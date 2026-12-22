// SPDX-License-Identifier: Apache-2.0
#include "stage.h"
#include "segment.hpp"
#include <atomic>
#include "echo_yomi.hpp"
#include "chibi_asr/chibi_asr.h"
#include "chibi_asr/kernels.h"
#include <M5Unified.h>
#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
namespace chibi_asr { extern bool tiled; }
extern "C" const uint8_t chibi_weights[],stage_assets[];
namespace {
auto &lcd=M5.Display;
constexpr int fs=segment::rate, limit=chibi::CaptureSamples;
int16_t *pcm;
uint16_t *face;
std::unique_ptr<chibi_asr::Recognizer> rec;
constexpr unsigned bg=0x101a30u, card=0x203250u, muted=0xa2b9d8u, mint=0x6de4c4u, white=0xf8fbffu, red=0xff927cu;
int volume=41;
int64_t now(){return esp_timer_get_time();}
int64_t last=0;
int inputMs=0,asrMs=0,ttsMs=0,outputMs=0;
std::string transcript;
std::vector<echo_voice::Reading> units;
std::vector<std::string> captions;
int sections=0,misses=0;
int yomiMs=0;
void stats(const char *where){
    printf("%s RAM=%u max=%u PS=%u max=%u stack=%u\n",where,
        unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
        unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),unsigned(uxTaskGetStackHighWaterMark(nullptr)));fflush(stdout);
}
void text(const char *s,int x,int y,unsigned color=white,bool jp=true){
    if(jp)lcd.setFont(&fonts::lgfxJapanGothic_20);else lcd.setFont(&fonts::Font2);
    lcd.setTextColor(color);lcd.setTextDatum(middle_center);lcd.drawString(s,x,y);
}
void portrait(stage::Phase state=stage::Idle,int age=-1,const chibi::Result *r=nullptr){
    if(age<0)age=int(now()/1000%3600000);
    stage::portrait(face,0,state,-1,age,r?r->samples/24:0,r?stage::lips(*r,age):0);
    lcd.setSwapBytes(true);
    lcd.pushImage(0,0,stage::width,stage::height,face);
    last=now();
}
void sound(){
    lcd.fillRect(288,184,192,72,bg);
    lcd.fillRoundRect(299,195,48,46,11,card);
    lcd.fillRoundRect(421,195,48,46,11,card);
    text("−",323,217,mint);text("＋",445,217,mint);
    char s[20];snprintf(s,sizeof(s),"%d%%",volume);text(s,384,217);
}
void info(const char *state,unsigned color=mint){
    lcd.fillRect(288,0,192,184,bg);
    text("AILOG  /  ECHO",384,22,muted,false);
    text(state,384,55,color);
    char s[48];
    if(inputMs)snprintf(s,sizeof(s),"MIC   %.2f s",inputMs/1000.f);else strcpy(s,"MIC   16 kHz");
    text(s,384,83,white,false);
    if(asrMs)snprintf(s,sizeof(s),"ASR   %.2f s",asrMs/1000.f);else strcpy(s,"ASR   TEXT");
    text(s,384,108,white,false);
    if(yomiMs)snprintf(s,sizeof(s),"YOMI  %.2f s",yomiMs/1000.f);else strcpy(s,"YOMI   ON");
    text(s,384,133,white,false);
    if(ttsMs)snprintf(s,sizeof(s),"TTS   %.2f s",ttsMs/1000.f);else strcpy(s,"TTS   24 kHz");
    text(s,384,158,white,false);
}
void message(const char* hint=nullptr){
    lcd.fillRoundRect(12,267,456,108,16,card);
    if(hint){text(hint,240,321);return;}
    std::string line;int row=0,cols=0;
    for(size_t i=0;i<transcript.size() && row<3;){
        auto c=uint8_t(transcript[i]);
        int n=c<128?1:c<224?2:c<240?3:4;
        if(i+n>transcript.size())break;
        line+=transcript.substr(i,n);i+=n;
        cols+=n==1?1:2;
        if(cols>=40||i==transcript.size()){
            text(line.c_str(),240,294+row*27);line.clear();cols=0;row++;
        }
    }
}
void buttons(const char* label,unsigned color=mint,bool replay=false){
    lcd.fillRoundRect(12,387,302,80,18,color);
    text(label,163,426,bg);
    lcd.fillRoundRect(326,387,142,80,18,card);
    text("もう一度",397,426,replay?mint:muted);
}
void standby(const char *msg=nullptr){
    portrait();info("待機中");sound();
    message(msg?msg:(transcript.empty()?"まずは「録音」をタップ":nullptr));
    buttons("録音",mint,!units.empty());stats("READY");
}
int touch(){
    M5.update();auto t=M5.Touch.getDetail();
    if(!t.wasPressed())return 0;
    if(t.y>=387&&t.y<470&&t.x>10&&t.x<470)return t.x<320?1:2;
    if(t.y>=184&&t.y<252&&t.x>=292){
        volume=std::clamp(volume+(t.x<360?-5:t.x>410?5:0),0,100);
        M5.Speaker.setVolume(stage::rawVolume(volume));sound();
    }
    return 0;
}
// Rarely a fast speaker fits more than 5.12 seconds of synthesized audio
// into a single ASR window. Retry shorter phrases without losing the suffix.
bool splitReading(size_t idx){
    std::string kana;
    size_t boundary=0;
    const auto tokens=std::string(units[idx].tokens);
    for(unsigned char c:tokens){
        if(c>=128)kana+=char(c);
        else if(c=='/' || c=='_'){
            if(!boundary || std::abs(int(kana.size()*2)-int(tokens.size())) <
                            std::abs(int(boundary*2)-int(tokens.size())))boundary=kana.size();
        }
    }
    if(kana.size()<12 || kana.size()%3)return false;
    size_t at=(kana.size()/6)*3;
    if(boundary>=kana.size()/3 && boundary<=2*kana.size()/3)at=boundary;
    while(at+3<kana.size() && echo_voice::small(kana,at))at+=3;
    if(!at || at>=kana.size())return false;
    auto a=kana.substr(0,at), b=kana.substr(at);
    echo_voice::Reading left{},right{};
    if(!chibi::yomi::readEcho(a.c_str(),a.c_str(),left) ||
       !chibi::yomi::readEcho(b.c_str(),b.c_str(),right))return false;
    units[idx]=left;
    units.insert(units.begin()+idx+1,right);
    auto caption=captions[idx];
    captions.insert(captions.begin()+idx+1,caption);
    return true;
}
bool speak(bool play){
    if(units.empty())return false;
    ttsMs=outputMs=0;
    for(size_t idx=0;idx<units.size();){
        if(captions.size()>1){
            transcript=captions[idx];message();
            char page[32];snprintf(page,sizeof(page),"%u / %u",unsigned(idx+1),unsigned(units.size()));
            text(page,240,361,muted,false);
        }
        auto &rd=units[idx];
        info("音声合成中");portrait(stage::Thinking);
        auto r=chibi::speak(rd.phones,true,true);
        if(!r.samples){
            auto before=now();
            if(!splitReading(idx)){puts("ERROR synth");return false;}
            yomiMs+=(now()-before)/1000;
            continue;
        }
        ++idx;
        ttsMs+=r.elapsed/1000;outputMs+=r.samples/24;
        if(play){
            M5.Speaker.setVolume(stage::rawVolume(volume));
            if(!M5.Speaker.begin()){puts("ERROR speaker begin");return false;}
            info("お話し中");buttons("停止",red);
            if(!M5.Speaker.playRaw(r.pcm,r.samples,24000,false,1,0)){M5.Speaker.end();return false;}
            auto start=now();bool stop=false;
            while(M5.Speaker.isPlaying(0)||now()-start<r.samples*1000LL/24){
                if(touch()==1){M5.Speaker.stop(0);stop=true;break;}
                if(now()-last>=35000)portrait(stage::Speaking,(now()-start)/1000,&r);
                vTaskDelay(pdMS_TO_TICKS(6));
            }
            M5.Speaker.end();
            if(stop)return true;
        }
    }
    printf("YOMI ms=%d parts=%d\n",yomiMs,int(units.size()));
    printf("DONE mic=%d asr=%d tts=%d audio=%d play=%d\n",inputMs,asrMs,ttsMs,outputMs,play);return true;
}
namespace trim {
struct Window {int skip, keep, lead, tail;};
Window window(const int16_t *x,int n,int peak,int mode){
    if(mode==1||mode==4)return {0,n,8000,8000};
    if(mode==2)return {0,n,3200,3200};
    // Only remove near-digital silence outside the utterance. The first
    // syllable needs more left context than the last syllable needs on the right.
    const int quiet=std::clamp(peak/512,2,60);
    int lo=0,hi=n;
    while(lo<n && std::abs(int(x[lo]))<=quiet)++lo;
    while(hi>lo && std::abs(int(x[hi-1]))<=quiet)--hi;
    const int left=mode==5 ? 6400 : (hi-lo>40000 ? 6400 : 5120);
    // Keep the mel grid aligned with the original 500 ms pad, in steps of 40 ms.
    int start=-8000+((lo+8000-left)/640)*640;
    int stop=hi+(mode==6?3200:2560);
    int skip=std::max(0,start), end=std::min(n,stop);
    return {skip,end-skip,skip-start,stop-end};
}
}

