#ifndef _ST7305_MONO1_H_
#define _ST7305_MONO1_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Copy a canonical logical MONO1 tile into ST7305 RAM.
 *
 * EmbeddedGUI logical 1 means bright/foreground.  ST7305 raw bit 1 means
 * black ink, so the adapter maps raw_ink = !logical_on.  The function only
 * modifies bits covered by the logical rectangle.
 */
void st7305_mono1_blit(uint8_t *ram, uint16_t logical_x, uint16_t logical_y, uint16_t width, uint16_t height,
                       const uint8_t *data, uint16_t stride_bytes);

#ifdef __cplusplus
}
#endif

#endif /* _ST7305_MONO1_H_ */
