// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tts.h"
#include "yomi.h"
#include <string>
#include <vector>
namespace echo_voice {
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
inline bool readings(const std::string& text,const std::string& kana,std::vector<Reading>& dest,const Reading *candidate=nullptr){
    dest.clear();
    bool encoded=false;
    if(!text.empty()){
        Reading predicted=candidate?*candidate:Reading{};
        if(predicted.phones[0] || chibi::yomi::read(text.c_str(),predicted,false)){
            // Only a successful, immediate single-text read leaves its own
            // context in enc[0]. A batched candidate does not qualify.
            encoded=!candidate;
            auto check=sounds(kana);
            if(check.empty() || sounds(predicted.tokens)==check){
                dest.push_back(predicted);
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
