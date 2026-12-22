"""Lossless layer streaming for the P4X echo model pair and S3 distilled TTS."""
from pathlib import Path
import numpy as np, zlib, struct, subprocess
p4=Path('work')
def u(n): return struct.pack('<I',n)
def pack(data):
    out=subprocess.run(['work/entropy'],input=u(len(data))+data,stdout=subprocess.PIPE,check=True).stdout
    assert len(out)==struct.unpack_from('<I',out)[0]+4
    assert subprocess.run(["work/test_pack"],input=out,stdout=subprocess.PIPE,check=True).stdout==data
    return out
def save(name,data):
    p=Path('work')/name
    if not p.exists() or p.read_bytes()!=data:p.write_bytes(data)
def pad(data):data.extend(bytes(-len(data)%16))
s=zlib.decompress((p4/'echo_asr.bin').read_bytes()[32:])
n,t,at,size=struct.unpack_from('<4I',s,8)
blob=bytearray(s[:n*96+t])
struct.pack_into('<I',blob,16,len(blob))
blob.extend(s[at:at+size])
pad(blob)
offsets=[]
for layer in range(14):
    offsets.append(len(blob))
    codes=bytearray();floats=bytearray()
    for i in range(n):
        rec=t+i*96
        k,d,r,c,rp,cp,a,b,g=struct.unpack_from('<64s8I',s,rec)
        k=k.rstrip(b'\0').decode()
        block=int(k.split('.')[1]) if k.startswith('blocks.') else 13 if 'head.' in k or k.startswith('norm.') else 12
        if block!=layer:continue
        if d==4:
            assert cp==g
            v=np.frombuffer(s,'u1',rp*cp//2,a).reshape(rp//16,cp//2,16).transpose(0,2,1)
            q=np.stack((v&15,v>>4),axis=-1).reshape(rp,cp//8,8)
            struct.pack_into('<II',blob,rec+84,len(codes),len(floats)*2)
            codes.extend((q[:,:,:4]|(q[:,:,4:]<<4)).tobytes())
            a=b;count=rp*2
        else:
            assert d==0
            struct.pack_into('<II',blob,rec+84,len(floats)*2,0)
            count=r*c
        floats.extend(np.frombuffer(s,'u1',count*2,a).reshape(2,count).T.copy().tobytes())
    assert len(codes)+2*len(floats)<=840000
    blob.extend(pack(codes)+pack(floats));pad(blob)
print('ASR',len(blob))
meta=len(blob)
m=(p4/'host_yomi.bin').read_bytes()
assert zlib.crc32(m)==0x66b34478
N=275200
blob.extend(pack(m[:-N*18]));pad(blob)
pos=0; yoffs=[]
for weights in [24576,393216]+[786432]*8+[1048576]*2:
    yoffs.append(len(blob))
    for base,stride in [(-N*18,1),(-N*17,1),(-N*16,16)]:
        i=len(m)+base+pos*stride
        blob.extend(pack(m[i:i+weights//32*stride]))
    pos+=weights//32;pad(blob)
assert pos==N
struct.pack_into('<I',blob,24,len(blob))
print('yomi',len(blob)-meta,'combined',len(blob),'start limit',hex(0xf90000-((len(blob)+65535)//65536)*65536))
save('trio.bin',blob)
save('asr_data.h',f'''#pragma once
constexpr unsigned asrSize={len(blob)},asrCRC=0x{zlib.crc32(blob):08x};
constexpr unsigned asrPages[]={{ {','.join(map(str,offsets))} }};
constexpr unsigned yomiMeta={meta},yomiPages[]={{ {','.join(map(str,yoffs))} }};
constexpr unsigned firstPage=0xf9-(asrSize+65535)/65536;
'''.encode())
tts=(p4/'tts.raw').read_bytes()
out=pack(tts[:212352])+pack(tts[212352:])
save('tts.pack',out)
print('tts',len(out),'app estimate',3688512-len(tts)+len(out)+60000)
for name in ['echo_layout.h','expanded_layout.h']:save(name,(p4/'p4'/name).read_bytes())
