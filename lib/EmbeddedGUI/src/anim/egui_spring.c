#include "anim/egui_spring.h"

#if EGUI_CONFIG_FUNCTION_SPRING

#include <math.h>
#include <string.h>

#include "core/egui_api.h"
#include "core/egui_core_internal.h"

static egui_float_t egui_spring_motion_scale_percent = EGUI_FLOAT_VALUE(100.0F);
static uint32_t egui_spring_frame_channel_count;
static uint32_t egui_spring_frame_substep_count;

static const float egui_spring_motion_table[EGUI_SPRING_MOTION_COUNT][3] = {
        {3.6F, 0.82F, 1.0F}, {2.6F, 0.78F, 1.0F}, {2.2F, 1.00F, 0.6F},
        {1.9F, 0.90F, 0.0F}, {2.8F, 0.50F, 1.0F}, {3.2F, 0.62F, 1.3F},
        {1.2F, 1.00F, 0.0F}, {2.3F, 0.78F, -0.8F}, {6.0F, 0.45F, 0.0F},
        {9.0F, 0.22F, 0.0F}, {2.8F, 1.00F, -0.5F}, {9.0F, 0.75F, 1.0F},
        {2.4F, 1.00F, 0.0F}, {0.6F, 1.00F, 0.0F},
};

void egui_spring_set_global_motion_scale(egui_float_t scale_percent)
{
    const egui_float_t low = EGUI_FLOAT_VALUE(25.0F);
    const egui_float_t high = EGUI_FLOAT_VALUE(300.0F);
    if (scale_percent < low) scale_percent = low;
    if (scale_percent > high) scale_percent = high;
    egui_spring_motion_scale_percent = scale_percent;
}

egui_float_t egui_spring_get_global_motion_scale(void)
{
    return egui_spring_motion_scale_percent;
}

void egui_spring_stats_begin_frame(void)
{
    egui_spring_frame_channel_count = 0U;
    egui_spring_frame_substep_count = 0U;
}

void egui_spring_stats_get(uint32_t *channel_count, uint32_t *substep_count)
{
    if (channel_count != NULL) *channel_count = egui_spring_frame_channel_count;
    if (substep_count != NULL) *substep_count = egui_spring_frame_substep_count;
}

static egui_float_t spring_from_float(float value)
{
    return EGUI_FLOAT_VALUE(value);
}

static float spring_to_float(egui_float_t value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return value;
#else
    return (float)value / 65536.0f;
#endif
}

static egui_float_t spring_abs_value(egui_float_t value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return fabsf(value);
#else
    return value < 0 ? -value : value;
#endif
}

static egui_float_t spring_mul(egui_float_t a, egui_float_t b)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return EGUI_FLOAT_MULT(a, b);
#else
    int64_t product = ((int64_t)a * (int64_t)b) >> EGUI_FLOAT_FRAC;
    const int64_t limit = (int64_t)30000 << EGUI_FLOAT_FRAC;
    if (product > limit)
    {
        product = limit;
    }
    else if (product < -limit)
    {
        product = -limit;
    }
    return (egui_float_t)product;
#endif
}

static egui_float_t spring_add_sat(egui_float_t a, egui_float_t b)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return a + b;
#else
    int64_t sum = (int64_t)a + (int64_t)b;
    const int64_t limit = (int64_t)30000 << EGUI_FLOAT_FRAC;
    if (sum > limit)
    {
        sum = limit;
    }
    else if (sum < -limit)
    {
        sum = -limit;
    }
    return (egui_float_t)sum;
#endif
}

static egui_float_t spring_div(egui_float_t a, egui_float_t b)
{
    return EGUI_FLOAT_DIV(a, b);
}

static float spring_clamp_float(float value, float low, float high)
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

static int spring_float_finite(float value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return isfinite(value) ? 1 : 0;
#else
    (void)value;
    return 1;
#endif
}

