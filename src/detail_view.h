/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Render model for the per-station DETAIL screen ("Listen Stations" -> select a station).
 * Pure logic (no drawing, no libc): given a stored station, the radio's own position, and
 * the current time, it builds the text lines to draw. Shows decoded info + distance +
 * 8-point compass direction; NO raw lat/lon (per spec). Host-testable (test_detail.c).
 *
 * Layout (up to DV_LINES lines, each <= DV_COLS-1 visible chars):
 *   0: "<CALLSIGN>"                 (the station, bold/title row when drawn)
 *   1: "Heard MM-DD HH:MM  12x"  or  "Heard 5m ago  12x"   (time heard + packet count)
 *   2: "Dist 38 km NE  />"      or  "Dist --"              (distance+dir + APRS symbol chars)
 *   3: "Via <digi>"  or  "Direct"                  (last repeater heard via / heard direct;
 *                                                    colour-coded by the drawer: red Via/green Direct)
 *   4..: comment                                   (clean comment, wrapped across up to three lines)
 */
#ifndef DETAIL_VIEW_H
#define DETAIL_VIEW_H
#include "station.h"

/* DV_LINES = 7, matching the on-screen box (list uses header + 6 rows). Layout: callsign(+count),
 * heard-when, dist+dir, "Via/Direct", then the comment WORD-wrapped across the remaining lines.
 * The on-screen text column fits only ~14 glyphs (target.c XL=13/XW=129 px), so detail_view wraps
 * at CMT_VIS(14), not DV_COLS-1; a comment longer than (DV_LINES-4)*CMT_VIS chars is clipped on
 * screen (still stored in full). target.c has a _Static_assert that detailview_t fits its RAM slot. */
#define DV_LINES 7
#define DV_COLS  28

typedef struct {
    char line[DV_LINES][DV_COLS];
    int  nlines;                 /* number of populated lines (<= DV_LINES) */
} detailview_t;

/* Build the detail view for station g.
 *  have_own = 1 and (own_lat,own_lon) valid -> distance/direction are computed when the
 *  station also has a position (g->has_pos); otherwise the Dist line shows "--".
 *  `now` is the current seconds value (for relative age when no wall-clock was captured). */
/*  metric = 1 -> distance in km; metric = 0 -> distance in statute miles. */
void detailview_build(detailview_t *dv, const station_t *g,
                      int have_own, long own_lat, long own_lon, int metric, unsigned now);

#endif
