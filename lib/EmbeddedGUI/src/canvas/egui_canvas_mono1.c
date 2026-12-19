#include <limits.h>
#include <math.h>
#include <string.h>

#include "canvas/egui_canvas.h"
#include "canvas/egui_canvas_gradient.h"
#include "core/egui_trig_lut.h"
#include "image/egui_image_mono1.h"

#if EGUI_CONFIG_COLOR_DEPTH == 1

/*
 * Native packed-bit canvas.  This backend has no RGB mixture: a colour is a
 * one-bit paint role.  Coordinates passed to the public API are screen
 * coordinates; the bitmap origin is the current PFB tile.
 */

static inline uint8_t egui_mono1_tone(egui_color_t color)
{
    return (uint8_t)(color.full & 1U);
}

static inline uint8_t egui_mono1_bayer(egui_dim_t x, egui_dim_t y)
{
    static const uint8_t matrix[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return (uint8_t)(matrix[((y & 3) << 2) | (x & 3)] * 16U + 8U);
}

static inline int egui_mono1_local_point(const egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t *local_x, egui_dim_t *local_y)
{
    if (self == NULL || self->storage == NULL || !egui_region_pt_in_rect(&self->base_view_work_region, x, y))
    {
        return 0;
    }

    *local_x = (egui_dim_t)(x - self->pfb_location_in_base_view.x);
    *local_y = (egui_dim_t)(y - self->pfb_location_in_base_view.y);
    return (*local_x >= 0 && *local_y >= 0 && *local_x < self->pfb_region.size.width && *local_y < self->pfb_region.size.height);
}

static inline void egui_mono1_write_local(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, uint8_t tone)
{
    uint32_t stride = EGUI_PFB_STRIDE_BYTES(self->pfb_region.size.width);
    uint32_t index = (uint32_t)y * stride + ((uint32_t)x >> 3);
    uint8_t mask = (uint8_t)(0x80U >> ((uint32_t)x & 7U));
    if (tone)
    {
        self->storage[index] |= mask;
    }
    else
    {
        self->storage[index] &= (uint8_t)~mask;
    }
}

static void egui_mono1_write_span(egui_canvas_t *self, egui_dim_t x0, egui_dim_t x1, egui_dim_t y,
                                  uint8_t tone)
{
    uint32_t stride;
    uint32_t first_byte;
    uint32_t last_byte;
    uint8_t first_mask;
    uint8_t last_mask;
    uint8_t *row;

    if (x0 > x1 || y < 0 || y >= self->pfb_region.size.height)
    {
        return;
    }
    stride = EGUI_PFB_STRIDE_BYTES(self->pfb_region.size.width);
    row = self->storage + (uint32_t)y * stride;
    first_byte = (uint32_t)x0 >> 3;
    last_byte = (uint32_t)x1 >> 3;
    first_mask = (uint8_t)(0xFFU >> ((uint32_t)x0 & 7U));
    last_mask = (uint8_t)(0xFFU << (7U - ((uint32_t)x1 & 7U)));

    if (first_byte == last_byte)
    {
        uint8_t mask = (uint8_t)(first_mask & last_mask);
        row[first_byte] = tone ? (uint8_t)(row[first_byte] | mask) : (uint8_t)(row[first_byte] & (uint8_t)~mask);
        return;
    }

    row[first_byte] = tone ? (uint8_t)(row[first_byte] | first_mask) : (uint8_t)(row[first_byte] & (uint8_t)~first_mask);
    if (first_byte + 1U < last_byte)
    {
        memset(row + first_byte + 1U, tone ? 0xFF : 0x00, last_byte - first_byte - 1U);
    }
    row[last_byte] = tone ? (uint8_t)(row[last_byte] | last_mask) : (uint8_t)(row[last_byte] & (uint8_t)~last_mask);
}

static inline void egui_mono1_pixel(egui_canvas_t *self, egui_dim_t x, egui_dim_t y,
                                    egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t lx;
    egui_dim_t ly;
    uint8_t tone = egui_mono1_tone(color);
    egui_alpha_t effective;

    if (!egui_mono1_local_point(self, x, y, &lx, &ly))
    {
        return;
    }

#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
    if (self->mask != NULL && self->mask->api != NULL && self->mask->api->mask_point != NULL)
    {
        self->mask->api->mask_point(self->mask, x, y, &color, &alpha);
        tone = egui_mono1_tone(color);
    }
#endif

    effective = egui_color_alpha_mix(self->alpha, alpha);
    if (effective == EGUI_ALPHA_0)
    {
        return;
    }
#if EGUI_CONFIG_MONO1_DITHER
    if (effective != EGUI_ALPHA_100 && effective <= egui_mono1_bayer(x, y))
#else
    if (effective != EGUI_ALPHA_100 && effective < 128U)
#endif
    {
        return;
    }
    egui_mono1_write_local(self, lx, ly, tone);
}

static void egui_mono1_screen_span(egui_canvas_t *self, egui_dim_t x0, egui_dim_t x1, egui_dim_t y,
                                   egui_color_t color, egui_alpha_t alpha, egui_alpha_t effective, uint8_t tone)
{
    if (y < self->base_view_work_region.location.y ||
        y >= self->base_view_work_region.location.y + self->base_view_work_region.size.height)
    {
        return;
    }
    x0 = EGUI_MAX(x0, self->base_view_work_region.location.x);
    x1 = EGUI_MIN(x1,
                  (egui_dim_t)(self->base_view_work_region.location.x +
                               self->base_view_work_region.size.width - 1));
    x0 = (egui_dim_t)(x0 - self->pfb_location_in_base_view.x);
    x1 = (egui_dim_t)(x1 - self->pfb_location_in_base_view.x);
    x0 = EGUI_MAX((egui_dim_t)0, x0);
    x1 = EGUI_MIN((egui_dim_t)(self->pfb_region.size.width - 1), x1);
    if (x0 > x1)
    {
        return;
    }
    if (effective == EGUI_ALPHA_100
#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
        && self->mask == NULL
#endif
    )
    {
        egui_mono1_write_span(self, x0, x1, (egui_dim_t)(y - self->pfb_location_in_base_view.y), tone);
    }
    else
    {
        for (; x0 <= x1; x0++)
        {
            egui_mono1_pixel(self, (egui_dim_t)(x0 + self->pfb_location_in_base_view.x), y, color, alpha);
        }
    }
}

void egui_canvas_draw_point(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_pixel(self, x, y, color, alpha);
}

void egui_canvas_fill_color_buffer(egui_color_int_t *dst, uint32_t count, egui_color_t color)
{
    uint8_t tone = egui_mono1_tone(color);
    uint32_t i;
    for (i = 0; i < count; i++)
    {
        dst[i] = tone ? 1U : 0U;
    }
}

void egui_canvas_draw_fillrect(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height, egui_color_t color,
                               egui_alpha_t alpha)
{
    egui_dim_t row;
    egui_dim_t col;
    egui_alpha_t effective;
    egui_dim_t x0;
    egui_dim_t x1;
    if (self == NULL || width <= 0 || height <= 0)
    {
        return;
    }

    effective = egui_color_alpha_mix(self->alpha, alpha);
#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
    if (self->mask == NULL)
#endif
    {
        const egui_region_t *work = &self->base_view_work_region;
        egui_dim_t local_y0;
        egui_dim_t local_y1;
        egui_dim_t abs_x0;
        egui_dim_t abs_y0;
        egui_dim_t abs_x1;
        egui_dim_t abs_y1;

        if (effective == EGUI_ALPHA_0)
        {
            return;
        }
        abs_x0 = EGUI_MAX(x, work->location.x);
        abs_y0 = EGUI_MAX(y, work->location.y);
        abs_x1 = EGUI_MIN((egui_dim_t)(x + width),
                          (egui_dim_t)(work->location.x + work->size.width)) -
                 1;
        abs_y1 = EGUI_MIN((egui_dim_t)(y + height),
                          (egui_dim_t)(work->location.y + work->size.height)) -
                 1;
        x0 = EGUI_MAX((egui_dim_t)0, (egui_dim_t)(abs_x0 - self->pfb_location_in_base_view.x));
        x1 = EGUI_MIN((egui_dim_t)(self->pfb_region.size.width - 1),
                      (egui_dim_t)(abs_x1 - self->pfb_location_in_base_view.x));
        local_y0 =
                EGUI_MAX((egui_dim_t)0, (egui_dim_t)(abs_y0 - self->pfb_location_in_base_view.y));
        local_y1 =
                EGUI_MIN((egui_dim_t)(self->pfb_region.size.height - 1),
                         (egui_dim_t)(abs_y1 - self->pfb_location_in_base_view.y));
        if (x0 > x1 || local_y0 > local_y1)
        {
            return;
        }
        for (egui_dim_t local_y = local_y0; local_y <= local_y1; ++local_y)
        {
            if (effective == EGUI_ALPHA_100)
            {
                egui_mono1_write_span(self, x0, x1, local_y, egui_mono1_tone(color));
            }
            else
            {
                const egui_dim_t screen_y = (egui_dim_t)(local_y + self->pfb_location_in_base_view.y);
                const uint8_t tone = egui_mono1_tone(color);
                for (egui_dim_t local_x = x0; local_x <= x1; ++local_x)
                {
                    const egui_dim_t screen_x =
                            (egui_dim_t)(local_x + self->pfb_location_in_base_view.x);
                    if (effective > egui_mono1_bayer(screen_x, screen_y))
                    {
                        egui_mono1_write_local(self, local_x, local_y, tone);
                    }
                }
            }
        }
        return;
    }

    for (row = 0; row < height; row++)
    {
        for (col = 0; col < width; col++)
        {
            egui_mono1_pixel(self, x + col, y + row, color, alpha);
        }
    }
}

void egui_canvas_draw_rectangle_fill(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height, egui_color_t color,
                                     egui_alpha_t alpha)
{
    egui_canvas_draw_fillrect(self, x, y, width, height, color, alpha);
}

void egui_canvas_draw_rectangle(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height,
                                egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    if (stroke_width <= 0 || width <= 0 || height <= 0)
    {
        return;
    }
    if (stroke_width * 2 >= width || stroke_width * 2 >= height)
    {
        egui_canvas_draw_fillrect(self, x, y, width, height, color, alpha);
        return;
    }
    egui_canvas_draw_fillrect(self, x, y, width, stroke_width, color, alpha);
    egui_canvas_draw_fillrect(self, x, y + height - stroke_width, width, stroke_width, color, alpha);
    egui_canvas_draw_fillrect(self, x, y + stroke_width, stroke_width, height - stroke_width * 2, color, alpha);
    egui_canvas_draw_fillrect(self, x + width - stroke_width, y + stroke_width, stroke_width, height - stroke_width * 2, color, alpha);
}

static int egui_mono1_round_contains(egui_dim_t px, egui_dim_t py, egui_dim_t x, egui_dim_t y, egui_dim_t w, egui_dim_t h,
                                     egui_dim_t rtl, egui_dim_t rtr, egui_dim_t rbl, egui_dim_t rbr)
{
    egui_dim_t cx;
    egui_dim_t cy;
    egui_dim_t r = 0;
    int64_t dx;
    int64_t dy;
    if (px < x || py < y || px >= x + w || py >= y + h)
    {
        return 0;
    }
    if (px < x + rtl && py < y + rtl)
    {
        cx = x + rtl;
        cy = y + rtl;
        r = rtl;
    }
    else if (px >= x + w - rtr && py < y + rtr)
    {
        cx = x + w - rtr - 1;
        cy = y + rtr;
        r = rtr;
    }
    else if (px < x + rbl && py >= y + h - rbl)
    {
        cx = x + rbl;
        cy = y + h - rbl - 1;
        r = rbl;
    }
    else if (px >= x + w - rbr && py >= y + h - rbr)
    {
        cx = x + w - rbr - 1;
        cy = y + h - rbr - 1;
        r = rbr;
    }
    else
    {
        return 1;
    }
    dx = (int64_t)px - cx;
    dy = (int64_t)py - cy;
    return (dx * dx + dy * dy) <= (int64_t)r * r;
}

static void egui_mono1_round_fill(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t w, egui_dim_t h,
                                  egui_dim_t rtl, egui_dim_t rtr, egui_dim_t rbl, egui_dim_t rbr, egui_color_t color,
                                  egui_alpha_t alpha)
{
    egui_dim_t py;
    egui_alpha_t effective = egui_color_alpha_mix(self->alpha, alpha);
    uint8_t tone = egui_mono1_tone(color);

    if (w <= 0 || h <= 0)
    {
        return;
    }
    for (py = y; py < y + h; py++)
    {
        egui_dim_t left = x;
        egui_dim_t right = (egui_dim_t)(x + w - 1);
        egui_dim_t local_y;
        egui_dim_t px;

        if (py < y + h && py < y + rtl)
        {
            const egui_dim_t dy = (egui_dim_t)(py - (y + rtl));
            const egui_dim_t rem = rtl * rtl - dy * dy;
            egui_dim_t root = rtl;
            while (root > 0 && root * root > rem)
            {
                root--;
            }
            left = (egui_dim_t)(x + rtl - root);
        }
        else if (py >= y + h - rbl && rbl > 0)
        {
            const egui_dim_t cy = (egui_dim_t)(y + h - rbl - 1);
            const egui_dim_t dy = (egui_dim_t)(py - cy);
            const egui_dim_t rem = rbl * rbl - dy * dy;
            egui_dim_t root = rbl;
            while (root > 0 && root * root > rem)
            {
                root--;
            }
            left = (egui_dim_t)(x + rbl - 1 - root);
        }

        if (py < y + rtr)
        {
            const egui_dim_t dy = (egui_dim_t)(py - (y + rtr));
            const egui_dim_t rem = rtr * rtr - dy * dy;
            egui_dim_t root = rtr;
            while (root > 0 && root * root > rem)
            {
                root--;
            }
            right = (egui_dim_t)(x + w - rtr - 1 + root);
        }
        else if (py >= y + h - rbr && rbr > 0)
        {
            const egui_dim_t cy = (egui_dim_t)(y + h - rbr - 1);
            const egui_dim_t dy = (egui_dim_t)(py - cy);
            const egui_dim_t rem = rbr * rbr - dy * dy;
            egui_dim_t root = rbr;
            while (root > 0 && root * root > rem)
            {
                root--;
            }
            right = (egui_dim_t)(x + w - rbr - 1 + root);
        }

        if (left > right || py < self->base_view_work_region.location.y ||
            py >= self->base_view_work_region.location.y + self->base_view_work_region.size.height)
        {
            continue;
        }
        left = EGUI_MAX(left, self->base_view_work_region.location.x);
        right = EGUI_MIN(right,
                         (egui_dim_t)(self->base_view_work_region.location.x +
                                      self->base_view_work_region.size.width - 1));
        local_y = (egui_dim_t)(py - self->pfb_location_in_base_view.y);
        left = (egui_dim_t)(left - self->pfb_location_in_base_view.x);
        right = (egui_dim_t)(right - self->pfb_location_in_base_view.x);
        left = EGUI_MAX((egui_dim_t)0, left);
        right = EGUI_MIN((egui_dim_t)(self->pfb_region.size.width - 1), right);
        if (left <= right)
        {
            if (effective == EGUI_ALPHA_100
#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
                && self->mask == NULL
#endif
            )
            {
                egui_mono1_write_span(self, left, right, local_y, tone);
            }
            else
            {
                for (px = left; px <= right; px++)
                {
                    egui_mono1_pixel(self, (egui_dim_t)(px + self->pfb_location_in_base_view.x), py,
                                     color, alpha);
                }
            }
        }
    }
}

void egui_canvas_draw_round_rectangle_fill(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height,
                                           egui_dim_t radius, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_round_rectangle_corners_fill(self, x, y, width, height, radius, radius, radius, radius, color, alpha);
}

void egui_canvas_draw_round_rectangle_corners_fill(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width,
                                                   egui_dim_t height, egui_dim_t rtl, egui_dim_t rbl, egui_dim_t rtr,
                                                   egui_dim_t rbr, egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_round_fill(self, x, y, width, height, rtl, rtr, rbl, rbr, color, alpha);
}

void egui_canvas_draw_round_rectangle(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height,
                                      egui_dim_t radius, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_round_rectangle_corners(self, x, y, width, height, radius, radius, radius, radius, stroke_width, color, alpha);
}

void egui_canvas_draw_round_rectangle_corners(egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width,
                                              egui_dim_t height, egui_dim_t rtl, egui_dim_t rbl, egui_dim_t rtr,
                                              egui_dim_t rbr, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t px;
    egui_dim_t py;
    egui_dim_t ix = x + stroke_width;
    egui_dim_t iy = y + stroke_width;
    egui_dim_t iw = width - stroke_width * 2;
    egui_dim_t ih = height - stroke_width * 2;
    if (stroke_width <= 0 || width <= 0 || height <= 0)
    {
        return;
    }
    for (py = y; py < y + height; py++)
    {
        for (px = x; px < x + width; px++)
        {
            int outer = egui_mono1_round_contains(px, py, x, y, width, height, rtl, rtr, rbl, rbr);
            int inner = iw > 0 && ih > 0 &&
                        egui_mono1_round_contains(px, py, ix, iy, iw, ih, EGUI_MAX(0, rtl - stroke_width),
                                                  EGUI_MAX(0, rtr - stroke_width), EGUI_MAX(0, rbl - stroke_width),
                                                  EGUI_MAX(0, rbr - stroke_width));
            if (outer && !inner)
            {
                egui_mono1_pixel(self, px, py, color, alpha);
            }
        }
    }
}

static int egui_mono1_in_angle(egui_dim_t dx, egui_dim_t dy, int16_t start, int16_t end)
{
    int32_t a;
    int32_t s = ((int32_t)start % 360 + 360) % 360;
    int32_t e = ((int32_t)end % 360 + 360) % 360;
    if (dx == 0 && dy == 0)
    {
        return 1;
    }
    /* Integer approximation is sufficient for the binary raster path. */
    a = (int32_t)(dy * 45 / (EGUI_ABS(dx) + EGUI_ABS(dy)));
    if (dx < 0)
    {
        a = 180 - a;
    }
    else if (dy < 0)
    {
        a = 360 + a;
    }
    a = (a + 360) % 360;
    if (s <= e)
    {
        return a >= s && a <= e;
    }
    return a >= s || a <= e;
}

static void egui_mono1_circle(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_dim_t stroke,
                              int fill, int16_t start, int16_t end, egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t x;
    egui_dim_t y;
    int64_t outer = (int64_t)r * r;
    int64_t inner_r = fill ? -1 : (int64_t)EGUI_MAX(0, r - stroke) * EGUI_MAX(0, r - stroke);
    egui_alpha_t effective = egui_color_alpha_mix(self->alpha, alpha);
    uint8_t tone = egui_mono1_tone(color);

    if (r < 0)
    {
        return;
    }
    if (((start % 360 + 360) % 360) == 0 && ((end % 360 + 360) % 360) == 0)
    {
        for (y = cy - r; y <= cy + r; y++)
        {
            const int64_t dy = y - cy;
            const int64_t rem = outer - dy * dy;
            egui_dim_t root;
            egui_dim_t left;
            egui_dim_t right;
            egui_dim_t inner_root = -1;

            if (rem < 0 || y < self->base_view_work_region.location.y ||
                y >= self->base_view_work_region.location.y + self->base_view_work_region.size.height)
            {
                continue;
            }
            root = r;
            while ((int64_t)root * root > rem)
            {
                root--;
            }
            left = (egui_dim_t)(cx - root);
            right = (egui_dim_t)(cx + root);

            if (!fill && inner_r >= 0 && dy * dy <= inner_r)
            {
                int64_t inner_rem = inner_r - dy * dy;
                inner_root = (egui_dim_t)(r - stroke);
                while ((int64_t)inner_root * inner_root > inner_rem)
                {
                    inner_root--;
                }
            }

            for (int pass = 0; pass < (inner_root >= 0 ? 2 : 1); pass++)
            {
                egui_dim_t lx = pass == 0 ? left : (egui_dim_t)(cx + inner_root + 1);
                egui_dim_t rx = inner_root >= 0 ? (pass == 0 ? (egui_dim_t)(cx - inner_root - 1) : right) : right;
                lx = EGUI_MAX(lx, self->base_view_work_region.location.x);
                rx = EGUI_MIN(rx,
                              (egui_dim_t)(self->base_view_work_region.location.x +
                                           self->base_view_work_region.size.width - 1));
                lx = (egui_dim_t)(lx - self->pfb_location_in_base_view.x);
                rx = (egui_dim_t)(rx - self->pfb_location_in_base_view.x);
                lx = EGUI_MAX((egui_dim_t)0, lx);
                rx = EGUI_MIN((egui_dim_t)(self->pfb_region.size.width - 1), rx);
                if (lx > rx)
                {
                    continue;
                }
                if (effective == EGUI_ALPHA_100
#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
                    && self->mask == NULL
#endif
                )
                {
                    egui_mono1_write_span(self, lx, rx,
                                          (egui_dim_t)(y - self->pfb_location_in_base_view.y), tone);
                }
                else
                {
                    for (x = lx; x <= rx; x++)
                    {
                        egui_mono1_pixel(self, (egui_dim_t)(x + self->pfb_location_in_base_view.x), y,
                                         color, alpha);
                    }
                }
            }
        }
        return;
    }
    for (y = cy - r; y <= cy + r; y++)
    {
        for (x = cx - r; x <= cx + r; x++)
        {
            int64_t dx = x - cx;
            int64_t dy = y - cy;
            int64_t d = dx * dx + dy * dy;
            if (d <= outer && d > inner_r && egui_mono1_in_angle((egui_dim_t)dx, (egui_dim_t)dy, start, end))
            {
                egui_mono1_pixel(self, x, y, color, alpha);
            }
        }
    }
}

void egui_canvas_draw_circle_fill_basic(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_color_t color,
                                        egui_alpha_t alpha)
{
    egui_mono1_circle(self, cx, cy, r, 0, 1, 0, 360, color, alpha);
}

void egui_canvas_draw_circle_basic(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_dim_t stroke,
                                   egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_circle(self, cx, cy, r, stroke, 0, 0, 360, color, alpha);
}

void egui_canvas_draw_circle_fill_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_color_t color,
                                     egui_alpha_t alpha)
{
    egui_canvas_draw_circle_fill_basic(self, cx, cy, r, color, alpha);
}

