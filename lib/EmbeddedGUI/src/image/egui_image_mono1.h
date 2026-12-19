#ifndef _EGUI_IMAGE_MONO1_H_
#define _EGUI_IMAGE_MONO1_H_

#include "egui_image.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Native monochrome raster resource.  Pixels are packed row-major, one row
 * per whole-byte boundary, most-significant bit first.  No RGB or grayscale
 * samples exist in this format.
 */
enum
{
    EGUI_IMAGE_MONO1_OPAQUE_BINARY = 0, /* bit 0/1 selects TONE_0/TONE_1 */
    EGUI_IMAGE_MONO1_STENCIL = 1,       /* bit 1 paints the requested tone */
    EGUI_IMAGE_MONO1_MASKED_BINARY = 2, /* mask bit 1 draws binary data */
};

typedef struct egui_image_mono1_info
{
    const uint8_t *data;
    const uint8_t *mask; /* optional A1 plane for MASKED_BINARY */
    uint16_t width;
    uint16_t height;
    uint16_t stride_bytes;
    uint8_t mode;
} egui_image_mono1_info_t;

typedef struct egui_image_mono1
{
    egui_image_t base;
} egui_image_mono1_t;

extern const egui_image_api_t egui_image_mono1_t_api_table;

#define egui_image_mono1_get_pixel(_info, _x, _y)                                                                                                                \
    ((((_info)->data[((uint32_t)(_y) * (uint32_t)(_info)->stride_bytes) + ((uint32_t)(_x) >> 3)]) >> (7U - ((uint32_t)(_x) & 7U))) & 1U)

#ifdef __cplusplus
}
#endif

#endif /* _EGUI_IMAGE_MONO1_H_ */
