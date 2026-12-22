#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#ifndef CHECK_PACK
#include "asr_data.h"
#endif
namespace streamed {
// One reader on the producer task. Expand directly into the current stage.
// rANS with 11 probability bits. Each page is covered by the startup CRC.
inline const uint8_t *base;
inline uint32_t table[2048];
inline uint32_t word(const uint8_t *p){uint32_t v;memcpy(&v,p,4);return v;}
inline unsigned length(const uint8_t *p){return word(p+4);}
inline const uint8_t *next(const uint8_t *p){return p+4+word(p);}
inline const uint8_t *decode(const uint8_t *p,void *dst,unsigned capacity){
    uint32_t n=length(p);
    if(n>capacity)throw std::runtime_error("Page too large");
    auto end=next(p);
    p+=8;
    unsigned j=0;
    for(unsigned c=0;c<256;++c){
        unsigned f=p[0]+256*p[1];p+=2;
        if(j+f>2048) throw std::runtime_error("Frequency");
        for(unsigned k=0;k<f;k++)table[j++]=c|(f<<8)|(k<<20);
    }
    if(j!=2048)throw std::runtime_error("Frequency sum");
    auto out=static_cast<uint8_t*>(dst);
    uint32_t x=word(p);p+=4;
    for(unsigned i=0;i<n;i++){
        uint32_t v=table[x&2047];
        out[i]=uint8_t(v);
        x=(x>>11)*((v>>8)&4095)+(v>>20);
        while(x<(1u<<23)){
            if(p==end)throw std::runtime_error("End of page");
            x=(x<<8)|*p++;
        }
    }
    if(p!=end || x!=(1u<<23))throw std::runtime_error("Invalid page");
    return p;
}
}
namespace chibi { uint8_t *layerMemory(); }
