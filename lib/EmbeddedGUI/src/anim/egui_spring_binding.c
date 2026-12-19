#include "anim/egui_spring_binding.h"

#if EGUI_CONFIG_FUNCTION_SPRING

#include <math.h>
#include <stdio.h>
#include <string.h>

#if EGUI_CONFIG_COLOR_DEPTH > 1
#include "widget/egui_view_label.h"
#endif

static egui_float_t binding_from_float(float value)
{
    return EGUI_FLOAT_VALUE(value);
}

static float binding_to_float(egui_float_t value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return value;
#else
    return (float)value / 65536.0f;
#endif
}

static egui_float_t binding_from_int(int32_t value)
{
    return (egui_float_t)EGUI_FLOAT_VALUE_INT(value);
}

static int32_t binding_round_int(egui_float_t value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return (int32_t)lroundf(value);
#else
    if (value >= 0)
    {
        return (int32_t)(((uint32_t)value + (1UL << (EGUI_FLOAT_FRAC - 1))) >> EGUI_FLOAT_FRAC);
    }
    return -(int32_t)(((uint32_t)(-value) + (1UL << (EGUI_FLOAT_FRAC - 1))) >> EGUI_FLOAT_FRAC);
#endif
}

static egui_float_t binding_mul(egui_float_t a, egui_float_t b)
{
    return EGUI_FLOAT_MULT(a, b);
}

static egui_float_t binding_clamp(egui_float_t value, egui_float_t low, egui_float_t high)
{
    if (value < low)
    {
        return low;
    }
    if (value > high)
    {
        return high;
    }
    return value;
}

static int region_equal(const egui_region_t *a, const egui_region_t *b)
{
    return a->location.x == b->location.x && a->location.y == b->location.y &&
           a->size.width == b->size.width && a->size.height == b->size.height;
}

static egui_dim_t scaled_dimension(egui_dim_t base, egui_float_t scale, egui_dim_t minimum)
{
    int32_t value = binding_round_int(binding_mul(binding_from_int(base), scale));
    if (value < minimum)
    {
        value = minimum;
    }
    if (value > 32767)
    {
        value = 32767;
    }
    return (egui_dim_t)value;
}

/* ---- Position ---- */

static void position_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_position_t *binding = (egui_spring_position_t *)user_data;
    const egui_dim_t next = (egui_dim_t)binding_round_int(value);
    EGUI_UNUSED(driver);
    if (binding->view == NULL)
    {
        return;
    }
    if (&binding->x == driver)
    {
        binding->applied_x = next;
    }
    else
    {
        binding->applied_y = next;
    }
    if (binding->view->region.location.x != binding->applied_x ||
        binding->view->region.location.y != binding->applied_y)
    {
        egui_view_set_position(binding->view, binding->applied_x, binding->applied_y);
    }
}

static void position_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_position_t *binding = (egui_spring_position_t *)user_data;
    EGUI_UNUSED(driver);
    if (egui_spring_position_is_rest(binding) && binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_position_init(egui_spring_position_t *binding, egui_view_t *view,
                               const egui_spring_spec_t *spec)
{
    const egui_dim_t x = view != NULL ? view->region.location.x : 0;
    const egui_dim_t y = view != NULL ? view->region.location.y : 0;
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    binding->view = view;
    binding->applied_x = x;
    binding->applied_y = y;
    egui_spring_driver_init(&binding->x, spec, binding_from_int(x), binding_from_float(1.0F));
    egui_spring_driver_init(&binding->y, spec, binding_from_int(y), binding_from_float(1.0F));
    if (view != NULL)
    {
        egui_animation_target_view_set(&binding->x.base, view);
        egui_animation_target_view_set(&binding->y.base, view);
    }
    egui_spring_driver_set_apply_cb(&binding->x, position_apply, binding);
    egui_spring_driver_set_apply_cb(&binding->y, position_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->x, position_complete, binding);
    egui_spring_driver_set_complete_cb(&binding->y, position_complete, binding);
}

void egui_spring_position_set_target(egui_spring_position_t *binding, egui_dim_t x, egui_dim_t y)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_retarget(&binding->x, binding_from_int(x));
    egui_spring_driver_retarget(&binding->y, binding_from_int(y));
}

