#include <stdio.h>
#include <assert.h>

#include "egui_view_slider.h"
#if EGUI_CONFIG_FUNCTION_EVENT_LITE
#include "core/egui_event.h"
#endif
#include "core/egui_core.h"
#include "egui_view_group.h"
#include "egui_view_circle_dirty.h"
#include "egui_view_linear_value_helper.h"
#include "style/egui_theme.h"

#if EGUI_CONFIG_FUNCTION_WIDGET_ENHANCED_DRAW
#include "canvas/egui_canvas_gradient.h"
#endif

/**
 * @file egui_view_slider.c
 * @brief Interactive horizontal slider built on shared linear-value geometry.
 *
 * Learning path:
 * - logical values are
 * clamped before drawing or callback dispatch,
 * - touch handling converts screen x coordinates back into slider values,
 * - value changes invalidate only
 * the affected track span and thumb circles.
 */

/**
 * @brief Resolve the effective maximum value, falling back to `100`.
 */
static uint8_t egui_view_slider_resolve_max(const egui_view_slider_t *local)
{
    if (local == NULL || local->max_value == 0u)
    {
        return 100u;
    }

    return local->max_value;
}

/**
 * @brief Clamp one value into the slider's configured logical range.
 */
static uint8_t egui_view_slider_clamp_value(const egui_view_slider_t *local, uint8_t value)
{
    uint8_t max_value = egui_view_slider_resolve_max(local);

    return value > max_value ? max_value : value;
}

/**
 * @brief Convert a logical slider value into a percentage used by drawing helpers.
 */
static uint8_t egui_view_slider_value_to_percent(const egui_view_slider_t *local, uint8_t value)
{
    uint8_t max_value = egui_view_slider_resolve_max(local);

    value = egui_view_slider_clamp_value(local, value);
    if (max_value >= 100u)
    {
        return value;
    }

    return (uint8_t)(((uint32_t)value * 100u + (uint32_t)max_value / 2u) / (uint32_t)max_value);
}

#if EGUI_CONFIG_FUNCTION_SPRING_UI
static uint8_t egui_view_slider_spring_round_percent(egui_float_t value)
{
    int32_t rounded;
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    rounded = (int32_t)(value + 0.5F);
#else
    rounded = (int32_t)((value + (1L << (EGUI_FLOAT_FRAC - 1))) >> EGUI_FLOAT_FRAC);
#endif
    if (rounded < 0)
    {
        rounded = 0;
    }
    if (rounded > 100)
    {
        rounded = 100;
    }
    return (uint8_t)rounded;
}

static uint8_t egui_view_slider_spring_percent(const egui_view_slider_t *local)
{
    if (local == NULL || !local->spring_position_enabled)
    {
        return 0;
    }
    return egui_view_slider_spring_round_percent(egui_spring_driver_get_value(&local->spring_position));
}

static void egui_view_slider_spring_apply(egui_spring_driver_t *driver, egui_float_t value, void *user_data)
{
    egui_view_slider_t *local = (egui_view_slider_t *)user_data;
    const uint8_t percent = egui_view_slider_spring_round_percent(value);
    EGUI_UNUSED(driver);
    if (percent != local->spring_applied_percent)
    {
        local->spring_applied_percent = percent;
        egui_view_invalidate((egui_view_t *)local);
    }
}

static void egui_view_slider_spring_retarget_logical(egui_view_t *self)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    const egui_float_t target =
            (egui_float_t)EGUI_FLOAT_VALUE_INT(egui_view_slider_value_to_percent(local, local->value));
    egui_spring_driver_retarget(&local->spring_position, target);
}

static void egui_view_slider_spring_release(egui_view_t *self, uint8_t cancelled)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    if (!local->spring_position_enabled)
    {
        return;
    }
    egui_view_slider_spring_retarget_logical(self);
    if (!cancelled && local->spring_touch_velocity_valid)
    {
        egui_spring_driver_impulse(&local->spring_position, local->spring_touch_velocity);
    }
    local->spring_touch_velocity_valid = 0U;
    local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
}
#endif

/**
 * @brief Register the callback fired after value changes.
 */
void egui_view_slider_set_on_value_changed_listener(egui_view_t *self, egui_view_on_value_changed_listener_t listener)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    local->on_value_changed = listener;
}

