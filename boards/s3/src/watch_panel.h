// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <M5Unified.h>

namespace watchPanel {
static unsigned synced, missed;
static void sync() {
    const auto start = micros();
    while (lgfx::gpio_in(38) && micros()-start < 24000) delayMicroseconds(5);
    while (!lgfx::gpio_in(38) && micros()-start < 24000) delayMicroseconds(5);
    if (micros()-start < 24000) ++synced;
    else ++missed;
}
static void begin() {
    auto *bus = M5.Display.getPanel()->getBus();
    bus->wait();
    M5.Display.setAutoDisplay(false);
    M5.Display.setBrightness(120);
}
}
