/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * LVGL settings. Only the settings that differ from LVGL's defaults are
 * here; lv_conf_internal.h in LVGL gives every other one its default.
 */

#ifndef LV_CONF_H
#define LV_CONF_H

/* 32 bits a pixel, the format of the Screen window's buffers. */
#define LV_COLOR_DEPTH 32

/* The C library's allocator and string functions, not LVGL's own pool. */
#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

/* Only the UI thread calls LVGL, so LVGL needs no locks. */
#define LV_USE_OS LV_OS_NONE

/* The built-in Montserrat sizes the screen uses. */
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_40 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT	      &lv_font_montserrat_28

/* Warnings and errors go to the app's log (lv_log_register_print_cb). */
#define LV_USE_LOG    1
#define LV_LOG_LEVEL  LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 0

#endif /* LV_CONF_H */
