/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Per-station detail screen model. Freestanding (no libc). See detail_view.h. */
#include "detail_view.h"
#include "dist.h"

/* Visible characters that fit the on-screen text column (target.c XL=13 + XW=129 px at FONT_SM
 * is ~14 fixed-width glyphs; confirmed on-device: a 14-char line filled the width and the 15th
 * clipped). Comment word-wrap and the header lines stay within this. */
#define CMT_VIS 14

/* --- tiny freestanding text helpers (bounded to a line end) --- */
static char *s_cpy(char *d, const char *s, char *end)
{
    while (*s && d < end) *d++ = *s++;
    return d;
}

static char *s_num(char *d, unsigned v, unsigned width, char *end)
{
    char t[10]; unsigned n = 0, pad;
    if (v == 0) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    for (pad = (width > n) ? width - n : 0; pad && d < end; pad--) *d++ = '0';
    while (n > 0 && d < end) *d++ = t[--n];
    return d;
}

static void put_when(char *out, const station_t *g, unsigned now, unsigned cap)
{
    char *d = out, *end = out + (cap ? cap - 1 : 0);
    if (end > out + CMT_VIS) end = out + CMT_VIS;  /* never exceed the visible screen width */
    if (g->year) {                                /* captured wall-clock: "MM-DD HH:MM" (fits ~14) */
        d = s_num(d, g->mon, 2, end);  if (d < end) *d++ = '-';
        d = s_num(d, g->day, 2, end);  if (d < end) *d++ = ' ';
        d = s_num(d, g->hour, 2, end); if (d < end) *d++ = ':';
        d = s_num(d, g->min, 2, end);
    } else {                                      /* relative age "Heard <n>s/m/h/d ago" */
        unsigned age = (now >= g->last_seen) ? now - g->last_seen : 0;
        char unit = 's'; unsigned val = age;
        if (age >= 86400) { val = age / 86400; unit = 'd'; }
        else if (age >= 3600) { val = age / 3600; unit = 'h'; }
        else if (age >= 60) { val = age / 60; unit = 'm'; }
        d = s_cpy(d, "Heard ", end);
        d = s_num(d, val, 0, end);
        if (d < end) *d++ = unit;
        d = s_cpy(d, " ago", end);
    }
    *d = 0;
}

/* "Dist 38 km NE" / "Dist 7 km N" / "Dist <1 km" / "Dist --" */
static void put_dist(char *out, const station_t *g, int have_own,
                     long own_lat, long own_lon, int metric, unsigned cap)
{
    char *d = out, *end = out + (cap ? cap - 1 : 0);
    d = s_cpy(d, "Dist ", end);
    if (end > out + CMT_VIS) end = out + CMT_VIS;    /* never exceed the visible screen width */
    if (!have_own || !g->has_pos) { d = s_cpy(d, "--", end); *d = 0; return; }
    {
        unsigned long m = (unsigned long)dist_m(own_lat, own_lon, g->lat, g->lon);
        int b = bearing8(own_lat, own_lon, g->lat, g->lon);
        /* metric -> whole km; imperial -> whole statute miles. 1 mi = 1609.344 m = 201168/125 m,
         * so mi = round(m*125/201168). dist_m can reach ~4e7 m, so m*125 would overflow 32 bits:
         * split via quotient/remainder (no 64-bit divide, no overflow, exact 1609.344 ratio). */
        long val;
        if (metric) {
            /* round(m/1000) without an (m+500) that could overflow near UINT32_MAX (dist_m is far
             * below that in practice, but keep it provably overflow-safe like the miles path). */
            val = (long)(m / 1000UL + (m % 1000UL + 500UL) / 1000UL);
        } else {
            unsigned long q = m / 201168UL, r = m % 201168UL;
            val = (long)(q * 125UL + (r * 125UL + 100584UL) / 201168UL);
        }
        const char *u = metric ? "km" : "mi";      /* no leading space: keeps 4-digit dist in ~14 cols */
        if (val == 0) {
            d = s_cpy(d, metric ? "<1km" : "<1mi", end);
        } else {
            d = s_num(d, (unsigned)val, 0, end);
            d = s_cpy(d, u, end);
        }
        if (b >= 0) { if (d < end) *d++ = ' '; d = s_cpy(d, dir8_name(b), end); }
    }
    *d = 0;
}

void detailview_build(detailview_t *dv, const station_t *g,
                      int have_own, long own_lat, long own_lon, int metric, unsigned now)
{
    int i;
    char *d, *end;
    for (i = 0; i < DV_LINES; i++) dv->line[i][0] = 0;

    /* The on-screen text column (target.c XL=13, XW=129 px, FONT_SM) fits only ~14 fixed-width
     * glyphs, so every line must stay within CMT_VIS visible chars or the firmware text primitive
     * clips it at the right edge (it does NOT wrap). We lay the detail out to that real width and
     * word-wrap the comment, instead of the old 27-char assumption that clipped on-device. */

    /* 0: callsign, with the packet count appended when heard more than once ("  Nx", or "  99+"
     * when over 99). Bounded to the visible width so a long callsign can't push it off-screen. */
    { d = dv->line[0]; end = d + CMT_VIS; d = s_cpy(d, g->call, end);
      if (g->count > 1) {
          if (d < end) *d++ = ' ';
          if (d < end) *d++ = ' ';
          if (g->count > 99) { d = s_cpy(d, "99+", end); }
          else { d = s_num(d, g->count, 0, end); if (d < end) *d++ = 'x'; }
      }
      *d = 0; }
    /* 1: heard when (relative/clock); no count fold - it would overflow the ~14-char line */
    put_when(dv->line[1], g, now, DV_COLS);
    /* 2: distance + direction only (the raw APRS symbol id is not human-readable, so not shown) */
    put_dist(dv->line[2], g, have_own, own_lat, own_lon, metric, DV_COLS);
    /* 3: "Via <digi>" (heard via the last repeater) or "Direct" - colour-coded by the drawer */
    { d = dv->line[3]; end = d + DV_COLS - 1;
      if (g->path[0]) { d = s_cpy(d, "Via ", end); d = s_cpy(d, g->path, end); }
      else            { d = s_cpy(d, "Direct", end); }
      *d = 0; }
    /* 4..: comment, WORD-wrapped to CMT_VIS visible chars across the remaining lines. A word
     * longer than a line is hard-broken. Leading/among-word spaces are collapsed. */
    {
        int li = 4;
        const char *m = g->msg;
        while (*m == ' ') m++;                        /* skip leading spaces */
        while (*m && li < DV_LINES) {
            int col = 0;
            d = dv->line[li]; end = d + DV_COLS - 1;
            while (*m) {
                const char *w = m; int wl = 0;
                while (w[wl] && w[wl] != ' ') wl++;   /* length of the next word */
                if (wl > CMT_VIS) {                   /* word wider than a line: hard-break */
                    if (col) break;                   /* finish this line first */
                    while (*m && *m != ' ' && col < CMT_VIS && d < end) { *d++ = *m++; col++; }
                    break;
                }
                if (col && col + 1 + wl > CMT_VIS) break;   /* word won't fit: wrap */
                if (col && d < end) { *d++ = ' '; col++; }
                while (wl-- && d < end) { *d++ = *m++; col++; }
                while (*m == ' ') m++;                 /* collapse spaces between words */
            }
            *d = 0;
            li++;
        }
        dv->nlines = (li > 4) ? li : 4;               /* lines 0..3 always present */
    }
}
