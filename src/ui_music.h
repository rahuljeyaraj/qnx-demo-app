/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page: the music stream that music-rx receives over the
 * 10BASE-T1S bus and plays, and its counts, as music-rx's status file
 * has them (music_status.h).
 *
 * Called from the UI thread only.
 */

#ifndef UI_MUSIC_H
#define UI_MUSIC_H

#include "lvgl.h"
#include "music_status.h"

int ui_music_create(lv_obj_t *page);
void ui_music_show(const struct music_status *s);

#endif /* UI_MUSIC_H */
