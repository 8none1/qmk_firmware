// SPDX-License-Identifier: GPL-2.0-or-later
// VialRGB on top of mainline VIA, so OpenRGB's "QMK VialRGB" controller can drive this keyboard.
// Adapted from vial-qmk (quantum/vialrgb.c, quantum/vial.c), which is based on qmk/qmk_firmware#13036.
//
// Only what OpenRGB uses is implemented: Vial's get_keyboard_id, and the VialRGB get/set commands.
// This is not a Vial keyboard: the Vial app's definition and unlock commands are not answered.
//
// Nothing here writes flash. set_mode uses the _noeeprom calls and direct_fastset fills a RAM buffer,
// so whatever the host sets is gone after a replug and the saved lighting comes back.
#include QMK_KEYBOARD_H
#include <string.h>
#include "raw_hid.h"
#include "via.h"

#define VIAL_PREFIX 0xFE // first byte of every Vial command
#define VIAL_GET_KEYBOARD_ID 0x00
#define VIAL_PROTOCOL_VERSION ((uint32_t)0x00000006)
#define VIALRGB_PROTOCOL_VERSION 1
#define VIAL_RAW_EPSIZE 32 // VIA and Vial packets are always 32 bytes
// Random, fixed: identifies this keyboard definition to Vial-aware hosts.
#define VIAL_KEYBOARD_UID {0x4B, 0x9D, 0x21, 0xE6, 0x7A, 0x03, 0xC8, 0x5F}

// Sub-commands of VIA's id_custom_get_value / id_custom_set_value. They start at 0x40, clear of VIA's
// own channel IDs (0 to 5), so VIA's lighting channel keeps working next to this.
enum { vialrgb_get_info = 0x40, vialrgb_get_mode = 0x41, vialrgb_get_supported = 0x42, vialrgb_get_number_leds = 0x43, vialrgb_get_led_info = 0x44 };
enum { vialrgb_set_mode = 0x41, vialrgb_direct_fastset = 0x42 };

typedef struct {
    uint16_t vialrgb_id;
    uint16_t qmk_id;
} vialrgb_supported_mode_t;

#include "vialrgb_effects.inc"

#define SUPPORTED_MODES_LENGTH (sizeof(supported_modes) / sizeof(*supported_modes))

hsv_t g_direct_mode_colors[RGB_MATRIX_LED_COUNT];

static uint16_t qmk_id_to_vialrgb_id(uint16_t id) {
    for (size_t i = 0; i < SUPPORTED_MODES_LENGTH; ++i) {
        if (supported_modes[i].qmk_id == id) return supported_modes[i].vialrgb_id;
    }
    return VIALRGB_EFFECT_OFF;
}

// Returns false for an ID this build does not have.
static bool vialrgb_id_to_qmk_id(uint16_t id, uint16_t *qmk_id) {
    for (size_t i = 0; i < SUPPORTED_MODES_LENGTH; ++i) {
        if (supported_modes[i].vialrgb_id == id) {
            *qmk_id = supported_modes[i].qmk_id;
            return true;
        }
    }
    return false;
}

// Supported effects (VialRGB IDs, ascending) greater than the ID in args; the rest is filled with 0xFF.
static void get_supported(uint8_t *args, uint8_t length) {
    uint16_t gt;
    memcpy(&gt, args, sizeof(gt));
    memset(args, 0xFF, length);
    for (size_t i = 0; i < SUPPORTED_MODES_LENGTH; ++i) {
        uint16_t id = supported_modes[i].vialrgb_id;
        if (id > gt && length >= sizeof(id)) {
            memcpy(args, &id, sizeof(id));
            length -= sizeof(id);
            args += sizeof(id);
        }
    }
}

// Row and column of the key an LED sits under, or 0xFF, 0xFF for an LED that is not under a key.
static void get_matrix_pos_for_led(uint16_t led, uint8_t *output) {
    output[0] = output[1] = 0xFF;
    for (uint8_t row = 0; row < MATRIX_ROWS; ++row) {
        for (uint8_t col = 0; col < MATRIX_COLS; ++col) {
            if (g_led_config.matrix_co[row][col] == led) {
                output[0] = row;
                output[1] = col;
                return;
            }
        }
    }
}

