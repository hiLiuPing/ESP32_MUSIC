#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "anim/egui_spring.h"

#if !EGUI_CONFIG_FUNCTION_SPRING
#error "Build this host test with EGUI_CONFIG_FUNCTION_SPRING enabled."
#endif

static egui_float_t f(float value)
{
    return EGUI_FLOAT_VALUE(value);
}

static float to_float(egui_float_t value)
{
#if EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    return value;
#else
    return (float)value / 65536.0f;
#endif
}

static egui_spring_channel_t make_channel(void)
{
    egui_spring_spec_t spec;
    egui_spring_channel_t channel;
    assert(egui_spring_spec_preset(EGUI_SPRING_PRESET_BOUNCY, &spec));
    egui_spring_channel_init(&channel, &spec, f(0.0f), f(1.0f));
    egui_spring_channel_set_target(&channel, f(100.0f));
    return channel;
}

static void test_retarget_preserves_state(void)
{
    egui_spring_channel_t channel = make_channel();
    egui_spring_channel_step(&channel, 16U);
    egui_spring_channel_step(&channel, 16U);
    {
        egui_float_t value = channel.value;
        egui_float_t velocity = channel.velocity;
        egui_spring_channel_set_target(&channel, f(-25.0f));
        assert(channel.value == value);
        assert(channel.velocity == velocity);
        assert(channel.target == f(-25.0f));
    }
}

static void test_frame_clamp_and_settle(void)
{
    egui_spring_channel_t long_frame = make_channel();
    egui_spring_channel_t capped_frame = make_channel();
    egui_spring_channel_step(&long_frame, 500U);
    egui_spring_channel_step(&capped_frame, 50U);
    assert(long_frame.value == capped_frame.value);
    assert(long_frame.velocity == capped_frame.velocity);

    for (unsigned i = 0; i < 1000U && !long_frame.rest; ++i)
    {
        egui_spring_channel_step(&long_frame, 17U);
    }
    if (!long_frame.rest)
    {
        printf("not settled: x=%f v=%f target=%f\n", to_float(long_frame.value),
               to_float(long_frame.velocity), to_float(long_frame.target));
        fflush(stdout);
    }
    assert(long_frame.rest);
    assert(long_frame.value == long_frame.target);
    assert(long_frame.velocity == f(0.0f));
}

static void test_variable_frame_rates_converge(void)
{
    egui_spring_channel_t fixed = make_channel();
    egui_spring_channel_t variable = make_channel();
    unsigned elapsed = 0U;
    while (elapsed < 1000U)
    {
        unsigned dt = elapsed % 3U == 0U ? 9U : (elapsed % 3U == 1U ? 16U : 23U);
        if (elapsed + dt > 1000U)
        {
            dt = 1000U - elapsed;
        }
        egui_spring_channel_step(&fixed, 10U);
        egui_spring_channel_step(&variable, dt);
        elapsed += dt;
    }
    assert(fabsf(to_float(fixed.value - variable.value)) < 1.0f);
    assert(fabsf(to_float(fixed.velocity - variable.velocity)) < 3.0f);
}

static void test_impulse_and_snap(void)
{
    egui_spring_channel_t channel = make_channel();
    egui_spring_channel_snap(&channel, f(12.0f));
    egui_spring_channel_impulse(&channel, f(40.0f));
    assert(!channel.rest);
    assert(channel.velocity == f(40.0f));
    egui_spring_channel_snap(&channel, f(7.0f));
    assert(channel.rest);
    assert(channel.value == f(7.0f));
    assert(channel.target == f(7.0f));
    assert(channel.velocity == f(0.0f));
}

static void test_damping_regimes_and_safety_bounds(void)
{
    const float damping_ratios[] = {0.35f, 1.0f, 1.8f};
    for (unsigned regime = 0; regime < sizeof(damping_ratios) / sizeof(damping_ratios[0]); ++regime)
    {
        egui_spring_spec_t spec;
        egui_spring_channel_t channel;
        spec.mass = f(1.0f);
        spec.stiffness = f(196.0f);
        spec.damping = f(2.0f * damping_ratios[regime] * 14.0f);
        spec.initial_response = f(0.0f);
        spec.rest_delta = f(0.1f);
        spec.rest_velocity = f(1.0f);
        egui_spring_channel_init(&channel, &spec, f(0.0f), f(1.0f));
        egui_spring_channel_set_target(&channel, f(250.0f));
        for (unsigned frame = 0; frame < 1000U && !channel.rest; ++frame)
        {
            egui_spring_channel_step(&channel, (frame % 4U == 0U) ? 33U : 13U);
            assert(isfinite(to_float(channel.value)));
            assert(isfinite(to_float(channel.velocity)));
        }
        assert(channel.rest);
        assert(channel.value == channel.target);
        assert(channel.velocity == f(0.0f));
    }

#if !EGUI_CONFIG_PERFORMANCE_USE_FLOAT
    {
        egui_spring_channel_t channel = make_channel();
        egui_spring_channel_set_target(&channel, f(16000.0f));
        egui_spring_channel_impulse(&channel, f(1000000.0f));
        for (unsigned frame = 0; frame < 2000U && !channel.rest; ++frame)
        {
            egui_spring_channel_step(&channel, 50U);
        }
        assert(channel.rest);
        assert(channel.value == f(16000.0f));
    }
#endif
}

static void test_motion_tokens_and_scale(void)
{
    egui_spring_spec_t spec;
    assert(egui_spring_spec_from_motion(EGUI_SPRING_MOTION_SNAPPY, &spec));
    assert(egui_spring_spec_from_motion(EGUI_SPRING_MOTION_WOBBLE, &spec));
    egui_spring_set_global_motion_scale(f(300.0f));
    assert(to_float(egui_spring_get_global_motion_scale()) > 299.0f);
    egui_spring_set_global_motion_scale(f(0.0f));
    assert(to_float(egui_spring_get_global_motion_scale()) >= 25.0f);
    egui_spring_set_global_motion_scale(f(100.0f));
}

int main(void)
{
    test_retarget_preserves_state();
    test_frame_clamp_and_settle();
    test_variable_frame_rates_converge();
    test_impulse_and_snap();
    test_damping_regimes_and_safety_bounds();
    test_motion_tokens_and_scale();
    puts("Spring physics tests passed");
    return 0;
}
