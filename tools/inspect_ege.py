"""Read-only EGE ELF inventory. No library loading or Android toolchain required."""
import argparse
import csv
import hashlib
import json
import re
import subprocess
from collections import Counter, defaultdict
from pathlib import Path
from elftools.elf.elffile import ELFFile
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB

ENGINE = ('EGE', 'EGEFramework', 'EGEGameKit')
ROOT = re.compile(r'^_Z(?:Thn?\d+_|Tv[\w]+?_\d+_)?(?:T[VIS]|TT)?N[KVR]*(\d+)(\w+)')
TARGET = re.compile(r'^(?:EGE::(?:ModuleManager::(?:RegisterModule|Tick|ProcessMessage|ProcessEvent|ProcessDelayMessages|PowerOn|PowerOff|ResetResources|UnloadResources)|GeometryFile::LoadFromBinary|BinaryXMLFile::LoadFromStream|Interpolation::(?:QuadIn|QuadOut|Next|Middle|Linear|Current)|Vector3::operator\*=)|EGEFramework::(?:FFrameworkModule::(?:Initialize|Tick|Finalize)|FResourceManager::(?:Initialize|Init\w+ResourceSet)|F2DSprite::OnImport|F2DAnimation::OnImport|F2DAnimationTrack::OnImportKeyFrameInfo)|EGEGameKit::FGKModule::(?:Initialize|Tick|Render|Finalize))\(')


def owner(name):
    if name.startswith(('Java_', 'JNI_')):
        return 'JNI'
    m = ROOT.match(name)
    if m:
        ns = m[2][:int(m[1])]
        if ns in (*ENGINE, 'CS2', 'cs2server'):
            return ns
    return 'other'


def tsv(path, header, rows):
    with path.open('w', encoding='utf-8', newline='') as out:
        w = csv.writer(out, delimiter='\t', lineterminator='\n')
        w.writerow(header)
        w.writerows(rows)


def identify(s):
    return hex(s['st_value'] & ~1 if s['st_info']['type'] == 'STT_FUNC' else s['st_value'])


