"""Check the desktop converters against the pinned ARM Bxml and Geom functions.
Only these synthetic objects are used. No JNI, initializers, native loading or game code.
"""
import argparse
import ast
import hashlib
import io
import os
from pathlib import Path
import struct
import subprocess
import tempfile
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1, UC_ARM_REG_R2 as R2,
    UC_ARM_REG_R3 as R3, UC_ARM_REG_PC as PC, UC_ARM_REG_LR as LR, UC_ARM_REG_SP as SP,
    UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC)

SHA = '18b49eb4b87bb85070be0a8262e8038329874b51147a922e58d6615aeb988ae4'
ROOT = Path(__file__).resolve().parents[1]


class Fixture:
    def __init__(self, data, thumb):
        if hashlib.sha256(data).hexdigest() != SHA:
            raise ValueError('This test is specific to the original EGE sample')
        elf = ELFFile(io.BytesIO(data))
        syms = list(elf.get_section_by_name('.dynsym').iter_symbols())
        self.symbols = {s.name: s['st_value'] for s in syms if s['st_value']}
        self.sizes = {s['st_value']: s['st_size'] for s in syms if s['st_size']}
        self.plt = {0x61bed0 + i*12: syms[r['r_info_sym']].name for i,r in
                    enumerate(elf.get_section_by_name('.rel.plt').iter_relocations())}
        self.got = {r['r_offset']: syms[r['r_info_sym']].name for r in
                    elf.get_section_by_name('.rel.dyn').iter_relocations() if r['r_info_sym']}
        self.cpu = u = Uc(UC_ARCH_ARM, UC_MODE_THUMB if thumb else UC_MODE_ARM)
        u.mem_map(0x600000, 0xa00000)
        for seg in elf.iter_segments():
            if seg['p_type']=='PT_LOAD':
                start = seg['p_vaddr']
                skip = max(0,0x600000-start)
                u.mem_write(start+skip,seg.data()[skip:])
        u.reg_write(UC_ARM_REG_C1_C0_2, 0xf00000)
        u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)

    def get(self, addr):
        return int.from_bytes(self.cpu.mem_read(addr,4),'little')

    def put(self, addr, *values):
        self.cpu.mem_write(addr,struct.pack('<'+'I'*len(values),*values))

    def wide(self, addr):
        b=bytearray()
        while self.cpu.mem_read(addr,2)!=b'\0\0':
            b+=self.cpu.mem_read(addr,2)
            addr+=2
            assert len(b)<4096
        return b.decode('utf-16le')