int egui_spring_spec_preset(egui_spring_preset_t preset, egui_spring_spec_t *out_spec)
{
    float frequency;
    float damping_ratio;
    float response;
    float omega;

    if (out_spec == NULL || preset < 0 || preset >= EGUI_SPRING_PRESET_COUNT)
    {
        return 0;
    }

    switch (preset)
    {
    case EGUI_SPRING_PRESET_SNAPPY:
        frequency = 3.6F;
        damping_ratio = 0.82F;
        response = 1.0F;
        break;
    case EGUI_SPRING_PRESET_SMOOTH:
        frequency = 2.2F;
        damping_ratio = 1.0F;
        response = 0.6F;
        break;
    case EGUI_SPRING_PRESET_BOUNCY:
        frequency = 2.8F;
        damping_ratio = 0.50F;
        response = 1.0F;
        break;
    case EGUI_SPRING_PRESET_GENTLE:
        frequency = 1.2F;
        damping_ratio = 1.0F;
        response = 0.0F;
        break;
    case EGUI_SPRING_PRESET_PRESS:
        frequency = 6.0F;
        damping_ratio = 0.45F;
        response = 0.0F;
        break;
    case EGUI_SPRING_PRESET_TOGGLE:
        frequency = 3.2F;
        damping_ratio = 0.62F;
        response = 1.3F;
        break;
    case EGUI_SPRING_PRESET_PAGE:
        frequency = 2.6F;
        damping_ratio = 0.78F;
        response = 1.0F;
        break;
    default:
        return 0;
    }

    omega = 6.2831853071795864769F * frequency;
    out_spec->mass = spring_from_float(1.0F);
    out_spec->stiffness = spring_from_float(omega * omega);
    out_spec->damping = spring_from_float(2.0F * damping_ratio * omega);
    out_spec->initial_response = spring_from_float(response);
    out_spec->rest_delta = spring_from_float(0.35F);
    out_spec->rest_velocity = spring_from_float(2.8F);
    return 1;
}

int egui_spring_spec_from_motion(egui_spring_motion_id_t motion, egui_spring_spec_t *out_spec)
{
    float f;
    float z;
    float r;
    float omega;
    if (out_spec == NULL || motion < 0 || motion >= EGUI_SPRING_MOTION_COUNT)
    {
        return 0;
    }
    f = egui_spring_motion_table[motion][0];
    z = egui_spring_motion_table[motion][1];
    r = egui_spring_motion_table[motion][2];
    omega = 6.2831853071795864769F * f;
    out_spec->mass = spring_from_float(1.0F);
    out_spec->stiffness = spring_from_float(omega * omega);
    out_spec->damping = spring_from_float(2.0F * z * omega);
    out_spec->initial_response = spring_from_float(r);
    out_spec->rest_delta = spring_from_float(0.35F);
    out_spec->rest_velocity = spring_from_float(2.8F);
    return 1;
}

int egui_spring_spec_sanitize(const egui_spring_spec_t *input, egui_spring_spec_t *output)
{
    egui_spring_spec_t clean;
    float mass;
    float stiffness;
    float damping;
    float response;
    float rest_delta;
    float rest_velocity;
    int changed = 0;

    if (output == NULL)
    {
        return 0;
    }
    if (input == NULL)
    {
        (void)egui_spring_spec_preset(EGUI_SPRING_PRESET_SNAPPY, &clean);
        *output = clean;
        return 1;
    }

    mass = spring_to_float(input->mass);
    stiffness = spring_to_float(input->stiffness);
    damping = spring_to_float(input->damping);
    response = spring_to_float(input->initial_response);
    rest_delta = spring_to_float(input->rest_delta);
    rest_velocity = spring_to_float(input->rest_velocity);

    if (!spring_float_finite(mass) || !spring_float_finite(stiffness) ||
        !spring_float_finite(damping) || !spring_float_finite(response) ||
        !spring_float_finite(rest_delta) || !spring_float_finite(rest_velocity))
    {
        mass = 1.0F;
        stiffness = 512.0F;
        damping = 45.0F;
        response = 0.0F;
        rest_delta = 0.35F;
        rest_velocity = 2.8F;
        changed = 1;
    }

    mass = spring_clamp_float(mass, 0.1F, 100.0F);
    stiffness = spring_clamp_float(stiffness, 0.0F, 4096.0F);
    damping = spring_clamp_float(damping, 0.0F, 1024.0F);
    response = spring_clamp_float(response, -2.0F, 2.0F);
    rest_delta = spring_clamp_float(rest_delta, 0.0001F, 10.0F);
    rest_velocity = spring_clamp_float(rest_velocity, 0.0001F, 1000.0F);

    clean.mass = spring_from_float(mass);
    clean.stiffness = spring_from_float(stiffness);
    clean.damping = spring_from_float(damping);
    clean.initial_response = spring_from_float(response);
    clean.rest_delta = spring_from_float(rest_delta);
    clean.rest_velocity = spring_from_float(rest_velocity);

    if (clean.mass != input->mass || clean.stiffness != input->stiffness ||
        clean.damping != input->damping || clean.initial_response != input->initial_response ||
        clean.rest_delta != input->rest_delta || clean.rest_velocity != input->rest_velocity)
    {
        changed = 1;
    }
    *output = clean;
    return changed;
}