def inventory(file, out, filt):
    elf = ELFFile(file)
    if elf.elfclass != 32 or not elf.little_endian or elf['e_machine'] != 'EM_ARM':
        raise ValueError('Expected an ARM32 little-endian ELF')
    dyn = list(elf.get_section_by_name('.dynsym').iter_symbols())
    defined = [s for s in dyn if s['st_shndx'] != 'SHN_UNDEF']
    engine = [s for s in defined if owner(s.name) in ENGINE]
    demangled = subprocess.run([filt, '-n'], input=''.join(s.name + '\n' for s in engine),
                               capture_output=True, text=True, encoding='utf-8', check=True).stdout.splitlines()
    names = dict(zip([s.name for s in engine], demangled, strict=True))
    labels = {s['st_value'] & ~1: names.get(s.name, s.name) for s in defined if s['st_info']['type'] == 'STT_FUNC'}
    plt = elf.get_section_by_name('.plt')
    rel = elf.get_section_by_name('.rel.plt')
    # This build uses gold ARM PLT0 (20 bytes) and 12-byte entries.
    if plt.data()[:4] != bytes.fromhex('04e02de5') or 20 + 12*rel.num_relocations() != plt['sh_size']:
        raise ValueError('Unsupported PLT format; do not guess call targets')
    for i, entry in enumerate(rel.iter_relocations()):
        symbol = dyn[entry['r_info_sym']].name
        labels[plt['sh_addr'] + 20 + i * 12] = names.get(symbol, symbol)
    counts = defaultdict(Counter)
    for s in defined:
        counts[owner(s.name)][s['st_info']['type'][4:]] += 1
    file.seek(0)
    summary = dict(sha256=hashlib.file_digest(file, 'sha256').hexdigest(), byte_length=file.seek(0, 2),
                   architecture=elf['e_machine'], bits=elf.elfclass, flags=hex(elf['e_flags']),
                   has_symtab=elf.has_section('.symtab'), has_debug_info=elf.has_section('.debug_info'),
                   needed=[t.needed for t in elf.get_section_by_name('.dynamic').iter_tags('DT_NEEDED')],
                   dynamic_entries=len(dyn), defined=len(defined), undefined_named=sum(1 for s in dyn if s.name and s['st_shndx']=='SHN_UNDEF'),
                   by_owner=counts, engine_records=len(engine), undecoded=sum(n==value for n,value in names.items()))
    out.mkdir(exist_ok=True, parents=True)
    summary_text = json.dumps(summary, ensure_ascii=False, indent=2, sort_keys=True)
    (out/'summary.json').write_text(summary_text + '\n', encoding='utf-8')
    print(summary_text)
    rows = [(owner(s.name), identify(s), s['st_size'], s['st_info']['type'][4:],
             ('thumb' if s['st_value'] & 1 else 'arm') if s['st_info']['type']=='STT_FUNC' else '-',
             names[s.name], s.name) for s in engine]
    tsv(out/'engine.tsv', ['owner','va','size','kind','mode','signature','mangled'], sorted(rows, key=lambda r:(r[0],r[5],r[6])))
    ro = elf.get_section_by_name('.rodata')
    strings = []
    for pat, enc in [(rb'[ -~]{5,}', 'ascii'), (rb'(?:[ -~]\x00){2,}', 'utf-16le')]:
        for m in re.finditer(pat, ro.data()):
            strings.append((hex(ro['sh_addr'] + m.start()), enc, m[0].decode(enc)))
    paths = [r for r in strings if re.search(r'(?:Include|Source)[\\/](?:Engine|EGEFramework|EGEGameKit|Module|Platform|Interface)[\\/].*\.(?:cpp|h|inl)$',r[2])]
    tsv(out/'source_paths.tsv', ['va','encoding','path'], paths)
    patterns = [r for r in strings if r[2].startswith('*.') and ' ' not in r[2]]
    tsv(out/'patterns.tsv', ['va','encoding','pattern'], patterns)
    getters, fields = [], []
    # This sample uses PIC via a per-library GOT base. Only keep
    # printable wide string literals, not arbitrary referenced data.
    got = 0xe980f4 if summary['sha256']=='18b49eb4b87bb85070be0a8262e8038329874b51147a922e58d6615aeb988ae4' else None
    wide = {int(a,16):v for a,enc,v in strings if enc=='utf-16le' and re.fullmatch(r'[A-Za-z_0-9]{1,64}',v)}
    calls, virtuals = [], []
    text = elf.get_section_by_name('.text')
    code = text.data()
    for s in engine:
        signature = names[s.name]
        if s['st_info']['type'] != 'STT_FUNC':
            continue
        va = s['st_value'] & ~1
        start = va - text['sh_addr']
        if re.fullmatch(r'(EGE|EGEFramework|EGEGameKit)::\w+::Get(ResourceType|FileID)\(\) const', signature):
            raw=code[start:start+s['st_size']]
            if s['st_value'] & 1 and len(raw)==4 and raw[1:]==bytes.fromhex('207047'):
                getters.append((signature.split('::')[-1].split('(')[0], raw[0], signature.split('::')[1], hex(va),raw.hex()))
        # Include the model and skeleton template layers that own the hierarchy and key list.
        inspect_import = re.match(r'^(?:EGEFramework|EGEGameKit)::(?:F\w+|TF(?:Model|ModelAniTrack|ModelAniPlayer|Skeleton|SkeletonBone)<.*>)::(?:OnImport\w*|Import|GetResTypeAndName|LoadPackageFile)\(',signature)
        if not TARGET.match(signature) and not (got and inspect_import and 'CS2::' not in signature):
            continue
        dis = Cs(CS_ARCH_ARM, CS_MODE_THUMB if s['st_value'] & 1 else CS_MODE_ARM)
        prev = []
        for i in dis.disasm(code[start:start + s['st_size']], va):
            if got and i.mnemonic in ('ldr','ldr.w') and (m:=re.search(r'\[pc, #(0x[0-9a-f]+|[0-9]+)\]',i.op_str)):
                loc=((i.address+4)&~3)+int(m[1],0)-text['sh_addr']
                ptr=(int.from_bytes(code[loc:loc+4],'little')+got)&0xffffffff
                if ptr in wide:
                    fields.append((signature.split('(')[0],hex(i.address),hex(ptr),wide[ptr]))
            if not TARGET.match(signature):
                continue
            if i.mnemonic in ('bl', 'blx', 'b.w'):
                if i.op_str.startswith('#'):
                    addr = int(i.op_str[1:], 0)
                    if not va <= addr < va + s['st_size']:
                        calls.append((signature, hex(i.address), i.mnemonic, hex(addr), labels.get(addr, '?')))
                elif i.mnemonic == 'blx':
                    virtuals.append((signature,hex(i.address),'; '.join(prev[-5:]),i.op_str))
            prev.append(i.mnemonic+' '+i.op_str)
    tsv(out/'calls.tsv', ['caller','site','instruction','target','callee'], calls)
    tsv(out/'indirect.tsv', ['caller','site','preceding_instructions','register'], virtuals)
    tsv(out/'type_ids.tsv', ['getter','id','class','va','thumb_hex'], sorted(getters))
    tsv(out/'import_fields.tsv', ['method','site','string_va','candidate'], sorted(fields))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--cxxfilt', default='c++filt')
    args = p.parse_args()
    with args.elf.open('rb') as stream:
        inventory(stream, args.output, args.cxxfilt)