void egui_spring_position_impulse(egui_spring_position_t *binding, egui_float_t vx,
                                  egui_float_t vy)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_impulse(&binding->x, vx);
    egui_spring_driver_impulse(&binding->y, vy);
}

void egui_spring_position_snap(egui_spring_position_t *binding, egui_dim_t x, egui_dim_t y)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_snap(&binding->x, binding_from_int(x));
    egui_spring_driver_snap(&binding->y, binding_from_int(y));
}

void egui_spring_position_pause(egui_spring_position_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->x);
        egui_spring_driver_pause(&binding->y);
    }
}

void egui_spring_position_resume(egui_spring_position_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->x);
        egui_spring_driver_resume(&binding->y);
    }
}

void egui_spring_position_stop(egui_spring_position_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->x, mode);
        egui_spring_driver_stop(&binding->y, mode);
    }
}

int egui_spring_position_is_rest(const egui_spring_position_t *binding)
{
    return binding != NULL ? (egui_spring_driver_is_rest(&binding->x) &&
                              egui_spring_driver_is_rest(&binding->y))
                           : 1;
}

void egui_spring_position_set_complete_cb(egui_spring_position_t *binding,
                                          egui_spring_notify_cb_t callback, void *user_data)
{
    if (binding != NULL)
    {
        binding->complete_cb = callback;
        binding->complete_user_data = user_data;
    }
}

/* ---- Scale ---- */

static void scale_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_scale_t *binding = (egui_spring_scale_t *)user_data;
    egui_region_t next;
    egui_float_t scale;
    EGUI_UNUSED(driver);

    if (binding == NULL || binding->view == NULL)
    {
        return;
    }
    scale = binding_clamp(value, binding->min_scale, binding->max_scale);
    next = binding->base_region;
    next.size.width = scaled_dimension(binding->base_region.size.width, scale, 1);
    next.size.height = scaled_dimension(binding->base_region.size.height, scale, 1);
    if (binding->anchor == EGUI_ANIMATION_RESIZE_MODE_CENTER)
    {
        next.location.x -= (next.size.width - binding->base_region.size.width) / 2;
        next.location.y -= (next.size.height - binding->base_region.size.height) / 2;
    }
    else if (binding->anchor == EGUI_ANIMATION_RESIZE_MODE_RIGHT)
    {
        next.location.x -= next.size.width - binding->base_region.size.width;
        next.location.y -= next.size.height - binding->base_region.size.height;
    }
    if (!region_equal(&next, &binding->applied_region))
    {
        binding->applied_region = next;
        egui_view_layout(binding->view, &next);
    }
}

static void scale_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_scale_t *binding = (egui_spring_scale_t *)user_data;
    EGUI_UNUSED(driver);
    if (egui_spring_scale_is_rest(binding) && binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_scale_init(egui_spring_scale_t *binding, egui_view_t *view,
                            const egui_spring_spec_t *spec, uint8_t anchor)
{
    egui_dim_t max_dimension = 1;
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    binding->view = view;
    binding->anchor = anchor;
    binding->min_scale = binding_from_float(0.05F);
    binding->max_scale = binding_from_float(8.0F);
    if (view != NULL)
    {
        egui_region_copy(&binding->base_region, &view->region);
        binding->applied_region = binding->base_region;
        max_dimension = view->region.size.width > view->region.size.height
                                ? view->region.size.width
                                : view->region.size.height;
        if (max_dimension < 1)
        {
            max_dimension = 1;
        }
    }
    egui_spring_driver_init(&binding->scale, spec, binding_from_float(1.0F),
                            binding_from_int(max_dimension));
    if (view != NULL)
    {
        egui_animation_target_view_set(&binding->scale.base, view);
    }
    egui_spring_driver_set_apply_cb(&binding->scale, scale_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->scale, scale_complete, binding);
}

void egui_spring_scale_set_target(egui_spring_scale_t *binding, egui_float_t scale)
{
    if (binding != NULL)
    {
        egui_spring_driver_retarget(&binding->scale, scale);
    }
}

void egui_spring_scale_impulse(egui_spring_scale_t *binding, egui_float_t velocity)
{
    if (binding != NULL)
    {
        egui_spring_driver_impulse(&binding->scale, velocity);
    }
}

void egui_spring_scale_snap(egui_spring_scale_t *binding, egui_float_t scale)
{
    if (binding != NULL)
    {
        egui_spring_driver_snap(&binding->scale, scale);
    }
}

void egui_spring_scale_set_limits(egui_spring_scale_t *binding, egui_float_t min_scale,
                                  egui_float_t max_scale)
{
    if (binding == NULL)
    {
        return;
    }
    if (max_scale < binding_from_float(0.05F))
    {
        max_scale = binding_from_float(0.05F);
    }
    if (min_scale < binding_from_float(0.01F))
    {
        min_scale = binding_from_float(0.01F);
    }
    if (min_scale > max_scale)
    {
        min_scale = max_scale;
    }
    binding->min_scale = min_scale;
    binding->max_scale = max_scale;
    scale_apply(&binding->scale, egui_spring_driver_get_value(&binding->scale), binding);
}

void egui_spring_scale_reset_baseline(egui_spring_scale_t *binding, const egui_region_t *region)
{
    if (binding == NULL || region == NULL)
    {
        return;
    }
    binding->base_region = *region;
    binding->applied_region = *region;
    egui_spring_driver_stop(&binding->scale, EGUI_SPRING_STOP_FREEZE);
    egui_spring_channel_snap(&binding->scale.channel, binding_from_float(1.0F));
    egui_spring_driver_snap(&binding->scale, binding_from_float(1.0F));
}

void egui_spring_scale_pause(egui_spring_scale_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->scale);
    }
}