void egui_canvas_draw_circle_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_dim_t stroke,
                                egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_circle_basic(self, cx, cy, r, stroke, color, alpha);
}

void egui_canvas_draw_arc_fill_basic(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start, int16_t end,
                                     egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_circle(self, cx, cy, r, 0, 1, start, end, color, alpha);
}

void egui_canvas_draw_arc_basic(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start, int16_t end,
                                egui_dim_t stroke, egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_circle(self, cx, cy, r, stroke, 0, start, end, color, alpha);
}

void egui_canvas_draw_arc_fill_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start, int16_t end,
                                  egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_fill_basic(self, cx, cy, r, start, end, color, alpha);
}

void egui_canvas_draw_arc_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start, int16_t end,
                             egui_dim_t stroke, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_basic(self, cx, cy, r, start, end, stroke, color, alpha);
}

void egui_canvas_draw_line(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2, egui_dim_t y2,
                           egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t x = x1;
    egui_dim_t y = y1;
    egui_dim_t dx;
    egui_dim_t sx;
    egui_dim_t dy;
    egui_dim_t sy;
    egui_dim_t steps;
    egui_dim_t step;
    int32_t error_x;
    int32_t error_y;
    egui_dim_t half = (egui_dim_t)((stroke_width - 1) / 2);
    egui_dim_t oy;
    egui_dim_t ox;

    if (stroke_width <= 0)
    {
        return;
    }

    if (y1 == y2)
    {
        egui_canvas_draw_fillrect(self, EGUI_MIN(x1, x2), y1 - half, EGUI_MAX(x1, x2) - EGUI_MIN(x1, x2) + 1,
                                  stroke_width, color, alpha);
        return;
    }
    if (x1 == x2)
    {
        egui_canvas_draw_fillrect(self, x1 - half, EGUI_MIN(y1, y2), stroke_width,
                                  EGUI_MAX(y1, y2) - EGUI_MIN(y1, y2) + 1, color, alpha);
        return;
    }

    dx = (egui_dim_t)EGUI_ABS(x2 - x1);
    sx = x1 < x2 ? 1 : -1;
    dy = (egui_dim_t)-EGUI_ABS(y2 - y1);
    sy = y1 < y2 ? 1 : -1;
    steps = EGUI_MAX(dx, (egui_dim_t)-dy);
    if (steps == 0)
    {
        egui_mono1_pixel(self, x, y, color, alpha);
        return;
    }
    error_x = steps >> 1;
    error_y = steps >> 1;

    /* Fixed iteration count: unlike a conditional Bresenham loop this is
     * guaranteed to terminate for every endpoint pair and always includes
     * the exact final endpoint. */
    for (step = 0; step <= steps; ++step)
    {
        if (half == 0)
        {
            egui_mono1_pixel(self, x, y, color, alpha);
        }
        else
        {
            for (oy = -half; oy <= half; oy++)
            {
                for (ox = -half; ox <= half; ox++)
                {
                    if (ox * ox + oy * oy <= half * half)
                    {
                        egui_mono1_pixel(self, x + ox, y + oy, color, alpha);
                    }
                }
            }
        }
        error_x += dx;
        if (error_x >= steps)
        {
            error_x -= steps;
            x += sx;
        }
        error_y += -dy;
        if (error_y >= steps)
        {
            error_y -= steps;
            y += sy;
        }
    }
}

