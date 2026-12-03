/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Render model for the "Listen Stations" list screen. Pure logic (no drawing, no libc):
 * given the station store + a scroll/selection state, it produces the header text and the
 * per-row text + symbol for the visible window, and handles up/down navigation with
 * scrolling. Host-testable; the firmware drawer (step 4b) draws the APRS symbol icon then
 * this text. VII-style row: "CALL-SSID        <date|age>".
 */
#ifndef LIST_VIEW_H
#define LIST_VIEW_H
#include "station.h"

#define LV_MAXROWS 6          /* most visible rows a screen can hold */
#define LV_ROWTXT  28         /* row text buffer size */

typedef struct {
    unsigned rows;            /* visible rows on screen (1..LV_MAXROWS) */
    unsigned top;             /* absolute index of the first visible row */
    unsigned sel;             /* absolute index of the selected station */
} listview_t;

/* initialise for a screen that shows `rows` rows (clamped to [1,LV_MAXROWS]). */
void listview_init(listview_t *v, unsigned rows);

/* clamp sel/top to the current store count (call after the store changes). */
void listview_clamp(listview_t *v, const stnstore_t *st);

/* move the selection down/up by one, scrolling the window to keep it visible. */
void listview_down(listview_t *v, const stnstore_t *st);
void listview_up(listview_t *v, const stnstore_t *st);

/* header line, e.g. "Listen Stations 1/8" (sel+1 / count); "Listen Stations 0/0" if empty. */
void listview_header(const listview_t *v, const stnstore_t *st, char *out, unsigned cap);

/* Fill one visible row i (0..rows-1). Returns 1 if a station occupies it (then out/stab/
 * scode/selected are set), 0 if the row is past the end (out[0]=0). `now` is the current
 * seconds value for age formatting. selected=1 iff this row is the selected one. */
int listview_row(const listview_t *v, const stnstore_t *st, unsigned i, unsigned now,
                 char *out, unsigned cap, unsigned char *stab, unsigned char *scode,
                 int *selected);

#endif