void egui_spring_scale_resume(egui_spring_scale_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->scale);
    }
}

void egui_spring_scale_stop(egui_spring_scale_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->scale, mode);
    }
}

int egui_spring_scale_is_rest(const egui_spring_scale_t *binding)
{
    return binding != NULL ? egui_spring_driver_is_rest(&binding->scale) : 1;
}

void egui_spring_scale_set_complete_cb(egui_spring_scale_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data)
{
    if (binding != NULL)
    {
        binding->complete_cb = callback;
        binding->complete_user_data = user_data;
    }
}

/* ---- Alpha ---- */

static void alpha_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_alpha_t *binding = (egui_spring_alpha_t *)user_data;
    int32_t next = binding_round_int(value);
    EGUI_UNUSED(driver);
    if (next < 0)
    {
        next = 0;
    }
    if (next > 255)
    {
        next = 255;
    }
    binding->applied_alpha = (egui_alpha_t)next;
    if (binding->view != NULL && egui_view_get_alpha(binding->view) != binding->applied_alpha)
    {
        egui_view_set_alpha(binding->view, binding->applied_alpha);
    }
}

static void alpha_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_alpha_t *binding = (egui_spring_alpha_t *)user_data;
    EGUI_UNUSED(driver);
    if (binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_alpha_init(egui_spring_alpha_t *binding, egui_view_t *view,
                            const egui_spring_spec_t *spec)
{
    const egui_alpha_t initial = view != NULL ? egui_view_get_alpha(view) : EGUI_ALPHA_100;
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    binding->view = view;
    binding->applied_alpha = initial;
    egui_spring_driver_init(&binding->alpha, spec, binding_from_int(initial),
                            binding_from_float(1.0F));
    if (view != NULL)
    {
        egui_animation_target_view_set(&binding->alpha.base, view);
    }
    egui_spring_driver_set_apply_cb(&binding->alpha, alpha_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->alpha, alpha_complete, binding);
}

void egui_spring_alpha_set_target(egui_spring_alpha_t *binding, egui_alpha_t alpha)
{
    if (binding != NULL)
    {
        egui_spring_driver_retarget(&binding->alpha, binding_from_int(alpha));
    }
}

void egui_spring_alpha_impulse(egui_spring_alpha_t *binding, egui_float_t velocity)
{
    if (binding != NULL)
    {
        egui_spring_driver_impulse(&binding->alpha, velocity);
    }
}

void egui_spring_alpha_snap(egui_spring_alpha_t *binding, egui_alpha_t alpha)
{
    if (binding != NULL)
    {
        egui_spring_driver_snap(&binding->alpha, binding_from_int(alpha));
    }
}

void egui_spring_alpha_pause(egui_spring_alpha_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->alpha);
    }
}

void egui_spring_alpha_resume(egui_spring_alpha_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->alpha);
    }
}

void egui_spring_alpha_stop(egui_spring_alpha_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->alpha, mode);
    }
}

