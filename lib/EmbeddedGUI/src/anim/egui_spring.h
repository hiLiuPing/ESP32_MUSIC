#ifndef _EGUI_SPRING_H_
#define _EGUI_SPRING_H_

#include "config/egui_config.h"

#if EGUI_CONFIG_FUNCTION_SPRING

#include "anim/egui_animation.h"
#include "core/egui_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum egui_spring_preset
{
    EGUI_SPRING_PRESET_SNAPPY = 0,
    EGUI_SPRING_PRESET_SMOOTH,
    EGUI_SPRING_PRESET_BOUNCY,
    EGUI_SPRING_PRESET_GENTLE,
    EGUI_SPRING_PRESET_PRESS,
    EGUI_SPRING_PRESET_TOGGLE,
    EGUI_SPRING_PRESET_PAGE,
    EGUI_SPRING_PRESET_COUNT
} egui_spring_preset_t;

typedef enum egui_spring_motion_id
{
    EGUI_SPRING_MOTION_SNAPPY = 0,
    EGUI_SPRING_MOTION_CAROUSEL,
    EGUI_SPRING_MOTION_SMOOTH,
    EGUI_SPRING_MOTION_FOLLOW,
    EGUI_SPRING_MOTION_BOUNCY,
    EGUI_SPRING_MOTION_TOGGLE,
    EGUI_SPRING_MOTION_GENTLE,
    EGUI_SPRING_MOTION_ZOOM,
    EGUI_SPRING_MOTION_PRESS,
    EGUI_SPRING_MOTION_WOBBLE,
    EGUI_SPRING_MOTION_EXIT,
    EGUI_SPRING_MOTION_VU_ATTACK,
    EGUI_SPRING_MOTION_VU_RELEASE,
    EGUI_SPRING_MOTION_PLATTER,
    EGUI_SPRING_MOTION_COUNT
} egui_spring_motion_id_t;

typedef enum egui_spring_stop_mode
{
    EGUI_SPRING_STOP_FREEZE = 0,
    EGUI_SPRING_STOP_SNAP,
} egui_spring_stop_mode_t;

/**
 * Physical description of a spring.  The same units are used regardless of
 * whether quality, stiffness and damping describe a pixel, alpha value, scale
 * factor or color channel.
 */
typedef struct egui_spring_spec
{
    egui_float_t mass;
    egui_float_t stiffness;
    egui_float_t damping;
    egui_float_t initial_response;
    egui_float_t rest_delta;    /* pixels at pixels_per_unit == 1 */
    egui_float_t rest_velocity; /* pixels/second at pixels_per_unit == 1 */
} egui_spring_spec_t;

/** Mutable scalar physics state.  Pure host tests can drive this directly. */
typedef struct egui_spring_channel
{
    egui_spring_spec_t spec;
    egui_float_t value;
    egui_float_t velocity;
    egui_float_t target;
    egui_float_t previous_target;
    egui_float_t alpha; /* stiffness / mass */
    egui_float_t beta;  /* damping / mass */
    egui_float_t gamma; /* initial_response * damping / (2 * mass) */
    egui_float_t rest_delta;
    egui_float_t rest_velocity;
    uint16_t solver_hz;
    uint8_t initialized;
    uint8_t active;
    uint8_t rest;
} egui_spring_channel_t;

typedef struct egui_spring_driver egui_spring_driver_t;

/** Called whenever the physical output changes. */
typedef void (*egui_spring_apply_cb_t)(egui_spring_driver_t *driver, egui_float_t value, void *user_data);
/** Called once when the spring naturally settles, or when a group settles. */
typedef void (*egui_spring_complete_cb_t)(egui_spring_driver_t *driver, void *user_data);
/** Completion callback for group and chain owners. */
typedef void (*egui_spring_notify_cb_t)(void *owner, void *user_data);
/** Return non-zero and write a new target to implement dynamic target tracking. */
typedef int (*egui_spring_target_provider_t)(egui_spring_driver_t *driver, egui_float_t *target, void *user_data);

/** Core-scheduled scalar spring. */
struct egui_spring_driver
{
    egui_animation_t base;
    egui_spring_channel_t channel;
    egui_spring_apply_cb_t apply_cb;
    void *apply_user_data;
    egui_spring_complete_cb_t complete_cb;
    void *complete_user_data;
    egui_spring_target_provider_t target_provider;
    void *target_user_data;
    uint32_t last_timestamp_ms;
    egui_float_t emitted_value;
    uint8_t has_timestamp : 1;
    uint8_t emitted_valid : 1;
    uint8_t paused : 1;
    uint8_t in_group : 1;
    uint8_t motion_valid : 1;
    egui_spring_motion_id_t motion_id;
};

typedef struct egui_spring_group_entry
{
    egui_spring_driver_t *driver;
} egui_spring_group_entry_t;