static void spring_channel_configure(egui_spring_channel_t *channel, egui_float_t pixels_per_unit)
{
    const float mass = spring_clamp_float(spring_to_float(channel->spec.mass), 0.1F, 100.0F);
    const float stiffness = spring_clamp_float(spring_to_float(channel->spec.stiffness), 0.0F, 4096.0F);
    const float damping = spring_clamp_float(spring_to_float(channel->spec.damping), 0.0F, 1024.0F);
    const float response =
            spring_clamp_float(spring_to_float(channel->spec.initial_response), -2.0F, 2.0F);
    const float alpha = stiffness / mass;
    const float beta = damping / mass;
    const float gamma = 0.5F * response * beta;
    const float omega = sqrtf(alpha);
    float required_hz = (float)EGUI_CONFIG_SPRING_SUBSTEP_HZ;
    float scale = pixels_per_unit > spring_from_float(0.0F)
                          ? spring_to_float(pixels_per_unit)
                          : 1.0F;
    float hz;

    if (scale < 0.0001F)
    {
        scale = 1.0F;
    }
    if (omega * 4.0F > required_hz)
    {
        required_hz = omega * 4.0F;
    }
    if (beta * 2.0F > required_hz)
    {
        required_hz = beta * 2.0F;
    }
    if (required_hz > 1920.0F)
    {
        required_hz = 1920.0F;
    }
    hz = ceilf(required_hz);
    if (hz < (float)EGUI_CONFIG_SPRING_SUBSTEP_HZ)
    {
        hz = (float)EGUI_CONFIG_SPRING_SUBSTEP_HZ;
    }
    channel->solver_hz = (uint16_t)hz;
    channel->alpha = spring_from_float(alpha);
    channel->beta = spring_from_float(beta);
    channel->gamma = spring_from_float(gamma);
    channel->rest_delta =
            spring_div(channel->spec.rest_delta, spring_from_float(scale));
    channel->rest_velocity =
            spring_div(channel->spec.rest_velocity, spring_from_float(scale));
}

void egui_spring_channel_init(egui_spring_channel_t *channel, const egui_spring_spec_t *spec,
                              egui_float_t initial_value, egui_float_t pixels_per_unit)
{
    egui_spring_spec_t clean;

    if (channel == NULL)
    {
        return;
    }
    memset(channel, 0, sizeof(*channel));
    (void)egui_spring_spec_sanitize(spec, &clean);
    channel->spec = clean;
    channel->value = initial_value;
#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    if (channel->value > EGUI_FLOAT_VALUE(16000.0f))
    {
        channel->value = EGUI_FLOAT_VALUE(16000.0f);
    }
    else if (channel->value < EGUI_FLOAT_VALUE(-16000.0f))
    {
        channel->value = EGUI_FLOAT_VALUE(-16000.0f);
    }
#endif
    channel->target = channel->value;
    channel->previous_target = channel->value;
    channel->initialized = 1U;
    channel->rest = 1U;
    channel->active = 0U;
    spring_channel_configure(channel, pixels_per_unit);
}

int egui_spring_channel_set_spec(egui_spring_channel_t *channel, const egui_spring_spec_t *spec,
                                 egui_float_t pixels_per_unit)
{
    egui_spring_spec_t clean;

    if (channel == NULL || !channel->initialized || spec == NULL)
    {
        return 0;
    }
    (void)egui_spring_spec_sanitize(spec, &clean);
    channel->spec = clean;
    spring_channel_configure(channel, pixels_per_unit);
    channel->rest = (channel->value == channel->target && channel->velocity == spring_from_float(0.0F))
                            ? 1U
                            : 0U;
    return 1;
}

void egui_spring_channel_set_target(egui_spring_channel_t *channel, egui_float_t target)
{
    if (channel == NULL || !channel->initialized)
    {
        return;
    }
#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    if (target > EGUI_FLOAT_VALUE(16000.0f))
    {
        target = EGUI_FLOAT_VALUE(16000.0f);
    }
    else if (target < EGUI_FLOAT_VALUE(-16000.0f))
    {
        target = EGUI_FLOAT_VALUE(-16000.0f);
    }
#endif
    channel->target = target;
    if (channel->value != target || channel->velocity != spring_from_float(0.0F))
    {
        channel->active = 1U;
        channel->rest = 0U;
    }
}

void egui_spring_channel_snap(egui_spring_channel_t *channel, egui_float_t value)
{
    if (channel == NULL || !channel->initialized)
    {
        return;
    }
#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    if (value > EGUI_FLOAT_VALUE(16000.0f))
    {
        value = EGUI_FLOAT_VALUE(16000.0f);
    }
    else if (value < EGUI_FLOAT_VALUE(-16000.0f))
    {
        value = EGUI_FLOAT_VALUE(-16000.0f);
    }
#endif
    channel->value = value;
    channel->target = value;
    channel->previous_target = value;
    channel->velocity = spring_from_float(0.0F);
    channel->active = 0U;
    channel->rest = 1U;
}

