# Spring test pages and CPU profile

## Key-operated test menu

In MONO1 self-test mode, boot now opens `Spring Test Menu`. It uses the board's
three physical keys and runs without touch input:

- **Left / Right** move the menu or list selection. The menu highlight and list
  focus position use Spring retargeting, so repeated key presses preserve the
  current velocity.
- **Middle** opens an item or operates the focused control.
- **Long-press Left** returns from a demo to the menu.
- **Long-press Right** returns from the render-stress page to the Spring menu.

The demo screens cover a button press/release scale spring, a moving and
fading card, a keyboard-operated slider, a toggle, a selectable list with a
spring number counter, plus a physics screen for target changes, pause/resume,
and velocity inspection. The render-stress benchmark remains available as a
separate menu item.

The `MOTION TUNING` screen exposes the LUMEN token table. Center toggles
between token mode and raw mass, stiffness, damping, response, and rest value
editing. Double-click Center cycles global motion speed through 50%, 100%, and
150%; the solver still clamps the scaled frame delta to 50 ms.

## CPU cost analysis

The previous MONO1 test page returned `true` from its service callback on every
GUI loop. `gui_page_service()` treats that as a changed page and
`gui_page_render()` invalidates the full root view. With `EGUI_CONFIG_MAX_FPS`
set to 51, the result is a full-screen render and display flush on every frame,
even when the scene is static between animation samples.

The stress scene also does much more draw work per frame than a typical widget:
the mixed scene draws many shapes, the native-image scene rotates an icon, the
gradient scene recomputes several gradients, and the scene transition may draw
16 tall shutters. The full-height PFB avoids replaying every primitive for
multiple tiles, but each redraw still processes the whole 384x168 image and
flushes it to the panel. This render/flush work dominates the spring solver.

At a 51 Hz refresh target, the scalar solver normally performs about five
substeps per channel per frame (240 Hz base solver rate). Four active channels
therefore perform around twenty small integration steps per rendered frame.
The solver has no per-frame trigonometry, square roots, or heap allocation;
those calculations are limited to initialization. The performance overlay's
CPU figure is `render time + flush time` divided by the sample window, not total
FreeRTOS task CPU utilization.

The overlay now has microsecond stage counters for animation, layout, render,
and flush wait, plus tile count and dirty area or pixel averages. ESP32 supplies
`micros()` through the platform timer hook; platforms without that hook fall
back to millisecond timing converted to microseconds.

The Spring menu is event-driven while idle: its page service no longer
invalidates continuously, and running spring callbacks invalidate the view
only when a spring output changes. The heavy drawing benchmark is capped at
25 frames per second so it can still reveal rendering pressure without forcing
the board to spend every refresh interval redrawing the complex scene. Compare
the overlay's FPS and `render | flush` times between the menu, Spring demos,
and stress page to separate animation integration cost from rendering cost.

The list focus frame now invalidates the union of its previous and new local
rectangles. EmbeddedGUI's dirty-region collector then shrinks the PFB probe to
those rectangles, so the list animation can refresh a small block instead of
the full 384x168 screen. The page draw callback still paints its normal
background; the canvas clip means only the dirty tile is actually rasterized.
The Spring test page opts into page-managed dirty regions, so menu/list key
events do not trigger an extra full-view invalidation after their local regions
have already been submitted.

MONO1 widgets are compatible with the same widget APIs used by RGB565, but
their visual defaults need different values. RGB colors collapse to a one-bit
tone, and translucent colors are thresholded or Bayer dithered. A colored
theme with gray alpha can therefore make text and selection backgrounds look
speckled or low contrast. The application now uses the native generated 16px
MONO1 font as its default. The Spring menu's font gallery compares native 10,
12, 14, 16, 18, and 20px glyphs so the final system font size can be chosen on
the actual panel. Keep text and focus frames opaque black or white in MONO1;
reserve alpha and color transitions for images and decorative motion.