void egui_canvas_draw_line_segment(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2, egui_dim_t y2,
                                   egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_line(self, x1, y1, x2, y2, stroke_width, color, alpha);
}

void egui_canvas_draw_line_hq(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2, egui_dim_t y2,
                              egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_line(self, x1, y1, x2, y2, stroke_width, color, alpha);
}

void egui_canvas_draw_line_segment_hq(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2,
                                      egui_dim_t y2, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_line(self, x1, y1, x2, y2, stroke_width, color, alpha);
}

void egui_canvas_draw_line_round_cap_hq(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2,
                                        egui_dim_t y2, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_line(self, x1, y1, x2, y2, stroke_width, color, alpha);
}

void egui_canvas_draw_polyline(egui_canvas_t *self, const egui_dim_t *points, uint8_t count, egui_dim_t stroke_width,
                               egui_color_t color, egui_alpha_t alpha)
{
    uint8_t i;
    if (points == NULL || count < 2)
    {
        return;
    }
    for (i = 1; i < count; i++)
    {
        egui_canvas_draw_line(self, points[(i - 1) * 2], points[(i - 1) * 2 + 1], points[i * 2], points[i * 2 + 1],
                              stroke_width, color, alpha);
    }
}

void egui_canvas_draw_polyline_hq(egui_canvas_t *self, const egui_dim_t *points, uint8_t count, egui_dim_t stroke_width,
                                  egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_polyline(self, points, count, stroke_width, color, alpha);
}

void egui_canvas_draw_polyline_round_cap_hq(egui_canvas_t *self, const egui_dim_t *points, uint8_t count,
                                            egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_polyline(self, points, count, stroke_width, color, alpha);
}

void egui_canvas_draw_arc_round_cap_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start,
                                       int16_t end, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_basic(self, cx, cy, r, start, end, stroke_width, color, alpha);
}

void egui_canvas_draw_arc_sweep(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start,
                                int16_t sweep, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_basic(self, cx, cy, r, start, (int16_t)(start + sweep), stroke_width, color, alpha);
}

void egui_canvas_draw_arc_fill_sweep(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start,
                                     int16_t sweep, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_fill_basic(self, cx, cy, r, start, (int16_t)(start + sweep), color, alpha);
}

void egui_canvas_draw_arc_round_cap_sweep_hq(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r,
                                             int16_t start, int16_t sweep, egui_dim_t stroke_width, egui_color_t color,
                                             egui_alpha_t alpha)
{
    egui_canvas_draw_arc_sweep(self, cx, cy, r, start, sweep, stroke_width, color, alpha);
}

void egui_canvas_draw_arc_corner(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start,
                                 int16_t end, egui_dim_t stroke_width, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_basic(self, cx, cy, r, start, end, stroke_width, color, alpha);
}

void egui_canvas_draw_arc_corner_fill(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int16_t start,
                                      int16_t end, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_arc_fill_basic(self, cx, cy, r, start, end, color, alpha);
}

void egui_canvas_draw_circle_corner_fill(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, int type,
                                         egui_color_t color, egui_alpha_t alpha)
{
    EGUI_UNUSED(type);
    egui_canvas_draw_circle_fill_basic(self, cx, cy, r, color, alpha);
}

void egui_canvas_draw_circle_corner(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t r, egui_dim_t stroke,
                                    int type, egui_color_t color, egui_alpha_t alpha)
{
    EGUI_UNUSED(type);
    egui_canvas_draw_circle_basic(self, cx, cy, r, stroke, color, alpha);
}

void egui_canvas_draw_ellipse_fill(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t rx, egui_dim_t ry,
                                   egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t y;
    int64_t arx = rx > 0 ? rx : 1;
    int64_t ary = ry > 0 ? ry : 1;
    egui_alpha_t effective = egui_color_alpha_mix(self->alpha, alpha);
    uint8_t tone = egui_mono1_tone(color);

    for (y = cy - ry; y <= cy + ry; y++)
    {
        const int64_t dy = y - cy;
        const int64_t rem = ary * ary - dy * dy;
        egui_dim_t root;
        if (rem < 0)
        {
            continue;
        }
        root = rx;
        while ((int64_t)root * root * ary * ary > arx * arx * rem)
        {
            root--;
        }
        egui_mono1_screen_span(self, (egui_dim_t)(cx - root), (egui_dim_t)(cx + root), y, color, alpha,
                               effective, tone);
    }
}

void egui_canvas_draw_ellipse(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t rx, egui_dim_t ry,
                              egui_dim_t stroke, egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t y;
    int64_t arx = rx > 0 ? rx : 1;
    int64_t ary = ry > 0 ? ry : 1;
    int64_t irx = EGUI_MAX(0, rx - stroke);
    int64_t iry = EGUI_MAX(0, ry - stroke);
    egui_alpha_t effective = egui_color_alpha_mix(self->alpha, alpha);
    uint8_t tone = egui_mono1_tone(color);

    for (y = cy - ry; y <= cy + ry; y++)
    {
        const int64_t dy = y - cy;
        const int64_t outer_rem = ary * ary - dy * dy;
        egui_dim_t outer_root;
        egui_dim_t inner_root = -1;
        if (outer_rem < 0)
        {
            continue;
        }
        outer_root = rx;
        while ((int64_t)outer_root * outer_root * ary * ary > arx * arx * outer_rem)
        {
            outer_root--;
        }
        if (irx > 0 && iry > 0 && dy * dy < iry * iry)
        {
            const int64_t inner_rem = iry * iry - dy * dy;
            inner_root = (egui_dim_t)irx;
            while ((int64_t)inner_root * inner_root * iry * iry > irx * irx * inner_rem)
            {
                inner_root--;
            }
        }
        if (inner_root < 0)
        {
            egui_mono1_screen_span(self, (egui_dim_t)(cx - outer_root), (egui_dim_t)(cx + outer_root), y,
                                   color, alpha, effective, tone);
        }
        else
        {
            egui_mono1_screen_span(self, (egui_dim_t)(cx - outer_root),
                                   (egui_dim_t)(cx - inner_root - 1), y, color, alpha, effective, tone);
            egui_mono1_screen_span(self, (egui_dim_t)(cx + inner_root + 1),
                                   (egui_dim_t)(cx + outer_root), y, color, alpha, effective, tone);
        }
    }
}

