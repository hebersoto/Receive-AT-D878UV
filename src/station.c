/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* RAM store of received APRS stations. Freestanding (no libc) so it links into the
 * firmware unchanged; also compiles on the host for unit tests. See station.h. */
#include "station.h"

/* order[] holds slot indices as unsigned char -> capacity must fit in a byte. */
typedef char stn_cap_fits[(STN_MAX <= 256) ? 1 : -1];

/* --- tiny freestanding string helpers (no libc on the target) --- */

/* bounded equality: true iff a and b match up to (and including) a NUL within `cap`.
 * Bounding guards against a caller-supplied callsign that is not NUL-terminated. */
static int s_eqn(const char *a, const char *b, unsigned cap)
{
    unsigned i = 0;
    for (; i < cap; i++) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0) return 1;
    }
    return 1;                         /* equal across the whole bounded window */
}

static void s_cpy(char *d, const char *s, unsigned cap)
{
    unsigned i = 0;
    if (cap == 0) return;
    while (i < cap - 1 && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}

void stnstore_init(stnstore_t *st)
{
    unsigned i;
    st->n = 0;
    st->total = 0;
    for (i = 0; i < STN_MAX; i++) st->order[i] = (unsigned char)i;
}

/* position of callsign in order[] (0..n-1), or -1 if not present */
static int find_pos(const stnstore_t *st, const char *call)
{
    unsigned i;
    for (i = 0; i < st->n; i++)
        if (s_eqn(st->e[st->order[i]].call, call, STN_CALL))
            return (int)i;
    return -1;
}

const station_t *stnstore_find(const stnstore_t *st, const char *call)
{
    int p = find_pos(st, call);
    return p < 0 ? 0 : &st->e[st->order[p]];
}

/* Shift order[0..start-1] up into order[1..start]; order[0] is left for the caller. */
static void shift_down(unsigned char *order, unsigned start)
{
    unsigned k;
    for (k = start; k > 0; k--) order[k] = order[k - 1];
}

/* Write s into dst. For a fresh slot (is_update=0) every field is replaced (so stale data
 * from an evicted station is cleared). For a repeat of a known station (is_update=1) the
 * merge KEEPS the last known position/symbol when the new packet has none, and KEEPS the
 * last non-empty comment when the new packet's comment is empty - so a position-less or
 * comment-less beacon does not erase data we already had. */
static void merge_fields(station_t *dst, const station_t *s, int is_update)
{
    s_cpy(dst->call, s->call, STN_CALL);
    if (!is_update || s->msg[0])
        s_cpy(dst->msg, s->msg, STN_MSG);             /* else keep the old comment */
    if (!is_update || s->path[0])
        s_cpy(dst->path, s->path, STN_PATH);          /* else keep the old path */
    if (!is_update || s->has_pos) {                   /* else keep the old position+symbol */
        dst->lat = s->lat;  dst->lon = s->lon;  dst->has_pos = s->has_pos;
        dst->sym_table = s->sym_table;  dst->sym_code = s->sym_code;
    }
    dst->ptype = s->ptype;                            /* latest data type */
    dst->year = s->year; dst->mon = s->mon; dst->day = s->day;
    dst->hour = s->hour; dst->min = s->min; dst->sec = s->sec;
}

int stnstore_add(stnstore_t *st, const station_t *s, unsigned now)
{
    int pos = find_pos(st, s->call);
    unsigned slot;
    unsigned prev_count = 0;
    unsigned newc;
    int is_update = (pos >= 0);

    st->total++;

    if (is_update) {                           /* known station: pull its slot to front */
        slot = st->order[pos];
        prev_count = st->e[slot].count;
        shift_down(st->order, (unsigned)pos);
    } else if (st->n < STN_MAX) {              /* free slot available (sits at order[n]) */
        slot = st->order[st->n];
        shift_down(st->order, st->n);
        st->n++;
    } else {                                   /* full: evict LRU (order[n-1]), reuse slot */
        slot = st->order[STN_MAX - 1];
        shift_down(st->order, STN_MAX - 1);
    }

    st->order[0] = (unsigned char)slot;
    merge_fields(&st->e[slot], s, is_update);
    st->e[slot].last_seen = now;
    newc = s->count ? s->count : prev_count + 1;
    if (newc > 65535u) newc = 65535u;                 /* count field is 16-bit */
    st->e[slot].count = (unsigned short)newc;
    return (int)slot;
}

unsigned stnstore_count(const stnstore_t *st) { return st->n; }

const station_t *stnstore_get(const stnstore_t *st, unsigned i)
{
    if (i >= st->n) return 0;
    return &st->e[st->order[i]];
}
