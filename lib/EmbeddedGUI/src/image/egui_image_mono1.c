#include <stddef.h>

#include "image/egui_image_mono1.h"

#if EGUI_CONFIG_COLOR_DEPTH == 1

static egui_color_t egui_mono1_role_color(egui_mono_tone_t tone)
{
    egui_color_t color;
    color.full = (uint8_t)(tone & 1U);
    return color;
}

static const egui_image_mono1_info_t *egui_mono1_info(const egui_image_t *self)
{
    return self != NULL ? (const egui_image_mono1_info_t *)self->res : NULL;
}

static int egui_mono1_get_size(const egui_image_t *self, egui_dim_t *width, egui_dim_t *height)
{
    const egui_image_mono1_info_t *info = egui_mono1_info(self);
    if (info == NULL || width == NULL || height == NULL)
    {
        return 0;
    }
    *width = (egui_dim_t)info->width;
    *height = (egui_dim_t)info->height;
    return 1;
}

static int egui_mono1_get_point_internal(const egui_image_mono1_info_t *info, egui_dim_t x, egui_dim_t y, egui_color_t *color, egui_alpha_t *alpha)
{
    uint32_t byte_index;
    uint32_t bit_index;
    uint8_t bit;

    if (info == NULL || x < 0 || y < 0 || x >= info->width || y >= info->height)
    {
        return 0;
    }

    byte_index = (uint32_t)y * info->stride_bytes + ((uint32_t)x >> 3);
    bit_index = 7U - ((uint32_t)x & 7U);
    bit = (uint8_t)((info->data[byte_index] >> bit_index) & 1U);

    if (info->mode == EGUI_IMAGE_MONO1_STENCIL)
    {
        if (color != NULL)
        {
            color->full = 1U;
        }
        if (alpha != NULL)
        {
            *alpha = bit ? EGUI_ALPHA_100 : EGUI_ALPHA_TRANSP;
        }
        return 1;
    }

    if (info->mode == EGUI_IMAGE_MONO1_MASKED_BINARY)
    {
        uint8_t visible = info->mask != NULL ? (uint8_t)((info->mask[byte_index] >> bit_index) & 1U) : 0U;
        if (color != NULL)
        {
            color->full = bit;
        }
        if (alpha != NULL)
        {
            *alpha = visible ? EGUI_ALPHA_100 : EGUI_ALPHA_TRANSP;
        }
        return 1;
    }

    if (color != NULL)
    {
        color->full = bit;
    }
    if (alpha != NULL)
    {
        *alpha = EGUI_ALPHA_100;
    }
    return 1;
}

static int egui_mono1_get_point(const egui_image_t *self, egui_dim_t x, egui_dim_t y, egui_color_t *color, egui_alpha_t *alpha)
{
    return egui_mono1_get_point_internal(egui_mono1_info(self), x, y, color, alpha);
}

static int egui_mono1_get_point_resize(const egui_image_t *self, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height,
                                       egui_color_t *color, egui_alpha_t *alpha)
{
    const egui_image_mono1_info_t *info = egui_mono1_info(self);
    egui_dim_t sx;
    egui_dim_t sy;

    if (info == NULL || width <= 0 || height <= 0)
    {
        return 0;
    }
    sx = (egui_dim_t)(((int32_t)x * info->width) / width);
    sy = (egui_dim_t)(((int32_t)y * info->height) / height);
    return egui_mono1_get_point_internal(info, sx, sy, color, alpha);
}