static int64_t egui_mono1_edge(egui_dim_t ax, egui_dim_t ay, egui_dim_t bx, egui_dim_t by, egui_dim_t px,
                               egui_dim_t py)
{
    return (int64_t)(px - ax) * (by - ay) - (int64_t)(py - ay) * (bx - ax);
}

void egui_canvas_draw_triangle_fill(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2, egui_dim_t y2,
                                    egui_dim_t x3, egui_dim_t y3, egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t x;
    egui_dim_t y;
    egui_dim_t min_x = EGUI_MIN(x1, EGUI_MIN(x2, x3));
    egui_dim_t max_x = EGUI_MAX(x1, EGUI_MAX(x2, x3));
    egui_dim_t min_y = EGUI_MIN(y1, EGUI_MIN(y2, y3));
    egui_dim_t max_y = EGUI_MAX(y1, EGUI_MAX(y2, y3));
    for (y = min_y; y <= max_y; y++)
    {
        for (x = min_x; x <= max_x; x++)
        {
            int64_t a = egui_mono1_edge(x1, y1, x2, y2, x, y);
            int64_t b = egui_mono1_edge(x2, y2, x3, y3, x, y);
            int64_t c = egui_mono1_edge(x3, y3, x1, y1, x, y);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))
            {
                egui_mono1_pixel(self, x, y, color, alpha);
            }
        }
    }
}

void egui_canvas_draw_triangle(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1, egui_dim_t x2, egui_dim_t y2,
                               egui_dim_t x3, egui_dim_t y3, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_line(self, x1, y1, x2, y2, 1, color, alpha);
    egui_canvas_draw_line(self, x2, y2, x3, y3, 1, color, alpha);
    egui_canvas_draw_line(self, x3, y3, x1, y1, 1, color, alpha);
}

static int egui_mono1_point_in_polygon(const egui_dim_t *p, uint8_t n, egui_dim_t x, egui_dim_t y)
{
    int inside = 0;
    uint8_t i;
    uint8_t j = (uint8_t)(n - 1);
    for (i = 0; i < n; i++)
    {
        int crosses = ((p[i * 2 + 1] > y) != (p[j * 2 + 1] > y)) &&
                      ((int64_t)x < ((int64_t)p[j * 2] - p[i * 2]) * (y - p[i * 2 + 1]) /
                                             (p[j * 2 + 1] - p[i * 2 + 1]) + p[i * 2]);
        if (crosses)
        {
            inside = !inside;
        }
        j = i;
    }
    return inside;
}

void egui_canvas_draw_polygon_fill(egui_canvas_t *self, const egui_dim_t *points, uint8_t count, egui_color_t color,
                                   egui_alpha_t alpha)
{
    egui_dim_t min_x;
    egui_dim_t max_x;
    egui_dim_t min_y;
    egui_dim_t max_y;
    egui_dim_t x;
    egui_dim_t y;
    uint8_t i;
    int32_t intersections[64];
    egui_alpha_t effective;
    uint8_t tone;

    if (points == NULL || count < 3)
    {
        return;
    }
    min_x = max_x = points[0];
    min_y = max_y = points[1];
    for (i = 0; i < count; i++)
    {
        min_x = EGUI_MIN(min_x, points[i * 2]);
        max_x = EGUI_MAX(max_x, points[i * 2]);
        min_y = EGUI_MIN(min_y, points[i * 2 + 1]);
        max_y = EGUI_MAX(max_y, points[i * 2 + 1]);
    }
    if (count > 64U)
    {
        for (y = min_y; y <= max_y; y++)
        {
            for (x = min_x; x <= max_x; x++)
            {
                if (egui_mono1_point_in_polygon(points, count, x, y))
                {
                    egui_mono1_pixel(self, x, y, color, alpha);
                }
            }
        }
        return;
    }

    effective = egui_color_alpha_mix(self->alpha, alpha);
    tone = egui_mono1_tone(color);
    for (y = min_y; y <= max_y; y++)
    {
        uint8_t intersection_count = 0U;
        uint8_t j = (uint8_t)(count - 1U);
        uint8_t a;
        uint8_t b;

        if (y < self->base_view_work_region.location.y ||
            y >= self->base_view_work_region.location.y + self->base_view_work_region.size.height)
        {
            continue;
        }
        for (i = 0; i < count; i++)
        {
            const egui_dim_t y0 = points[j * 2 + 1];
            const egui_dim_t y1 = points[i * 2 + 1];
            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y))
            {
                const egui_dim_t x0 = points[j * 2];
                const egui_dim_t x1 = points[i * 2];
                intersections[intersection_count++] =
                        (int32_t)x0 + ((int32_t)(x1 - x0) * (y - y0)) / (y1 - y0);
            }
            j = i;
        }

        for (a = 1; a < intersection_count; a++)
        {
            const int32_t value = intersections[a];
            b = a;
            while (b > 0U && intersections[b - 1U] > value)
            {
                intersections[b] = intersections[b - 1U];
                b--;
            }
            intersections[b] = value;
        }

        for (a = 0U; a + 1U < intersection_count; a = (uint8_t)(a + 2U))
        {
            egui_dim_t x0 = (egui_dim_t)intersections[a];
            egui_dim_t x1 = (egui_dim_t)intersections[a + 1U];
            x0 = EGUI_MAX(x0, self->base_view_work_region.location.x);
            x1 = EGUI_MIN(x1,
                          (egui_dim_t)(self->base_view_work_region.location.x +
                                       self->base_view_work_region.size.width - 1));
            x0 = (egui_dim_t)(x0 - self->pfb_location_in_base_view.x);
            x1 = (egui_dim_t)(x1 - self->pfb_location_in_base_view.x);
            x0 = EGUI_MAX((egui_dim_t)0, x0);
            x1 = EGUI_MIN((egui_dim_t)(self->pfb_region.size.width - 1), x1);
            if (x0 > x1)
            {
                continue;
            }
            if (effective == EGUI_ALPHA_100
#if EGUI_CONFIG_FUNCTION_SUPPORT_MASK
                && self->mask == NULL
#endif
            )
            {
                egui_mono1_write_span(self, x0, x1,
                                      (egui_dim_t)(y - self->pfb_location_in_base_view.y), tone);
            }
            else
            {
                egui_dim_t px;
                for (px = x0; px <= x1; px++)
                {
                    egui_mono1_pixel(self, (egui_dim_t)(px + self->pfb_location_in_base_view.x), y,
                                     color, alpha);
                }
            }
        }
    }
}

void egui_canvas_draw_polygon(egui_canvas_t *self, const egui_dim_t *points, uint8_t count, egui_dim_t stroke_width,
                              egui_color_t color, egui_alpha_t alpha)
{
    if (points != NULL && count >= 2)
    {
        egui_canvas_draw_polyline(self, points, count, stroke_width, color, alpha);
        egui_canvas_draw_line(self, points[(count - 1) * 2], points[(count - 1) * 2 + 1], points[0], points[1],
                              stroke_width, color, alpha);
    }
}

void egui_canvas_draw_bezier_quad(egui_canvas_t *self, egui_dim_t x0, egui_dim_t y0, egui_dim_t cx, egui_dim_t cy,
                                  egui_dim_t x1, egui_dim_t y1, egui_dim_t stroke, egui_color_t color,
                                  egui_alpha_t alpha)
{
    egui_dim_t px = x0;
    egui_dim_t py = y0;
    int i;
    for (i = 1; i <= 16; i++)
    {
        int64_t t = i;
        egui_dim_t nx = (egui_dim_t)(((16 - t) * (16 - t) * x0 + 2 * (16 - t) * t * cx + t * t * x1) / 256);
        egui_dim_t ny = (egui_dim_t)(((16 - t) * (16 - t) * y0 + 2 * (16 - t) * t * cy + t * t * y1) / 256);
        egui_canvas_draw_line(self, px, py, nx, ny, stroke, color, alpha);
        px = nx;
        py = ny;
    }
}

void egui_canvas_draw_bezier_cubic(egui_canvas_t *self, egui_dim_t x0, egui_dim_t y0, egui_dim_t cx0, egui_dim_t cy0,
                                   egui_dim_t cx1, egui_dim_t cy1, egui_dim_t x1, egui_dim_t y1, egui_dim_t stroke,
                                   egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t px = x0;
    egui_dim_t py = y0;
    int i;
    for (i = 1; i <= 16; i++)
    {
        int64_t t = i;
        int64_t u = 16 - t;
        egui_dim_t nx = (egui_dim_t)((u * u * u * x0 + 3 * u * u * t * cx0 + 3 * u * t * t * cx1 + t * t * t * x1) / 4096);
        egui_dim_t ny = (egui_dim_t)((u * u * u * y0 + 3 * u * u * t * cy0 + 3 * u * t * t * cy1 + t * t * t * y1) / 4096);
        egui_canvas_draw_line(self, px, py, nx, ny, stroke, color, alpha);
        px = nx;
        py = ny;
    }
}

egui_color_t egui_gradient_get_color(const egui_gradient_stop_t *stops, uint8_t count, uint8_t t)
{
    egui_color_t color;
    color.full = 0;
    if (stops != NULL && count != 0)
    {
        uint8_t i;
        color = stops[0].color;
        for (i = 1; i < count; i++)
        {
            if (t >= stops[i].position)
            {
                color = stops[i].color;
            }
        }
    }
    return color;
}

egui_color_t egui_gradient_color_at_pos(const egui_gradient_t *gradient, egui_dim_t px, egui_dim_t py, egui_dim_t w,
                                        egui_dim_t h)
{
    egui_color_t color;
    color.full = 0;
    if (gradient != NULL && gradient->stops != NULL && gradient->stop_count != 0)
    {
        uint8_t t = 0;
        if (gradient->type == EGUI_GRADIENT_TYPE_LINEAR_HORIZONTAL && w > 1)
        {
            t = (uint8_t)((int32_t)px * 255 / (w - 1));
        }
        else if (w > 1 && h > 1)
        {
            t = (uint8_t)((int32_t)py * 255 / (h - 1));
        }
        color = egui_gradient_get_color(gradient->stops, gradient->stop_count, t);
        color.full &= 1U;
    }
    return color;
}

enum
{
    EGUI_MONO1_GRAD_RECT,
    EGUI_MONO1_GRAD_ROUND,
    EGUI_MONO1_GRAD_CIRCLE,
    EGUI_MONO1_GRAD_ELLIPSE,
    EGUI_MONO1_GRAD_TRIANGLE,
    EGUI_MONO1_GRAD_POLYGON,
    EGUI_MONO1_GRAD_CIRCLE_RING,
    EGUI_MONO1_GRAD_RECT_RING,
    EGUI_MONO1_GRAD_ROUND_RING,
    EGUI_MONO1_GRAD_CAPSULE,
};

