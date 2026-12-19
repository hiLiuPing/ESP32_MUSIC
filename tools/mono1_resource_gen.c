/*
 * Offline generator for native EmbeddedGUI MONO1 image resources.
 *
 * Input is a binary PBM (P4) black/white master.  The generated C file
 * contains final packed pixels only.  No RGB samples or converter code are
 * linked into the firmware.
 *
 * Build:
 *   cc -std=c99 -Wall -Wextra -Werror tools/mono1_resource_gen.c -o mono1_resource_gen
 * Use:
 *   mono1_resource_gen input.pbm output.c resource_name stencil|binary [mask.pbm]
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_IMAGE_BYTES (1024U * 1024U)

typedef struct
{
    uint16_t width;
    uint16_t height;
    size_t source_stride;
    size_t output_stride;
    uint8_t pixels[MAX_IMAGE_BYTES];
} bitmap_t;

static void fail(const char *message)
{
    fprintf(stderr, "mono1_resource_gen: %s\n", message);
    exit(1);
}

static int pbm_token(FILE *file, char *out, size_t capacity)
{
    int ch;
    size_t used = 0;
    for (;;)
    {
        ch = fgetc(file);
        if (ch == '#')
        {
            while ((ch = fgetc(file)) != EOF && ch != '\n')
            {
            }
        }
        else if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n')
        {
            break;
        }
    }
    if (ch == EOF)
    {
        return 0;
    }
    while (ch != EOF && ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n')
    {
        if (used + 1 >= capacity)
        {
            return 0;
        }
        out[used++] = (char)ch;
        ch = fgetc(file);
    }
    out[used] = '\0';
    return used != 0;
}

static void read_pbm(const char *path, bitmap_t *bitmap, int invert_for_stencil)
{
    FILE *file = fopen(path, "rb");
    char token[32];
    unsigned long width;
    unsigned long height;
    size_t count;

    if (file == NULL)
    {
        fail("cannot open PBM input");
    }
    if (!pbm_token(file, token, sizeof(token)) || strcmp(token, "P4") != 0)
    {
        fail("input must be a binary PBM (P4)");
    }
    if (!pbm_token(file, token, sizeof(token)))
    {
        fail("missing PBM width");
    }
    width = strtoul(token, NULL, 10);
    if (!pbm_token(file, token, sizeof(token)))
    {
        fail("missing PBM height");
    }
    height = strtoul(token, NULL, 10);
    if (width == 0 || height == 0 || width > 65535UL || height > 65535UL)
    {
        fail("unsupported PBM dimensions");
    }

    bitmap->width = (uint16_t)width;
    bitmap->height = (uint16_t)height;
    bitmap->source_stride = (size_t)((width + 7UL) >> 3);
    bitmap->output_stride = bitmap->source_stride;
    count = bitmap->source_stride * (size_t)height;
    if (count > sizeof(bitmap->pixels))
    {
        fail("PBM exceeds generator size limit");
    }
    if (fread(bitmap->pixels, 1, count, file) != count)
    {
        fail("short PBM pixel data");
    }
    fclose(file);

    /*
     * PBM uses 1 for black.  In a stencil, bit 1 means "paint foreground",
     * so an authored black-on-white master needs inversion.  Binary opaque
     * images retain the source bit as the two logical tones.
     */
    if (invert_for_stencil)
    {
        size_t i;
        for (i = 0; i < count; ++i)
        {
            bitmap->pixels[i] = (uint8_t)~bitmap->pixels[i];
        }
    }

    if (bitmap->output_stride != bitmap->source_stride)
    {
        fail("internal stride mismatch");
    }
}

static uint32_t checksum(const uint8_t *data, size_t count)
{
    uint32_t hash = 2166136261U;
    size_t i;
    for (i = 0; i < count; ++i)
    {
        hash ^= data[i];
        hash *= 16777619U;
    }
    return hash;
}

