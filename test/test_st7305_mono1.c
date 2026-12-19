#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bsp/st7305_mono1.h"

#define LOGICAL_W 384U
#define LOGICAL_H 168U
#define STRIDE    (LOGICAL_W / 8U)
#define RAM_BYTES (42U * 192U)

static uint8_t framebuffer[RAM_BYTES];
static uint8_t tile[STRIDE * LOGICAL_H];

static void test_polarity_and_storage_size(void)
{
    /* Logical 1 is bright; ST7305 physical zero is white. */
    memset(tile, 0x00, sizeof(tile));
    memset(framebuffer, 0xA5, sizeof(framebuffer));
    st7305_mono1_blit(framebuffer, 0, 0, LOGICAL_W, LOGICAL_H, tile, STRIDE);
    for (size_t i = 0; i < sizeof(framebuffer); ++i)
    {
        assert(framebuffer[i] == 0xFFU);
    }

    memset(tile, 0xFF, sizeof(tile));
    st7305_mono1_blit(framebuffer, 0, 0, LOGICAL_W, LOGICAL_H, tile, STRIDE);
    for (size_t i = 0; i < sizeof(framebuffer); ++i)
    {
        assert(framebuffer[i] == 0x00U);
    }
}

static void test_four_corners(void)
{
    static const uint16_t lx[] = {0, 383, 0, 383};
    static const uint16_t ly[] = {0, 0, 167, 167};
    static const uint16_t index[] = {41, 8063, 0, 8022};
    static const uint8_t mask[] = {0x02, 0x01, 0x80, 0x40};

    for (size_t i = 0; i < 4; ++i)
    {
        memset(framebuffer, 0x5A, sizeof(framebuffer));
        memset(tile, 0x00, sizeof(tile));
        /* One bright logical pixel becomes raw zero. */
        tile[(size_t)(ly[i] * STRIDE) + (lx[i] >> 3)] |= (uint8_t)(0x80U >> (lx[i] & 7U));
        st7305_mono1_blit(framebuffer, 0, 0, LOGICAL_W, LOGICAL_H, tile, STRIDE);
        for (size_t byte = 0; byte < sizeof(framebuffer); ++byte)
        {
            if (byte == index[i])
            {
                assert(framebuffer[byte] == (uint8_t)(0xFFU & ~mask[i]));
            }
            else
            {
                assert(framebuffer[byte] == 0xFFU);
            }
        }
    }
}

static void test_partial_tile_preserves_neighbours(void)
{
    static uint8_t row[1] = {0x80}; /* one logical bright pixel */
    memset(framebuffer, 0x3C, sizeof(framebuffer));
    st7305_mono1_blit(framebuffer, 17, 9, 1, 1, row, 1);

    /*
     * logical (17,9) -> physical (158,17): byte 8*42 + 39 = 375,
     * bit 7-(2*2+1)=2.
     */
    for (size_t i = 0; i < sizeof(framebuffer); ++i)
    {
        if (i == 375U)
        {
            assert(framebuffer[i] == (uint8_t)(0x3C & ~0x04U));
        }
        else
        {
            assert(framebuffer[i] == 0x3C);
        }
    }
}

int main(void)
{
    test_polarity_and_storage_size();
    test_four_corners();
    test_partial_tile_preserves_neighbours();
    puts("st7305 native mono1 tests: ok");
    return 0;
}