void egui_spring_channel_impulse(egui_spring_channel_t *channel, egui_float_t velocity_delta)
{
    if (channel == NULL || !channel->initialized)
    {
        return;
    }
#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    velocity_delta = spring_add_sat(channel->velocity, velocity_delta);
    channel->velocity = velocity_delta;
#else
    channel->velocity += velocity_delta;
#endif
    if (channel->value != channel->target || channel->velocity != spring_from_float(0.0F))
    {
        channel->active = 1U;
        channel->rest = 0U;
    }
}

int egui_spring_channel_step(egui_spring_channel_t *channel, uint32_t dt_ms)
{
    egui_float_t dt_seconds;
    egui_float_t target_rate;
    uint32_t steps;
    uint32_t i;
    uint32_t clamped_dt;

    if (channel == NULL || !channel->initialized)
    {
        return 1;
    }
    if (!channel->active && channel->rest)
    {
        return 1;
    }
    if (dt_ms == 0U)
    {
        return channel->rest;
    }

    {
        float scale = spring_to_float(egui_spring_motion_scale_percent) * 0.01F;
        uint32_t scaled_dt = (uint32_t)((float)dt_ms * scale + 0.5F);
        if (scaled_dt == 0U) scaled_dt = 1U;
        if (scaled_dt > (uint32_t)EGUI_CONFIG_SPRING_MAX_DT_MS)
        {
            scaled_dt = (uint32_t)EGUI_CONFIG_SPRING_MAX_DT_MS;
        }
        dt_ms = scaled_dt;
    }

    clamped_dt = dt_ms > (uint32_t)EGUI_CONFIG_SPRING_MAX_DT_MS
                         ? (uint32_t)EGUI_CONFIG_SPRING_MAX_DT_MS
                         : dt_ms;
    dt_seconds = spring_div((egui_float_t)(clamped_dt << EGUI_FLOAT_FRAC),
                            (egui_float_t)(1000U << EGUI_FLOAT_FRAC));
    if (dt_seconds <= spring_from_float(0.0F))
    {
        return channel->rest;
    }

    steps = (clamped_dt * (uint32_t)channel->solver_hz + 999U) / 1000U;
    if (steps < 1U)
    {
        steps = 1U;
    }
    if (steps > 64U)
    {
        steps = 64U;
    }
    egui_spring_frame_channel_count++;
    egui_spring_frame_substep_count += steps;

#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    /* Target changes can be discontinuous (for example at first start). Bound
     * their response velocity so Q16.16 stays in range and interaction spikes
     * cannot turn the restoring force into an overflow. */
    {
        egui_float_t delta = channel->target - channel->previous_target;
        const egui_float_t maximum_delta = spring_mul(EGUI_FLOAT_VALUE(1000.0f), dt_seconds);
        if (delta > maximum_delta)
        {
            delta = maximum_delta;
        }
        else if (delta < -maximum_delta)
        {
            delta = -maximum_delta;
        }
        target_rate = spring_div(delta, dt_seconds);
    }
#else
    target_rate = spring_div(channel->target - channel->previous_target, dt_seconds);
#endif
#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    if (target_rate > EGUI_FLOAT_VALUE(1000.0f))
    {
        target_rate = EGUI_FLOAT_VALUE(1000.0f);
    }
    else if (target_rate < EGUI_FLOAT_VALUE(-1000.0f))
    {
        target_rate = EGUI_FLOAT_VALUE(-1000.0f);
    }
#endif
    {
        const egui_float_t h = spring_div(dt_seconds, spring_from_float((float)steps));
        for (i = 0U; i < steps; ++i)
        {
            /* Re-evaluate spring force at every substep. Holding it constant
             * for a whole frame turns the restoring force into a linear ramp
             * and causes a spring to diverge after its first overshoot. */
            const egui_float_t force = spring_add_sat(
                    spring_mul(channel->alpha, channel->target - channel->value),
                    spring_mul(channel->gamma, target_rate));
            const egui_float_t acceleration = spring_add_sat(force, -spring_mul(channel->beta, channel->velocity));
            channel->velocity = spring_add_sat(channel->velocity, spring_mul(h, acceleration));
            channel->value = spring_add_sat(channel->value, spring_mul(h, channel->velocity));
        }
    }
    channel->previous_target = channel->target;

    if (!spring_float_finite(spring_to_float(channel->value)) ||
        !spring_float_finite(spring_to_float(channel->velocity)))
    {
        channel->value = channel->target;
        channel->velocity = spring_from_float(0.0F);
    }

    if (spring_abs_value(channel->value - channel->target) <= channel->rest_delta &&
        spring_abs_value(channel->velocity) <= channel->rest_velocity)
    {
        channel->value = channel->target;
        channel->velocity = spring_from_float(0.0F);
        channel->active = 0U;
        channel->rest = 1U;
    }
    else
    {
        channel->rest = 0U;
    }
    return channel->rest;
}

