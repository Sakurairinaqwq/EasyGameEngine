"""Produce deterministic test vectors from selected pure functions of the pinned ARM sample."""
import argparse
import hashlib
import math
import random
import re
import struct
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_SP, UC_ARM_REG_PC,
                               UC_ARM_REG_LR, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC)

SHA256 = '18b49eb4b87bb85070be0a8262e8038329874b51147a922e58d6615aeb988ae4'
END, DATA = 0x1000000, 0x1100000


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def as_float(x):
    return struct.unpack('<f', struct.pack('<I', x))[0]


def math_stub(cpu, addr, size, name):
    lo = cpu.reg_read(UC_ARM_REG_R0)
    if name == 'exp2':
        hi = cpu.reg_read(UC_ARM_REG_R1)
        x = struct.unpack('<d', struct.pack('<II', lo, hi))[0]
        a, b = struct.unpack('<II', struct.pack('<d', 2.0**x))
        cpu.reg_write(UC_ARM_REG_R0, a)
        cpu.reg_write(UC_ARM_REG_R1, b)
    else:
        cpu.reg_write(UC_ARM_REG_R0, bits({'cosf':math.cos, 'sinf':math.sin}[name](as_float(lo))))
    cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))


def collect(stream):
    if hashlib.file_digest(stream, 'sha256').hexdigest() != SHA256:
        raise ValueError('Wrong binary for this ABI fixture')
    elf = ELFFile(stream)
    syms = list(elf.get_section_by_name('.dynsym').iter_symbols())
    addresses = {s.name: s['st_value'] for s in syms}
    cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    cpu.mem_map(0x600000, END-0x600000)
    cpu.mem_map(DATA, 0x10000)
    for section in ['.text', '.plt', '.rodata']:
        sec = elf.get_section_by_name(section)
        cpu.mem_write(sec['sh_addr'], sec.data())
    cpu.reg_write(UC_ARM_REG_C1_C0_2, 0xf00000)
    # Resolve only math constants referenced through R_ARM_GLOB_DAT.
    for rel in elf.get_section_by_name('.rel.dyn').iter_relocations():
        symbol = syms[rel['r_info_sym']]
        if rel['r_info_type'] == 21 and symbol.name.startswith('_ZN3EGE4Math'):
            cpu.mem_write(rel['r_offset'], struct.pack('<I', symbol['st_value']))
    cpu.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
    for i, r in enumerate(elf.get_section_by_name('.rel.plt').iter_relocations()):
        name = syms[r['r_info_sym']].name
        if name in ('exp2','sinf','cosf'):
            target = elf.get_section_by_name('.plt')['sh_addr'] + 20 + i*12
            cpu.hook_add(UC_HOOK_CODE, math_stub, name, target, target)

    def call(symbol, r0, r1=0):
        cpu.reg_write(UC_ARM_REG_SP, DATA + 0xf000)
        cpu.reg_write(UC_ARM_REG_LR, END)
        cpu.reg_write(UC_ARM_REG_R0, r0)
        cpu.reg_write(UC_ARM_REG_R1, r1)
        try:
            cpu.emu_start(addresses[symbol], END, count=2000)
            if cpu.reg_read(UC_ARM_REG_PC) != END:
                raise ValueError('instruction limit')
        except Exception as e:
            raise RuntimeError(f'{symbol} at {cpu.reg_read(UC_ARM_REG_PC):#x}') from e
        return as_float(cpu.reg_read(UC_ARM_REG_R0))

    for s in sorted(addresses):
        m = re.fullmatch(r'_ZN3EGE13Interpolation\d+([A-Za-z]+)E([fv])', s)
        if m:
            for a in ([0.0] if m[2]=='v' else [0, .0625, .125, .25, .375, .499, .5, .501, .625, .75, .875, .9375, 1]):
                yield (m[1], a, call(s, bits(a)))
    rng = random.Random(0x454745)
    for name, symbol, n, k in [('v2m3','_ZN3EGE7Vector2mLERKNS_7Matrix3E',2,9),
                               ('v3m4','_ZN3EGE7Vector3mLERKNS_7Matrix4E',3,16),
                               ('v3m3','_ZN3EGE7Vector3mLERKNS_7Matrix3E',3,9),
                               ('m3m3','_ZN3EGE7Matrix3mLERKS0_',9,9),
                               ('m4m4','_ZN3EGE7Matrix4mLERKS0_',16,16),
                               ('quat','_ZN3EGE10QuaternionmLERKS0_',4,4)]:
        for case in range(12):
            x = [rng.randint(-12, 12) / 4 for _ in range(n+k)]
            if name=='v3m4' and case < 2:
                x[6::4] = [0,0,0,case]  # explicitly exercise w == 0 and w == 1
            cpu.mem_write(DATA, struct.pack(f'<{n+k}f', *x))
            call(symbol, DATA, DATA+n*4)
            yield (name, *x, *struct.unpack(f'<{n}f', cpu.mem_read(DATA, n*4)))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('output', type=Path)
    args = p.parse_args()
    with args.elf.open('rb') as stream:
        rows = list(collect(stream))
    args.output.write_text(''.join(' '.join(map(str, row))+'\n' for row in rows), encoding='ascii', newline='\n')
    print(len(rows), 'vectors,', len(set(row[0] for row in rows)), 'functions')