static void emit_array(FILE *out, const char *name, const bitmap_t *bitmap)
{
    size_t count = bitmap->output_stride * bitmap->height;
    size_t i;
    fprintf(out, "static const uint8_t %s[%luU] = {\n", name, (unsigned long)count);
    for (i = 0; i < count; ++i)
    {
        if ((i & 15U) == 0)
        {
            fputs("        ", out);
        }
        fprintf(out, "0x%02XU%s%s", bitmap->pixels[i], i + 1U == count ? "" : ",", (i & 15U) == 15U ? "\n" : " ");
    }
    if ((count & 15U) != 0)
    {
        fputc('\n', out);
    }
    fputs("};\n", out);
}

int main(int argc, char **argv)
{
    bitmap_t pixels;
    bitmap_t mask;
    FILE *out;
    FILE *manifest;
    char manifest_path[1024];
    int stencil;
    int masked;

    if (argc != 5 && argc != 6)
    {
        fail("usage: mono1_resource_gen input.pbm output.c symbol stencil|binary [mask.pbm]");
    }
    stencil = strcmp(argv[4], "stencil") == 0;
    if (!stencil && strcmp(argv[4], "binary") != 0)
    {
        fail("mode must be stencil or binary");
    }
    read_pbm(argv[1], &pixels, stencil);
    masked = argc == 6;
    if (masked)
    {
        read_pbm(argv[5], &mask, 0);
        if (mask.width != pixels.width || mask.height != pixels.height)
        {
            fail("mask dimensions differ from image dimensions");
        }
    }
    if (strlen(argv[2]) + sizeof(".manifest") >= sizeof(manifest_path))
    {
        fail("output path too long");
    }
    strcpy(manifest_path, argv[2]);
    strcat(manifest_path, ".manifest");

    out = fopen(argv[2], "wb");
    if (out == NULL)
    {
        fail("cannot create C output");
    }
    fprintf(out, "/* Generated by tools/mono1_resource_gen.c. Do not edit. */\n");
    fprintf(out, "#include \"image/egui_image_mono1.h\"\n\n");
    emit_array(out, "mono1_data", &pixels);
    if (masked)
    {
        fputc('\n', out);
        emit_array(out, "mono1_mask", &mask);
    }
    fprintf(out, "\nstatic const egui_image_mono1_info_t %s_info = {\n", argv[3]);
    fprintf(out, "        .data = mono1_data,\n");
    fprintf(out, "        .mask = %s,\n", masked ? "mono1_mask" : "NULL");
    fprintf(out, "        .width = %uU,\n", (unsigned)pixels.width);
    fprintf(out, "        .height = %uU,\n", (unsigned)pixels.height);
    fprintf(out, "        .stride_bytes = %luU,\n", (unsigned long)pixels.output_stride);
    fprintf(out, "        .mode = EGUI_IMAGE_MONO1_%s,\n",
            masked ? "MASKED_BINARY" : (stencil ? "STENCIL" : "OPAQUE_BINARY"));
    fprintf(out, "};\n\nEGUI_IMAGE_SUB_DEFINE_CONST(egui_image_mono1_t, %s, &%s_info);\n", argv[3], argv[3]);
    if (fclose(out) != 0)
    {
        fail("failed to finish C output");
    }

    manifest = fopen(manifest_path, "wb");
    if (manifest == NULL)
    {
        fail("cannot create resource manifest");
    }
    fprintf(manifest, "format=MONO1_ROW_MSB\n");
    fprintf(manifest, "symbol=%s\nwidth=%u\nheight=%u\nstride=%lu\nmode=%s\n",
            argv[3], (unsigned)pixels.width, (unsigned)pixels.height, (unsigned long)pixels.output_stride,
            masked ? "masked_binary" : (stencil ? "stencil" : "opaque_binary"));
    fprintf(manifest, "data_fnv1a=%08X\n", (unsigned)checksum(pixels.pixels, pixels.output_stride * pixels.height));
    if (masked)
    {
        fprintf(manifest, "mask_fnv1a=%08X\n", (unsigned)checksum(mask.pixels, mask.output_stride * mask.height));
    }
    fclose(manifest);
    printf("generated %s (%ux%u, %lu bytes)\n", argv[2], (unsigned)pixels.width, (unsigned)pixels.height,
           (unsigned long)(pixels.output_stride * pixels.height));
    return 0;
}