#ifndef EGUI_SPRING_PHYSICS_ONLY
static void egui_spring_driver_emit(egui_spring_driver_t *driver, int force)
{
    if (driver == NULL || driver->apply_cb == NULL)
    {
        return;
    }
    if (force || !driver->emitted_valid || driver->channel.value != driver->emitted_value)
    {
        driver->emitted_value = driver->channel.value;
        driver->emitted_valid = 1U;
        driver->apply_cb(driver, driver->channel.value, driver->apply_user_data);
    }
}

static void egui_spring_driver_finish(egui_spring_driver_t *driver)
{
    egui_animation_stop(&driver->base);
    driver->base.is_ended = 1U;
    egui_animation_notify_end(&driver->base);
    if (!driver->in_group && driver->complete_cb != NULL)
    {
        driver->complete_cb(driver, driver->complete_user_data);
    }
}

static void egui_spring_driver_on_start(egui_animation_t *self)
{
    egui_spring_driver_t *driver = (egui_spring_driver_t *)self;
    driver->last_timestamp_ms = 0U;
    driver->has_timestamp = 0U;
    driver->paused = 0U;
    driver->base.is_ended = 0U;
}

static void egui_spring_driver_update(egui_animation_t *self, uint32_t current_time)
{
    egui_spring_driver_advance((egui_spring_driver_t *)self, current_time);
}

/* Spring nodes do not use normalized progress, but the Core's generic
 * complete/fill path may still call on_update(). Keep that path safe. */
static void egui_spring_noop_on_update(egui_animation_t *self, egui_float_t fraction)
{
    (void)self;
    (void)fraction;
}

static const egui_animation_api_t egui_spring_driver_api = {
        .on_start = egui_spring_driver_on_start,
        .update = egui_spring_driver_update,
        .on_update = egui_spring_noop_on_update,
};

void egui_spring_driver_init(egui_spring_driver_t *driver, const egui_spring_spec_t *spec,
                             egui_float_t initial_value, egui_float_t pixels_per_unit)
{
    if (driver == NULL)
    {
        return;
    }
    memset(driver, 0, sizeof(*driver));
    egui_animation_init(&driver->base);
    driver->base.api = &egui_spring_driver_api;
    egui_spring_channel_init(&driver->channel, spec, initial_value, pixels_per_unit);
}

void egui_spring_driver_set_apply_cb(egui_spring_driver_t *driver, egui_spring_apply_cb_t callback,
                                     void *user_data)
{
    if (driver == NULL)
    {
        return;
    }
    driver->apply_cb = callback;
    driver->apply_user_data = user_data;
}

void egui_spring_driver_set_complete_cb(egui_spring_driver_t *driver,
                                        egui_spring_complete_cb_t callback, void *user_data)
{
    if (driver == NULL)
    {
        return;
    }
    driver->complete_cb = callback;
    driver->complete_user_data = user_data;
}

void egui_spring_driver_set_target_provider(egui_spring_driver_t *driver,
                                            egui_spring_target_provider_t provider, void *user_data)
{
    if (driver == NULL)
    {
        return;
    }
    driver->target_provider = provider;
    driver->target_user_data = user_data;
}

void egui_spring_driver_set_motion(egui_spring_driver_t *driver, egui_spring_motion_id_t motion)
{
    egui_spring_spec_t spec;
    if (driver == NULL || !egui_spring_spec_from_motion(motion, &spec))
    {
        return;
    }
    if (egui_spring_channel_set_spec(&driver->channel, &spec, spring_from_float(1.0F)))
    {
        driver->motion_valid = 1U;
        driver->motion_id = motion;
    }
}

void egui_spring_driver_retarget(egui_spring_driver_t *driver, egui_float_t target)
{
    if (driver == NULL)
    {
        return;
    }
    egui_spring_channel_set_target(&driver->channel, target);
    if (!driver->in_group && !driver->base.is_running && !driver->paused &&
        driver->base.target_view != NULL)
    {
        egui_spring_driver_start(driver);
    }
}

void egui_spring_driver_snap(egui_spring_driver_t *driver, egui_float_t value)
{
    if (driver == NULL)
    {
        return;
    }
    egui_spring_channel_snap(&driver->channel, value);
    egui_spring_driver_emit(driver, 1);
}