// args: index of the first LED (2 bytes), number of LEDs, then H, S, V for each.
static void fast_set_leds(const uint8_t *args, uint8_t length) {
    if (length < 3) return;
    uint16_t first_index = args[0] | (args[1] << 8);
    uint8_t  num_leds    = args[2];
    length -= 3;
    args += 3;
    if (num_leds * 3 > length) return;

    for (uint8_t i = 0; i < num_leds; ++i) {
        if (i + first_index >= RGB_MATRIX_LED_COUNT) break;
        uint8_t val                         = args[i * 3 + 2];
        g_direct_mode_colors[i + first_index].h = args[i * 3 + 0];
        g_direct_mode_colors[i + first_index].s = args[i * 3 + 1];
        g_direct_mode_colors[i + first_index].v = (val > RGB_MATRIX_MAXIMUM_BRIGHTNESS) ? RGB_MATRIX_MAXIMUM_BRIGHTNESS : val;
    }
}

static void vialrgb_get_value(uint8_t *data, uint8_t length) {
    uint8_t *args = &data[2];
    switch (data[1]) {
        case vialrgb_get_info:
            args[0] = VIALRGB_PROTOCOL_VERSION & 0xFF;
            args[1] = VIALRGB_PROTOCOL_VERSION >> 8;
            args[2] = RGB_MATRIX_MAXIMUM_BRIGHTNESS;
            break;
        case vialrgb_get_mode: {
            uint16_t id = rgb_matrix_is_enabled() ? qmk_id_to_vialrgb_id(rgb_matrix_get_mode()) : VIALRGB_EFFECT_OFF;
            args[0]     = id & 0xFF;
            args[1]     = id >> 8;
            args[2]     = rgb_matrix_get_speed();
            args[3]     = rgb_matrix_get_hue();
            args[4]     = rgb_matrix_get_sat();
            args[5]     = rgb_matrix_get_val();
            break;
        }
        case vialrgb_get_supported:
            get_supported(args, length - 2);
            break;
        case vialrgb_get_number_leds:
            args[0] = RGB_MATRIX_LED_COUNT & 0xFF;
            args[1] = RGB_MATRIX_LED_COUNT >> 8;
            break;
        case vialrgb_get_led_info: {
            uint16_t led = args[0] | (args[1] << 8);
            if (led >= RGB_MATRIX_LED_COUNT) return;
            args[0] = g_led_config.point[led].x;
            args[1] = g_led_config.point[led].y;
            args[2] = g_led_config.flags[led];
            get_matrix_pos_for_led(led, &args[3]);
            break;
        }
    }
}

static void vialrgb_set_value(uint8_t *data, uint8_t length) {
    uint8_t *args = &data[2];
    switch (data[1]) {
        case vialrgb_set_mode: {
            uint16_t id = args[0] | (args[1] << 8);
            uint16_t qmk_id;
            if (id == VIALRGB_EFFECT_OFF) {
                rgb_matrix_disable_noeeprom();
            } else if (vialrgb_id_to_qmk_id(id, &qmk_id)) {
                rgb_matrix_enable_noeeprom();
                rgb_matrix_mode_noeeprom(qmk_id);
            } else {
                return; // not an effect this build has: leave the lighting as it is
            }
            rgb_matrix_set_speed_noeeprom(args[2]);
            rgb_matrix_sethsv_noeeprom(args[3], args[4], args[5]);
            break;
        }
        case vialrgb_direct_fastset:
            fast_set_leds(args, length - 2);
            break;
    }
}

// VIA calls this first for every raw HID packet. Returning true means the packet was handled and
// answered here; false hands it to VIA.
bool via_command_kb(uint8_t *data, uint8_t length) {
    if (length != VIAL_RAW_EPSIZE) return false;

    switch (data[0]) {
        case VIAL_PREFIX:
            if (data[1] != VIAL_GET_KEYBOARD_ID) return false;
            {
                // Reply layout (vial-qmk vial.c): protocol version, keyboard UID, flags. Flag bit 0: VialRGB.
                const uint8_t uid[] = VIAL_KEYBOARD_UID;
                memset(data, 0, length);
                data[0] = VIAL_PROTOCOL_VERSION & 0xFF;
                data[1] = (VIAL_PROTOCOL_VERSION >> 8) & 0xFF;
                data[2] = (VIAL_PROTOCOL_VERSION >> 16) & 0xFF;
                data[3] = (VIAL_PROTOCOL_VERSION >> 24) & 0xFF;
                memcpy(&data[4], uid, sizeof(uid));
                data[12] = 1;
            }
            break;
        case id_custom_get_value:
            if (data[1] < vialrgb_get_info || data[1] > vialrgb_get_led_info) return false;
            vialrgb_get_value(data, length);
            break;
        case id_custom_set_value:
            if (data[1] != vialrgb_set_mode && data[1] != vialrgb_direct_fastset) return false;
            vialrgb_set_value(data, length);
            break;
        default:
            return false;
    }
    raw_hid_send(data, length);
    return true;
}