egui_view_on_value_changed_listener_t egui_view_slider_get_on_value_changed_listener(egui_view_t *self)
{
    if (self == NULL)
    {
        return NULL;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return local->on_value_changed;
}

#if EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH
/**
 * @brief Convert a percentage back into the slider's logical value range.
 */
static uint8_t egui_view_slider_percent_to_value(const egui_view_slider_t *local, uint8_t percent)
{
    uint8_t max_value = egui_view_slider_resolve_max(local);
    uint8_t value;

    if (percent > 100u)
    {
        percent = 100u;
    }

    if (max_value >= 100u)
    {
        return percent;
    }

    value = (uint8_t)(((uint32_t)percent * (uint32_t)max_value + 50u) / 100u);
    return egui_view_slider_clamp_value(local, value);
}

/**
 * @brief Compute thumb position and radius for one slider value.
 */
static uint8_t egui_view_slider_get_thumb_metrics(egui_view_t *self, egui_view_slider_t *local, uint8_t value, egui_dim_t *out_thumb_x, egui_dim_t *out_thumb_y,
                                                  egui_dim_t *out_thumb_radius)
{
    egui_region_t region;
    egui_view_linear_value_metrics_t metrics;
    uint8_t percent;

    if (self->region_screen.size.width <= 0 || self->region_screen.size.height <= 0)
    {
        return 0;
    }

    egui_view_get_work_region(self, &region);

    if (!egui_view_linear_value_get_metrics(&region, 1, &metrics))
    {
        return 0;
    }

    percent = egui_view_slider_value_to_percent(local, value);

    if (out_thumb_x != NULL)
    {
        *out_thumb_x = egui_view_linear_value_get_x(&metrics, percent);
    }
    if (out_thumb_y != NULL)
    {
        *out_thumb_y = metrics.center_y;
    }
    if (out_thumb_radius != NULL)
    {
        *out_thumb_radius = metrics.knob_radius;
    }

    return 1;
}
#endif

#if EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH
/**
 * @brief Compute the thumb dirty region used for pressed-state refreshes.
 */
static uint8_t egui_view_slider_get_thumb_dirty_region(egui_view_t *self, egui_view_slider_t *local, uint8_t value, egui_region_t *dirty_region)
{
    egui_dim_t thumb_x;
    egui_dim_t thumb_y;
    egui_dim_t thumb_radius;

    if (dirty_region == NULL)
    {
        return 0;
    }

    if (!egui_view_slider_get_thumb_metrics(self, local, value, &thumb_x, &thumb_y, &thumb_radius))
    {
        egui_region_init_empty(dirty_region);
        return 0;
    }

    egui_region_init_empty(dirty_region);
    egui_view_circle_dirty_add_circle_region(dirty_region, thumb_x, thumb_y, thumb_radius, EGUI_VIEW_CIRCLE_DIRTY_AA_PAD + 1);
    return !egui_region_is_empty(dirty_region);
}
#endif

/**
 * @brief Invalidate only the changed track span and old/new thumb areas.
 */
static void egui_view_slider_invalidate_value_change(egui_view_t *self, egui_view_slider_t *local, uint8_t old_value)
{
    egui_region_t region;
    egui_region_t dirty_region;
    egui_view_linear_value_metrics_t metrics;
    egui_dim_t old_thumb_x;
    egui_dim_t new_thumb_x;
    egui_dim_t diff_x;
    egui_dim_t diff_w;
    uint8_t old_percent;
    uint8_t new_percent;

    if (self->region_screen.size.width <= 0 || self->region_screen.size.height <= 0)
    {
        egui_view_invalidate(self);
        return;
    }

    if (egui_view_has_pending_dirty(self))
    {
        egui_view_invalidate_full(self);
        return;
    }

    egui_view_get_work_region(self, &region);

    if (!egui_view_linear_value_get_metrics(&region, 1, &metrics))
    {
        egui_view_invalidate(self);
        return;
    }

    old_percent = egui_view_slider_value_to_percent(local, old_value);
    new_percent = egui_view_slider_value_to_percent(local, local->value);
    old_thumb_x = egui_view_linear_value_get_x(&metrics, old_percent);
    new_thumb_x = egui_view_linear_value_get_x(&metrics, new_percent);

    egui_region_init_empty(&dirty_region);

    diff_x = EGUI_MIN(old_thumb_x, new_thumb_x) - metrics.track_radius;
    diff_w = EGUI_ABS(new_thumb_x - old_thumb_x) + metrics.track_radius * 2 + 1;
    egui_view_circle_dirty_add_rect_region(&dirty_region, diff_x, metrics.track_y, diff_w, metrics.track_height, EGUI_VIEW_CIRCLE_DIRTY_AA_PAD);

    egui_view_circle_dirty_add_circle_region(&dirty_region, old_thumb_x, metrics.center_y, metrics.knob_radius, EGUI_VIEW_CIRCLE_DIRTY_AA_PAD + 1);
    egui_view_circle_dirty_add_circle_region(&dirty_region, new_thumb_x, metrics.center_y, metrics.knob_radius, EGUI_VIEW_CIRCLE_DIRTY_AA_PAD + 1);

    if (egui_region_is_empty(&dirty_region))
    {
        return;
    }

    egui_view_invalidate_region(self, &dirty_region);
}

/**
 * @brief Clamp, store, notify, and redraw when the slider value changes.
 */
void egui_view_slider_set_value(egui_view_t *self, uint8_t value)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    uint8_t old_value;

    value = egui_view_slider_clamp_value(local, value);
    if (value != local->value)
    {
        old_value = local->value;
        local->value = value;
        if (local->on_value_changed)
        {
            local->on_value_changed(self, value);
        }
#if EGUI_CONFIG_FUNCTION_EVENT_LITE
        egui_view_send_event(self, EGUI_EVENT_VALUE_CHANGED, &local->value);
#endif

        egui_view_slider_invalidate_value_change(self, local, old_value);
#if EGUI_CONFIG_FUNCTION_SPRING_UI
        if (local->spring_position_enabled && !local->is_dragging)
        {
            egui_view_slider_spring_retarget_logical(self);
        }
#endif
    }
}

