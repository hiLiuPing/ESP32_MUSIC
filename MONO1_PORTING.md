# EmbeddedGUI MONO1 implementation notes

MONO1 is selected at compile time:

```ini
build_flags = ... -DEGUI_CONFIG_COLOR_DEPTH=1
```

The PlatformIO environment for this firmware is:

```text
pio run -e mono1
```

## Pixel contract

- PFB memory contains one bit per pixel.
- Each row is padded to a byte boundary; bit 7 is the leftmost pixel.
- Logical 0 is dark/background. Logical 1 is bright/foreground.
- A tile is described by `egui_mono1_tile_t`; its stride is explicit.
- The display driver maps logical values to electrical/controller polarity.
  ST7305 raw bit 1 means black, therefore `st7305_mono1_blit()` writes
  `raw_black = !logical_on` and applies the existing physical rotation and
  4-by-2 controller packing.

For 384x168 with a 384x8, single-buffer PFB, the GUI PFB allocation is 384
bytes.  The ST7305 driver's 8064-byte controller shadow is separate.  The
monochrome animation self-test uses a 384x168 full-frame PFB (8064 bytes) so
the whole scene is rendered once per frame instead of replaying every
primitive for seven 8-line tiles.

## Native resources

The MONO1 build does not contain a runtime RGB-to-mono resource converter.
It rejects RGB565, RGB32, multi-bit alpha images, QOI, RLE, SVG, multi-bit
bitmap fonts and runtime TTF rasterization in `egui_config_validate.h`.

`egui_image_mono1_t` describes native packed images in three modes:

- `OPAQUE_BINARY`: each source bit chooses tone 0 or tone 1.
- `STENCIL`: bit 1 paints the requested foreground tone; bit 0 is unchanged.
- `MASKED_BINARY`: an A1 plane suppresses transparent pixels; visible pixels
  choose tone 0 or tone 1.

Scaling uses nearest-neighbor lookup.  Direct blits stay exact one-bit copies;
rotated images use inverse fixed-point mapping with a 2x2 output-pixel
coverage mask, then ordered dithering, so their edges move smoothly without
allocating a grayscale framebuffer.

## Refresh and animation timing

The MONO1 self-test enables EmbeddedGUI's on-screen performance monitor and
runs at 51 FPS.  The ST7305 high-power scan rate is configured to 51 Hz;
the controller's OSC register only provides 51 Hz or lower documented high
power rates.

The refresh timer alternates whole-millisecond intervals (19/20 ms for
51 FPS) while accumulating the fractional remainder.  This keeps the average
frame period at `1000 / 51 = 19.6078 ms` instead of drifting at a rounded
52.6 FPS.  The self-test page does not own a second refresh timer; every
rendered frame is sampled from one monotonic time axis.

The `mono1` PlatformIO environment uses `-O3`; the remaining application
environments keep PlatformIO's original optimization flags.  On the tested
ESP32-S3 at 240 MHz, the final self-test's per-frame work is at most 19 ms
across all 15 scenes, with an unconditional one-tick GUI delay so CPU0's IDLE
task can service the task watchdog.

MONO1 gradients use 16x16 ordered Bayer dithering between paint roles.
Horizontal, vertical, radial and angular gradients therefore remain
continuous on a one-bit panel instead of snapping at a color stop.

## Generating resources

The C99 resource generator is `tools/mono1_resource_gen.c`:

```text
mono1_resource_gen input.pbm output.c resource_name stencil|binary [mask.pbm]
```

It accepts authored PBM (P4) masters and emits final C bit arrays plus a
`.manifest` with dimensions, stride, mode and FNV-1a checksums.

The application generators are:

```text
python tools/generate_mono1_icons.py
python tools/generate_mono1_fonts.py
```

`generate_mono1_icons.py` produces 61 native 64x64 weather stencils.
`generate_mono1_fonts.py` produces final 1-bit Montserrat glyph masks and
`src/gui/resources/mono1_fonts.manifest`.  Multi-bit Montserrat objects are
not exported when color depth is 1.  The application Chinese font provider
loads the checked-in `heiti_1_*.bin` banks in MONO1 builds instead of the
4-bit banks.

`src/gui/resources/mono1_resources.c` contains hand-authored native one-bit
sky, ground, vehicle and camp sprites used by the monochrome home scene.

## Verification

The host-side ST7305 mapping test is pure C:

```text
gcc -std=c99 -Wall -Wextra -Werror -Iinclude test/test_st7305_mono1.c src/bsp/st7305_mono1.c -o test_st7305_mono1
test_st7305_mono1
```

It checks controller polarity, all four logical corners, storage dimensions
and preservation of unrelated controller bits during partial updates.

The implementation is CPU-side validated by the MONO1 and RGB565 PlatformIO
builds.  ST7305 glass output must still be checked on the physical
384x168 panel before release.
