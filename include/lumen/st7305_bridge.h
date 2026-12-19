#ifndef PROJECT_LUMEN_ST7305_BRIDGE_H
#define PROJECT_LUMEN_ST7305_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void lumen_st7305_init(void);
void lumen_st7305_flush(const uint8_t *framebuffer, uint32_t dirty_pages);
void lumen_st7305_set_power(uint8_t on);
uint8_t lumen_st7305_read_keys(void);
uint32_t lumen_st7305_millis(void);
void lumen_st7305_wait_display(void);
void lumen_st7305_wait(void);

#ifdef __cplusplus
}
#endif

#endif