/**
 * @brief Return the current logical slider value.
 */
uint8_t egui_view_slider_get_value(egui_view_t *self)
{
    if (self == NULL)
    {
        return 0;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return local->value;
}

uint8_t egui_view_slider_get_max_value(egui_view_t *self)
{
    if (self == NULL)
    {
        return 100u;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    if (local->max_value == 0u)
    {
        return 100u;
    }
    return local->max_value;
}

int egui_view_slider_get_is_dragging(egui_view_t *self)
{
    if (self == NULL)
    {
        return 0;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return (int)local->is_dragging;
}

egui_color_t egui_view_slider_get_track_color(egui_view_t *self)
{
    egui_color_t zero;
    zero.full = 0;
    if (self == NULL)
    {
        return zero;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return local->track_color;
}

egui_color_t egui_view_slider_get_active_color(egui_view_t *self)
{
    egui_color_t zero;
    zero.full = 0;
    if (self == NULL)
    {
        return zero;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return local->active_color;
}

egui_color_t egui_view_slider_get_thumb_color(egui_view_t *self)
{
    egui_color_t zero;
    zero.full = 0;
    if (self == NULL)
    {
        return zero;
    }
    EGUI_LOCAL_INIT(egui_view_slider_t);
    return local->thumb_color;
}

#if EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH
/**
 * @brief Convert one touch x position into a new slider value.
 */
static void egui_view_slider_update_value_from_touch(egui_view_t *self, egui_dim_t touch_x,
                                                     uint32_t event_time_ms)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    egui_view_linear_value_metrics_t metrics;
    uint8_t percent;

    // Convert screen touch_x to local coordinates
    egui_dim_t local_x = touch_x - self->region_screen.location.x;

    if (!egui_view_linear_value_get_metrics(&self->region, 1, &metrics))
    {
        return;
    }

    percent = egui_view_linear_value_get_value_from_local_x(&metrics, local_x);
    uint8_t new_value = egui_view_slider_percent_to_value(local, percent);
#if EGUI_CONFIG_FUNCTION_SPRING_UI
    if (local->spring_position_enabled)
    {
        if (local->spring_touch_velocity_valid && event_time_ms > local->spring_touch_time_ms)
        {
            const uint32_t dt_ms = event_time_ms - local->spring_touch_time_ms;
            if (dt_ms <= 200U)
            {
                const int32_t delta = (int32_t)percent - (int32_t)local->spring_applied_percent;
                int32_t velocity = delta * 1000 / (int32_t)dt_ms;
                if (velocity > 1200)
                {
                    velocity = 1200;
                }
                if (velocity < -1200)
                {
                    velocity = -1200;
                }
                local->spring_touch_velocity = (egui_float_t)EGUI_FLOAT_VALUE_INT(velocity);
            }
            else
            {
                local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
            }
        }
        else
        {
            local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
        }
        local->spring_touch_time_ms = event_time_ms;
        local->spring_touch_velocity_valid = 1U;
        egui_spring_driver_stop(&local->spring_position, EGUI_SPRING_STOP_FREEZE);
        egui_spring_driver_snap(&local->spring_position,
                                (egui_float_t)EGUI_FLOAT_VALUE_INT(percent));
    }
#else
    EGUI_UNUSED(event_time_ms);
#endif
    egui_view_slider_set_value(self, new_value);
}
#endif

/**
 * @brief Draw the background track, active fill, and draggable thumb.
 */
void egui_view_slider_on_draw(egui_view_t *self)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    egui_canvas_t *canvas = egui_view_get_canvas(self);
    egui_region_t region;
    egui_view_linear_value_metrics_t metrics;
    egui_dim_t thumb_x;
    egui_dim_t thumb_y;
    egui_dim_t track_draw_x;
    egui_dim_t track_draw_width;
    egui_dim_t active_width;
    uint8_t percent;

    egui_view_get_work_region(self, &region);

    if (!egui_view_linear_value_get_metrics(&region, 1, &metrics))
    {
        return;
    }

#if EGUI_CONFIG_FUNCTION_SPRING_UI
    percent = local->spring_position_enabled ? egui_view_slider_spring_percent(local)
                                             : egui_view_slider_value_to_percent(local, local->value);
#else
    percent = egui_view_slider_value_to_percent(local, local->value);
#endif
    thumb_x = egui_view_linear_value_get_x(&metrics, percent);
    thumb_y = metrics.center_y;
    track_draw_x = metrics.start_x;
    track_draw_width = metrics.usable_width;

    /* Query theme styles for 3 parts */
    const egui_theme_t *theme = egui_theme_get(egui_view_get_core(self));
    const egui_widget_style_desc_t *desc = theme ? theme->slider : NULL;
    egui_state_t state = egui_style_get_view_state(self);

    const egui_style_t *track_style = desc ? egui_style_get(desc, EGUI_PART_MAIN, state) : NULL;
    const egui_style_t *fill_style = desc ? egui_style_get(desc, EGUI_PART_INDICATOR, state) : NULL;
    const egui_style_t *knob_style = desc ? egui_style_get(desc, EGUI_PART_KNOB, state) : NULL;

    egui_color_t track_color = track_style ? track_style->bg_color : local->track_color;
    egui_color_t fill_color = fill_style ? fill_style->bg_color : local->active_color;
    egui_color_t knob_color = knob_style ? knob_style->bg_color : local->thumb_color;

    // Background (Grey)
#if EGUI_CONFIG_FUNCTION_WIDGET_ENHANCED_DRAW
    {
        egui_canvas_draw_round_rectangle_fill(canvas, track_draw_x, metrics.track_y, track_draw_width, metrics.track_height, metrics.track_radius, track_color,
                                              EGUI_ALPHA_100);
    }
#else
    egui_canvas_draw_round_rectangle_fill(canvas, track_draw_x, metrics.track_y, track_draw_width, metrics.track_height, metrics.track_radius, track_color,
                                          EGUI_ALPHA_100);
#endif

    // Active Track (Blue)
    active_width = thumb_x - track_draw_x;
    if (active_width > 0)
    {
#if EGUI_CONFIG_FUNCTION_WIDGET_ENHANCED_DRAW
        egui_canvas_draw_round_rectangle_fill(canvas, track_draw_x, metrics.track_y, active_width, metrics.track_height, metrics.track_radius, fill_color,
                                              EGUI_ALPHA_100);
#else
        egui_canvas_draw_round_rectangle_fill(canvas, track_draw_x, metrics.track_y, active_width, metrics.track_height, metrics.track_radius, fill_color,
                                              EGUI_ALPHA_100);
#endif
    }

    // Draw thumb circle
#if EGUI_CONFIG_FUNCTION_WIDGET_ENHANCED_DRAW
    {
        egui_canvas_draw_circle_fill_hq(canvas, thumb_x, thumb_y, metrics.knob_radius, knob_color, EGUI_ALPHA_100);
        // Draw a subtle border around the knob for visibility on same-color backgrounds
        egui_canvas_draw_circle(canvas, thumb_x, thumb_y, metrics.knob_radius, 1, EGUI_THEME_BORDER, 80);
    }
#else
    egui_canvas_draw_circle_fill_basic(canvas, thumb_x, thumb_y, metrics.knob_radius, knob_color, EGUI_ALPHA_100);
    egui_canvas_draw_circle_basic(canvas, thumb_x, thumb_y, metrics.knob_radius, 1, EGUI_THEME_BORDER, EGUI_ALPHA_100);
#endif
}

#if EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH
/**
 * @brief Handle press, drag, and release for the slider thumb interaction.
 */
int egui_view_slider_on_touch_event(egui_view_t *self, egui_motion_event_t *event)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);

    if (self->is_enable == false)
    {
        return 0;
    }

    switch (event->type)
    {
    case EGUI_MOTION_EVENT_ACTION_DOWN:
    {
        egui_region_t dirty_region;
        const egui_region_t *dirty_ptr = NULL;
        uint8_t old_value = local->value;

        local->is_dragging = 1;
#if EGUI_CONFIG_FUNCTION_SPRING_UI
        local->spring_touch_velocity_valid = 0U;
        local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
#endif

        // Request parent to not intercept touch events
        if (self->parent != NULL)
        {
            egui_view_group_request_disallow_intercept_touch_event((egui_view_t *)self->parent, 1);
        }

        // Update value from touch position
        egui_view_slider_update_value_from_touch(self, event->location.x, event->timestamp);

        if (old_value == local->value && egui_view_slider_get_thumb_dirty_region(self, local, local->value, &dirty_region))
        {
            dirty_ptr = &dirty_region;
        }

        egui_view_set_pressed_with_region(self, true, dirty_ptr);
        break;
    }
    case EGUI_MOTION_EVENT_ACTION_MOVE:
    {
        if (local->is_dragging)
        {
            egui_view_slider_update_value_from_touch(self, event->location.x, event->timestamp);
        }
        break;
    }
    case EGUI_MOTION_EVENT_ACTION_UP:
    case EGUI_MOTION_EVENT_ACTION_CANCEL:
    {
        egui_region_t dirty_region;
        const egui_region_t *dirty_ptr = NULL;

        if (egui_view_slider_get_thumb_dirty_region(self, local, local->value, &dirty_region))
        {
            dirty_ptr = &dirty_region;
        }

        local->is_dragging = 0;
        egui_view_set_pressed_with_region(self, false, dirty_ptr);
#if EGUI_CONFIG_FUNCTION_SPRING_UI
        egui_view_slider_spring_release(self, event->type == EGUI_MOTION_EVENT_ACTION_CANCEL);
#endif
        break;
    }
    default:
        break;
    }

    return 1; // consume event
}
#endif // EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH

#if EGUI_CONFIG_FUNCTION_SUPPORT_KEY
static int egui_view_slider_on_key_event(egui_view_t *self, egui_key_event_t *event)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);

    if (self->is_enable == false || event == NULL)
    {
        return 0;
    }

    if (event->key_code != EGUI_KEY_CODE_LEFT && event->key_code != EGUI_KEY_CODE_RIGHT)
    {
        return egui_view_on_key_event(self, event);
    }

    if (event->type == EGUI_KEY_EVENT_ACTION_DOWN)
    {
        return 1;
    }

    if (event->type == EGUI_KEY_EVENT_ACTION_UP || event->type == EGUI_KEY_EVENT_ACTION_REPEAT)
    {
        if (event->key_code == EGUI_KEY_CODE_LEFT)
        {
            if (local->value == 0u)
            {
                return 0;
            }
            egui_view_slider_set_value(self, (local->value > 0u) ? (uint8_t)(local->value - 1u) : 0u);
        }
        else
        {
            if (local->value >= egui_view_slider_resolve_max(local))
            {
                return 0;
            }
            egui_view_slider_set_value(self, (uint8_t)(local->value + 1u));
        }
        return 1;
    }

    return 1;
}
#endif