typedef struct egui_mono1_gradient_shape
{
    uint8_t type;
    egui_dim_t x;
    egui_dim_t y;
    egui_dim_t w;
    egui_dim_t h;
    egui_dim_t rtl;
    egui_dim_t rtr;
    egui_dim_t rbl;
    egui_dim_t rbr;
    egui_dim_t stroke;
    egui_dim_t cx;
    egui_dim_t cy;
    egui_dim_t rx;
    egui_dim_t ry;
    egui_dim_t x1;
    egui_dim_t y1;
    egui_dim_t x2;
    egui_dim_t y2;
    egui_dim_t x3;
    egui_dim_t y3;
    const egui_dim_t *points;
    uint8_t count;
} egui_mono1_gradient_shape_t;

/* Coordinates are doubled so pixel centers (2*x + 1) stay integral. */
static int egui_mono1_inside_round_rect_2x(int32_t px, int32_t py, egui_dim_t x, egui_dim_t y,
                                           egui_dim_t w, egui_dim_t h, egui_dim_t rtl,
                                           egui_dim_t rtr, egui_dim_t rbl, egui_dim_t rbr)
{
    const int32_t left = (int32_t)x << 1;
    const int32_t top = (int32_t)y << 1;
    const int32_t right = (int32_t)(x + w) << 1;
    const int32_t bottom = (int32_t)(y + h) << 1;
    int32_t radius;
    int32_t dx;
    int32_t dy;

    if (px < left || px >= right || py < top || py >= bottom)
    {
        return 0;
    }
    if (px < left + ((int32_t)rtl << 1) && py < top + ((int32_t)rtl << 1))
    {
        if (rtl == 0)
        {
            return 1;
        }
        radius = (int32_t)rtl << 1;
        dx = px - left - radius;
        dy = py - top - radius;
        return dx * dx + dy * dy <= radius * radius;
    }
    if (px >= right - ((int32_t)rtr << 1) && py < top + ((int32_t)rtr << 1))
    {
        if (rtr == 0)
        {
            return 1;
        }
        radius = (int32_t)rtr << 1;
        dx = px - right + radius;
        dy = py - top - radius;
        return dx * dx + dy * dy <= radius * radius;
    }
    if (px < left + ((int32_t)rbl << 1) && py >= bottom - ((int32_t)rbl << 1))
    {
        if (rbl == 0)
        {
            return 1;
        }
        radius = (int32_t)rbl << 1;
        dx = px - left - radius;
        dy = py - bottom + radius;
        return dx * dx + dy * dy <= radius * radius;
    }
    if (px >= right - ((int32_t)rbr << 1) && py >= bottom - ((int32_t)rbr << 1))
    {
        if (rbr == 0)
        {
            return 1;
        }
        radius = (int32_t)rbr << 1;
        dx = px - right + radius;
        dy = py - bottom + radius;
        return dx * dx + dy * dy <= radius * radius;
    }
    return 1;
}

static int64_t egui_mono1_cross_2x(int32_t ax, int32_t ay, int32_t bx, int32_t by, int32_t px,
                                   int32_t py)
{
    return (int64_t)(bx - ax) * (py - ay) - (int64_t)(by - ay) * (px - ax);
}

static inline int egui_mono1_shape_contains(const egui_mono1_gradient_shape_t *shape,
                                            egui_dim_t sx, egui_dim_t sy)
{
    const int32_t px = ((int32_t)sx << 1) + 1;
    const int32_t py = ((int32_t)sy << 1) + 1;

    switch (shape->type)
    {
    case EGUI_MONO1_GRAD_RECT:
        return sx >= shape->x && sx < shape->x + shape->w && sy >= shape->y &&
               sy < shape->y + shape->h;
    case EGUI_MONO1_GRAD_ROUND:
        return egui_mono1_inside_round_rect_2x(px, py, shape->x, shape->y, shape->w, shape->h,
                                               shape->rtl, shape->rtr, shape->rbl, shape->rbr);
    case EGUI_MONO1_GRAD_CIRCLE:
    {
        const int64_t dx = px - ((int32_t)shape->cx << 1);
        const int64_t dy = py - ((int32_t)shape->cy << 1);
        const int64_t radius = (int64_t)shape->rx << 1;
        return dx * dx + dy * dy <= radius * radius;
    }
    case EGUI_MONO1_GRAD_CIRCLE_RING:
    {
        const int64_t dx = px - ((int32_t)shape->cx << 1);
        const int64_t dy = py - ((int32_t)shape->cy << 1);
        const int64_t outer = (int64_t)shape->rx << 1;
        const int64_t inner = outer - ((int64_t)shape->stroke << 1);
        const int64_t distance = dx * dx + dy * dy;
        return distance <= outer * outer && distance >= inner * inner;
    }
    case EGUI_MONO1_GRAD_ELLIPSE:
    {
        const int64_t dx = px - ((int32_t)shape->cx << 1);
        const int64_t dy = py - ((int32_t)shape->cy << 1);
        const int64_t rx = (int64_t)shape->rx << 1;
        const int64_t ry = (int64_t)shape->ry << 1;
        return rx > 0 && ry > 0 && dx * dx * ry * ry + dy * dy * rx * rx <= rx * rx * ry * ry;
    }
    case EGUI_MONO1_GRAD_TRIANGLE:
    {
        const int64_t c1 = egui_mono1_cross_2x((int32_t)shape->x1 << 1,
                                               (int32_t)shape->y1 << 1,
                                               (int32_t)shape->x2 << 1,
                                               (int32_t)shape->y2 << 1, px, py);
        const int64_t c2 = egui_mono1_cross_2x((int32_t)shape->x2 << 1,
                                               (int32_t)shape->y2 << 1,
                                               (int32_t)shape->x3 << 1,
                                               (int32_t)shape->y3 << 1, px, py);
        const int64_t c3 = egui_mono1_cross_2x((int32_t)shape->x3 << 1,
                                               (int32_t)shape->y3 << 1,
                                               (int32_t)shape->x1 << 1,
                                               (int32_t)shape->y1 << 1, px, py);
        return (c1 >= 0 && c2 >= 0 && c3 >= 0) || (c1 <= 0 && c2 <= 0 && c3 <= 0);
    }
    case EGUI_MONO1_GRAD_POLYGON:
    {
        int inside = 0;
        uint8_t previous = (uint8_t)(shape->count - 1U);
        for (uint8_t current = 0U; current < shape->count; ++current)
        {
            const int32_t ax = (int32_t)shape->points[previous * 2U] << 1;
            const int32_t ay = (int32_t)shape->points[previous * 2U + 1U] << 1;
            const int32_t bx = (int32_t)shape->points[current * 2U] << 1;
            const int32_t by = (int32_t)shape->points[current * 2U + 1U] << 1;
            if ((ay > py) != (by > py))
            {
                const int64_t lhs = (int64_t)(px - ax) * (by - ay);
                const int64_t rhs = (int64_t)(bx - ax) * (py - ay);
                if ((by > ay && lhs < rhs) || (by < ay && lhs > rhs))
                {
                    inside = !inside;
                }
            }
            previous = current;
        }
        return inside;
    }
    case EGUI_MONO1_GRAD_RECT_RING:
        return sx >= shape->x && sx < shape->x + shape->w && sy >= shape->y &&
               sy < shape->y + shape->h && !(sx >= shape->x + shape->stroke &&
                                              sx < shape->x + shape->w - shape->stroke &&
                                              sy >= shape->y + shape->stroke &&
                                              sy < shape->y + shape->h - shape->stroke);
    case EGUI_MONO1_GRAD_ROUND_RING:
    {
        egui_dim_t inner_rtl =
                shape->rtl > shape->stroke ? (egui_dim_t)(shape->rtl - shape->stroke) : 0;
        egui_dim_t inner_rtr =
                shape->rtr > shape->stroke ? (egui_dim_t)(shape->rtr - shape->stroke) : 0;
        egui_dim_t inner_rbl =
                shape->rbl > shape->stroke ? (egui_dim_t)(shape->rbl - shape->stroke) : 0;
        egui_dim_t inner_rbr =
                shape->rbr > shape->stroke ? (egui_dim_t)(shape->rbr - shape->stroke) : 0;
        return egui_mono1_inside_round_rect_2x(px, py, shape->x, shape->y, shape->w, shape->h,
                                               shape->rtl, shape->rtr, shape->rbl, shape->rbr) &&
               !egui_mono1_inside_round_rect_2x(
                       px, py, (egui_dim_t)(shape->x + shape->stroke),
                       (egui_dim_t)(shape->y + shape->stroke),
                       (egui_dim_t)(shape->w - shape->stroke * 2),
                       (egui_dim_t)(shape->h - shape->stroke * 2), inner_rtl, inner_rtr, inner_rbl,
                       inner_rbr);
    }
    case EGUI_MONO1_GRAD_CAPSULE:
    {
        const int32_t ax = (int32_t)shape->x1 << 1;
        const int32_t ay = (int32_t)shape->y1 << 1;
        const int32_t bx = (int32_t)shape->x2 << 1;
        const int32_t by = (int32_t)shape->y2 << 1;
        const int32_t vx = bx - ax;
        const int32_t vy = by - ay;
        const int32_t wx = px - ax;
        const int32_t wy = py - ay;
        const int64_t length = (int64_t)vx * vx + (int64_t)vy * vy;
        const int64_t projection = (int64_t)wx * vx + (int64_t)wy * vy;
        const int64_t radius = shape->stroke;
        if (length == 0 || projection <= 0)
        {
            return (int64_t)wx * wx + (int64_t)wy * wy <= radius * radius;
        }
        if (projection >= length)
        {
            const int64_t dx = px - bx;
            const int64_t dy = py - by;
            return dx * dx + dy * dy <= radius * radius;
        }
        {
            const int64_t cross = (int64_t)vx * wy - (int64_t)vy * wx;
            return cross * cross <= radius * radius * length;
        }
    }
    default:
        return 0;
    }
}

