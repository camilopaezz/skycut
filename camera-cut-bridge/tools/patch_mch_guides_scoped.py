"""Version-checked Mch patch: only jobs bearing the bridge marker keep guides.

The receiver removes the pen-up-only marker from its input buffer. A private
stack local selects guide handling for this invocation only. Unmarked jobs
retain both original vendor branches. All hooks are position independent.
"""
import argparse
import hashlib
import struct
from pathlib import Path
from patch_mch_manifest import parse_pe, rva_to_off

BASE='36635db74e73e7735828bf954b972c59f5e380cce5c92a51739dacea78170ffc'
GLOBAL='feda6236b7caeba5a6c773a0bbca705f380fab5b245c51892b15a1136c3fea41'
SCOPED='f11f4b69622a2390495bbe111d0f43165b6b3d9b68f39fa1dd2b6dfb95a82ec4'
MARKER=b' '+b'U0,0 '*8
GUARD=struct.pack('<i',-0x450)

class Code:
    def __init__(self,rva): self.rva=rva;self.data=bytearray();self.labels={};self.refs=[]
    def emit(self,data): self.data.extend(bytes.fromhex(data) if isinstance(data,str) else data)
    def label(self,name): self.labels[name]=self.rva+len(self.data)
    def jump(self,opcode,target):
        self.emit(opcode);self.refs.append((len(self.data),target));self.emit(b'\0'*4)
    def finish(self):
        for pos,target in self.refs:
            address=self.labels[target] if isinstance(target,str) else target
            struct.pack_into('<i',self.data,pos,address-(self.rva+pos+4))
        return bytes(self.data)

def hooks(rva):
    c=Code(rva)
    c.label('entry');c.emit('9c 60')
    c.emit(b'\xc7\x85'+GUARD+struct.pack('<I',0))
    # ECX still contains the receiver object at this point in the prologue.
    c.emit('8b c1 8b 88 84 40 01 00 8b b0 88 40 01 00')
    c.emit('85 f6');c.jump('0f84','done')
    c.emit('81 f9');c.emit(struct.pack('<I',64*1024*1024));c.jump('0f87','done')
    c.emit('83 f9');c.emit(bytes([len(MARKER)]));c.jump('0f82','done')
    c.emit('89 f2 01 ca 83 e9');c.emit(bytes([len(MARKER)-1]))
    c.jump('e8','pic');c.label('pic');c.emit('5f 81 c7')
    marker_offset=len(c.data);c.emit(b'\0'*4)
    c.emit('fc');c.label('scan');c.emit('51 56 57 b9')
    c.emit(struct.pack('<I',len(MARKER)));c.emit('f3 a6 5f 5e 59')
    c.jump('0f84','found');c.emit('46 49');c.jump('0f85','scan');c.jump('e9','done')
    c.label('found');c.emit('89 f7 47 83 c6');c.emit(bytes([len(MARKER)]))
    c.emit('89 d1 29 f1 f3 a4 c6 07 00 8b 44 24 18') # saved ECX in pushad frame
    c.emit('83 a8 84 40 01 00');c.emit(bytes([len(MARKER)-1]))
    c.emit(b'\xc7\x85'+GUARD+struct.pack('<I',1))
    c.label('done');c.emit('61 9d 89 4d ec 8b 45 ec');c.jump('e9',0xd857)
    c.label('corner');c.emit(b'\x83\xbd'+GUARD+b'\0');c.jump('0f85',0xed41)
    c.emit('83 bd 18 fe ff ff 00');c.jump('e9',0xed3f)
    c.label('direction');c.emit(b'\x83\xbd'+GUARD+b'\0');c.jump('0f85',0xf0ca)
    c.emit('83 bd dc fe ff ff 00');c.jump('e9',0xedb5)
    c.label('marker');c.emit(MARKER)
    struct.pack_into('<i',c.data,marker_offset,c.labels['marker']-c.labels['pic'])
    return c.finish(),c.labels

def patch(data):
    digest=hashlib.sha256(data).hexdigest()
    if SCOPED and digest==SCOPED:return data
    _,_,sections,_=parse_pe(data);result=bytearray(data)
    def replace(rva,before,after):
        offset=rva_to_off(rva,sections,len(result))
        if result[offset:offset+len(before)]!=before:raise ValueError('Unexpected bytes at '+hex(rva))
        if len(before)!=len(after):raise ValueError('Patch size mismatch')
        result[offset:offset+len(before)]=after
    if digest==GLOBAL:
        replace(0xed3f,bytes.fromhex('90 90'),bytes.fromhex('75 29'))
        replace(0xedb5,bytes.fromhex('e9 10 03 00 00 90'),bytes.fromhex('0f 84 0f 03 00 00'))
    if hashlib.sha256(result).hexdigest()!=BASE:raise ValueError('Unsupported CameraCutMch binary')
    pe=struct.unpack_from('<I',result,0x3c)[0];coff=pe+4;opt=coff+20
    count=struct.unpack_from('<H',result,coff+2)[0]
    table=opt+struct.unpack_from('<H',result,coff+16)[0];header=table+count*40
    if header+40>min(s[2] for s in sections):raise ValueError('No section header space')
    file_align=struct.unpack_from('<I',result,opt+36)[0]
    section_align=struct.unpack_from('<I',result,opt+32)[0]
    align=lambda n,a:(n+a-1)//a*a
    rva=align(max(s[0]+max(s[1],s[3]) for s in sections),section_align)
    code,labels=hooks(rva)
    for site,name,old in ((0xd851,'entry','89 4d ec 8b 45 ec'),
                          (0xed38,'corner','83 bd 18 fe ff ff 00'),
                          (0xedae,'direction','83 bd dc fe ff ff 00')):
        before=bytes.fromhex(old)
        after=b'\xe9'+struct.pack('<i',labels[name]-(site+5))+b'\x90'*(len(before)-5)
        replace(site,before,after)
    replace(0xd821,bytes.fromhex('81 ec 34 04 00 00'),bytes.fromhex('81 ec 44 04 00 00'))
    replace(0xf696,bytes.fromhex('81 c4 40 04 00 00'),bytes.fromhex('81 c4 50 04 00 00'))
    raw=align(len(result),file_align);size=align(len(code),file_align)
    result.extend(b'\0'*(raw-len(result)));result.extend(code);result.extend(b'\0'*(raw+size-len(result)))
    result[header:header+40]=struct.pack('<8sIIIIIIHHI',b'.scguide',len(code),rva,size,raw,0,0,0,0,0x60000020)
    struct.pack_into('<H',result,coff+2,count+1)
    struct.pack_into('<I',result,opt+4,struct.unpack_from('<I',result,opt+4)[0]+size)
    struct.pack_into('<I',result,opt+56,align(rva+len(code),section_align))
    struct.pack_into('<I',result,opt+64,0)
    return bytes(result)

def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('source',type=Path);cli.add_argument('output',type=Path)
    args=cli.parse_args()
    if args.source.resolve()==args.output.resolve():cli.error('Output must differ from source')
    result=patch(args.source.read_bytes())
    with args.output.open('xb') as stream:stream.write(result)
    print('Scoped guide-preserving CameraCutMch:',args.output)
    print('SHA256:',hashlib.sha256(result).hexdigest())

if __name__=='__main__':main()
