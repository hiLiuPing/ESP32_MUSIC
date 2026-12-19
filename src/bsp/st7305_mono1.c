#include "bsp/st7305_mono1.h"

#include <stddef.h>

#define ST7305_MONO1_RAM_WIDTH  42U /* 168 physical pixels / 4 */
#define ST7305_MONO1_RAM_HEIGHT 192U
#define ST7305_MONO1_LOGICAL_W  384U
#define ST7305_MONO1_LOGICAL_H  168U

static void st7305_mono1_write_pixel(uint8_t *ram, uint16_t physical_x, uint16_t physical_y, uint8_t raw_black)
{
    uint32_t byte_index = ((uint32_t)(physical_y >> 1) * ST7305_MONO1_RAM_WIDTH) + (physical_x >> 2);
    uint32_t bit_index = 7U - (((physical_x & 3U) * 2U) + (physical_y & 1U));
    uint8_t mask = (uint8_t)(1U << bit_index);

    if (raw_black)
    {
        ram[byte_index] |= mask;
    }
    else
    {
        ram[byte_index] &= (uint8_t)~mask;
    }
}

void st7305_mono1_blit(uint8_t *ram, uint16_t logical_x, uint16_t logical_y, uint16_t width, uint16_t height,
                       const uint8_t *data, uint16_t stride_bytes)
{
    uint16_t row;
    uint16_t col;

    if (ram == NULL || data == NULL || width == 0 || height == 0 || stride_bytes < (uint16_t)((width + 7U) >> 3))
    {
        return;
    }

    for (row = 0; row < height; row++)
    {
        uint16_t ly = (uint16_t)(logical_y + row);
        if (ly >= ST7305_MONO1_LOGICAL_H)
        {
            continue;
        }
        for (col = 0; col < width; col++)
        {
            uint16_t lx = (uint16_t)(logical_x + col);
            const uint8_t *row_data;
            uint8_t logical_on;
            uint16_t physical_x;
            uint16_t physical_y;
            if (lx >= ST7305_MONO1_LOGICAL_W)
            {
                continue;
            }
            row_data = data + (uint32_t)row * stride_bytes;
            logical_on = (uint8_t)((row_data[col >> 3] >> (7U - (col & 7U))) & 1U);
            physical_x = (uint16_t)(167U - ly);
            physical_y = lx;
            st7305_mono1_write_pixel(ram, physical_x, physical_y, (uint8_t)!logical_on);
        }
    }
}
