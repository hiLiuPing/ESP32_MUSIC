# EmbeddedGUI Spring Animation

## Goal and compatibility

The Spring module adds a physical animation path alongside the existing Tween
engine. Tween timing, interpolation, animation sets, and existing completion
callbacks keep their current behavior. Spring objects are caller-owned and use
the Core animation queue; the module does not allocate memory dynamically.

The application enables the engine with `EGUI_CONFIG_FUNCTION_SPRING` and may
compile built-in widget motion with `EGUI_CONFIG_FUNCTION_SPRING_UI`. Widget
motion remains opt-in per widget instance. Both switches default to disabled
in EmbeddedGUI's library defaults. Color bindings are only available when the
display uses color channels; MONO1 uses position, size, scale, and alpha.

## Layers

1. `egui_spring_channel_t` is the view-independent scalar solver. It owns the
   current value, velocity, target, physical spec, and rest thresholds.
2. `egui_spring_driver_t` advances a channel from Core timestamps, applies
   values through a callback, and provides target tracking and lifecycle APIs.
3. `egui_spring_binding.*` adapts drivers to position, scale, alpha, size,
   color, and formatted counters. Setters are skipped when the quantized
   output has not changed.
4. Optional widgets configure drivers for button press/release, card
   visibility, menu selection, page movement, sliders, and number pickers.

Groups advance caller-owned drivers in parallel. Chains sequence Tween,
Spring, or Group animation nodes with optional delays. Keep every object alive
until it has been stopped or its completion callback has run.

## Physics and time

The public spec contains mass, stiffness, damping, initial response, position
rest tolerance, and velocity rest tolerance. Presets `SNAPPY`, `SMOOTH`,
`BOUNCY`, `GENTLE`, `PRESS`, `TOGGLE`, and `PAGE` are derived from LUMEN's
frequency, damping-ratio, and response values using `k = (2*pi*f)^2` and
`c = 4*pi*f*zeta` for unit mass.

At each Core timestamp, elapsed time is capped at 50 ms. The frame is split
into at least 240 Hz substeps, with more steps for stiff or heavily damped
springs. Integration is semi-implicit Euler. A channel settles only when both
position error and speed are below their thresholds, then snaps exactly to
its target. Q16.16 builds use saturating products and bounded state/target
velocity to prevent integer overflow; these limits are safety bounds for
extreme caller input.

Changing a target preserves current value and velocity. Pause preserves both
and resume resets the time baseline, so paused wall time is not integrated.
`FREEZE` stops at the current state; `SNAP` lands on the current target.
Completion is based on rest, not a fixed duration.

## Basic use

```c
egui_spring_spec_t spec;
egui_spring_driver_t spring;

egui_spring_spec_preset(EGUI_SPRING_PRESET_BOUNCY, &spec);
egui_spring_driver_init(&spring, &spec, EGUI_FLOAT_VALUE(0), EGUI_FLOAT_VALUE(1));
egui_animation_target_view_set(&spring.base, view);
egui_spring_driver_set_apply_cb(&spring, apply_position, context);
egui_spring_driver_retarget(&spring, EGUI_FLOAT_VALUE(120));

/* Later, including while it is moving: preserves velocity. */
egui_spring_driver_retarget(&spring, EGUI_FLOAT_VALUE(40));
```

If a spring is configured without a target view, bind it before calling
`egui_spring_driver_start()`. A target retarget auto-starts an idle driver
when it is already bound. Call `egui_spring_driver_stop()` before destroying
the target view or its owner.

## Widget integration

Widget APIs expose explicit opt-in configuration. Current built-in behavior:

- Button scale compresses on press and retargets to rest on release/cancel.
- Card visibility retargets its scale/alpha/position presentation.
- Menu selection moves and resizes the selection frame across item changes.
- `viewpage`, `viewpage_cache`, and the application page manager use spring
  retargeting for page transitions. Cached pages settle to the selected logical
  page, apply gesture velocity on release, and notify after settling.
- Slider and number picker preserve continuous display state while committing
  discrete values through the existing logical APIs.

Spring-driven widgets stop their drivers when disabling the feature and when
detaching from the window. Keep widget storage alive until detach completes.

## Validation and implementation status

`test/test_egui_spring_physics.c` exercises target retarget continuity, frame
clamping, variable frame-rate convergence, settling, impulse, and snap. Build
it as a host test with `EGUI_SPRING_PHYSICS_ONLY`, the EmbeddedGUI include
paths, and section garbage collection to discard unrelated inline canvas
helpers.

Implemented: scalar engine, Core driver, presets, bindings, Group/Chain
primitives, and widget/page integrations. Remaining before full plan
acceptance: lifecycle coverage for Core callbacks/groups/chains, shared
velocity-tracker integration across all gesture-driven widgets, complete widget
interaction tests, and RGB565/mono1 device validation. Group target providers
are resolved in a first pass before any child integrates, so group behavior
does not depend on child insertion order.

The MONO1 ST7305 path now coalesces dirty tile writes, uses a 60% area cutoff,
and expands partial windows to complete three-byte controller column groups so
edge bits remain intact. The Arduino fallback remains synchronous; explicit
`startPartialTransfer`, `isTransferBusy`, and `waitTransferComplete` hooks are
available for an ESP-IDF SPI DMA implementation after board SPI ownership is
confirmed. The performance overlay also reports spring channel and substep
counts and the maximum sampled frame work time.