def bxml(data, buf, compact):
    f=Fixture(data,False)
    u,get,put=f.cpu,f.get,f.put
    u.mem_map(0x2000000,0x200000)
    reg,setr=u.reg_read,u.reg_write
    file,reader,status=0x2000000,0x2000100,0x2000200
    vreader,vfile,velem=0x2000300,0x2000400,0x2000500
    tramp,end=0x2001000,0x2002000
    put(file,vfile); put(reader,vreader)
    put(vfile+0x5c,tramp+0x100)
    put(velem+0x40,f.symbols['_ZNK3EGE16BinaryXMLElement16GetParentElementEv'])
    for n in range(0x30,0x78,4):
        put(vreader+n,tramp+n)
    pos,heap=0,0x2040000

    def hook(cpu,a,size,ctx):
        nonlocal pos,heap
        p,q,r=reg(R0),reg(R1),reg(R2)
        if a in (0x61bee8,0x61c074):
            setr(R0,heap); heap+=(p+15)&~15
            assert heap<0x21f0000
        elif a==0x66ac80: # append one pointer to the string table
            put(p+12,0x2020000);put(0x2020000+get(p)*4,get(q));put(p,get(p)+1)
        elif a in (tramp+0x100,0x61c08c): # initial Unload and heap free
            pass
        elif a==tramp+0x30:
            pos=(pos+3)&~3
        elif tramp<=a<tramp+0x80:
            width={0x50:r,0x54:1,0x58:2,0x5c:4,0x60:1,0x64:2,0x68:4,0x70:4,0x74:8}[a-tramp]
            assert pos+width<=len(buf)
            u.mem_write(q,buf[pos:pos+width]);pos+=width;setr(R0,width)
        elif a==0xa510be: # fix unrelocated element vtables for the final parent walk
            for i in range(get(file+0x28)):
                put(get(file+0x2c)+i*40,velem)
            return
        elif a==0x622818:
            setr(PC,0xb1b681);return
        else:
            setr(PC,f.symbols[f.plt[a]]);return
        setr(PC,reg(LR))

    for a in (0x61bee8,0x61c074,0x61c08c,0x66ac80,0x66ac98,0x66acc8,0x66acd4,0x66ace0,0x66ad88,0x66ad94,0x622818,0xa510be):
        u.hook_add(UC_HOOK_CODE,hook,begin=a,end=a)
    u.hook_add(UC_HOOK_CODE,hook,begin=tramp,end=tramp+0x100)
    setr(SP,0x21ff000);setr(LR,end);setr(R0,status);setr(R1,file);setr(R2,reader)
    u.emu_start(0xa5103d,end,count=200000)
    assert reg(PC)==end and get(status)==1 and pos==len(buf)
    root=get(file+0x14)
    first=get(root+12);second=get(first+28)
    child=get(root+28);sibling=get(child+24)
    assert f.wide(get(root+4))=='r' and f.wide(get(first+4))=='a' and f.wide(get(second+4))=='b'
    assert get(second+24)==first and get(child+16)==root and get(sibling+20)==child
    if compact:
        assert (f.wide(get(child+4)),f.wide(get(sibling+4)),f.wide(get(child+8)))==('c','zz','中&')
        assert f.wide(get(first+8))=='中&' and get(second+8)==0xfffffffe
    else:
        assert (f.wide(get(child+4)),f.wide(get(sibling+4)),f.wide(get(child+8)))==('foo','bar','中😀')
        assert f.wide(get(first+8))=='1' and f.wide(get(second+8))=='"\n&'
    print('Bxml: ARM LoadFromStream validated',pos,'bytes')


