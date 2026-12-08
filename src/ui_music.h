/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page on the screen: the spectrum of the music that music-rx
 * plays, from its levels file (levels.h). Each frequency band is a
 * green bar, the bass at the left and the treble at the right, with a
 * white cap at its recent peak. The bars turn red for a moment when a
 * packet was lost. A flat grey line shows while no stream plays or
 * music-rx is not running.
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