/** Parallel spring group.  Children are owned by the caller and advance with one timestamp. */
typedef struct egui_spring_group
{
    egui_animation_t base;
    egui_spring_group_entry_t entries[EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN];
    uint8_t count;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_group_t;

typedef struct egui_spring_chain_step
{
    egui_animation_t *animation;
    uint16_t delay_ms;
    uint32_t delay_started_ms;
    uint8_t started : 1;
    uint8_t delay_started : 1;
} egui_spring_chain_step_t;

/** Sequential chain accepting Tween, Spring and Spring Group animation nodes. */
typedef struct egui_spring_chain
{
    egui_animation_t base;
    egui_spring_chain_step_t steps[EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS];
    uint8_t count;
    uint8_t current;
    egui_spring_notify_cb_t complete_cb;
    void *complete_user_data;
} egui_spring_chain_t;

/* ---- Specs and pure scalar physics ---- */

/** Fill a spec with one of the LUMEN-derived physical presets. */
int egui_spring_spec_preset(egui_spring_preset_t preset, egui_spring_spec_t *out_spec);
int egui_spring_spec_from_motion(egui_spring_motion_id_t motion, egui_spring_spec_t *out_spec);
void egui_spring_set_global_motion_scale(egui_float_t scale_percent);
egui_float_t egui_spring_get_global_motion_scale(void);
/** Reset and read the cheap per-frame solver counters used by the perf overlay. */
void egui_spring_stats_begin_frame(void);
void egui_spring_stats_get(uint32_t *channel_count, uint32_t *substep_count);
/** Clamp invalid values to safe solver ranges and return non-zero when changed. */
int egui_spring_spec_sanitize(const egui_spring_spec_t *input, egui_spring_spec_t *output);
/** Initialize a channel at rest. pixels_per_unit converts the pixel-based rest thresholds. */
void egui_spring_channel_init(egui_spring_channel_t *channel, const egui_spring_spec_t *spec,
                              egui_float_t initial_value, egui_float_t pixels_per_unit);
/** Replace dynamics while preserving value and velocity. */
int egui_spring_channel_set_spec(egui_spring_channel_t *channel, const egui_spring_spec_t *spec,
                                 egui_float_t pixels_per_unit);
/** Change target without resetting value, velocity or elapsed state. */
void egui_spring_channel_set_target(egui_spring_channel_t *channel, egui_float_t target);
/** Set value and target and clear velocity. */
void egui_spring_channel_snap(egui_spring_channel_t *channel, egui_float_t value);
/** Add an instantaneous velocity impulse in output-units per second. */
void egui_spring_channel_impulse(egui_spring_channel_t *channel, egui_float_t velocity_delta);
/**
 * Integrate one frame in milliseconds.  Returns the new rest flag.
 * The frame is split into bounded integer substeps.
 */
int egui_spring_channel_step(egui_spring_channel_t *channel, uint32_t dt_ms);

/* ---- Core-scheduled driver ---- */

void egui_spring_driver_init(egui_spring_driver_t *driver, const egui_spring_spec_t *spec,
                             egui_float_t initial_value, egui_float_t pixels_per_unit);
void egui_spring_driver_set_apply_cb(egui_spring_driver_t *driver, egui_spring_apply_cb_t callback,
                                     void *user_data);
void egui_spring_driver_set_complete_cb(egui_spring_driver_t *driver,
                                        egui_spring_complete_cb_t callback, void *user_data);
void egui_spring_driver_set_target_provider(egui_spring_driver_t *driver,
                                            egui_spring_target_provider_t provider, void *user_data);
void egui_spring_driver_set_motion(egui_spring_driver_t *driver, egui_spring_motion_id_t motion);
void egui_spring_driver_retarget(egui_spring_driver_t *driver, egui_float_t target);
void egui_spring_driver_snap(egui_spring_driver_t *driver, egui_float_t value);
void egui_spring_driver_impulse(egui_spring_driver_t *driver, egui_float_t velocity_delta);
void egui_spring_driver_start(egui_spring_driver_t *driver);
void egui_spring_driver_pause(egui_spring_driver_t *driver);
void egui_spring_driver_resume(egui_spring_driver_t *driver);
void egui_spring_driver_stop(egui_spring_driver_t *driver, egui_spring_stop_mode_t mode);
int egui_spring_driver_is_running(const egui_spring_driver_t *driver);
int egui_spring_driver_is_paused(const egui_spring_driver_t *driver);
int egui_spring_driver_is_rest(const egui_spring_driver_t *driver);
egui_float_t egui_spring_driver_get_value(const egui_spring_driver_t *driver);
egui_float_t egui_spring_driver_get_velocity(const egui_spring_driver_t *driver);
egui_float_t egui_spring_driver_get_target(const egui_spring_driver_t *driver);

/* ---- Parallel group ---- */

void egui_spring_group_init(egui_spring_group_t *group);
/** Add a driver.  Add upstream/primary drivers before followers that read their output. */
int egui_spring_group_add(egui_spring_group_t *group, egui_spring_driver_t *driver);
void egui_spring_group_set_complete_cb(egui_spring_group_t *group,
                                      egui_spring_notify_cb_t callback, void *user_data);
void egui_spring_group_start(egui_spring_group_t *group);
void egui_spring_group_pause(egui_spring_group_t *group);
void egui_spring_group_resume(egui_spring_group_t *group);
void egui_spring_group_stop(egui_spring_group_t *group, egui_spring_stop_mode_t mode);
int egui_spring_group_is_rest(const egui_spring_group_t *group);
int egui_spring_group_is_running(const egui_spring_group_t *group);

/* ---- Sequential mixed animation chain ---- */

void egui_spring_chain_init(egui_spring_chain_t *chain);
int egui_spring_chain_add(egui_spring_chain_t *chain, egui_animation_t *animation,
                          uint16_t delay_ms);
void egui_spring_chain_set_complete_cb(egui_spring_chain_t *chain,
                                       egui_spring_notify_cb_t callback, void *user_data);
void egui_spring_chain_start(egui_spring_chain_t *chain);
void egui_spring_chain_stop(egui_spring_chain_t *chain);
int egui_spring_chain_is_running(const egui_spring_chain_t *chain);

/* ---- Internal animation API callbacks shared by wrappers ---- */

void egui_spring_driver_advance(egui_spring_driver_t *driver, uint32_t timestamp_ms);

#ifdef __cplusplus
}
#endif

#endif /* EGUI_CONFIG_FUNCTION_SPRING */

#endif /* _EGUI_SPRING_H_ */
