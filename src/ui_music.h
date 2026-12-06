/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page on the screen: a waveform of the music that music-rx
 * plays, from its levels file (levels.h). The newest sound comes in at
 * the right, so the wave moves to the left. It is green while music
 * plays, with a red bar where a packet was lost, and a flat grey line
 * while no stream plays or music-rx is not running.
 *
 * Called from the UI thread only.
 */

#ifndef UI_MUSIC_H
#define UI_MUSIC_H

#include "levels.h"
#include "lvgl.h"

int ui_music_create(lv_obj_t *page);
void ui_music_show(const struct levels_view *v);

#endif /* UI_MUSIC_H */