// Only the producer touches the microphone, touch panel and display while
// recording. The consumer may read closed buffers and run ASR + yomi, but
// must wait for the final handoff before using vocoder memory again.
TaskHandle_t recorder=nullptr;
std::atomic<int> available{0}; // negative means finished, encoded as -1-length
std::atomic<bool> cancel{false};
int simulated=0;
bool micFailed=false;
void capture(void*){
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        int n=0;
        auto start=now();
        while(n<(simulated?simulated:limit) && !cancel.load()){
            if(simulated){
                vTaskDelay(pdMS_TO_TICKS(50));
                n=std::min(n+800,simulated);
            }else{
                if(touch()==1)break;
                if(!M5.Mic.record(pcm+n,800,fs)){micFailed=true;break;}
                n+=800;
            }
            // M5Unified queues at most two 50 ms buffers. Do not touch them.
            available.store(std::max(0,n-1600),std::memory_order_release);
            if(n%3200==0){
                char clock[32];
                snprintf(clock,sizeof(clock),"%.1f / 60 s",n/float(fs));
                lcd.fillRect(146,316,188,25,card);text(clock,240,328,mint,false);
                lcd.fillRoundRect(40,350,n*400/limit,6,3,red);
                if(now()-last>90000)portrait();
            }
        }
        if(!simulated){
            while(M5.Mic.isRecording())vTaskDelay(pdMS_TO_TICKS(5));
            M5.Mic.end();
        }
        printf("CAPTURE elapsed=%d samples=%d stack=%u\n",int((now()-start)/1000),n,unsigned(uxTaskGetStackHighWaterMark(nullptr)));
        available.store(-1-n,std::memory_order_release);
    }
}
void recognize(int16_t *pcm,int n,bool test,int mode){
    int peak=0;
    for(int i=0;i<n;i++)peak=std::max(peak,std::abs(int(pcm[i])));
    if(test)printf("INPUT samples=%d peak=%d\n",n,peak);
    if(peak<80)return;
    auto win=trim::window(pcm,n,peak,mode);
    float gain=std::clamp(22937.f/peak,1.f,32.f);
    for(int i=0;i<n;i++)pcm[i]=int16_t(std::clamp(int(pcm[i]*gain),-32768,32767));

    auto start=now();
    chibi_asr::RecognizeOptions opt;opt.ctc_only=true;
    opt.pad_lead=win.lead;opt.pad_tail=win.tail;
    chibi_asr::tiled=(mode!=3 && mode!=4);
    chibi_asr::Timings tm{};
    auto result=[&] {
        chibi_asr::ScopedTiles scratch(chibi::asrTile(0),chibi::asrTile(1));
        return rec->recognize_i16(pcm+win.skip,win.keep,&tm,opt);
    }();
    asrMs+=(now()-start)/1000;
    transcript=result.text;
    std::vector<echo_voice::Reading> part;
    auto beforeYomi=now();
    bool fromText=false;
    echo_voice::readings(result.text,result.kana,part,fromText);
    // Keep the ASR text on screen even when speech uses the kana head.
    if(transcript.empty())transcript=echo_voice::spelled(result.kana);
    yomiMs+=(now()-beforeYomi)/1000;
    if(test){
        printf("ROUTE %s\n",fromText?"TEXT":"FALLBACK");
        printf("CAPTION %s\n",transcript.c_str());
        printf("CONTEXT %s\n",result.text.c_str());
        for(auto &r:part)printf("READING %s %s\n",r.tokens,r.phones);
    }
    if(test)printf("PERF mode=%d frames=%d mel=%.1f sub=%.1f enc=%.1f ctc=%.1f origin=%d\n",
        mode,result.frames,tm.fbank_ms,tm.subsample_ms,tm.encoder_ms,tm.ctc_ms,win.skip-win.lead);
    if(test)printf("KANA %s\n",result.kana.c_str());
    if(part.empty()){++misses;return;}
    for(auto &rd:part){
        units.push_back(rd);
        captions.push_back(transcript);
    }
}

