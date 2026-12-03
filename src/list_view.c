/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Render model for the "Listen Stations" list screen. Pure logic, freestanding. See
 * list_view.h. Row text is "CALL-SSID  <when>", where <when> is the captured date
 * "MM-DD HH:MM" if the entry has a wall-clock (year != 0), else a relative age "<n>s/m/h/d"
 * computed from `now - last_seen`. */
#include "list_view.h"

static char *s_cpy(char *d, const char *s, char *end)
{
    while (*s && d < end) *d++ = *s++;
    return d;
}

/* append an unsigned value, optionally zero-padded to `width` (0 = no padding) */
static char *s_num(char *d, unsigned v, unsigned width, char *end)
{
    char t[10]; unsigned n = 0, pad;
    if (v == 0) t[n++] = '0';
    while (v) { t[n++] = (char)('0' + v % 10); v /= 10; }
    for (pad = (width > n) ? width - n : 0; pad && d < end; pad--) *d++ = '0';  /* leading zeros */
    while (n > 0 && d < end) *d++ = t[--n];
    return d;
}

void listview_init(listview_t *v, unsigned rows)
{
    if (rows < 1) rows = 1;
    if (rows > LV_MAXROWS) rows = LV_MAXROWS;
    v->rows = rows;
    v->top = 0;
    v->sel = 0;
}

void listview_clamp(listview_t *v, const stnstore_t *st)
{
    unsigned n = stnstore_count(st);
    if (n == 0) { v->sel = 0; v->top = 0; return; }
    if (v->sel >= n) v->sel = n - 1;
    if (v->sel < v->top) v->top = v->sel;                 /* scrolled above window */
    if (v->sel >= v->top + v->rows) v->top = v->sel - v->rows + 1; /* below window */
    /* avoid a short last page with blank rows when we could show a full window */
    if (n >= v->rows && v->top + v->rows > n) v->top = n - v->rows;
    if (n < v->rows) v->top = 0;
}

void listview_down(listview_t *v, const stnstore_t *st)
{
    unsigned n = stnstore_count(st);
    if (n == 0) return;
    if (v->sel + 1 < n) v->sel++;
    listview_clamp(v, st);
}

void listview_up(listview_t *v, const stnstore_t *st)
{
    if (stnstore_count(st) == 0) return;
    if (v->sel > 0) v->sel--;
    listview_clamp(v, st);
}

void listview_header(const listview_t *v, const stnstore_t *st, char *out, unsigned cap)
{
    unsigned n = stnstore_count(st);
    char *d = out, *end = out + (cap ? cap - 1 : 0);
    if (cap == 0) return;
    d = s_cpy(d, "Listen Stations ", end);
    d = s_num(d, n ? v->sel + 1 : 0, 0, end);
    if (d < end) *d++ = '/';
    d = s_num(d, n, 0, end);
    *d = 0;
}

/* append the "<when>" field for a station */
static char *put_when(char *d, const station_t *g, unsigned now, char *end)
{
    if (g->year) {                                        /* captured wall-clock: MM-DD HH:MM */
        d = s_num(d, g->mon, 2, end);  if (d < end) *d++ = '-';
        d = s_num(d, g->day, 2, end);  if (d < end) *d++ = ' ';
        d = s_num(d, g->hour, 2, end); if (d < end) *d++ = ':';
        d = s_num(d, g->min, 2, end);
    } else {                                              /* relative age */
        unsigned age = (now >= g->last_seen) ? now - g->last_seen : 0;
        char unit = 's'; unsigned val = age;
        if (age >= 86400) { val = age / 86400; unit = 'd'; }
        else if (age >= 3600) { val = age / 3600; unit = 'h'; }
        else if (age >= 60) { val = age / 60; unit = 'm'; }
        d = s_num(d, val, 0, end);
        if (d < end) *d++ = unit;
    }
    return d;
}

int listview_row(const listview_t *v, const stnstore_t *st, unsigned i, unsigned now,
                 char *out, unsigned cap, unsigned char *stab, unsigned char *scode,
                 int *selected)
{
    unsigned abs_i = v->top + i;
    const station_t *g;
    char *d, *end;
    if (cap) out[0] = 0;
    if (stab) *stab = 0;
    if (scode) *scode = 0;
    if (selected) *selected = 0;
    if (i >= v->rows) return 0;
    g = stnstore_get(st, abs_i);
    if (!g) return 0;
    d = out; end = out + (cap ? cap - 1 : 0);
    d = s_cpy(d, g->call, end);
    if (d < end) *d++ = ' ';
    if (d < end) *d++ = ' ';
    d = put_when(d, g, now, end);
    *d = 0;
    if (stab) *stab = g->sym_table;
    if (scode) *scode = g->sym_code;
    if (selected) *selected = (abs_i == v->sel);
    return 1;
}
