#include "gui/resources/home_sky_objects_res.h"

#if EGUI_CONFIG_COLOR_DEPTH == 1

#include "image/egui_image_mono1.h"

/*
 * Hand-authored native one-bit sky sprites.  These arrays are final pixels;
 * no colour master or decoder is present in the MONO1 build.
 */
static const uint8_t mono1_cloud_data[10U][3U] = {
        {0x00, 0x00, 0x00}, {0x01, 0x80, 0x00}, {0x03, 0xC0, 0x00}, {0x07, 0xE0, 0x00},
        {0x0F, 0xF0, 0x00}, {0x1F, 0xF8, 0x00}, {0x1F, 0xF8, 0x00}, {0x0F, 0xF0, 0x00},
        {0x07, 0xE0, 0x00}, {0x00, 0x00, 0x00},
};
static const uint8_t mono1_bird_data[8U][3U] = {
        {0x00, 0x00, 0x00}, {0x00, 0x00, 0x00}, {0x01, 0x02, 0x00}, {0x03, 0x86, 0x00},
        {0x06, 0xC0, 0x00}, {0x0C, 0x60, 0x00}, {0x00, 0x00, 0x00}, {0x00, 0x00, 0x00},
};

static const egui_image_mono1_info_t mono1_cloud_info = {
        .data = &mono1_cloud_data[0][0],
        .mask = NULL,
        .width = 24U,
        .height = 10U,
        .stride_bytes = 3U,
        .mode = EGUI_IMAGE_MONO1_STENCIL,
};
static const egui_image_mono1_info_t mono1_bird_info = {
        .data = &mono1_bird_data[0][0],
        .mask = NULL,
        .width = 24U,
        .height = 8U,
        .stride_bytes = 3U,
        .mode = EGUI_IMAGE_MONO1_STENCIL,
};

EGUI_IMAGE_SUB_DEFINE_CONST(egui_image_mono1_t, mono1_cloud, &mono1_cloud_info);
EGUI_IMAGE_SUB_DEFINE_CONST(egui_image_mono1_t, mono1_bird, &mono1_bird_info);

static const home_sky_asset_t mono1_cloud_asset = {
        .image = (const egui_image_std_t *)&mono1_cloud,
        .width = 24U,
        .height = 10U,
};
static const home_sky_asset_t mono1_bird_asset = {
        .image = (const egui_image_std_t *)&mono1_bird,
        .width = 24U,
        .height = 8U,
};

/*
 * Native one-bit scene sprites.  They intentionally use separate,
 * hand-authored shapes for the monochrome UI.  Keeping the same public
 * resource names lets the screen compose them without colour fallbacks.
 */
static const uint8_t mono1_scene_ground[1U] = {0xA5U};
static const uint8_t mono1_scene_bike[8U] = {0x18U, 0x24U, 0x42U, 0x7EU, 0x42U, 0x99U, 0xA5U, 0x00U};
static const uint8_t mono1_scene_house[8U] = {0x18U, 0x3CU, 0x7EU, 0xFFU, 0xDBU, 0xFFU, 0xE7U, 0x7EU};
static const uint8_t mono1_scene_fire[8U] = {0x18U, 0x3CU, 0x7EU, 0x5AU, 0xFFU, 0x7EU, 0x3CU, 0x18U};
static const egui_image_mono1_info_t mono1_scene_ground_info = {
        .data = mono1_scene_ground, .mask = NULL, .width = 8U, .height = 1U, .stride_bytes = 1U,
        .mode = EGUI_IMAGE_MONO1_OPAQUE_BINARY,
};
static const egui_image_mono1_info_t mono1_scene_bike_info = {
        .data = mono1_scene_bike, .mask = NULL, .width = 8U, .height = 8U, .stride_bytes = 1U,
        .mode = EGUI_IMAGE_MONO1_STENCIL,
};
static const egui_image_mono1_info_t mono1_scene_house_info = {
        .data = mono1_scene_house, .mask = NULL, .width = 8U, .height = 8U, .stride_bytes = 1U,
        .mode = EGUI_IMAGE_MONO1_STENCIL,
};
static const egui_image_mono1_info_t mono1_scene_fire_info = {
        .data = mono1_scene_fire, .mask = NULL, .width = 8U, .height = 8U, .stride_bytes = 1U,
        .mode = EGUI_IMAGE_MONO1_STENCIL,
};

#define EGUI_DEFINE_MONO1_SCENE_RESOURCE(_name, _info)                                                                                                         \
    extern const egui_image_mono1_t _name;                                                                                                                     \
    const egui_image_mono1_t _name = {.base = {.res = _info, .api = &egui_image_mono1_t_api_table}}

EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_grass, &mono1_scene_ground_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_grass0, &mono1_scene_ground_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_bike1, &mono1_scene_bike_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_bike2, &mono1_scene_bike_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_bike3, &mono1_scene_bike_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(qoi_scene_bike4, &mono1_scene_bike_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(home_camp_house, &mono1_scene_house_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(home_camp_fire1, &mono1_scene_fire_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(home_camp_fire2, &mono1_scene_fire_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(home_camp_fire3, &mono1_scene_fire_info);
EGUI_DEFINE_MONO1_SCENE_RESOURCE(home_camp_fire4, &mono1_scene_fire_info);

uint8_t home_sky_cloud_count(void)
{
    return 1U;
}

const home_sky_asset_t *home_sky_cloud_get(uint8_t index)
{
    return index == 0U ? &mono1_cloud_asset : NULL;
}

uint8_t home_sky_bird_count(void)
{
    return 1U;
}

const home_sky_asset_t *home_sky_bird_get(uint8_t index)
{
    return index == 0U ? &mono1_bird_asset : NULL;
}

#endif /* MONO1 */