void egui_spring_driver_impulse(egui_spring_driver_t *driver, egui_float_t velocity_delta)
{
    if (driver == NULL)
    {
        return;
    }
    egui_spring_channel_impulse(&driver->channel, velocity_delta);
    if (!driver->in_group && !driver->base.is_running && !driver->paused &&
        driver->base.target_view != NULL)
    {
        egui_spring_driver_start(driver);
    }
}

void egui_spring_driver_start(egui_spring_driver_t *driver)
{
    if (driver == NULL)
    {
        return;
    }
    egui_animation_start(&driver->base);
}

void egui_spring_driver_pause(egui_spring_driver_t *driver)
{
    if (driver == NULL || !driver->base.is_running || driver->paused)
    {
        return;
    }
    driver->paused = 1U;
    driver->has_timestamp = 0U;
}

void egui_spring_driver_resume(egui_spring_driver_t *driver)
{
    if (driver == NULL || !driver->paused)
    {
        return;
    }
    driver->paused = 0U;
    driver->has_timestamp = 0U;
}

void egui_spring_driver_stop(egui_spring_driver_t *driver, egui_spring_stop_mode_t mode)
{
    if (driver == NULL)
    {
        return;
    }
    if (mode == EGUI_SPRING_STOP_SNAP)
    {
        egui_spring_channel_snap(&driver->channel, driver->channel.target);
        egui_spring_driver_emit(driver, 1);
    }
    driver->paused = 0U;
    driver->has_timestamp = 0U;
    egui_animation_stop(&driver->base);
    driver->base.is_ended = 1U;
}

int egui_spring_driver_is_running(const egui_spring_driver_t *driver)
{
    return driver != NULL ? egui_animation_is_running((egui_animation_t *)&driver->base) : 0;
}

int egui_spring_driver_is_paused(const egui_spring_driver_t *driver)
{
    return driver != NULL ? (driver->paused != 0U) : 0;
}

int egui_spring_driver_is_rest(const egui_spring_driver_t *driver)
{
    return driver != NULL ? (driver->channel.rest != 0U) : 1;
}

egui_float_t egui_spring_driver_get_value(const egui_spring_driver_t *driver)
{
    return driver != NULL ? driver->channel.value : spring_from_float(0.0F);
}

egui_float_t egui_spring_driver_get_velocity(const egui_spring_driver_t *driver)
{
    return driver != NULL ? driver->channel.velocity : spring_from_float(0.0F);
}

egui_float_t egui_spring_driver_get_target(const egui_spring_driver_t *driver)
{
    return driver != NULL ? driver->channel.target : spring_from_float(0.0F);
}

static void egui_spring_driver_resolve_target(egui_spring_driver_t *driver)
{
    egui_float_t provider_target;
    if (driver != NULL && driver->target_provider != NULL &&
        driver->target_provider(driver, &provider_target, driver->target_user_data))
    {
        egui_spring_channel_set_target(&driver->channel, provider_target);
    }
}

static void egui_spring_driver_advance_resolved(egui_spring_driver_t *driver, uint32_t timestamp_ms)
{
    uint32_t dt_ms;
    int rest;

    if (driver == NULL || driver->paused)
    {
        return;
    }
    if (!driver->base.is_started)
    {
        driver->base.is_started = 1U;
        egui_animation_notify_start(&driver->base);
    }
    if (!driver->has_timestamp)
    {
        driver->last_timestamp_ms = timestamp_ms;
        driver->has_timestamp = 1U;
        egui_spring_driver_emit(driver, 0);
        if (driver->channel.rest)
        {
            egui_spring_driver_finish(driver);
        }
        return;
    }

    dt_ms = timestamp_ms - driver->last_timestamp_ms;
    driver->last_timestamp_ms = timestamp_ms;
    if (dt_ms == 0U)
    {
        return;
    }
    rest = egui_spring_channel_step(&driver->channel, dt_ms);
    egui_spring_driver_emit(driver, 0);
    if (rest)
    {
        egui_spring_driver_finish(driver);
    }
}

void egui_spring_driver_advance(egui_spring_driver_t *driver, uint32_t timestamp_ms)
{
    egui_spring_driver_resolve_target(driver);
    egui_spring_driver_advance_resolved(driver, timestamp_ms);
}

/* ---- Parallel group ---- */

static void egui_spring_group_on_start(egui_animation_t *self)
{
    egui_spring_group_t *group = (egui_spring_group_t *)self;
    uint8_t i;

    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_t *driver = group->entries[i].driver;
        if (driver == NULL)
        {
            continue;
        }
        driver->in_group = 1U;
        driver->base.is_inside_animation = 1U;
        if (driver->base.target_view == NULL && group->base.target_view != NULL)
        {
            driver->base.target_view = group->base.target_view;
        }
        egui_animation_start(&driver->base);
    }
}

