#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

/* On the S3, leave DMA-capable SRAM for I2S while Wi-Fi and TLS are active. */
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_STRING    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_BUILTIN
#if defined(ARDUINO_ARCH_ESP32)
#define LV_MEM_SIZE             (48 * 1024U)
/* LVGL 9.2 TLSF derives its largest valid pool from both values. */
#define LV_MEM_POOL_EXPAND_SIZE (176 * 1024U)
#else
#define LV_MEM_SIZE             (128 * 1024U)
#endif

#define LV_DEF_REFR_PERIOD      16
#define LV_DPI_DEF              160

#define LV_USE_LOG              0

/* Fonts */
#define LV_FONT_MONTSERRAT_12   1
#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_16   1
#define LV_FONT_MONTSERRAT_20   1
#define LV_FONT_MONTSERRAT_24   1
#define LV_FONT_MONTSERRAT_28   1
#define LV_FONT_MONTSERRAT_48   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_14

/* Widgets used by AgentPet UI */
#define LV_USE_ARC              1
#define LV_USE_BAR              1
#define LV_USE_BUTTON           1
#define LV_USE_LABEL            1
#define LV_USE_TILEVIEW         1

/* Themes */
#define LV_USE_THEME_DEFAULT    1
#define LV_THEME_DEFAULT_DARK   0

#endif /* LV_CONF_H */