int egui_spring_alpha_is_rest(const egui_spring_alpha_t *binding)
{
    return binding != NULL ? egui_spring_driver_is_rest(&binding->alpha) : 1;
}

void egui_spring_alpha_set_complete_cb(egui_spring_alpha_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data)
{
    if (binding != NULL)
    {
        binding->complete_cb = callback;
        binding->complete_user_data = user_data;
    }
}

/* ---- Size ---- */

static void size_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_size_t *binding = (egui_spring_size_t *)user_data;
    egui_region_t next;
    EGUI_UNUSED(driver);
    EGUI_UNUSED(value);

    if (binding == NULL || binding->view == NULL)
    {
        return;
    }
    next = binding->base_region;
    {
        egui_dim_t width = (egui_dim_t)binding_round_int(
                egui_spring_driver_get_value(&binding->width));
        egui_dim_t height = (egui_dim_t)binding_round_int(
                egui_spring_driver_get_value(&binding->height));
        if (width < binding->min_width)
        {
            width = binding->min_width;
        }
        if (height < binding->min_height)
        {
            height = binding->min_height;
        }
        next.size.width = width;
        next.size.height = height;
    }
    if (binding->anchor == EGUI_ANIMATION_RESIZE_MODE_CENTER)
    {
        next.location.x -= (next.size.width - binding->base_region.size.width) / 2;
        next.location.y -= (next.size.height - binding->base_region.size.height) / 2;
    }
    else if (binding->anchor == EGUI_ANIMATION_RESIZE_MODE_RIGHT)
    {
        next.location.x -= next.size.width - binding->base_region.size.width;
        next.location.y -= next.size.height - binding->base_region.size.height;
    }
    if (!region_equal(&next, &binding->applied_region))
    {
        binding->applied_region = next;
        egui_view_layout(binding->view, &next);
    }
}

static void size_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_size_t *binding = (egui_spring_size_t *)user_data;
    EGUI_UNUSED(driver);
    if (egui_spring_size_is_rest(binding) && binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_size_init(egui_spring_size_t *binding, egui_view_t *view,
                           const egui_spring_spec_t *spec, uint8_t anchor)
{
    const egui_dim_t width = view != NULL ? view->region.size.width : 0;
    const egui_dim_t height = view != NULL ? view->region.size.height : 0;
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    binding->view = view;
    binding->anchor = anchor;
    binding->min_width = 1;
    binding->min_height = 1;
    if (view != NULL)
    {
        egui_region_copy(&binding->base_region, &view->region);
        binding->applied_region = binding->base_region;
    }
    egui_spring_driver_init(&binding->width, spec, binding_from_int(width), binding_from_float(1.0F));
    egui_spring_driver_init(&binding->height, spec, binding_from_int(height), binding_from_float(1.0F));
    if (view != NULL)
    {
        egui_animation_target_view_set(&binding->width.base, view);
        egui_animation_target_view_set(&binding->height.base, view);
    }
    egui_spring_driver_set_apply_cb(&binding->width, size_apply, binding);
    egui_spring_driver_set_apply_cb(&binding->height, size_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->width, size_complete, binding);
    egui_spring_driver_set_complete_cb(&binding->height, size_complete, binding);
}

void egui_spring_size_set_minimum(egui_spring_size_t *binding, egui_dim_t min_width,
                                  egui_dim_t min_height)
{
    if (binding == NULL)
    {
        return;
    }
    binding->min_width = min_width > 0 ? min_width : 1;
    binding->min_height = min_height > 0 ? min_height : 1;
    size_apply(&binding->width, egui_spring_driver_get_value(&binding->width), binding);
}

void egui_spring_size_set_target(egui_spring_size_t *binding, egui_dim_t width,
                                 egui_dim_t height)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_retarget(&binding->width, binding_from_int(width));
    egui_spring_driver_retarget(&binding->height, binding_from_int(height));
}

void egui_spring_size_impulse(egui_spring_size_t *binding, egui_float_t vw, egui_float_t vh)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_impulse(&binding->width, vw);
    egui_spring_driver_impulse(&binding->height, vh);
}

void egui_spring_size_snap(egui_spring_size_t *binding, egui_dim_t width, egui_dim_t height)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_snap(&binding->width, binding_from_int(width));
    egui_spring_driver_snap(&binding->height, binding_from_int(height));
}