def geom(data):
    f=Fixture(data,True)
    u,get,put=f.cpu,f.get,f.put
    u.mem_map(0x1000000,0x200000)
    def read(p,n): return bytes(u.mem_read(p,n))
    for addr,name in f.got.items():
        if addr>=0xe944b0 and name in f.symbols:
            put(addr,f.symbols[name])
    for vt in (0xe7f8c4,0xe7cbe4,0xe7cec8,0xe7f9a4):
        for i in range(8,f.sizes[vt],4):
            if f.got.get(vt+i) in f.symbols:
                put(vt+i,f.symbols[f.got[vt+i]])
    heap=0x1100000
    def alloc(n):
        nonlocal heap
        ret=heap;heap+=(n+7)&~7
        assert heap<0x1200000
        return ret

    def hook(cpu,addr,size,ctx):
        a,b,c=(u.reg_read(j) for j in (R0,R1,R2))
        name=f.plt[addr]
        if name=='__aeabi_memcpy':u.mem_write(a,read(b,c))
        elif name=='__aeabi_memset':u.mem_write(a,bytes([c])*b)
        elif name=='__umodsi3':a%=b
        elif name=='_ZN3EGE8Platform12StringLengthEPKw':a=len(f.wide(a).encode('utf-16le'))//2
        elif name in ('_Znwj','_Znaj','_ZN3EGE8Platform11GlobalAllocEj'):a=alloc(a)
        elif name in ('_ZdaPv','_ZN3EGE8Platform10GlobalFreeEPv'):pass
        elif name=='_ZN3EGE8Platform13GetEndianTypeEv':a=0
        elif name=='_ZN3EGE8Platform13CompareStringEPKwS2_NS_6_uboolE':a=int(f.wide(a)!=f.wide(b))
        elif name in f.symbols and any(t in name for t in ('Geometry','StringIwL','Vector3')):
            u.reg_write(PC,f.symbols[name]);return
        else: raise RuntimeError(name)
        u.reg_write(R0,a);u.reg_write(PC,u.reg_read(LR))
    u.hook_add(UC_HOOK_CODE,hook,begin=0x61bebc,end=0x68abce)
    def call(addr,*args):
        u.reg_write(SP,0x10fe000);u.reg_write(LR,0x10ff001)
        for register,value in zip((R0,R1,R2,R3),args):u.reg_write(register,value)
        u.emu_start(addr|1,0x10ff000,count=150000)
        assert u.reg_read(PC)==0x10ff000
    def string(dest,text):
        raw=text.encode('utf-16le');addr=alloc(len(raw)+2)
        u.mem_write(addr,raw+b'\0\0');put(dest,addr,len(raw)//2,len(raw)//2+1)

    file,chunk,stream,status,buffer=0x1000100,0x1000400,0x1000700,0x1000a00,0x1010000
    put(0xe980f4-0x3a14,0x1008000)
    call(0xa54b60,file)
    put(file+0x120,1,1,10,chunk-8);put(chunk-8,chunk);put(chunk,0xe7f8c4+8)
    string(chunk+0x14,'M网')
    for i in range(18):string(chunk+0x60+12*i,['a','UV2'][i] if i<2 else '')
    put(chunk+0x20,1,0x1fb,76,1,3,2)
    vertex=struct.pack('<3fI7fI7f',1,-2,3.5,0x80402010,0,0,1,0.25,0.75,-1,2,0x04030201,0.25,0.5,0.125,0.125,1,0,0)
    put(chunk+0x180,0x1001000,0x1001100);u.mem_write(0x1001000,vertex);u.mem_write(0x1001100,b'\0'*6)
    put(stream,0xe7cec8+8);put(stream+0x10,65536,buffer,buffer)
    call(0xa5529c,status,file,stream,0)
    assert get(status)==1
    blob=read(buffer,get(stream+0x18)-buffer)
    assert hashlib.sha256(blob).hexdigest()=='7cb9fef913d848abcb6494a9980c21570d9cb31d5e3875b6108530e67088e668'
    for build in [2,1,0]:
        src=blob if build==2 else (blob[:10]+bytes([build])+blob[11:388]+struct.pack('<I',1)*(4+build)
                                 +blob[392:468 if build else 456]+blob[468:])
        u.mem_write(buffer,src);put(stream,0xe7cbe4+8);put(stream+0x10,0,0,len(src),buffer,buffer)
        target=alloc(0x130);call(0xa54b60,target);put(target+0x124,1);put(target+0x12c,alloc(8));put(status,0)
        call(0xa54eb0,status,target,stream)
        m=get(get(target+0x12c))
        assert get(status)==1 and get(stream+0x20)-buffer==len(src) and get(m+0x28)==(76 if build else 64)
        assert read(get(m+0x180),get(m+0x28))==vertex[:get(m+0x28)] and read(get(m+0x184),6)==b'\0'*6
        assert f.wide(get(m+0x14))=='M网' and f.wide(get(m+0x6c))=='UV2'
        print(f'Geom: ARM LoadFromBinary 1.0.0.{build} validated {len(src)} bytes')
    return blob


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('Run without -O; checks depend on assertions')
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('asset_tool',type=Path)
    args=p.parse_args()
    image=args.elf.read_bytes()
    with tempfile.TemporaryDirectory(dir=os.getenv('PI_SCRATCH_DIR')) as temp:
        folder=Path(temp)
        def convert(op,source,target):
            subprocess.run([args.asset_tool.resolve(),op,folder/source,folder/target],check=True)
            return (folder/target).read_bytes()
        (folder/'test.xml').write_text('<r a="1" b="&quot;&#10;&amp;"><foo>中😀</foo><bar/></r>',encoding='utf-8')
        bxml(image,convert('bxml','test.xml','test.bin'),False)
        fixture=(ROOT/'bxml/tests/BinaryXMLTests.cpp').read_text(encoding='utf-8').split('const Bytes compact{',1)[1].split('};',1)[0]
        bxml(image,bytes(ord(v) if isinstance(v,str) else v for v in ast.literal_eval('['+fixture+']')),True)
        original=geom(image)
        (folder/'arm.geom').write_bytes(original)
        convert('mesh-xml','arm.geom','arm.xml')
        convert('bxml','arm.xml','arm.bxml')
        assert convert('geom','arm.bxml','desktop.geom')==original
        print('Geom: ARM -> desktop XML -> Bxml -> Geom, byte-identical')
