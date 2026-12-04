"""Offline x86 regression replay against real vendor binaries; no hardware APIs.

Requires developer packages pefile and unicorn. Pass the pre-patch binary and
the newly generated scoped binary. Proprietary binaries are not test fixtures.
"""
import argparse
import struct
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_EBP, UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_ECX

MARKER=b' '+b'U0,0 '*8

def replay(binary,data,scoped=False,base=0x400000):
    pe=pefile.PE(str(binary));u=Uc(UC_ARCH_X86,UC_MODE_32)
    if pe.OPTIONAL_HEADER.ImageBase!=base:pe.relocate_image(base)
    u.mem_map(base,0x300000);u.mem_write(base,pe.get_memory_mapped_image())
    u.mem_map(0x100000,0x200000)
    bp,obj,raw,target=0x180000,0x200000,0x230000,0x240000
    def get(a):return struct.unpack('<I',u.mem_read(a,4))[0]
    def put(a,n):u.mem_write(a,struct.pack('<I',n))
    def string(a):return bytes(u.mem_read(a,4096)).split(b'\0')[0]
    def ret(value=0):
        sp=u.reg_read(UC_X86_REG_ESP);u.reg_write(UC_X86_REG_EAX,value)
        u.reg_write(UC_X86_REG_EIP,get(sp));u.reg_write(UC_X86_REG_ESP,sp+4)
    u.mem_write(raw,data);put(obj+0x14088,raw);put(obj+0x14084,len(data))
    put(bp-0x14,obj);put(bp-0x58,target);put(bp-0x124,1)
    put(bp-0x450,1) # stale prior mode must be reset by the real entry hook
    u.reg_write(UC_X86_REG_EBP,bp);u.reg_write(UC_X86_REG_ESP,bp-0x1000)
    u.reg_write(UC_X86_REG_ECX,obj)
    u.mem_write(0x260000,b'\xdb\x05'+struct.pack('<I',0x260100)+b'\xc3')
    phase='entry' if scoped else 'filter'
    def hook(uc,addr,size,unused):
        rva=addr-base;sp=uc.reg_read(UC_X86_REG_ESP)
        if phase=='entry':
            if rva==0xd857:uc.emu_stop()
            elif not (0xd851<=rva<=0xd857 or 0x1dd000<=rva<0x1df000):
                raise RuntimeError('Unexpected entry execution '+hex(addr))
            return
        if rva==0x6ef0:
            hay,needle=get(sp+4),string(get(sp+8));pos=string(hay).find(needle)
            ret(0 if pos<0 else hay+pos)
        elif rva in (0x105310,0x108450):
            value=int(string(get(sp+4)).split(b',')[0].split(b' ')[0])
            if rva==0x105310:ret(value & 0xffffffff)
            else:put(0x260100,value & 0xffffffff);uc.reg_write(UC_X86_REG_EIP,0x260000)
        elif rva==0x105700:
            destination,source,count=(get(sp+i) for i in (4,8,12))
            uc.mem_write(destination,bytes(uc.mem_read(source,count)));ret(destination)
        elif rva==0x105a70:
            destination,value,count=(get(sp+i) for i in (4,8,12))
            uc.mem_write(destination,bytes([value])*count);ret(destination)
        elif rva==0xf0ca:uc.emu_stop()
        elif not (0xe504<=rva<=0xf0ca or 0x1dd000<=rva<0x1df000 or 0x260000<=addr<0x260007):
            raise RuntimeError('Unexpected filter execution '+hex(addr))
    u.hook_add(UC_HOOK_CODE,hook)
    if scoped:
        u.emu_start(base+0xd851,base+0xd858,count=2000000)
        stripped=bytes(u.mem_read(raw,get(obj+0x14084)))
        expected=data.replace(MARKER,b' ',1)
        assert stripped==expected,'Marker must be removed without touching payload'
        marked=MARKER in data
        assert get(bp-0x450)==int(marked),'Per-invocation mode was not reset'
        assert u.reg_read(UC_X86_REG_ESP)==bp-0x1000,'Hook changed stack'
        assert u.reg_read(UC_X86_REG_ECX)==obj,'Hook changed receiver'
        phase='filter'
    put(obj+0x14080,raw);put(obj+0x1407c,get(obj+0x14084))
    u.emu_start(base+0xe504,base+0xf0cb,count=2000000)
    return bytes(u.mem_read(raw,get(obj+0x1407c)))

def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('original',type=Path);cli.add_argument('scoped',type=Path)
    args=cli.parse_args()
    fixtures=Path(__file__).parent/'fixtures'
    manual=(fixtures/'corteLaGuias.plt').read_bytes()
    data=manual.replace(b' IN ',b' IN TB26,4800,40800 CT1 ')
    tagged=data.replace(b' U0,640',MARKER+b'U0,640',1)
    corners=(b'U4800,40400',b'U0,40400',b'U0,400',b'U4800,400')
    baseline=replay(args.original,data)
    for base in (0x400000,0x14000000):
        ordinary=replay(args.scoped,data,True,base)
        converted=replay(args.scoped,tagged,True,base)
        assert ordinary==baseline,'Unmarked guided job differs from original vendor'
        assert all(mark not in ordinary for mark in corners)
        assert b'U0,640' not in ordinary,'Unmarked direction mark must be stripped'
        assert ordinary[ordinary.index(b'U402,38399'):]==data[data.index(b'U402,38399'):]
        assert all(mark in converted for mark in corners)
        assert b'U0,640 D0,520' in converted
        assert converted[converted.index(b'U402,38399'):]==baseline[baseline.index(b'U402,38399'):]
        for other in (manual,(fixtures/'corteLa.plt').read_bytes(),
                      tagged.replace(MARKER,b' '+b'U0,0 '*7,1)):
            assert replay(args.scoped,other,True,base)==replay(args.original,other), 'Ordinary job changed'
    print('PASS: marked guides preserved, marker removed, unmarked jobs byte-identical to vendor, stale mode reset, relocated image, artwork unchanged.')

if __name__=='__main__':main()