static inline uint8_t egui_mono1_gradient_position(const egui_gradient_t *gradient,
                                                   const egui_mono1_gradient_shape_t *shape,
                                                   egui_dim_t px, egui_dim_t py)
{
    float position = 0.0F;

    if (gradient->type == EGUI_GRADIENT_TYPE_LINEAR_HORIZONTAL)
    {
        if (shape->w > 1)
        {
            uint32_t value = (uint32_t)(px * 255) / (uint32_t)(shape->w - 1);
            return (uint8_t)EGUI_MIN(value, 255U);
        }
    }
    else if (gradient->type == EGUI_GRADIENT_TYPE_LINEAR_VERTICAL)
    {
        if (shape->h > 1)
        {
            uint32_t value = (uint32_t)(py * 255) / (uint32_t)(shape->h - 1);
            return (uint8_t)EGUI_MIN(value, 255U);
        }
    }
    else if (gradient->type == EGUI_GRADIENT_TYPE_RADIAL)
    {
        const float dx = (float)(px - gradient->center_x);
        const float dy = (float)(py - gradient->center_y);
        const float distance = sqrtf(dx * dx + dy * dy);
        if (gradient->radius > 0)
        {
            position = distance * 255.0F / (float)gradient->radius;
        }
    }
    else if (gradient->type == EGUI_GRADIENT_TYPE_ANGULAR)
    {
        float angle = atan2f((float)(py - gradient->center_y),
                             (float)(px - gradient->center_x));
        if (angle < 0.0F)
        {
            angle += 6.2831853071795864769F;
        }
        position = angle * 255.0F / 6.2831853071795864769F;
    }

    if (position <= 0.0F)
    {
        return 0U;
    }
    if (position >= 255.0F)
    {
        return 255U;
    }
    return (uint8_t)(position + 0.5);
}

static inline uint8_t egui_mono1_gradient_intensity(const egui_gradient_t *gradient,
                                                    uint8_t position)
{
    uint8_t previous = 0U;

    if (position <= gradient->stops[0].position)
    {
        return gradient->stops[0].color.full & 1U ? 255U : 0U;
    }
    for (uint8_t index = 1U; index < gradient->stop_count; ++index)
    {
        if (position <= gradient->stops[index].position)
        {
            const uint8_t span = (uint8_t)(gradient->stops[index].position -
                                           gradient->stops[previous].position);
            const uint8_t offset = (uint8_t)(position - gradient->stops[previous].position);
            const int16_t from = (gradient->stops[previous].color.full & 1U) ? 255 : 0;
            const int16_t to = (gradient->stops[index].color.full & 1U) ? 255 : 0;
            return span == 0U
                           ? (uint8_t)to
                           : (uint8_t)(from + (to - from) * (int16_t)offset / (int16_t)span);
        }
        previous = index;
    }
    return gradient->stops[gradient->stop_count - 1U].color.full & 1U ? 255U : 0U;
}

static void egui_mono1_draw_gradient_shape(egui_canvas_t *self, const egui_gradient_t *gradient,
                                           const egui_mono1_gradient_shape_t *shape)
{
    egui_alpha_t alpha;
    uint8_t intensity_lut[256];
    uint8_t x_intensity[384];

    if (self == NULL || gradient == NULL || gradient->stops == NULL ||
        gradient->stop_count == 0U || shape == NULL || shape->w <= 0 || shape->h <= 0)
    {
        return;
    }
    alpha = egui_color_alpha_mix(self->alpha, gradient->alpha);
    if (alpha == 0U)
    {
        return;
    }

    for (uint16_t position = 0U; position < 256U; ++position)
    {
        intensity_lut[position] = egui_mono1_gradient_intensity(gradient, (uint8_t)position);
    }

    if (gradient->type == EGUI_GRADIENT_TYPE_LINEAR_HORIZONTAL && shape->w <= 384)
    {
        for (egui_dim_t px = 0; px < shape->w; ++px)
        {
            x_intensity[px] = intensity_lut[egui_mono1_gradient_position(
                    gradient, shape, px, 0)];
        }
        for (egui_dim_t sy = shape->y; sy < shape->y + shape->h; ++sy)
        {
            for (egui_dim_t sx = shape->x; sx < shape->x + shape->w; ++sx)
            {
                egui_dim_t local_x;
                egui_dim_t local_y;
                if (!egui_mono1_shape_contains(shape, sx, sy) ||
                    !egui_mono1_local_point(self, sx, sy, &local_x, &local_y) ||
                    (alpha != EGUI_ALPHA_100 && alpha <= egui_mono1_bayer(sx + 2, sy + 1)))
                {
                    continue;
                }
                egui_mono1_write_local(self, local_x, local_y,
                                       (uint8_t)(x_intensity[sx - shape->x] >
                                                 egui_mono1_bayer(sx, sy)));
            }
        }
        return;
    }

    if (gradient->type == EGUI_GRADIENT_TYPE_LINEAR_VERTICAL)
    {
        for (egui_dim_t sy = shape->y; sy < shape->y + shape->h; ++sy)
        {
            const uint8_t intensity =
                    intensity_lut[egui_mono1_gradient_position(gradient, shape, 0,
                                                               (egui_dim_t)(sy - shape->y))];
            for (egui_dim_t sx = shape->x; sx < shape->x + shape->w; ++sx)
            {
                egui_dim_t local_x;
                egui_dim_t local_y;
                if (!egui_mono1_shape_contains(shape, sx, sy) ||
                    !egui_mono1_local_point(self, sx, sy, &local_x, &local_y) ||
                    (alpha != EGUI_ALPHA_100 && alpha <= egui_mono1_bayer(sx + 2, sy + 1)))
                {
                    continue;
                }
                egui_mono1_write_local(self, local_x, local_y,
                                       (uint8_t)(intensity > egui_mono1_bayer(sx, sy)));
            }
        }
        return;
    }

    for (egui_dim_t sy = shape->y; sy < shape->y + shape->h; ++sy)
    {
        for (egui_dim_t sx = shape->x; sx < shape->x + shape->w; ++sx)
        {
            const egui_dim_t px = (egui_dim_t)(sx - shape->x);
            const egui_dim_t py = (egui_dim_t)(sy - shape->y);
            egui_dim_t local_x;
            egui_dim_t local_y;
            uint8_t position;
            uint8_t intensity;
            uint8_t tone;

            if (!egui_mono1_shape_contains(shape, sx, sy))
            {
                continue;
            }
            if (!egui_mono1_local_point(self, sx, sy, &local_x, &local_y))
            {
                continue;
            }
            if (alpha != EGUI_ALPHA_100 && alpha <= egui_mono1_bayer(sx + 2, sy + 1))
            {
                continue;
            }

            position = egui_mono1_gradient_position(gradient, shape, px, py);
            intensity = intensity_lut[position];
            tone = (uint8_t)(intensity > egui_mono1_bayer(sx, sy));
            egui_mono1_write_local(self, local_x, local_y, tone);
        }
    }
}

static egui_color_t egui_mono1_gradient_color(const egui_gradient_t *gradient)
{
    egui_color_t color;
    color.full = 0;
    if (gradient != NULL && gradient->stops != NULL && gradient->stop_count != 0)
    {
        color = gradient->stops[0].color;
        color.full &= 1U;
    }
    return color;
}

void egui_canvas_draw_rectangle_fill_gradient(egui_canvas_t *self, egui_dim_t x, egui_dim_t y,
                                              egui_dim_t w, egui_dim_t h,
                                              const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_RECT,
                                         .x = x,
                                         .y = y,
                                         .w = w,
                                         .h = h};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_round_rectangle_fill_gradient(egui_canvas_t *self, egui_dim_t x, egui_dim_t y,
                                                    egui_dim_t w, egui_dim_t h, egui_dim_t r,
                                                    const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_ROUND,
                                         .x = x,
                                         .y = y,
                                         .w = w,
                                         .h = h,
                                         .rtl = r,
                                         .rtr = r,
                                         .rbl = r,
                                         .rbr = r};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_round_rectangle_corners_fill_gradient(
        egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t w, egui_dim_t h,
        egui_dim_t rtl, egui_dim_t rbl, egui_dim_t rtr, egui_dim_t rbr, const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_ROUND,
                                         .x = x,
                                         .y = y,
                                         .w = w,
                                         .h = h,
                                         .rtl = rtl,
                                         .rtr = rtr,
                                         .rbl = rbl,
                                         .rbr = rbr};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_circle_fill_gradient(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy,
                                           egui_dim_t r, const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_CIRCLE,
                                         .x = (egui_dim_t)(cx - r),
                                         .y = (egui_dim_t)(cy - r),
                                         .w = (egui_dim_t)(r * 2 + 1),
                                         .h = (egui_dim_t)(r * 2 + 1),
                                         .cx = cx,
                                         .cy = cy,
                                         .rx = r};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_triangle_fill_gradient(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1,
                                             egui_dim_t x2, egui_dim_t y2, egui_dim_t x3,
                                             egui_dim_t y3, const egui_gradient_t *g)
{
    const egui_dim_t min_x = EGUI_MIN(x1, EGUI_MIN(x2, x3));
    const egui_dim_t min_y = EGUI_MIN(y1, EGUI_MIN(y2, y3));
    const egui_dim_t max_x = EGUI_MAX(x1, EGUI_MAX(x2, x3));
    const egui_dim_t max_y = EGUI_MAX(y1, EGUI_MAX(y2, y3));
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_TRIANGLE,
                                         .x = min_x,
                                         .y = min_y,
                                         .w = (egui_dim_t)(max_x - min_x + 1),
                                         .h = (egui_dim_t)(max_y - min_y + 1),
                                         .x1 = x1,
                                         .y1 = y1,
                                         .x2 = x2,
                                         .y2 = y2,
                                         .x3 = x3,
                                         .y3 = y3};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_ellipse_fill_gradient(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy,
                                            egui_dim_t rx, egui_dim_t ry, const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_ELLIPSE,
                                         .x = (egui_dim_t)(cx - rx),
                                         .y = (egui_dim_t)(cy - ry),
                                         .w = (egui_dim_t)(rx * 2 + 1),
                                         .h = (egui_dim_t)(ry * 2 + 1),
                                         .cx = cx,
                                         .cy = cy,
                                         .rx = rx,
                                         .ry = ry};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_polygon_fill_gradient(egui_canvas_t *self, const egui_dim_t *points,
                                            uint8_t count, const egui_gradient_t *g)
{
    egui_dim_t min_x;
    egui_dim_t min_y;
    egui_dim_t max_x;
    egui_dim_t max_y;
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_POLYGON};

    if (points == NULL || count < 3U)
    {
        return;
    }
    min_x = max_x = points[0];
    min_y = max_y = points[1];
    for (uint8_t index = 1U; index < count; ++index)
    {
        min_x = EGUI_MIN(min_x, points[index * 2U]);
        max_x = EGUI_MAX(max_x, points[index * 2U]);
        min_y = EGUI_MIN(min_y, points[index * 2U + 1U]);
        max_y = EGUI_MAX(max_y, points[index * 2U + 1U]);
    }
    shape.x = min_x;
    shape.y = min_y;
    shape.w = (egui_dim_t)(max_x - min_x + 1);
    shape.h = (egui_dim_t)(max_y - min_y + 1);
    shape.points = points;
    shape.count = count;
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_circle_ring_fill_gradient(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy,
                                                egui_dim_t outer_r, egui_dim_t inner_r,
                                                const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_CIRCLE_RING,
                                         .x = (egui_dim_t)(cx - outer_r),
                                         .y = (egui_dim_t)(cy - outer_r),
                                         .w = (egui_dim_t)(outer_r * 2 + 1),
                                         .h = (egui_dim_t)(outer_r * 2 + 1),
                                         .stroke = (egui_dim_t)(outer_r - inner_r),
                                         .cx = cx,
                                         .cy = cy,
                                         .rx = outer_r};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_rectangle_ring_fill_gradient(egui_canvas_t *self, egui_dim_t x, egui_dim_t y,
                                                   egui_dim_t w, egui_dim_t h, egui_dim_t stroke,
                                                   const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_RECT_RING,
                                         .x = x,
                                         .y = y,
                                         .w = w,
                                         .h = h,
                                         .stroke = stroke};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_round_rectangle_ring_fill_gradient(
        egui_canvas_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t w, egui_dim_t h,
        egui_dim_t stroke, egui_dim_t r, const egui_gradient_t *g)
{
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_ROUND_RING,
                                         .x = x,
                                         .y = y,
                                         .w = w,
                                         .h = h,
                                         .rtl = r,
                                         .rtr = r,
                                         .rbl = r,
                                         .rbr = r,
                                         .stroke = stroke};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_line_capsule_fill_gradient(egui_canvas_t *self, egui_dim_t x1, egui_dim_t y1,
                                                 egui_dim_t x2, egui_dim_t y2, egui_dim_t stroke,
                                                 const egui_gradient_t *g)
{
    const egui_dim_t radius = (egui_dim_t)((stroke + 1) >> 1);
    const egui_dim_t min_x = (egui_dim_t)(EGUI_MIN(x1, x2) - radius);
    const egui_dim_t min_y = (egui_dim_t)(EGUI_MIN(y1, y2) - radius);
    const egui_dim_t max_x = (egui_dim_t)(EGUI_MAX(x1, x2) + radius);
    const egui_dim_t max_y = (egui_dim_t)(EGUI_MAX(y1, y2) + radius);
    egui_mono1_gradient_shape_t shape = {.type = EGUI_MONO1_GRAD_CAPSULE,
                                         .x = min_x,
                                         .y = min_y,
                                         .w = (egui_dim_t)(max_x - min_x + 1),
                                         .h = (egui_dim_t)(max_y - min_y + 1),
                                         .stroke = stroke,
                                         .x1 = x1,
                                         .y1 = y1,
                                         .x2 = x2,
                                         .y2 = y2};
    egui_mono1_draw_gradient_shape(self, g, &shape);
}

