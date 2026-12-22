"""Pack ASR and contextual chibi-yomi for the offline echo demo."""
import numpy as np,struct,zlib
from pathlib import Path
work=Path('work')
repo=work
def put(name,data):
    Path(name).write_bytes(data)
    print(name,len(data),flush=True)
def asr():
    s=bytearray(zlib.decompress((work/'ctc.bin').read_bytes()[32:]))
    n,t=struct.unpack_from('<II',s,8)
    ranges=[]
    from ctc import read_safetensors
    # 10 levels per output row inside Conformer blocks, packed into the
    # existing four-bit PIE layout. Keep the front-end and CTC heads intact.
    density=9.0
    weights=read_safetensors(work/"asr/model.safetensors")
    for i in range(n):
        k,d,r,cc,rp,cp,a,b,g=struct.unpack_from('<64s8I',s,t+i*96)
        if d==4:
            assert cp==g
            name=k.rstrip(b'\0').decode()
            if name.startswith("blocks."):
                # Preserve mean and variance of each row while limiting entropy.
                w=weights[name].astype('f4')
                assert w.shape==(r,cc)
                mu=w.mean(axis=1,keepdims=True)
                std=w.std(axis=1,keepdims=True)
                lo=w.min(axis=1,keepdims=True)
                step=np.maximum((w.max(axis=1,keepdims=True)-lo)/density,1e-10)
                q=np.rint((w-lo)/step).clip(0,15)
                scale=std/np.maximum(q.std(axis=1,keepdims=True),1.e-9)
                off=mu-scale*q.mean(axis=1,keepdims=True)
                sm=np.zeros((2,rp),'f4')
                sm[0,:r]=scale[:,0]
                sm[1,:r]=off[:,0]
                v=np.zeros((rp,cp),'u1')
                v[:r,:cc]=q
                v=v.reshape(rp//16,16,cp//2,2)
                s[a:a+rp*cp//2]=(v[...,0]|(v[...,1]<<4)).transpose(0,2,1).tobytes()
                s[b:b+rp*8]=sm.tobytes()
            ranges.append((b,rp*2))
        else:
            assert d==0
            ranges.append((a,r*cc))
    for off,count in ranges:
        x=np.frombuffer(s,'<f4',count,off)
        assert np.isfinite(x).all() and abs(x).max()<65504
        q=x.astype('<f2').view('u1').reshape(count,2)
        s[off:off+count*4]=q.T.copy().tobytes()+bytes(count*2)
    (work/'p4/asr_ranges.inc').write_text(''.join('{%d,%d},\n'%p for p in ranges))
    z=zlib.compress(s,9)
    header=struct.pack('<4s4I12x',b'CHB1',1,len(s),len(z),zlib.crc32(s))
    put(work/'echo_asr.bin',header+z)
    return s
def yomi(s):
    m=(repo/'yomi.bin').read_bytes()
    assert len(m)==6822264 and zlib.crc32(m)==0xe528c11f
    x=np.frombuffer(m[715504:],np.uint8).reshape(-1,20)
    first=3*10046
    assert len(x)-first==(10124720-1318320)//32
    def rows(a,b):return x[first+(a-1318320)//32:first+(b-1318320)//32]
    sel=rows(1318320,10124720)
    q=sel[:,4:].copy()
    coeff=sel[:,:4].copy().view('<i2').astype(np.int32)
    mul,offset=coeff.T
    # Q7 slope in units of 8, signed Q7 centre at code 8, units of 64.
    slope=np.clip((mul+4)//8,0,255).astype('u1')
    center=np.clip((offset+8*mul+32)//64+128,0,255).astype('u1')
    v=np.concatenate([q&15,q>>4],axis=1).astype(np.int32)
    a=(mul[:,None]*v+offset[:,None]+64)>>7
    b=(((v-8)*(slope.astype('i4')*8)[:,None])+((center.astype('i4')-128)*64)[:,None]+64)>>7
    print('Yomi int8 diff',np.mean(abs(a-b)),np.max(abs(a-b)))
    codes=set(ord(c) for c in s[s.index(b'kana_tokens\t'):].split(b'\0')[0].decode() if ord(c)>31)
    codes.update(map(ord,'、。？！!?'))
    alpha=np.frombuffer(m,'<u4',10046,187536)
    ids=np.asarray([i for i,c in enumerate(alpha) if i<2 or c in codes])
    print('char count',len(ids))
    # Sparse expanded layout retains only reachable entries but all layers.
    meta=bytearray()
    def add(off,part):
        meta.extend(struct.pack('<II',off,len(part))+part)
    for a0,b0 in [(0,81648),(227728,375024)]:add(a0,m[a0:b0])
    for a0,b0 in [(81648,187536),(455408,715504)]:
        v=np.frombuffer(m[a0:b0],'<f4')
        assert np.isfinite(v).all() and abs(v).max()<65504
        add(a0|0x80000000,v.astype('<f2').view('u1').reshape(-1,2).T.copy().tobytes())
    add(187536,alpha[ids].tobytes())
    add(415216,np.frombuffer(m,'<f4',10046,415216)[ids].tobytes())
    add(715504,x[:10046*3].reshape(10046,60)[ids].tobytes())
    meta.extend(bytes(8))
    data=bytes(meta)+slope.tobytes()+center.tobytes()+q.tobytes()
    z=zlib.compress(data,9)
    put(work/'echo_yomi.bin',z)
    pos=((work/'echo_asr.bin').stat().st_size+15)&~15
    assert 0x6d0000<pos<0x8c0000
    n=min(0x8c0000-pos,len(z)-4194304-16)
    put(work/'tail.bin',z[4194304+n:])
    put(work/'host_yomi.bin',data)
    import re
    cfg=(repo/'p4/yomi_layout.h').read_text()
    assert len(ids)*60+715504<=1318320-320000
    cfg=re.sub(r'\{(\d{7}),',lambda m:'{'+str(int(m[1])-320000)+',',cfg)
    (work/'p4/expanded_layout.h').write_text(cfg.replace('expandedSize=10124720','expandedSize=9804720'))
    (work/'p4/echo_layout.h').write_text(f'''constexpr int echoChars={len(ids)}, echoSize={len(data)}, echoBlocks={len(sel)};
constexpr int spillAddress={0x330000+pos-0x6d0000}, spillBytes={n};
constexpr uint32_t echoCRC=0x{zlib.crc32(data):08x};
''')
if __name__=='__main__':
 s=asr()
 yomi(s)
 print('app limit',0x310000,'bytes including tail')
