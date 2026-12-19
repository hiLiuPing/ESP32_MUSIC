#ifndef _EGUI_SPRING_BINDING_H_
#define _EGUI_SPRING_BINDING_H_

#include "config/egui_config.h"

#if EGUI_CONFIG_FUNCTION_SPRING

#include "anim/egui_animation_resize.h"
#include "anim/egui_spring.h"
#include "widget/egui_view.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct egui_spring_position
{
    egui_spring_driver_t x;
    egui_spring_driver_t y;
    egui_view_t *view;
    egui_dim_t applied_x;
    egui_dim_t applied_y;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_position_t;

typedef struct egui_spring_scale
{
    egui_spring_driver_t scale;
    egui_view_t *view;
    egui_region_t base_region;
    egui_region_t applied_region;
    uint8_t anchor;
    egui_float_t min_scale;
    egui_float_t max_scale;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_scale_t;

typedef struct egui_spring_alpha
{
    egui_spring_driver_t alpha;
    egui_view_t *view;
    egui_alpha_t applied_alpha;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_alpha_t;

typedef struct egui_spring_size
{
    egui_spring_driver_t width;
    egui_spring_driver_t height;
    egui_view_t *view;
    egui_region_t base_region;
    egui_region_t applied_region;
    uint8_t anchor;
    egui_dim_t min_width;
    egui_dim_t min_height;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_size_t;

#if EGUI_CONFIG_COLOR_DEPTH > 1
typedef void (*egui_spring_color_apply_cb_t)(void *user_data, egui_color_t color);

typedef struct egui_spring_color
{
    egui_spring_driver_t red;
    egui_spring_driver_t green;
    egui_spring_driver_t blue;
    egui_color_t applied_color;
    egui_spring_color_apply_cb_t apply_cb;
    void *apply_user_data;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
    uint8_t applied_valid;
} egui_spring_color_t;
#endif

#ifndef EGUI_SPRING_COUNTER_TEXT_SIZE
#define EGUI_SPRING_COUNTER_TEXT_SIZE 24
#endif

typedef void (*egui_spring_counter_format_cb_t)(void *user_data, int32_t value, char *buffer,
                                                uint32_t buffer_size);
typedef void (*egui_spring_counter_apply_cb_t)(void *user_data, const char *text);

typedef struct egui_spring_counter
{
    egui_spring_driver_t value;
    egui_spring_counter_format_cb_t format_cb;
    egui_spring_counter_apply_cb_t apply_cb;
    void *user_data;
    char text_buffer[EGUI_SPRING_COUNTER_TEXT_SIZE];
    char applied_text[EGUI_SPRING_COUNTER_TEXT_SIZE];
    int32_t applied_value;
    uint8_t applied_valid;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_counter_t;

void egui_spring_position_init(egui_spring_position_t *binding, egui_view_t *view,
                               const egui_spring_spec_t *spec);
void egui_spring_position_set_target(egui_spring_position_t *binding, egui_dim_t x, egui_dim_t y);
void egui_spring_position_impulse(egui_spring_position_t *binding, egui_float_t vx,
                                  egui_float_t vy);
void egui_spring_position_snap(egui_spring_position_t *binding, egui_dim_t x, egui_dim_t y);
void egui_spring_position_pause(egui_spring_position_t *binding);
void egui_spring_position_resume(egui_spring_position_t *binding);
void egui_spring_position_stop(egui_spring_position_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_position_is_rest(const egui_spring_position_t *binding);
void egui_spring_position_set_complete_cb(egui_spring_position_t *binding,
                                          egui_spring_notify_cb_t callback, void *user_data);

void egui_spring_scale_init(egui_spring_scale_t *binding, egui_view_t *view,
                            const egui_spring_spec_t *spec, uint8_t anchor);
void egui_spring_scale_set_target(egui_spring_scale_t *binding, egui_float_t scale);
void egui_spring_scale_impulse(egui_spring_scale_t *binding, egui_float_t velocity);
void egui_spring_scale_snap(egui_spring_scale_t *binding, egui_float_t scale);
void egui_spring_scale_set_limits(egui_spring_scale_t *binding, egui_float_t min_scale,
                                  egui_float_t max_scale);
void egui_spring_scale_reset_baseline(egui_spring_scale_t *binding, const egui_region_t *region);
void egui_spring_scale_pause(egui_spring_scale_t *binding);
void egui_spring_scale_resume(egui_spring_scale_t *binding);
void egui_spring_scale_stop(egui_spring_scale_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_scale_is_rest(const egui_spring_scale_t *binding);
void egui_spring_scale_set_complete_cb(egui_spring_scale_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data);

void egui_spring_alpha_init(egui_spring_alpha_t *binding, egui_view_t *view,
                            const egui_spring_spec_t *spec);
void egui_spring_alpha_set_target(egui_spring_alpha_t *binding, egui_alpha_t alpha);
void egui_spring_alpha_impulse(egui_spring_alpha_t *binding, egui_float_t velocity);
void egui_spring_alpha_snap(egui_spring_alpha_t *binding, egui_alpha_t alpha);
void egui_spring_alpha_pause(egui_spring_alpha_t *binding);
void egui_spring_alpha_resume(egui_spring_alpha_t *binding);
void egui_spring_alpha_stop(egui_spring_alpha_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_alpha_is_rest(const egui_spring_alpha_t *binding);
void egui_spring_alpha_set_complete_cb(egui_spring_alpha_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data);

void egui_spring_size_init(egui_spring_size_t *binding, egui_view_t *view,
                           const egui_spring_spec_t *spec, uint8_t anchor);
void egui_spring_size_set_minimum(egui_spring_size_t *binding, egui_dim_t min_width,
                                  egui_dim_t min_height);
void egui_spring_size_set_target(egui_spring_size_t *binding, egui_dim_t width,
                                 egui_dim_t height);
void egui_spring_size_impulse(egui_spring_size_t *binding, egui_float_t vw, egui_float_t vh);
void egui_spring_size_snap(egui_spring_size_t *binding, egui_dim_t width, egui_dim_t height);
void egui_spring_size_reset_baseline(egui_spring_size_t *binding, const egui_region_t *region);
void egui_spring_size_pause(egui_spring_size_t *binding);
void egui_spring_size_resume(egui_spring_size_t *binding);
void egui_spring_size_stop(egui_spring_size_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_size_is_rest(const egui_spring_size_t *binding);
void egui_spring_size_set_complete_cb(egui_spring_size_t *binding,
                                      egui_spring_notify_cb_t callback, void *user_data);

#if EGUI_CONFIG_COLOR_DEPTH > 1
void egui_spring_color_init(egui_spring_color_t *binding, egui_view_t *target_view,
                            const egui_spring_spec_t *spec, egui_color_t initial_color,
                            egui_spring_color_apply_cb_t apply_cb, void *user_data);
void egui_spring_color_init_label(egui_spring_color_t *binding, egui_view_t *label,
                                  const egui_spring_spec_t *spec, egui_color_t initial_color);
void egui_spring_color_set_target(egui_spring_color_t *binding, egui_color_t color);
void egui_spring_color_impulse(egui_spring_color_t *binding, egui_float_t vr, egui_float_t vg,
                               egui_float_t vb);
void egui_spring_color_snap(egui_spring_color_t *binding, egui_color_t color);
void egui_spring_color_pause(egui_spring_color_t *binding);
void egui_spring_color_resume(egui_spring_color_t *binding);
void egui_spring_color_stop(egui_spring_color_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_color_is_rest(const egui_spring_color_t *binding);
void egui_spring_color_set_complete_cb(egui_spring_color_t *binding,
                                       egui_spring_notify_cb_t callback, void *user_data);
#endif

void egui_spring_counter_init(egui_spring_counter_t *binding, egui_view_t *target_view,
                              const egui_spring_spec_t *spec, int32_t initial_value,
                              egui_spring_counter_format_cb_t format_cb,
                              egui_spring_counter_apply_cb_t apply_cb, void *user_data);
void egui_spring_counter_set_target(egui_spring_counter_t *binding, int32_t value);
void egui_spring_counter_snap(egui_spring_counter_t *binding, int32_t value);
void egui_spring_counter_pause(egui_spring_counter_t *binding);
void egui_spring_counter_resume(egui_spring_counter_t *binding);
void egui_spring_counter_stop(egui_spring_counter_t *binding, egui_spring_stop_mode_t mode);
int egui_spring_counter_is_rest(const egui_spring_counter_t *binding);

#ifdef __cplusplus
}
#endif

#endif /* EGUI_CONFIG_FUNCTION_SPRING */

#endif /* _EGUI_SPRING_BINDING_H_ */