void egui_canvas_draw_arc_ring_fill_gradient(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy, egui_dim_t outer_r,
                                             egui_dim_t inner_r, int32_t start, int32_t end, const egui_gradient_t *g)
{
    egui_mono1_circle(self, cx, cy, outer_r, outer_r - inner_r, 0, (int16_t)start, (int16_t)end,
                      egui_mono1_gradient_color(g), g != NULL ? g->alpha : 255);
}

void egui_canvas_draw_arc_ring_fill_gradient_round_cap(egui_canvas_t *self, egui_dim_t cx, egui_dim_t cy,
                                                       egui_dim_t outer_r, egui_dim_t inner_r, int32_t start,
                                                       int32_t end, const egui_gradient_t *g, uint8_t cap_mode)
{
    EGUI_UNUSED(cap_mode);
    egui_canvas_draw_arc_ring_fill_gradient(self, cx, cy, outer_r, inner_r, start, end, g);
}

void egui_canvas_draw_image_gradient_overlay(egui_canvas_t *self, const egui_image_t *img, egui_dim_t x,
                                             egui_dim_t y, egui_dim_t w, egui_dim_t h, const egui_gradient_t *g,
                                             egui_alpha_t overlay_alpha)
{
    EGUI_UNUSED(g);
    EGUI_UNUSED(overlay_alpha);
    egui_canvas_draw_image_resize(self, img, x, y, w, h);
}

static int16_t egui_mono1_normalize_angle(int32_t angle_deg)
{
    angle_deg %= 360;
    if (angle_deg < 0)
    {
        angle_deg += 360;
    }
    return (int16_t)angle_deg;
}

static int32_t egui_mono1_sin_q15(int32_t angle_deg)
{
    int32_t sign = 1;
    int32_t degrees = ((angle_deg % 360) + 360) % 360;

    if (degrees > 180)
    {
        degrees = 360 - degrees;
        sign = -1;
    }
    if (degrees > 90)
    {
        degrees = 180 - degrees;
    }
    return (egui_trig_float_to_q15(egui_trig_sin_lut[degrees]) * sign);
}

static int32_t egui_mono1_cos_q15(int32_t angle_deg)
{
    return egui_mono1_sin_q15(angle_deg + 90);
}

static void egui_mono1_rotate_offset(int32_t dx, int32_t dy, int16_t angle_deg, int16_t scale_q8,
                                     int32_t *out_dx, int32_t *out_dy)
{
    const int32_t sin_a = egui_mono1_sin_q15(angle_deg);
    const int32_t cos_a = egui_mono1_cos_q15(angle_deg);
    const int32_t fwd_m00 = (cos_a * scale_q8) >> 8;
    const int32_t fwd_m01 = (-sin_a * scale_q8) >> 8;
    const int32_t fwd_m10 = (sin_a * scale_q8) >> 8;
    const int32_t fwd_m11 = (cos_a * scale_q8) >> 8;

    *out_dx = (int32_t)(((int64_t)dx * fwd_m00 + (int64_t)dy * fwd_m01 + (1 << 14)) >> 15);
    *out_dy = (int32_t)(((int64_t)dx * fwd_m10 + (int64_t)dy * fwd_m11 + (1 << 14)) >> 15);
}

static void egui_mono1_anchor_to_center(egui_dim_t anchor_x, egui_dim_t anchor_y, egui_dim_t width,
                                        egui_dim_t height, egui_dim_t pivot_x, egui_dim_t pivot_y,
                                        int16_t angle_deg, int16_t scale_q8, egui_dim_t *center_x,
                                        egui_dim_t *center_y)
{
    int32_t rotated_dx;
    int32_t rotated_dy;

    egui_mono1_rotate_offset((int32_t)pivot_x - (width >> 1),
                             (int32_t)pivot_y - (height >> 1), angle_deg, scale_q8, &rotated_dx,
                             &rotated_dy);
    *center_x = (egui_dim_t)((int32_t)anchor_x + pivot_x - rotated_dx);
    *center_y = (egui_dim_t)((int32_t)anchor_y + pivot_y - rotated_dy);
}

static inline void egui_mono1_sample_image(const egui_image_mono1_info_t *info, int32_t sx,
                                           int32_t sy, egui_color_t paint, uint8_t use_paint,
                                           uint8_t *present, uint8_t *tone)
{
    uint32_t byte_index;
    uint8_t bit_index;
    uint8_t bit;

    *present = 0U;
    *tone = 0U;
    if (info == NULL || sx < 0 || sy < 0 || sx >= info->width || sy >= info->height)
    {
        return;
    }

    byte_index = (uint32_t)sy * info->stride_bytes + ((uint32_t)sx >> 3);
    bit_index = (uint8_t)(7U - ((uint32_t)sx & 7U));
    bit = (uint8_t)((info->data[byte_index] >> bit_index) & 1U);

    if (info->mode == EGUI_IMAGE_MONO1_STENCIL)
    {
        *present = bit;
        *tone = use_paint ? (uint8_t)(paint.full & 1U) : EGUI_MONO_TONE_1;
    }
    else if (info->mode == EGUI_IMAGE_MONO1_MASKED_BINARY)
    {
        *present = info->mask != NULL
                           ? (uint8_t)((info->mask[byte_index] >> bit_index) & 1U)
                           : 0U;
        *tone = use_paint ? (uint8_t)(paint.full & 1U) : bit;
    }
    else
    {
        *present = 1U;
        *tone = use_paint ? (uint8_t)(paint.full & 1U) : bit;
    }
}