void egui_spring_size_reset_baseline(egui_spring_size_t *binding, const egui_region_t *region)
{
    if (binding == NULL || region == NULL)
    {
        return;
    }
    egui_spring_driver_stop(&binding->width, EGUI_SPRING_STOP_FREEZE);
    egui_spring_driver_stop(&binding->height, EGUI_SPRING_STOP_FREEZE);
    binding->base_region = *region;
    binding->applied_region = *region;
    egui_spring_channel_snap(&binding->width.channel, binding_from_int(region->size.width));
    egui_spring_channel_snap(&binding->height.channel, binding_from_int(region->size.height));
    egui_spring_driver_snap(&binding->width, binding_from_int(region->size.width));
    egui_spring_driver_snap(&binding->height, binding_from_int(region->size.height));
}

void egui_spring_size_pause(egui_spring_size_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->width);
        egui_spring_driver_pause(&binding->height);
    }
}

void egui_spring_size_resume(egui_spring_size_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->width);
        egui_spring_driver_resume(&binding->height);
    }
}

void egui_spring_size_stop(egui_spring_size_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->width, mode);
        egui_spring_driver_stop(&binding->height, mode);
    }
}

int egui_spring_size_is_rest(const egui_spring_size_t *binding)
{
    return binding != NULL ? (egui_spring_driver_is_rest(&binding->width) &&
                              egui_spring_driver_is_rest(&binding->height))
                           : 1;
}

void egui_spring_size_set_complete_cb(egui_spring_size_t *binding,
                                      egui_spring_notify_cb_t callback, void *user_data)
{
    if (binding != NULL)
    {
        binding->complete_cb = callback;
        binding->complete_user_data = user_data;
    }
}

/* ---- Color ---- */

#if EGUI_CONFIG_COLOR_DEPTH > 1

typedef struct binding_rgb
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} binding_rgb_t;

static binding_rgb_t binding_color_to_rgb(egui_color_t color)
{
    binding_rgb_t rgb;
#if EGUI_CONFIG_COLOR_DEPTH == 8
    rgb.red = color.color.red;
    rgb.green = color.color.green;
    rgb.blue = color.color.blue;
#elif EGUI_CONFIG_COLOR_DEPTH == 16
    rgb.red = (uint8_t)((color.color.red << 3) | (color.color.red >> 2));
    rgb.green = (uint8_t)((color.color.green << 2) | (color.color.green >> 4));
    rgb.blue = (uint8_t)((color.color.blue << 3) | (color.color.blue >> 2));
#else
    rgb.red = (uint8_t)color.color.red;
    rgb.green = (uint8_t)color.color.green;
    rgb.blue = (uint8_t)color.color.blue;
#endif
    return rgb;
}

static egui_color_t binding_rgb_to_color(binding_rgb_t rgb)
{
    egui_color_t color;
    color.full = 0;
#if EGUI_CONFIG_COLOR_DEPTH == 8
    color.color.red = rgb.red;
    color.color.green = rgb.green;
    color.color.blue = rgb.blue;
#elif EGUI_CONFIG_COLOR_DEPTH == 16
    color.color.red = (uint16_t)(rgb.red >> 3);
    color.color.green = (uint16_t)(rgb.green >> 2);
    color.color.blue = (uint16_t)(rgb.blue >> 3);
#else
    color.color.red = rgb.red;
    color.color.green = rgb.green;
    color.color.blue = rgb.blue;
#endif
    return color;
}

static void color_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_color_t *binding = (egui_spring_color_t *)user_data;
    binding_rgb_t rgb;
    egui_color_t next;
    EGUI_UNUSED(driver);
    EGUI_UNUSED(value);

    rgb.red = (uint8_t)binding_round_int(egui_spring_driver_get_value(&binding->red));
    rgb.green = (uint8_t)binding_round_int(egui_spring_driver_get_value(&binding->green));
    rgb.blue = (uint8_t)binding_round_int(egui_spring_driver_get_value(&binding->blue));
    next = binding_rgb_to_color(rgb);
    if (!binding->applied_valid || next.full != binding->applied_color.full)
    {
        binding->applied_color = next;
        binding->applied_valid = 1U;
        if (binding->apply_cb != NULL)
        {
            binding->apply_cb(binding->apply_user_data, next);
        }
    }
}

