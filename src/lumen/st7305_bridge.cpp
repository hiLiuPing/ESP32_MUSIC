#include "lumen/st7305_bridge.h"

#include <algorithm>
#include <cstring>

#include "bsp/bsp_display.h"
#include "bsp/bsp_keys.h"
#include "app/key_types.h"
#include "task/task_system.h"

#ifndef LUMEN_FORCE_FULL_REFRESH
#define LUMEN_FORCE_FULL_REFRESH 1
#endif

extern "C" void lumen_st7305_init(void) {
    bsp_keys_init();
}

extern "C" void lumen_st7305_flush(const uint8_t *framebuffer,
                                     uint32_t dirty_pages) {
    if (framebuffer == nullptr) return;

    auto &display = bsp_display();
    uint8_t row_data[8][48] = {};
    bool changed = false;
    for (uint16_t page = 0; page < 21U; ++page) {
        if ((dirty_pages & (static_cast<uint32_t>(1U) << page)) == 0U) continue;
        memset(row_data, 0, sizeof(row_data));
        const uint16_t y0 = static_cast<uint16_t>(page * 8U);
        const uint16_t height = std::min<uint16_t>(8U, 168U - y0);
        for (uint16_t row = 0; row < height; ++row) {
            uint8_t *dst = row_data[row];
            for (uint16_t x = 0; x < 384U; ++x) {
                const uint8_t lumen_on = static_cast<uint8_t>(
                    (framebuffer[static_cast<uint32_t>(page) * 384U + x] >> row) & 1U);
                /* LUMEN uses set bits for foreground; ST7305 uses black ink. */
                if (lumen_on == 0U) dst[x >> 3U] |= static_cast<uint8_t>(0x80U >> (x & 7U));
            }
        }
        display.blitMono1(0, static_cast<int16_t>(y0), 384,
                          static_cast<int16_t>(height), &row_data[0][0], 48);
        changed = true;
    }
    if (changed) {
#if LUMEN_FORCE_FULL_REFRESH
        /* The logical Y axis maps to the controller's reversed column axis.
         * Until the rotated partial-window address order is proven, force the
         * transfer window to the full panel so vertical motion cannot leave
         * stale pixels behind. The shadow buffer is still updated by dirty page. */
        display.startPartialTransfer(0, 0, 384, 168, nullptr, 0);
#endif
        display.display();
    }
}

extern "C" void lumen_st7305_set_power(uint8_t on) {
    bsp_display_set_sleeping(on == 0U);
}

extern "C" uint8_t lumen_st7305_read_keys(void) {
    uint8_t keys = 0;
    if (bsp_key_is_pressed(KeyId::Left)) keys |= static_cast<uint8_t>(1U << 0U);
    if (bsp_key_is_pressed(KeyId::Right)) keys |= static_cast<uint8_t>(1U << 1U);
    if (bsp_key_is_pressed(KeyId::Middle)) keys |= static_cast<uint8_t>(1U << 2U);
    return keys;
}

extern "C" uint32_t lumen_st7305_millis(void) {
    return millis();
}

extern "C" void lumen_st7305_wait_display(void) {
    xEventGroupWaitBits(HardwareEventGroup, HW_EVENT_DISPLAY_READY,
                        pdFALSE, pdTRUE, portMAX_DELAY);
}

extern "C" void lumen_st7305_wait(void) {
    (void)xSemaphoreTake(GuiWakeSemaphore, pdMS_TO_TICKS(15));
}
