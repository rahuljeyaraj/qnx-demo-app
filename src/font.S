/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The font of the screen's text, built into the program: Montserrat
 * Medium from LVGL's tree (SIL Open Font License 1.1), which LVGL's
 * TinyTTF draws at any size (ui.c). The path is from the repository's
 * top, where make runs.
 */

	.section .rodata
	.balign 4
	.global ui_ttf
	.global ui_ttf_end
ui_ttf:
	.incbin "ext/lvgl/scripts/built_in_font/Montserrat-Medium.ttf"
ui_ttf_end:
	.byte 0