#if EGUI_CONFIG_FUNCTION_SPRING_UI
static void egui_view_slider_on_detach_spring(egui_view_t *self)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    if (local->spring_position_enabled)
    {
        egui_spring_driver_stop(&local->spring_position, EGUI_SPRING_STOP_FREEZE);
    }
    egui_view_on_detach_from_window(self);
}
#endif

const egui_view_api_t EGUI_VIEW_API_TABLE_NAME(egui_view_slider_t) = {
        .dispatch_touch_event = egui_view_dispatch_touch_event,
#if EGUI_CONFIG_FUNCTION_SUPPORT_TOUCH
        .on_touch_event = egui_view_slider_on_touch_event,
#else
        .on_touch_event = egui_view_on_touch_event,
#endif
        .on_intercept_touch_event = egui_view_on_intercept_touch_event,
        .compute_scroll = egui_view_compute_scroll,
        .calculate_layout = egui_view_calculate_layout,
        .request_layout = egui_view_request_layout,
        .draw = egui_view_draw,
        .on_attach_to_window = egui_view_on_attach_to_window,
        .on_draw = egui_view_slider_on_draw,
#if EGUI_CONFIG_FUNCTION_SPRING_UI
        .on_detach_from_window = egui_view_slider_on_detach_spring,
#else
        .on_detach_from_window = egui_view_on_detach_from_window,
#endif
#if EGUI_CONFIG_FUNCTION_SUPPORT_KEY
        .dispatch_key_event = egui_view_dispatch_key_event,
        .on_key_event = egui_view_slider_on_key_event,
#endif
};