void process(int n,bool play,bool test,int mode=0){
    const bool live=!test || mode==7;
    inputMs=live?0:n/16;yomiMs=asrMs=ttsMs=outputMs=sections=misses=0;
    units.clear();captions.clear();transcript.clear();
    if(live){
        info("録音中",red);buttons("止めて読み上げ",red);
        message(" ");text("話してください（最大60秒）",240,295);
        text("0.0 / 60 s",240,328,mint,false);
        simulated=test?n:0;
        micFailed=false;available.store(0);cancel.store(false);
        xTaskNotifyGive(recorder);
    }
    int offset=0;
    bool pending=live;
    try{
        for(;;){
            int ready=pending?available.load(std::memory_order_acquire):n;
            if(pending && ready>=0){
                if(ready-offset<=segment::window){vTaskDelay(pdMS_TO_TICKS(20));continue;}
            }else{
                if(pending){n=-1-ready;pending=false;inputMs=n/16;}
                ready=n;
                if(n-offset<4000)break;
                info("認識中");portrait(stage::Thinking);buttons("認識中",muted);
                char status[80];
                snprintf(status,sizeof(status),"声を聞き取っています  %d%%",offset*100/n);
                message(status);
            }
            int length=ready-offset;
            if(length>segment::window)length=segment::cut(pcm+offset);
            if(test)printf("WINDOW offset=%d samples=%d live=%d\n",offset,length,pending);
            recognize(pcm+offset,length,test,mode);
            offset+=length;
            ++sections;
        }
    }catch(...){
        cancel.store(true);
        while(live && available.load(std::memory_order_acquire)>=0)vTaskDelay(pdMS_TO_TICKS(10));
        throw;
    }
    if(live && micFailed){units.clear();standby("マイクを確認してください");return;}
    if(n<4000){standby("もう少し長く話してください");return;}
    if(test)printf("SEGMENTS %d missed=%d covered=%d\n",sections,misses,offset);
    if(units.empty()){transcript.clear();standby("もう一度話してください");return;}
    transcript=captions.front();message();
    bool ok=speak(play);
    standby(!ok?"再生できませんでした":misses?"一部を聞き取れませんでした":nullptr);
}
void record(){
    M5.Speaker.end();
    auto mc=M5.Mic.config();mc.sample_rate=fs;mc.task_priority=7;
    mc.dma_buf_len=256;mc.dma_buf_count=8;
    M5.Mic.config(mc);
    if(!M5.Mic.begin()){puts("ERROR mic");standby("マイクを確認してください");return;}
    process(0,true,false);
}
void command(const char *line){
    if(!strcmp(line,"?")){stats("ECHO 1.4");return;}
    if(!strncmp(line,"PCM ",4)){
        int n=0,p=0,mode=0;if(sscanf(line+4,"%d %d %d",&n,&p,&mode)<2||n<4000||n>limit)return;
        puts("SEND");fflush(stdout);
        int got=0;
        while(got<n*2){
            int r=usb_serial_jtag_read_bytes((char*)pcm+got,2*n-got,pdMS_TO_TICKS(2500));
            if(r<=0){puts("TIMEOUT");return;}got+=r;
        }
        process(n,p==1,true,mode);return;
    }
    if(!strcmp(line,"PLAY")&&!units.empty()){speak(true);standby();}
}
}
extern "C" void app_main(){
    auto usb=USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();usb.tx_buffer_size=4096;usb.rx_buffer_size=8192;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));usb_serial_jtag_vfs_use_driver();
    auto cfg=M5.config();cfg.internal_mic=true;cfg.internal_spk=true;cfg.output_power=false;cfg.external_display_value=0;
    M5.begin(cfg);lcd.setRotation(0);lcd.setBrightness(144);lcd.fillScreen(bg);
    text("AILOG  /  ECHO",240,206,mint,false);text("準備中",240,248);
    vTaskPrioritySet(nullptr,4);stats("BOOT");
    try{
        if(!chibi_asr::pie_self_test(false))throw std::runtime_error("PIE");
        chibi_asr::set_num_threads(2);
        auto model=chibi_asr::load_model_partition("chibi_yomi_1");
        rec=std::make_unique<chibi_asr::Recognizer>(std::move(model),0,false);
        stats("ASR");
        auto alloc=[](size_t n){return heap_caps_aligned_alloc(128,n,MALLOC_CAP_SPIRAM);};
        face=(uint16_t*)alloc(stage::width*stage::height*2);
        if(!face||!stage::init(stage_assets)||!chibi::init(chibi_weights))throw std::runtime_error("TTS");
        stats("TTS");
        text("読みモデルを準備中",240,288);
        if(!chibi::yomi::init(echo_voice::load))throw std::runtime_error("YOMI");
        pcm=chibi::captureBuffer();
        if(!pcm || xTaskCreatePinnedToCore(capture,"capture",10240,nullptr,5,&recorder,0)!=pdPASS)
            throw std::runtime_error("CAPTURE");
        stats("YOMI");
        lcd.fillScreen(bg);standby();
    }catch(const std::exception &e){
        printf("ERROR %s\n",e.what());stats("FAIL");text("起動エラー",240,285,red);return;
    }
    char line[64];int used=0;
    for(;;){
        try{
            if(now()-last>=66000)portrait();
            int key=touch();
            if(key==1)record();
            if(key==2&&!units.empty()){bool ok=speak(true);standby(ok?nullptr:"再生できませんでした");}
            char ch;
            if(usb_serial_jtag_read_bytes(&ch,1,pdMS_TO_TICKS(8))==1){
                if(ch=='\n'){line[used]=0;used=0;command(line);}
                else if(ch!='\r'&&used<63)line[used++]=ch;
            }
        }catch(const std::exception &e){
            printf("ERROR %s\n",e.what());M5.Speaker.end();M5.Mic.end();units.clear();standby("もう一度お試しください");
        }
    }
}
