#pragma once
#include <stdint.h>
#include "esp_timer.h"
namespace chibi {int8_t *borrowTile(int i);}
namespace timing {
inline uint32_t unpack,ff,attention,conv,yomi,tts;
struct Scope {
    uint32_t &total;
    uint32_t start=esp_timer_get_time();
    explicit Scope(uint32_t &v):total(v){}
    ~Scope(){total+=uint32_t(esp_timer_get_time())-start;}
};
}