static void egui_mono1_draw_image_transform_internal(egui_canvas_t *self, const egui_image_t *img,
                                                     egui_dim_t center_x, egui_dim_t center_y,
                                                     int16_t angle_deg, int16_t scale_q8,
                                                     egui_color_t paint, uint8_t use_paint,
                                                     egui_alpha_t alpha)
{
    const egui_image_mono1_info_t *info;
    egui_alpha_t effective_alpha;
    int16_t angle;
    int16_t scale;
    int32_t sin_a;
    int32_t cos_a;
    int32_t inv_m00;
    int32_t inv_m01;
    int32_t inv_m10;
    int32_t inv_m11;
    int32_t min_x = 0x7FFFFFFF;
    int32_t min_y = 0x7FFFFFFF;
    int32_t max_x = -0x7FFFFFFF;
    int32_t max_y = -0x7FFFFFFF;
    int32_t clip_x0;
    int32_t clip_y0;
    int32_t clip_x1;
    int32_t clip_y1;
    int32_t dy;
    int32_t dx;
    static const int32_t subpixel_offset[2] = {-8192, 8192};

    if (self == NULL || img == NULL || img->res == NULL ||
        img->api != &egui_image_mono1_t_api_table || alpha == 0U)
    {
        return;
    }

    info = (const egui_image_mono1_info_t *)img->res;
    if (info->width == 0U || info->height == 0U)
    {
        return;
    }
    effective_alpha = egui_color_alpha_mix(self->alpha, alpha);
    if (effective_alpha == 0U)
    {
        return;
    }

    angle = egui_mono1_normalize_angle(angle_deg);
    scale = scale_q8 > 0 ? scale_q8 : 256;
    sin_a = egui_mono1_sin_q15(angle);
    cos_a = egui_mono1_cos_q15(angle);
    inv_m00 = (cos_a << 8) / scale;
    inv_m01 = (sin_a << 8) / scale;
    inv_m10 = (-sin_a << 8) / scale;
    inv_m11 = (cos_a << 8) / scale;

    for (uint8_t corner = 0U; corner < 4U; ++corner)
    {
        const int32_t corner_x = (corner & 1U) != 0U ? info->width : 0;
        const int32_t corner_y = (corner & 2U) != 0U ? info->height : 0;
        int32_t rotated_x;
        int32_t rotated_y;

        egui_mono1_rotate_offset(corner_x - ((int32_t)info->width >> 1),
                                 corner_y - ((int32_t)info->height >> 1), angle, scale, &rotated_x,
                                 &rotated_y);
        rotated_x += center_x;
        rotated_y += center_y;
        if (rotated_x < min_x)
        {
            min_x = rotated_x;
        }
        if (rotated_x > max_x)
        {
            max_x = rotated_x;
        }
        if (rotated_y < min_y)
        {
            min_y = rotated_y;
        }
        if (rotated_y > max_y)
        {
            max_y = rotated_y;
        }
    }
    min_x--;
    min_y--;
    max_x++;
    max_y++;

    clip_x0 = EGUI_MAX(self->base_view_work_region.location.x,
                       self->pfb_location_in_base_view.x);
    clip_y0 = EGUI_MAX(self->base_view_work_region.location.y,
                       self->pfb_location_in_base_view.y);
    clip_x1 = EGUI_MIN(self->base_view_work_region.location.x +
                               self->base_view_work_region.size.width,
                       self->pfb_location_in_base_view.x + self->pfb_region.size.width);
    clip_y1 = EGUI_MIN(self->base_view_work_region.location.y +
                               self->base_view_work_region.size.height,
                       self->pfb_location_in_base_view.y + self->pfb_region.size.height);
    if (min_x < clip_x0)
    {
        min_x = clip_x0;
    }
    if (min_y < clip_y0)
    {
        min_y = clip_y0;
    }
    if (max_x > clip_x1)
    {
        max_x = clip_x1;
    }
    if (max_y > clip_y1)
    {
        max_y = clip_y1;
    }
    if (min_x >= max_x || min_y >= max_y)
    {
        return;
    }

    {
        int32_t sample_delta_x[4];
        int32_t sample_delta_y[4];
        uint8_t sample_index = 0U;
        for (uint8_t sample_y = 0U; sample_y < 2U; ++sample_y)
        {
            for (uint8_t sample_x = 0U; sample_x < 2U; ++sample_x)
            {
                const int32_t offset_x = 16384 + subpixel_offset[sample_x];
                const int32_t offset_y = 16384 + subpixel_offset[sample_y];
                sample_delta_x[sample_index] =
                        (int32_t)(((int64_t)offset_x * inv_m00 +
                                   (int64_t)offset_y * inv_m01) >>
                                  15);
                sample_delta_y[sample_index] =
                        (int32_t)(((int64_t)offset_x * inv_m10 +
                                   (int64_t)offset_y * inv_m11) >>
                                  15);
                sample_index++;
            }
        }

    for (dy = min_y; dy < max_y; ++dy)
    {
        const int64_t rel_x = ((int64_t)min_x - center_x) << 15;
        const int64_t rel_y = ((int64_t)dy - center_y) << 15;
        int32_t scan_x =
                (int32_t)(((rel_x * inv_m00 + rel_y * inv_m01) >> 15) +
                          ((int64_t)info->width << 14));
        int32_t scan_y =
                (int32_t)(((rel_x * inv_m10 + rel_y * inv_m11) >> 15) +
                          ((int64_t)info->height << 14));

        for (dx = min_x; dx < max_x; ++dx)
        {
            uint8_t present_count = 0U;
            uint8_t tone1_count = 0U;
            uint32_t coverage;
            uint8_t bayer;
            uint8_t current_sample = 0U;

            for (uint8_t sample_y = 0U; sample_y < 2U; ++sample_y)
            {
                for (uint8_t sample_x = 0U; sample_x < 2U; ++sample_x)
                {
                    uint8_t present;
                    uint8_t tone;

                    egui_mono1_sample_image(info,
                                            (scan_x + sample_delta_x[current_sample]) >> 15,
                                            (scan_y + sample_delta_y[current_sample]) >> 15,
                                            paint, use_paint, &present, &tone);
                    if (present)
                    {
                        present_count++;
                        tone1_count += tone;
                    }
                    current_sample++;
                }
            }
            scan_x += inv_m00;
            scan_y += inv_m10;

            if (present_count == 0U)
            {
                continue;
            }
            coverage = ((uint32_t)present_count * 255U + 2U) >> 2;
            if (effective_alpha != EGUI_ALPHA_100)
            {
                coverage = (coverage * effective_alpha + 127U) / 255U;
            }
            if (coverage == 0U)
            {
                continue;
            }
            bayer = egui_mono1_bayer((egui_dim_t)dx, (egui_dim_t)dy);
            if (coverage <= bayer)
            {
                continue;
            }
            {
                uint8_t tone;
                if (info->mode == EGUI_IMAGE_MONO1_STENCIL || use_paint)
                {
                    tone = (uint8_t)(paint.full & 1U);
                }
                else if (info->mode == EGUI_IMAGE_MONO1_MASKED_BINARY)
                {
                    tone = tone1_count * 2U >= present_count;
                }
                else
                {
                    tone = (uint8_t)(((uint32_t)tone1_count * 255U + (present_count >> 1)) /
                                             present_count >
                                     bayer);
                }
                egui_mono1_write_local(self, (egui_dim_t)(dx - self->pfb_location_in_base_view.x),
                                       (egui_dim_t)(dy - self->pfb_location_in_base_view.y), tone);
            }
        }
    }
    }
}

static void egui_mono1_draw_image_rotate_impl(egui_canvas_t *self, const egui_image_t *img,
                                              egui_dim_t x, egui_dim_t y, egui_dim_t pivot_x,
                                              egui_dim_t pivot_y, int16_t angle_deg,
                                              int16_t scale_q8, egui_color_t paint,
                                              uint8_t use_paint, egui_alpha_t alpha)
{
    egui_dim_t center_x;
    egui_dim_t center_y;
    egui_dim_t image_width;
    egui_dim_t image_height;

    if (img == NULL || img->api == NULL || img->api->get_size == NULL ||
        !img->api->get_size(img, &image_width, &image_height))
    {
        return;
    }
    scale_q8 = scale_q8 > 0 ? scale_q8 : 256;
    egui_mono1_anchor_to_center(x, y, image_width, image_height, pivot_x, pivot_y, angle_deg,
                                scale_q8, &center_x, &center_y);
    egui_mono1_draw_image_transform_internal(self, img, center_x, center_y, angle_deg, scale_q8,
                                             paint, use_paint, alpha);
}

void egui_canvas_draw_image_transform(egui_canvas_t *self, const egui_image_t *img, egui_dim_t x,
                                      egui_dim_t y, int16_t angle_deg, int16_t scale_q8)
{
    egui_color_t paint;
    paint.full = EGUI_MONO_TONE_1;
    egui_mono1_draw_image_transform_internal(self, img, x, y, angle_deg, scale_q8, paint, 0U,
                                             EGUI_ALPHA_100);
}

void egui_canvas_draw_image_rotate(egui_canvas_t *self, const egui_image_t *img, egui_dim_t x,
                                   egui_dim_t y, int16_t angle_deg)
{
    egui_dim_t image_width;
    egui_dim_t image_height;
    egui_color_t paint;

    if (img == NULL || img->api == NULL || img->api->get_size == NULL ||
        !img->api->get_size(img, &image_width, &image_height))
    {
        return;
    }
    paint.full = EGUI_MONO_TONE_1;
    egui_mono1_draw_image_rotate_impl(self, img, x, y, image_width >> 1, image_height >> 1,
                                      angle_deg, 256, paint, 0U, EGUI_ALPHA_100);
}

void egui_canvas_draw_image_rotate_scale(egui_canvas_t *self, const egui_image_t *img,
                                         egui_dim_t x, egui_dim_t y, int16_t angle_deg,
                                         int16_t scale_q8)
{
    egui_dim_t image_width;
    egui_dim_t image_height;
    egui_color_t paint;

    if (img == NULL || img->api == NULL || img->api->get_size == NULL ||
        !img->api->get_size(img, &image_width, &image_height))
    {
        return;
    }
    paint.full = EGUI_MONO_TONE_1;
    egui_mono1_draw_image_rotate_impl(self, img, x, y, image_width >> 1, image_height >> 1,
                                      angle_deg, scale_q8, paint, 0U, EGUI_ALPHA_100);
}

void egui_canvas_draw_image_rotate_pivot(egui_canvas_t *self, const egui_image_t *img,
                                         egui_dim_t x, egui_dim_t y, egui_dim_t pivot_x,
                                         egui_dim_t pivot_y, int16_t angle_deg, int16_t scale_q8)
{
    egui_color_t paint;
    paint.full = EGUI_MONO_TONE_1;
    egui_mono1_draw_image_rotate_impl(self, img, x, y, pivot_x, pivot_y, angle_deg, scale_q8, paint,
                                      0U, EGUI_ALPHA_100);
}

void egui_canvas_draw_image_rotate_color(egui_canvas_t *self, const egui_image_t *img,
                                         egui_dim_t x, egui_dim_t y, int16_t angle_deg,
                                         egui_color_t color, egui_alpha_t alpha)
{
    egui_dim_t image_width;
    egui_dim_t image_height;

    if (img == NULL || img->api == NULL || img->api->get_size == NULL ||
        !img->api->get_size(img, &image_width, &image_height))
    {
        return;
    }
    egui_mono1_draw_image_rotate_impl(self, img, x, y, image_width >> 1, image_height >> 1,
                                      angle_deg, 256, color, 1U, alpha);
}

void egui_canvas_draw_text_transform(egui_canvas_t *self, const egui_font_t *font, const void *string, egui_dim_t x,
                                     egui_dim_t y, int16_t angle_deg, int16_t scale_q8, egui_color_t color,
                                     egui_alpha_t alpha)
{
    EGUI_UNUSED(angle_deg);
    EGUI_UNUSED(scale_q8);
    egui_canvas_draw_text(self, font, string, x, y, color, alpha);
}

void egui_canvas_draw_text_rotate(egui_canvas_t *self, const egui_font_t *font, const void *string, egui_dim_t x,
                                  egui_dim_t y, int16_t angle_deg, egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_text_transform(self, font, string, x, y, angle_deg, 256, color, alpha);
}

void egui_canvas_draw_text_rotate_scale(egui_canvas_t *self, const egui_font_t *font, const void *string,
                                        egui_dim_t x, egui_dim_t y, int16_t angle_deg, int16_t scale_q8,
                                        egui_color_t color, egui_alpha_t alpha)
{
    egui_canvas_draw_text_transform(self, font, string, x, y, angle_deg, scale_q8, color, alpha);
}

void egui_canvas_draw_text_rotate_pivot(egui_canvas_t *self, const egui_font_t *font, const void *string,
                                        egui_dim_t x, egui_dim_t y, egui_dim_t pivot_x, egui_dim_t pivot_y,
                                        int16_t angle_deg, int16_t scale_q8, egui_color_t color, egui_alpha_t alpha)
{
    EGUI_UNUSED(pivot_x);
    EGUI_UNUSED(pivot_y);
    egui_canvas_draw_text_transform(self, font, string, x, y, angle_deg, scale_q8, color, alpha);
}

void egui_canvas_transform_release_frame_cache(egui_canvas_t *self)
{
    EGUI_UNUSED(self);
}

#endif /* MONO1 */