static void egui_spring_group_update(egui_animation_t *self, uint32_t current_time)
{
    egui_spring_group_t *group = (egui_spring_group_t *)self;
    uint8_t i;
    int started = 0;
    int ended = 1;

    /* Resolve all targets before any child is integrated. This makes dynamic
     * target evaluation independent of child insertion order. */
    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_resolve_target(group->entries[i].driver);
    }
    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_t *driver = group->entries[i].driver;
        if (driver == NULL)
        {
            continue;
        }
        egui_spring_driver_advance_resolved(driver, current_time);
        started |= driver->base.is_started ? 1 : 0;
        ended &= driver->base.is_ended ? 1 : 0;
    }

    if (started && !group->base.is_started)
    {
        group->base.is_started = 1U;
        egui_animation_notify_start(self);
    }
    if (ended && !group->base.is_ended)
    {
        egui_animation_stop(self);
        group->base.is_ended = 1U;
        for (i = 0U; i < group->count; ++i)
        {
            egui_spring_driver_t *driver = group->entries[i].driver;
            if (driver != NULL)
            {
                driver->in_group = 0U;
                driver->base.is_inside_animation = 0U;
            }
        }
        egui_animation_notify_end(self);
        if (group->complete_cb != NULL)
        {
            group->complete_cb(group, group->complete_user_data);
        }
    }
}

static const egui_animation_api_t egui_spring_group_api = {
        .on_start = egui_spring_group_on_start,
        .update = egui_spring_group_update,
        .on_update = egui_spring_noop_on_update,
};

void egui_spring_group_init(egui_spring_group_t *group)
{
    if (group == NULL)
    {
        return;
    }
    memset(group, 0, sizeof(*group));
    egui_animation_init(&group->base);
    group->base.api = &egui_spring_group_api;
}

int egui_spring_group_add(egui_spring_group_t *group, egui_spring_driver_t *driver)
{
    uint8_t i;

    if (group == NULL || driver == NULL || group->count >= EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN)
    {
        return 0;
    }
    for (i = 0U; i < group->count; ++i)
    {
        if (group->entries[i].driver == driver)
        {
            return 1;
        }
    }
    group->entries[group->count++].driver = driver;
    driver->in_group = 1U;
    driver->base.is_inside_animation = 1U;
    return 1;
}

void egui_spring_group_set_complete_cb(egui_spring_group_t *group,
                                      egui_spring_notify_cb_t callback, void *user_data)
{
    if (group != NULL)
    {
        group->complete_cb = callback;
        group->complete_user_data = user_data;
    }
}

void egui_spring_group_start(egui_spring_group_t *group)
{
    if (group != NULL)
    {
        egui_animation_start(&group->base);
    }
}

void egui_spring_group_pause(egui_spring_group_t *group)
{
    uint8_t i;
    if (group == NULL)
    {
        return;
    }
    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_pause(group->entries[i].driver);
    }
}

void egui_spring_group_resume(egui_spring_group_t *group)
{
    uint8_t i;
    if (group == NULL)
    {
        return;
    }
    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_resume(group->entries[i].driver);
    }
}

void egui_spring_group_stop(egui_spring_group_t *group, egui_spring_stop_mode_t mode)
{
    uint8_t i;
    if (group == NULL)
    {
        return;
    }
    for (i = 0U; i < group->count; ++i)
    {
        egui_spring_driver_stop(group->entries[i].driver, mode);
        if (group->entries[i].driver != NULL)
        {
            group->entries[i].driver->in_group = 0U;
            group->entries[i].driver->base.is_inside_animation = 0U;
        }
    }
    egui_animation_stop(&group->base);
    group->base.is_ended = 1U;
}

int egui_spring_group_is_rest(const egui_spring_group_t *group)
{
    uint8_t i;
    if (group == NULL)
    {
        return 1;
    }
    for (i = 0U; i < group->count; ++i)
    {
        if (!egui_spring_driver_is_rest(group->entries[i].driver))
        {
            return 0;
        }
    }
    return 1;
}

int egui_spring_group_is_running(const egui_spring_group_t *group)
{
    return group != NULL ? egui_animation_is_running((egui_animation_t *)&group->base) : 0;
}

/* ---- Sequential mixed animation chain ---- */

static void egui_spring_chain_finish(egui_spring_chain_t *chain)
{
    uint8_t i;
    egui_animation_stop(&chain->base);
    chain->base.is_ended = 1U;
    for (i = 0U; i < chain->count; ++i)
    {
        if (chain->steps[i].animation != NULL)
        {
            chain->steps[i].animation->is_inside_animation = 0U;
        }
    }
    egui_animation_notify_end(&chain->base);
    if (chain->complete_cb != NULL)
    {
        chain->complete_cb(chain, chain->complete_user_data);
    }
}

