#ifndef _EGUI_CONFIG_ANIM_DEFAULT_H_
#define _EGUI_CONFIG_ANIM_DEFAULT_H_

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Animation feature switches ---- */

/**
 * Animation delay.
 * When enabled, egui_animation_t gains a delay_ms field.
 */
#ifndef EGUI_CONFIG_FUNCTION_ANIM_DELAY
#define EGUI_CONFIG_FUNCTION_ANIM_DELAY 0
#endif

/**
 * Animation on-complete callback.
 * When enabled, egui_animation_t gains on_complete_cb + on_complete_user_data.
 */
#ifndef EGUI_CONFIG_FUNCTION_ANIM_COMPLETE_CB
#define EGUI_CONFIG_FUNCTION_ANIM_COMPLETE_CB 0
#endif

/**
 * Animation pause/resume.
 * When enabled, egui_animation_t gains is_paused + pause_elapsed fields.
 */
#ifndef EGUI_CONFIG_FUNCTION_ANIM_PAUSE_RESUME
#define EGUI_CONFIG_FUNCTION_ANIM_PAUSE_RESUME 0
#endif

/**
 * Animation timeline entry capacity.
 * Used by egui_animation_timeline_t when EGUI_CONFIG_FUNCTION_ANIM_DELAY is enabled.
 */
#ifndef EGUI_CONFIG_ANIM_TIMELINE_MAX_ENTRIES
#define EGUI_CONFIG_ANIM_TIMELINE_MAX_ENTRIES 8
#endif

/**
 * LUMEN-style physical spring animation engine.
 * Disabled by default so applications that do not use springs pay no RAM or
 * flash cost.
 */
#ifndef EGUI_CONFIG_FUNCTION_SPRING
#define EGUI_CONFIG_FUNCTION_SPRING 0
#endif

/**
 * Built-in widget spring interactions.  Widgets still opt in per instance;
 * this switch only compiles their motion state and setters.
 */
#ifndef EGUI_CONFIG_FUNCTION_SPRING_UI
#define EGUI_CONFIG_FUNCTION_SPRING_UI 0
#endif

/** Base integration rate; high stiffness may increase the substep count. */
#ifndef EGUI_CONFIG_SPRING_SUBSTEP_HZ
#define EGUI_CONFIG_SPRING_SUBSTEP_HZ 240
#endif

/** Longest frame delta fed to the solver, in milliseconds. */
#ifndef EGUI_CONFIG_SPRING_MAX_DT_MS
#define EGUI_CONFIG_SPRING_MAX_DT_MS 50
#endif

/** Bounded child capacity for a parallel spring group. */
#ifndef EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN
#define EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN 8
#endif

/** Bounded step capacity for a mixed Tween/Spring/Group animation chain. */
#ifndef EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS
#define EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS 8
#endif

/**
 * LUMEN-style physical spring animation engine.
 * Disabled by default so applications that do not use springs pay no RAM or
 * flash cost.
 */
#ifndef EGUI_CONFIG_FUNCTION_SPRING
#define EGUI_CONFIG_FUNCTION_SPRING 0
#endif

/**
 * Built-in widget spring interactions.  Widgets still opt in per instance;
 * this switch only compiles their motion state and setters.
 */
#ifndef EGUI_CONFIG_FUNCTION_SPRING_UI
#define EGUI_CONFIG_FUNCTION_SPRING_UI 0
#endif

/** Base integration rate; high stiffness may increase the substep count. */
#ifndef EGUI_CONFIG_SPRING_SUBSTEP_HZ
#define EGUI_CONFIG_SPRING_SUBSTEP_HZ 240
#endif

/** Longest frame delta fed to the solver, in milliseconds. */
#ifndef EGUI_CONFIG_SPRING_MAX_DT_MS
#define EGUI_CONFIG_SPRING_MAX_DT_MS 50
#endif

/** Bounded child capacity for a parallel spring group. */
#ifndef EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN
#define EGUI_CONFIG_SPRING_GROUP_MAX_CHILDREN 8
#endif

/** Bounded step capacity for a mixed Tween/Spring/Group animation chain. */
#ifndef EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS
#define EGUI_CONFIG_SPRING_CHAIN_MAX_STEPS 8
#endif

#ifdef __cplusplus
}
#endif

#endif /* _EGUI_CONFIG_ANIM_DEFAULT_H_ */