static void color_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_color_t *binding = (egui_spring_color_t *)user_data;
    EGUI_UNUSED(driver);
    if (egui_spring_color_is_rest(binding) && binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_color_init(egui_spring_color_t *binding, egui_view_t *target_view,
                            const egui_spring_spec_t *spec, egui_color_t initial_color,
                            egui_spring_color_apply_cb_t apply_cb, void *user_data)
{
    binding_rgb_t rgb;
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    rgb = binding_color_to_rgb(initial_color);
    binding->applied_color = initial_color;
    binding->apply_cb = apply_cb;
    binding->apply_user_data = user_data;
    egui_spring_driver_init(&binding->red, spec, binding_from_int(rgb.red), binding_from_float(1.0F));
    egui_spring_driver_init(&binding->green, spec, binding_from_int(rgb.green), binding_from_float(1.0F));
    egui_spring_driver_init(&binding->blue, spec, binding_from_int(rgb.blue), binding_from_float(1.0F));
    if (target_view != NULL)
    {
        egui_animation_target_view_set(&binding->red.base, target_view);
        egui_animation_target_view_set(&binding->green.base, target_view);
        egui_animation_target_view_set(&binding->blue.base, target_view);
    }
    egui_spring_driver_set_apply_cb(&binding->red, color_apply, binding);
    egui_spring_driver_set_apply_cb(&binding->green, color_apply, binding);
    egui_spring_driver_set_apply_cb(&binding->blue, color_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->red, color_complete, binding);
    egui_spring_driver_set_complete_cb(&binding->green, color_complete, binding);
    egui_spring_driver_set_complete_cb(&binding->blue, color_complete, binding);
}

static void label_color_apply(void *user_data, egui_color_t color)
{
    egui_view_t *label = (egui_view_t *)user_data;
    egui_view_label_set_font_color(label, color, EGUI_ALPHA_100);
}

void egui_spring_color_init_label(egui_spring_color_t *binding, egui_view_t *label,
                                  const egui_spring_spec_t *spec, egui_color_t initial_color)
{
    if (label != NULL)
    {
        egui_view_label_set_font_color(label, initial_color, EGUI_ALPHA_100);
    }
    egui_spring_color_init(binding, label, spec, initial_color, label_color_apply, label);
}

void egui_spring_color_set_target(egui_spring_color_t *binding, egui_color_t color)
{
    binding_rgb_t rgb;
    if (binding == NULL)
    {
        return;
    }
    rgb = binding_color_to_rgb(color);
    egui_spring_driver_retarget(&binding->red, binding_from_int(rgb.red));
    egui_spring_driver_retarget(&binding->green, binding_from_int(rgb.green));
    egui_spring_driver_retarget(&binding->blue, binding_from_int(rgb.blue));
}

void egui_spring_color_impulse(egui_spring_color_t *binding, egui_float_t vr, egui_float_t vg,
                               egui_float_t vb)
{
    if (binding == NULL)
    {
        return;
    }
    egui_spring_driver_impulse(&binding->red, vr);
    egui_spring_driver_impulse(&binding->green, vg);
    egui_spring_driver_impulse(&binding->blue, vb);
}

void egui_spring_color_snap(egui_spring_color_t *binding, egui_color_t color)
{
    binding_rgb_t rgb;
    if (binding == NULL)
    {
        return;
    }
    rgb = binding_color_to_rgb(color);
    egui_spring_driver_snap(&binding->red, binding_from_int(rgb.red));
    egui_spring_driver_snap(&binding->green, binding_from_int(rgb.green));
    egui_spring_driver_snap(&binding->blue, binding_from_int(rgb.blue));
    color_apply(&binding->red, binding_from_int(rgb.red), binding);
}

void egui_spring_color_pause(egui_spring_color_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->red);
        egui_spring_driver_pause(&binding->green);
        egui_spring_driver_pause(&binding->blue);
    }
}

void egui_spring_color_resume(egui_spring_color_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->red);
        egui_spring_driver_resume(&binding->green);
        egui_spring_driver_resume(&binding->blue);
    }
}

void egui_spring_color_stop(egui_spring_color_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->red, mode);
        egui_spring_driver_stop(&binding->green, mode);
        egui_spring_driver_stop(&binding->blue, mode);
    }
}

int egui_spring_color_is_rest(const egui_spring_color_t *binding)
{
    return binding != NULL ? (egui_spring_driver_is_rest(&binding->red) &&
                              egui_spring_driver_is_rest(&binding->green) &&
                              egui_spring_driver_is_rest(&binding->blue))
                           : 1;
}