static void egui_spring_chain_on_start(egui_animation_t *self)
{
    egui_spring_chain_t *chain = (egui_spring_chain_t *)self;
    chain->current = 0U;
    chain->base.is_ended = 0U;
    if (chain->count == 0U)
    {
        chain->current = 1U;
    }
}

static void egui_spring_chain_update(egui_animation_t *self, uint32_t current_time)
{
    egui_spring_chain_t *chain = (egui_spring_chain_t *)self;

    for (;;)
    {
        egui_spring_chain_step_t *step;
        egui_animation_t *animation;

        if (chain->current >= chain->count)
        {
            if (!chain->base.is_ended)
            {
                egui_spring_chain_finish(chain);
            }
            return;
        }
        step = &chain->steps[chain->current];
        if (step->animation == NULL)
        {
            chain->current++;
            step = NULL;
            continue;
        }
        if (!step->started)
        {
            if (step->delay_ms > 0U)
            {
                if (!step->delay_started)
                {
                    step->delay_started = 1U;
                    step->delay_started_ms = current_time;
                }
                if ((current_time - step->delay_started_ms) < (uint32_t)step->delay_ms)
                {
                    return;
                }
            }
            step->started = 1U;
            step->animation->is_inside_animation = 1U;
            if (step->animation->target_view == NULL && chain->base.target_view != NULL)
            {
                step->animation->target_view = chain->base.target_view;
            }
            egui_animation_start(step->animation);
        }

        animation = step->animation;
        animation->api->update(animation, current_time);
        if (!animation->is_started)
        {
            return;
        }
        if (!chain->base.is_started)
        {
            chain->base.is_started = 1U;
            egui_animation_notify_start(self);
        }
        if (animation->is_running && !animation->is_ended)
        {
            return;
        }

        chain->current++;
        if (chain->current >= chain->count)
        {
            egui_spring_chain_finish(chain);
            return;
        }
    }
}

static const egui_animation_api_t egui_spring_chain_api = {
        .on_start = egui_spring_chain_on_start,
        .update = egui_spring_chain_update,
        .on_update = egui_spring_noop_on_update,
};

void egui_spring_chain_init(egui_spring_chain_t *chain)
{
    if (chain == NULL)
    {
        return;
    }
    memset(chain, 0, sizeof(*chain));
    egui_animation_init(&chain->base);
    chain->base.api = &egui_spring_chain_api;
}

int egui_spring_chain_add(egui_spring_chain_t *chain, egui_animation_t *animation,
                          uint16_t delay_ms)
{
    egui_spring_chain_step_t *step;

    if (chain == NULL || animation == NULL || chain->count >= EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS)
    {
        return 0;
    }
    if (animation->is_running)
    {
        egui_animation_stop(animation);
    }
    step = &chain->steps[chain->count++];
    memset(step, 0, sizeof(*step));
    step->animation = animation;
    step->delay_ms = delay_ms;
    animation->is_inside_animation = 1U;
    return 1;
}

void egui_spring_chain_set_complete_cb(egui_spring_chain_t *chain,
                                       egui_spring_notify_cb_t callback, void *user_data)
{
    if (chain != NULL)
    {
        chain->complete_cb = callback;
        chain->complete_user_data = user_data;
    }
}

void egui_spring_chain_start(egui_spring_chain_t *chain)
{
    uint8_t i;
    if (chain == NULL)
    {
        return;
    }
    for (i = 0U; i < chain->count; ++i)
    {
        chain->steps[i].started = 0U;
        chain->steps[i].delay_started = 0U;
    }
    egui_animation_start(&chain->base);
}

void egui_spring_chain_stop(egui_spring_chain_t *chain)
{
    uint8_t i;
    if (chain == NULL)
    {
        return;
    }
    for (i = 0U; i < chain->count; ++i)
    {
        if (chain->steps[i].animation != NULL)
        {
            egui_animation_stop(chain->steps[i].animation);
            chain->steps[i].animation->is_inside_animation = 0U;
            chain->steps[i].started = 0U;
            chain->steps[i].delay_started = 0U;
        }
    }
    egui_animation_stop(&chain->base);
    chain->base.is_ended = 1U;
}

int egui_spring_chain_is_running(const egui_spring_chain_t *chain)
{
    return chain != NULL ? egui_animation_is_running((egui_animation_t *)&chain->base) : 0;
}
#endif /* EGUI_SPRING_PHYSICS_ONLY */

#endif /* EGUI_CONFIG_FUNCTION_SPRING */
