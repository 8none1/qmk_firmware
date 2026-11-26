# VIA for remapping, plus a VialRGB handler on VIA's raw HID channel so OpenRGB can set
# individual LEDs (vialrgb.c, rgb_matrix_user.inc).
VIA_ENABLE = yes
RGB_MATRIX_CUSTOM_USER = yes
SRC += vialrgb.c