static void egui_mono1_draw(const egui_image_t *self, egui_canvas_t *canvas, egui_dim_t x, egui_dim_t y, egui_dim_t width, egui_dim_t height,
                            egui_mono_tone_t paint, uint8_t use_paint, egui_alpha_t alpha)
{
    const egui_image_mono1_info_t *info = egui_mono1_info(self);
    egui_dim_t dy;
    egui_dim_t dx;

    if (info == NULL || canvas == NULL || width <= 0 || height <= 0 || alpha == 0)
    {
        return;
    }

    for (dy = 0; dy < height; dy++)
    {
        int32_t sy = (info->height == (uint32_t)height) ? dy : ((int32_t)dy * info->height) / height;
        for (dx = 0; dx < width; dx++)
        {
            egui_color_t color;
            egui_alpha_t pixel_alpha;
            int32_t sx = (info->width == (uint32_t)width) ? dx : ((int32_t)dx * info->width) / width;
            uint32_t byte_index = (uint32_t)sy * info->stride_bytes + ((uint32_t)sx >> 3);
            uint32_t bit_index = 7U - ((uint32_t)sx & 7U);
            uint8_t bit = (uint8_t)((info->data[byte_index] >> bit_index) & 1U);

            if (info->mode == EGUI_IMAGE_MONO1_STENCIL)
            {
                if (!bit)
                {
                    continue;
                }
                color = egui_mono1_role_color(use_paint ? paint : EGUI_MONO_TONE_1);
                pixel_alpha = alpha;
            }
            else if (info->mode == EGUI_IMAGE_MONO1_MASKED_BINARY)
            {
                uint8_t visible = info->mask != NULL ? (uint8_t)((info->mask[byte_index] >> bit_index) & 1U) : 0U;
                if (!visible)
                {
                    continue;
                }
                color = egui_mono1_role_color(use_paint ? paint : (egui_mono_tone_t)bit);
                pixel_alpha = alpha;
            }
            else
            {
                color = egui_mono1_role_color(use_paint ? paint : (egui_mono_tone_t)bit);
                pixel_alpha = alpha;
            }

            egui_canvas_draw_point(canvas, x + dx, y + dy, color, pixel_alpha);
        }
    }
}

static void egui_mono1_draw_image(const egui_image_t *self, egui_canvas_t *canvas, egui_dim_t x, egui_dim_t y)
{
    const egui_image_mono1_info_t *info = egui_mono1_info(self);
    if (info != NULL)
    {
        egui_mono1_draw(self, canvas, x, y, info->width, info->height, EGUI_MONO_TONE_1, 0, EGUI_ALPHA_100);
    }
}

static void egui_mono1_draw_image_resize(const egui_image_t *self, egui_canvas_t *canvas, egui_dim_t x, egui_dim_t y, egui_dim_t width,
                                         egui_dim_t height)
{
    egui_mono1_draw(self, canvas, x, y, width, height, EGUI_MONO_TONE_1, 0, EGUI_ALPHA_100);
}

static void egui_mono1_draw_image_color(const egui_image_t *self, egui_canvas_t *canvas, egui_dim_t x, egui_dim_t y, egui_color_t color,
                                        egui_alpha_t alpha)
{
    const egui_image_mono1_info_t *info = egui_mono1_info(self);
    if (info != NULL)
    {
        egui_mono1_draw(self, canvas, x, y, info->width, info->height, (egui_mono_tone_t)(color.full & 1U), 1, alpha);
    }
}

static void egui_mono1_draw_image_resize_color(const egui_image_t *self, egui_canvas_t *canvas, egui_dim_t x, egui_dim_t y,
                                               egui_dim_t width, egui_dim_t height, egui_color_t color, egui_alpha_t alpha)
{
    egui_mono1_draw(self, canvas, x, y, width, height, (egui_mono_tone_t)(color.full & 1U), 1, alpha);
}

const egui_image_api_t egui_image_mono1_t_api_table = {
        .get_size = egui_mono1_get_size,
        .get_point = egui_mono1_get_point,
        .get_point_resize = egui_mono1_get_point_resize,
        .draw_image = egui_mono1_draw_image,
        .draw_image_resize = egui_mono1_draw_image_resize,
        .draw_image_color = egui_mono1_draw_image_color,
        .draw_image_resize_color = egui_mono1_draw_image_resize_color,
};

#endif /* MONO1 */
