// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tts.h"
#include "yomi.h"
#include <esp_partition.h>
#include <esp_heap_caps.h>
#include <miniz.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
extern "C" const uint8_t yomi_tail[],yomi_tail_end[];
namespace echo_voice {
namespace storage {
#include "echo_layout.h"
}
// Read zlib stream in bounded chunks directly into the model's PSRAM.
inline bool load(int off,void *dst,int len){
    auto *p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_ANY,"files");
    if(off || !p || p->address!=0xa30000 || p->size!=0x400000 || len<=0)return false;
    auto *factory=esp_partition_find_first(ESP_PARTITION_TYPE_APP,ESP_PARTITION_SUBTYPE_ANY,"factory");
    constexpr size_t spill=storage::spillAddress, extra=storage::spillBytes;
    if(!factory || factory->address!=0x20000 || spill<0x330000 ||
       spill+extra>factory->address+factory->size)return false;
    auto *dec=(tinfl_decompressor*)heap_caps_malloc(sizeof(tinfl_decompressor),MALLOC_CAP_SPIRAM);
    constexpr size_t block=32768;
    auto *buf=(uint8_t*)heap_caps_malloc(block,MALLOC_CAP_SPIRAM);
    if(!dec || !buf){free(dec);free(buf);return false;}
    tinfl_init(dec);
    const size_t total=p->size+extra+size_t(yomi_tail_end-yomi_tail);
    size_t pos=0,written=0;
    auto *out=(uint8_t*)dst;
    bool ok=false;
    while(pos<total){
        size_t count=std::min(block,total-pos);
        if(pos<p->size){
            count=std::min(count,size_t(p->size-pos));
            if(esp_partition_read(p,pos,buf,count)!=ESP_OK)break;
        }else if(pos<p->size+extra){
            count=std::min<size_t>(count,p->size+extra-pos);
            if(esp_partition_read(factory,spill-factory->address+pos-p->size,buf,count)!=ESP_OK)break;
        }else memcpy(buf,yomi_tail+(pos-p->size-extra),count);
        size_t in=count,space=len-written;
        auto result=tinfl_decompress(dec,buf,&in,out,out+written,&space,
          TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF|
          (pos+count<total?TINFL_FLAG_HAS_MORE_INPUT:0));
        pos+=in;written+=space;
        if(result==TINFL_STATUS_DONE){ok=pos==total && written==size_t(len);break;}
        if(result!=TINFL_STATUS_NEEDS_MORE_INPUT || !in)break;
    }
    free(buf);free(dec);return ok;
}
using Reading=chibi::yomi::Reading;
// The CTC kana vocabulary contains single three-byte katakana, '?' and '_'.
inline bool small(const std::string &s,size_t pos){
    if(pos>=s.size())return false;
    for(auto *v:{"ャ","ュ","ョ","ァ","ィ","ゥ","ェ","ォ","ヮ","ー","ッ"})
        if(!s.compare(pos,3,v))return true;
    return false;
}
inline std::string spelled(const std::string& kana){
    std::string text;
    for(char c:kana)if(c=='_')text+="、";else text+=c;
    return text;
}
// Strip pitch and boundary marks for comparison only. Neither the written
// transcription nor the predicted speech tokens are modified by this check.
inline std::string sounds(const std::string& src){
    std::string out;
    for(size_t i=0;i<src.size();){
        if(uint8_t(src[i])<128){++i;continue;}
        if(i+3>src.size())break;
        auto c=src.substr(i,3);i+=3;
        if(c=="ヲ")c="オ";
        if(c=="ヅ")c="ズ";
        if(c=="ヂ")c="ジ";
        if(c!="？" && c!="。" && c!="、")out+=c;
    }
    return out;
}
inline bool readings(const std::string& text,const std::string& kana,std::vector<Reading>& dest,bool &fromText){
    dest.clear();
    fromText=false;
    bool encoded=false;
    if(!text.empty()){
        Reading predicted{};
        if(chibi::yomi::read(text.c_str(),predicted,false)){
            encoded=true;
            auto check=sounds(kana);
            if(check.empty() || sounds(predicted.tokens)==check){
                dest.push_back(predicted);
                fromText=true;
                return true;
            }
        }
    }
    // The independent kana stream can rescue a misrecognized kanji, a
    // missing syllable or a sentence exceeding the 32 character window.
    if(kana.empty())return false;
    size_t from=0;
    while(from<kana.size()){
        size_t to=from,cut=0;
        int chars=0;
        while(to<kana.size()&&chars<30){
            if(kana[to]=='_'){cut=to+1;to++;}
            else if(uint8_t(kana[to])>=224 && to+3<=kana.size())to+=3;
            else return false;
            chars++;
        }
        if(to<kana.size()){
            if(cut>from+9)to=cut;
            else while(to>from+3 && small(kana,to))to-=3;
        }
        auto part=kana.substr(from,to-from);
        auto context=from==0 && to==kana.size() ? text : std::string{};
        Reading r{};
        if((context.empty() || !chibi::yomi::readEcho(context.c_str(),part.c_str(),r,encoded)) &&
           !chibi::yomi::readEcho(spelled(part).c_str(),part.c_str(),r)){
            dest.clear();return false;
        }
        dest.push_back(r);
        from=to;
    }
    return !dest.empty();
}
}