/**
 * @brief Initialize the slider with default colors and a `0..100` range.
 */
void egui_view_slider_init(egui_view_t *self, egui_core_t *core)
{
    EGUI_INIT_LOCAL(egui_view_slider_t);
    // call super init.
    egui_view_init(self, core);
    // update api.
    self->api = &EGUI_VIEW_API_TABLE_NAME(egui_view_slider_t);

    // init local data.
    local->on_value_changed = NULL;
    local->value = 0;
    local->is_dragging = 0;
    local->max_value = 100u;
    local->track_color = EGUI_THEME_TRACK_BG;
    local->active_color = EGUI_THEME_PRIMARY;
    local->thumb_color = EGUI_THEME_THUMB;
#if EGUI_CONFIG_FUNCTION_SPRING_UI
    local->spring_position_enabled = 0U;
    local->spring_touch_velocity_valid = 0U;
    local->spring_touch_time_ms = 0U;
    local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
    local->spring_applied_percent = 0U;
#endif
#if EGUI_CONFIG_FUNCTION_SUPPORT_FOCUS
    self->is_focusable = true;
#endif

    egui_view_set_view_name(self, "egui_view_slider");
}

#if EGUI_CONFIG_FUNCTION_SPRING_UI
void egui_view_slider_set_spring_position(egui_view_t *self, const egui_spring_spec_t *spec)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);
    uint8_t percent;
    if (self == NULL)
    {
        return;
    }
    percent = egui_view_slider_value_to_percent(local, local->value);
    if (spec == NULL)
    {
        if (local->spring_position_enabled)
        {
            egui_spring_driver_stop(&local->spring_position, EGUI_SPRING_STOP_FREEZE);
            egui_spring_driver_snap(&local->spring_position,
                                    (egui_float_t)EGUI_FLOAT_VALUE_INT(percent));
        }
        local->spring_position_enabled = 0U;
        egui_view_invalidate(self);
        return;
    }
    egui_spring_driver_init(&local->spring_position, spec,
                            (egui_float_t)EGUI_FLOAT_VALUE_INT(percent),
                            EGUI_FLOAT_VALUE(1.0F));
    egui_animation_target_view_set(&local->spring_position.base, self);
    egui_spring_driver_set_apply_cb(&local->spring_position, egui_view_slider_spring_apply, local);
    local->spring_position_enabled = 1U;
    local->spring_applied_percent = percent;
    local->spring_touch_velocity_valid = 0U;
    local->spring_touch_velocity = EGUI_FLOAT_VALUE(0.0F);
    egui_view_invalidate(self);
}
#endif

/**
 * @brief Apply geometry and initial value from one parameter block.
 */
void egui_view_slider_apply_params(egui_view_t *self, const egui_view_slider_params_t *params)
{
    EGUI_LOCAL_INIT(egui_view_slider_t);

    self->region = params->region;

    local->value = egui_view_slider_clamp_value(local, params->value);
#if EGUI_CONFIG_FUNCTION_SPRING_UI
    if (local->spring_position_enabled)
    {
        const uint8_t percent = egui_view_slider_value_to_percent(local, local->value);
        egui_spring_driver_stop(&local->spring_position, EGUI_SPRING_STOP_FREEZE);
        egui_spring_driver_snap(&local->spring_position,
                                (egui_float_t)EGUI_FLOAT_VALUE_INT(percent));
    }
#endif

    egui_view_invalidate(self);
}

/**
 * @brief Convenience initializer that chains slider init and params.
 */
void egui_view_slider_init_with_params(egui_view_t *self, egui_core_t *core, const egui_view_slider_params_t *params)
{
    egui_view_slider_init(self, core);
    egui_view_slider_apply_params(self, params);
}
