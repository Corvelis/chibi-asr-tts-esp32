// SPDX-License-Identifier: Apache-2.0
#include "chibi_asr/chibi_asr.h"
#include "chibi_asr/kernels.h"
#include "asr_data.h"
#include "segment.hpp"
#include "stage.h"
#include "tts.h"
#include "yomi.h"
#include "echo_yomi.hpp"
#include "stream_weights.h"
#include "fast_s3.h"
#include <M5Unified.h>
#include <esp_spi_flash.h>
#include <esp_rom_crc.h>
#include <memory>
#include <algorithm>
#include <vector>
#if STACKCHAN_VOICE_STOPWATCH
#include "watch_panel.h"
#include "StopwatchAudioHardware.h"
constexpr bool watch=true;
#else
constexpr bool watch=false;
#endif
namespace chibi {void *recognitionMemory();int16_t *captureBuffer();}
namespace chibi_asr {void useScratch(void*);}
extern "C" const int8_t s3_tts[];
extern "C" const uint8_t s3_stage[];
namespace {
constexpr int W=watch?468:320,H=watch?468:240;
constexpr int fs=16000,limit=60*fs;
constexpr unsigned bg=0x101a30u,card=0x243855u,mint=0x6de4c4u,white=0xf8fbffu,red=0xff927cu;
const char *board=watch?"StopWatch":"CoreS3";
M5Canvas screen(&M5.Display);
uint16_t *face;
int16_t *pcm;
std::unique_ptr<chibi_asr::Recognizer> rec;
std::vector<chibi::yomi::Reading> lines;
std::vector<std::string> captions;
int volume=41,yomiMs=0,asrMs=0,synthMs=0,inMs=0,outMs=0;
void status(const char *tag){
    Serial.printf("%s %s heap=%u psram=%u stack=%u\n",tag,board,ESP.getFreeHeap(),ESP.getFreePsram(),uxTaskGetStackHighWaterMark(nullptr));
}
void show(){
    screen.pushSprite(0,0);
#if STACKCHAN_VOICE_STOPWATCH
    watchPanel::sync();
    auto *bus=M5.Display.getPanel()->getBus();
    bus->beginTransaction();M5.Display.display();bus->wait();bus->endTransaction();
#endif
}
void label(const char *t,int x,int y,unsigned color=white,bool jp=true){
    if(jp)screen.setFont(&fonts::lgfxJapanGothic_20);
    else screen.setFont(&fonts::Font2);
    screen.setTextColor(color);
    screen.drawString(t,x,y);
}
constexpr int buttonY=watch?365:185, left=watch?105:10;
void avatar(stage::Phase phase=stage::Idle,const chibi::Result *r=nullptr,int ms=0){
    stage::portrait(face,0,phase,-1,ms,r?r->samples/24:0,r?stage::lips(*r,ms):0);
    screen.pushImage(watch?62:0,watch?83:0,stage::width,stage::height,face);
}
enum State{Idle,Recording,Analyzing,ReadingText,Generating,Playing};
void draw(State phase,const char *line=nullptr){
    screen.fillScreen(bg);
    const int x=watch?310:240,y=watch?92:12;
    if(watch)label("AILOG    /    ECHO",W/2,48,mint,false);
    const char *title[]={"待機中","録音中","音声認識中","読み推定中","音声合成中","お話し中"};
    label(title[phase],x,y,phase==Recording?red:mint);
    char b[48];
    snprintf(b,sizeof(b),"MIC  %.2f s",inMs/1000.f);label(b,x,y+22,white,false);
    snprintf(b,sizeof(b),"ASR  %.2f s",asrMs/1000.f);label(b,x,y+39,white,false);
    snprintf(b,sizeof(b),"YOMI  %.2f s",yomiMs/1000.f);label(b,x,y+56,white,false);
    snprintf(b,sizeof(b),"TTS  %.2f s",synthMs/1000.f);label(b,x,y+73,white,false);
    snprintf(b,sizeof(b),"%d%%",volume);label(b,x,y+106,white,false);
    for(int sign:{-1,1}){
        screen.fillRoundRect(x+sign*52-20,y+86,40,40,9,card);
        label(sign>0?"＋":"−",x+sign*52,y+106,mint);
    }
    avatar(phase==Analyzing||phase==ReadingText||phase==Generating?stage::Thinking:stage::Idle);
    const int top=watch?247:144;
    screen.fillRoundRect(watch?55:8,top,watch?358:304,watch?90:36,12,card);
    if(line){
        std::string s(line);size_t offset=0;
        for(int row=0;row<(watch?3:1)&&offset<s.size();row++){
            size_t start=offset;int n=0;
            while(offset<s.size() && n<(watch?32:28)){
                int bytes=uint8_t(s[offset])<128?1:3;
                offset+=bytes;n+=bytes==1?1:2;
            }
            label(s.substr(start,offset-start).c_str(),W/2,top+18+row*26);
        }
    }else label("録音をタップ",W/2,top+(watch?45:18));
    int sep=watch?250:192;
    bool stop=phase==Recording||phase==Playing;
    screen.fillRoundRect(left,buttonY,sep-left-5,48,13,stop?red:mint);
    label(stop?"停止":phase==Idle?"録音":"処理中",(sep+left)/2,buttonY+24,bg);
    screen.fillRoundRect(sep+4,buttonY,W-left-sep-4,48,13,card);
    label("もう一度",(W-left+sep)/2,buttonY+24,lines.empty()?0x8a9ebau:mint);
    show();
}
int key(){
    M5.update();
    auto t=M5.Touch.getDetail();
    if(!t.wasPressed())return 0;
    if(t.y>=buttonY&&t.y<buttonY+48&&t.x>=left&&t.x<W-left)return t.x<(watch?250:192)?1:2;
    int x=t.x-(watch?310:240), y=t.y-(watch?198:118);
    if(abs(x)>=30&&abs(x)<75&&abs(y)<=24){
        volume=std::clamp(volume+(x<0?-5:5),0,100);
        M5.Speaker.setVolume(stage::rawVolume(volume));return 3;
    }
    return 0;
}
void ready(const char *message=nullptr){
    draw(Idle,message?message:captions.empty()?nullptr:captions.back().c_str());
    status("READY"); Serial.flush();
}
bool speaker(bool on){
    if(!on){if(M5.Speaker.isRunning())M5.Speaker.end();}
    else if(!M5.Speaker.begin())return false;
#if STACKCHAN_VOICE_STOPWATCH
    if(!setStopwatchSpeakerHardware(on))return false;
#endif
    return true;
}
bool speak(bool play){
    synthMs=outMs=0;
    if(lines.empty())return false;
    for(auto &line:lines){
        delay(1);
        auto title=captions.at(&line-lines.data()).c_str();
        draw(Generating,title);
        auto result=chibi::speak(line.phones,true,true,&line!=lines.data());
        if(!result.samples){Serial.println("ERROR synth");return false;}
        synthMs+=result.elapsed/1000;outMs+=result.samples/24;
        if(!play)continue;
        M5.Speaker.setVolume(stage::rawVolume(volume));
        if(!speaker(true)){Serial.println("ERROR speaker");speaker(false);return false;}
        draw(Playing,title);
        if(!M5.Speaker.playRaw(result.pcm,result.samples,24000,false,1,0)){speaker(false);return false;}
        uint32_t start=millis(),tick=0;
        while(M5.Speaker.isPlaying(0)||millis()-start<unsigned(result.samples/24)){
            if(key()==1){M5.Speaker.stop(0);speaker(false);return true;}
            if(millis()-tick>=55){tick=millis();avatar(stage::Speaking,&result,tick-start);show();}
            delay(6);
        }
        speaker(false);
    }
    Serial.printf("COST page=%u ff=%u attn=%u conv=%u ym=%u voice=%u\n",timing::unpack/1000,timing::ff/1000,timing::attention/1000,timing::conv/1000,timing::yomi/1000,timing::tts/1000);
    delay(8);
    Serial.printf("DONE input=%d asr=%d tts=%d audio=%d play=%d parts=%u yomi=%d\n",inMs,asrMs,synthMs,outMs,play,unsigned(lines.size()),yomiMs);
    return true;
}
void process(int n,bool play,bool test){
    timing::unpack=timing::ff=timing::conv=timing::attention=timing::tts=timing::yomi=0;
    struct Utterance{std::string text,kana;};
    std::vector<Utterance> recognized;
    captions.clear();lines.clear();yomiMs=asrMs=synthMs=0;inMs=n/16;
    if(n<4000){ready("もう少し長く話して");return;}
    std::vector<chibi_asr::Recognizer::Clip> clips;
    for(int at=0;at<n;){
        int count=n-at>segment::window?segment::cut(pcm+at):n-at;
        int16_t *x=pcm+at;at+=count;
        int peak=0;
        for(int i=0;i<count;i++)peak=std::max(peak,abs(int(x[i])));
        if(peak<80)continue;
        int a=0,b=count,q=std::clamp(peak/512,2,60);
        while(a<b&&abs(int(x[a]))<=q)++a;
        while(b>a&&abs(int(x[b-1]))<=q)--b;
        int left=b-a>40000?6400:5120;
        a=-8000+((a+8000-left)/640)*640;
        b+=2560;
        float gain=std::clamp(22937.f/peak,1.f,32.f);
        for(int i=0;i<count;i++)x[i]=int16_t(int(x[i]*gain));
        clips.push_back({x+std::max(a,0),std::min(count,b)-std::max(a,0),std::max(0,-a),std::max(0,b-count)});
    }
    draw(Analyzing,"認識しています");
    for(size_t at=0;at<clips.size();){
        chibi_asr::Timings tm{};
        chibi_asr::Result batch[4];
        auto start=millis();
        chibi_asr::useScratch(chibi::recognitionMemory());
        int used=rec->batch(clips.data()+at,clips.size()-at,batch,tm);
        chibi_asr::useScratch(nullptr);
        asrMs+=millis()-start;
        if(test)Serial.printf("ASR mel=%.1f sub=%.1f enc=%.1f ctc=%.1f\n",tm.fbank_ms,tm.subsample_ms,tm.encoder_ms,tm.ctc_ms);
        for(int i=0;i<used;i++){
            auto &r=batch[i];
            if(!r.kana.empty()||!r.ctc.empty())recognized.push_back({r.ctc,r.kana});
        }
        at+=used;
    }
    if(recognized.empty()){ready("もう一度話して");return;}
    // Show the ASR transcript as soon as recognition finishes.
    // Pronunciation corrections must not replace it with synthesis tokens.
    auto transcript=[](const Utterance &u){
        return u.text.empty()?echo_voice::spelled(u.kana):u.text;
    };
    draw(ReadingText,transcript(recognized.front()).c_str());
    auto start=millis();
    if(!chibi::yomi::prepare()){Serial.println("ERROR yomi meta");ready("読み推定エラー");return;}
    chibi::yomi::Reading batch[4];
    int index=0,used=0;
    for(size_t pos=0;pos<recognized.size();++pos){
        const auto &u=recognized[pos];
        if(index>=used){
            const char *texts[4]={};
            int count=std::min<int>(4,recognized.size()-pos);
            for(int i=0;i<count;i++)texts[i]=recognized[pos+i].text.c_str();
            used=chibi::yomi::readBatch(texts,count,batch);index=0;
        }
        std::vector<chibi::yomi::Reading> parts;
        if(!echo_voice::readings(u.text,u.kana,parts,used?&batch[index++]:nullptr)){
            lines.clear();captions.clear();ready("もう一度話して");return;
        }
        for(auto &part:parts){
            captions.emplace_back(transcript(u));
            lines.push_back(part);
        }
    }
    yomiMs=millis()-start;
    if(test){
        // Report the exact UTF-8 streams separately from timed inference.
        uint32_t kana=0,txt=0,phones=0;
        auto append=[](uint32_t &crc,const std::string &str){
            crc=esp_rom_crc32_le(crc,reinterpret_cast<const uint8_t*>(str.data()),str.size());
        };
        for(const auto &r:recognized){
            append(kana,r.kana);append(txt,r.text+"\n");
            Serial.printf("KANA %s\n",r.kana.c_str());delay(7);
            Serial.printf("TEXT %s\n",r.text.c_str());delay(7);
        }
        for(const auto &caption:captions){
            Serial.printf("CAPTION %s\n",caption.c_str());delay(7);
        }
        for(const auto &r:lines){
            append(phones,std::string(r.tokens)+" "+r.phones+"\n");
            Serial.printf("READ FINAL %s %s\n",r.tokens,r.phones);delay(7);
        }
        Serial.printf("YOMI ms=%d\n",yomiMs);delay(8);
        Serial.printf("CHECK %08x %08x %08x\n",kana,txt,phones);delay(8);
    }
    if(speak(play))ready();else ready("合成エラー");
}
void record(){
    captions.clear();lines.clear();inMs=yomiMs=asrMs=synthMs=0;
    speaker(false);
    auto mc=M5.Mic.config();mc.sample_rate=fs;mc.task_priority=7;mc.dma_buf_count=8;mc.dma_buf_len=256;
    M5.Mic.config(mc);
    if(!M5.Mic.begin()){ready("マイクエラー");return;}
    draw(Recording,"話してください");
    int n=0;
    while(n<limit){
        if(key()==1)break;
        if(!M5.Mic.record(pcm+n,800,fs))break;
        n+=800;
        if(n%4800==0){
            char s[30];snprintf(s,sizeof(s),"%.1f / 60 s",n/float(fs));
            int y=watch?292:162;
            screen.fillRect(W/2-80,y-12,160,24,card);label(s,W/2,y,white,false);show();
        }
    }
    while(M5.Mic.isRecording())delay(5);
    M5.Mic.end();process(n,true,false);
}
const char *initVoice(){
    if(!psramFound() || ESP.getFlashChipSize()!=(16<<20))return "Memory";
    constexpr int np=(asrSize+65535)/65536;
    int pages[np];
    for(int i=0,p=firstPage;i<np;i++,p++){
        if(watch && (p==0x5f||p==0x7e))++p;
        pages[i]=p;
    }
    static spi_flash_mmap_handle_t handle;
    const void *data=nullptr;
    if(spi_flash_mmap_pages(pages,np,SPI_FLASH_MMAP_DATA,&data,&handle)!=ESP_OK)return "Map";
    chibi_asr::ModelBuffer buf;
    buf.data=(uint8_t*)data;buf.size=asrSize;
    if(esp_rom_crc32_le(0,buf.data,asrSize)!=asrCRC)return "ASR CRC";
    chibi_asr::set_num_threads(2);
    streamed::base=buf.data;
    if(!chibi::init(s3_tts))return "TTS";
    status("TTS");
    rec=std::make_unique<chibi_asr::Recognizer>(std::move(buf),0,true);
    status("ASR");
    pcm=chibi::captureBuffer();
    face=(uint16_t*)ps_malloc(stage::width*stage::height*2);
    if(!face || !stage::init(s3_stage))return "Stage";
    status("STAGE");
    return nullptr;
}
// Hardware CDC readBytes() busy-polls. Yield between chunks even if a
// full minute of USB test audio is coming in continuously.
bool receivePcm(int samples){
    uint8_t *dst=reinterpret_cast<uint8_t *>(pcm);
    int remaining=samples*2;
    uint32_t last=millis();
    while(remaining){
        const int count=std::min(remaining,std::min(1024,Serial.available()));
        if(count>0){
            int got=Serial.read(dst,count);
            if(got>0){dst+=got;remaining-=got;last=millis();}
        }
        if(millis()-last>3500)return false;
        delay(1);
    }
    return true;
}
void run(void*){
    const char *err=nullptr;
    try{err=initVoice();}catch(const std::exception &e){Serial.println(e.what());err="Memory";}
    if(err){
        label(err,W/2,H/2,red,false);show();
        for(;;){Serial.printf("ERROR %s\n",err);status("FAIL");delay(1500);}
    }
    ready();
    uint32_t last=millis();
    for(;;){
        try{
            int k=key();
            if(k==1)record();
            else if(k==2&&!lines.empty()){speak(true);ready();}
            else if(k==3)ready();
            if(Serial.available()){
                String cmd=Serial.readStringUntil('\n');cmd.trim();
                int n=0,p=0;
                if(cmd=="?")status("ECHO-S3 0.3.1");
                else if(sscanf(cmd.c_str(),"PCM %d %d",&n,&p)==2 && n>=4000&&n<=limit){
                    Serial.println("SEND"); Serial.flush();
                    if(receivePcm(n))process(n,p==1,true);
                    else Serial.println("TIMEOUT");
                }
            }
            if(millis()-last>180){last=millis();avatar(stage::Idle,nullptr,last%3600000);show();}
        }catch(const std::exception &e){
            chibi_asr::useScratch(nullptr);
            Serial.printf("ERROR %s\n",e.what());lines.clear();captions.clear();ready("再試行してください");
        }
        delay(10);
    }
}
}
void setup(){
    Serial.setRxBufferSize(4096);Serial.setTxBufferSize(2048);Serial.begin(115200);Serial.setTimeout(3500);
    auto cfg=M5.config();cfg.internal_mic=true;cfg.internal_spk=true;cfg.internal_imu=false;
    M5.begin(cfg);M5.Display.setRotation(watch?0:1);
    M5.Mic.end();if(M5.Speaker.isRunning())M5.Speaker.end();
    if(M5.Display.width()!=W || M5.Display.height()!=H){
        Serial.println("ERROR screen");return;
    }
#if STACKCHAN_VOICE_STOPWATCH
    watchPanel::begin();
#endif
    screen.setPsram(true);screen.setColorDepth(16);
    if(!screen.createSprite(W,H))return;
    screen.setSwapBytes(true);screen.setTextDatum(middle_center);screen.fillScreen(bg);
    label("AILOG   /   ECHO",W/2,H/2-18,mint,false);label("準備中",W/2,H/2+18);show();
    if(xTaskCreatePinnedToCore(run,"echo",32768,nullptr,3,nullptr,0)!=pdPASS)status("FAIL");
}
void loop(){delay(500);}
