#ifndef __HOME_CAMP_RES_H__
#define __HOME_CAMP_RES_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "image/egui_image_std.h"

#if EGUI_CONFIG_FUNCTION_IMAGE_FORMAT_RGB565 || EGUI_CONFIG_COLOR_DEPTH == 1

extern const egui_image_std_t home_camp_house;
extern const egui_image_std_t home_camp_fire1;
extern const egui_image_std_t home_camp_fire2;
extern const egui_image_std_t home_camp_fire3;
extern const egui_image_std_t home_camp_fire4;

#endif /* EGUI_CONFIG_FUNCTION_IMAGE_FORMAT_RGB565 */

#ifdef __cplusplus
}
#endif

#endif /* __HOME_CAMP_RES_H__ */