void egui_spring_color_set_complete_cb(egui_spring_color_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data)
{
    if (binding != NULL)
    {
        binding->complete_cb = callback;
        binding->complete_user_data = user_data;
    }
}

#endif /* EGUI_CONFIG_COLOR_DEPTH > 1 */

/* ---- Counter ---- */

static void counter_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_spring_counter_t *binding = (egui_spring_counter_t *)user_data;
    const int32_t rounded = binding_round_int(value);
    EGUI_UNUSED(driver);

    if (binding->applied_valid && rounded == binding->applied_value)
    {
        return;
    }
    binding->text_buffer[0] = '\0';
    if (binding->format_cb != NULL)
    {
        binding->format_cb(binding->user_data, rounded, binding->text_buffer,
                           EGUI_SPRING_COUNTER_TEXT_SIZE);
        binding->text_buffer[EGUI_SPRING_COUNTER_TEXT_SIZE - 1U] = '\0';
    }
    else
    {
        (void)snprintf(binding->text_buffer, sizeof(binding->text_buffer), "%ld",
                       (long)rounded);
    }
    binding->applied_value = rounded;
    if (!binding->applied_valid || strcmp(binding->applied_text, binding->text_buffer) != 0)
    {
        strcpy(binding->applied_text, binding->text_buffer);
        binding->applied_valid = 1U;
        if (binding->apply_cb != NULL)
        {
            binding->apply_cb(binding->user_data, binding->applied_text);
        }
    }
}

static void counter_complete(egui_spring_driver_t *driver, void *user_data)
{
    egui_spring_counter_t *binding = (egui_spring_counter_t *)user_data;
    EGUI_UNUSED(driver);
    if (binding->complete_cb != NULL)
    {
        binding->complete_cb(binding, binding->complete_user_data);
    }
}

void egui_spring_counter_init(egui_spring_counter_t *binding, egui_view_t *target_view,
                              const egui_spring_spec_t *spec, int32_t initial_value,
                              egui_spring_counter_format_cb_t format_cb,
                              egui_spring_counter_apply_cb_t apply_cb, void *user_data)
{
    if (binding == NULL)
    {
        return;
    }
    memset(binding, 0, sizeof(*binding));
    binding->format_cb = format_cb;
    binding->apply_cb = apply_cb;
    binding->user_data = user_data;
    egui_spring_driver_init(&binding->value, spec, binding_from_int(initial_value),
                            binding_from_float(1.0F));
    if (target_view != NULL)
    {
        egui_animation_target_view_set(&binding->value.base, target_view);
    }
    egui_spring_driver_set_apply_cb(&binding->value, counter_apply, binding);
    egui_spring_driver_set_complete_cb(&binding->value, counter_complete, binding);
    counter_apply(&binding->value, binding_from_int(initial_value), binding);
}

void egui_spring_counter_set_target(egui_spring_counter_t *binding, int32_t value)
{
    if (binding != NULL)
    {
        egui_spring_driver_retarget(&binding->value, binding_from_int(value));
    }
}

void egui_spring_counter_snap(egui_spring_counter_t *binding, int32_t value)
{
    if (binding != NULL)
    {
        egui_spring_driver_snap(&binding->value, binding_from_int(value));
        counter_apply(&binding->value, binding_from_int(value), binding);
    }
}

void egui_spring_counter_pause(egui_spring_counter_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_pause(&binding->value);
    }
}

void egui_spring_counter_resume(egui_spring_counter_t *binding)
{
    if (binding != NULL)
    {
        egui_spring_driver_resume(&binding->value);
    }
}

void egui_spring_counter_stop(egui_spring_counter_t *binding, egui_spring_stop_mode_t mode)
{
    if (binding != NULL)
    {
        egui_spring_driver_stop(&binding->value, mode);
        if (mode == EGUI_SPRING_STOP_SNAP)
        {
            counter_apply(&binding->value, egui_spring_driver_get_value(&binding->value), binding);
        }
    }
}

int egui_spring_counter_is_rest(const egui_spring_counter_t *binding)
{
    return binding != NULL ? egui_spring_driver_is_rest(&binding->value) : 1;
}

#endif /* EGUI_CONFIG_FUNCTION_SPRING */
