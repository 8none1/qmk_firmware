// SPDX-License-Identifier: GPL-2.0-or-later
// "Direct" effect for VialRGB: shows the per-LED colours the host last sent (vialrgb.c).
// Adapted from vial-qmk quantum/rgb_matrix/animations/vialrgb_direct_anim.h.
RGB_MATRIX_EFFECT(VIALRGB_DIRECT)
#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS

extern hsv_t g_direct_mode_colors[RGB_MATRIX_LED_COUNT];

static bool VIALRGB_DIRECT(effect_params_t* params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);

    for (uint8_t i = led_min; i < led_max; i++) {
        rgb_t rgb = rgb_matrix_hsv_to_rgb(g_direct_mode_colors[i]);
        rgb_matrix_set_color(i, rgb.r, rgb.g, rgb.b);
    }
    return rgb_matrix_check_finished_leds(led_max);
}

#endif // RGB_MATRIX_CUSTOM_EFFECT_IMPLS
