#pragma once
#include <cstdint>
namespace chibi::yomi {
struct Reading {
    char phones[200]{};
    char tokens[512]{};
    int64_t us = 0;
};
using ReadAt = bool (*)(int offset, void *dst, int bytes);
#ifdef CHIBI_MAPPED
bool initMapped(const int8_t *data, int bytes);
#else
bool init(ReadAt read);
#endif
bool read(const char *text, Reading &out, bool compactReading=false);
// reuseContext is valid only immediately after a successful read of this exact text.
bool readEcho(const char *text,const char *kana,Reading &out,bool reuseContext=false);
} // namespace chibi::yomi
