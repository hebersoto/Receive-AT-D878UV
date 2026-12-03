/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Host unit test for the RAM station store. Build/run:
 *   cc -O2 -Wall -o /tmp/test_station test_station.c station.c && /tmp/test_station
 */
#include <stdio.h>
#include <string.h>
#include "station.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static station_t mk(const char *call, long lat, long lon, const char *msg)
{
    station_t s;
    memset(&s, 0, sizeof s);
    snprintf(s.call, sizeof s.call, "%s", call);
    snprintf(s.msg, sizeof s.msg, "%s", msg ? msg : "");
    s.lat = lat; s.lon = lon; s.has_pos = (lat || lon);
    s.sym_table = '/'; s.sym_code = '>';
    return s;
}

int main(void)
{
    stnstore_t st;
    const station_t *g;
    station_t s;
    unsigned i;

    stnstore_init(&st);
    CHECK(stnstore_count(&st) == 0);
    CHECK(stnstore_get(&st, 0) == NULL);
    CHECK(stnstore_find(&st, "KP3M-7") == NULL);

    /* 1. insert three distinct stations */
    s = mk("KP3M-7", 302000, -450000, "mobile test"); stnstore_add(&st, &s, 100);
    s = mk("N0CALL-0", 500000, 80000, "Repeater"); stnstore_add(&st, &s, 101);
    s = mk("N0CALL-7", 480000, 110000, "Mobile");  stnstore_add(&st, &s, 102);
    CHECK(stnstore_count(&st) == 3);
    /* most-recent-first: newest (N0CALL-7) at index 0 */
    g = stnstore_get(&st, 0); CHECK(g && !strcmp(g->call, "N0CALL-7"));
    g = stnstore_get(&st, 1); CHECK(g && !strcmp(g->call, "N0CALL-0"));
    g = stnstore_get(&st, 2); CHECK(g && !strcmp(g->call, "KP3M-7"));
    g = stnstore_get(&st, 3); CHECK(g == NULL);

    /* 2. count bumping + dedup + move-to-front + field update */
    g = stnstore_find(&st, "KP3M-7"); CHECK(g && g->count == 1);
    s = mk("KP3M-7", 185000, -661000, "Arrived"); stnstore_add(&st, &s, 103);
    CHECK(stnstore_count(&st) == 3);                   /* no new slot */
    g = stnstore_get(&st, 0); CHECK(g && !strcmp(g->call, "KP3M-7")); /* moved to front */
    CHECK(g && g->count == 2);                          /* heard twice */
    CHECK(g && g->lat == 185000 && !strcmp(g->msg, "Arrived")); /* fields updated */
    CHECK(st.total == 4);                               /* 4 packets ingested */

    /* 3. re-hearing an older one moves it to front, order otherwise preserved */
    s = mk("N0CALL-0", 500000, 80000, "Repeater"); stnstore_add(&st, &s, 104);
    g = stnstore_get(&st, 0); CHECK(g && !strcmp(g->call, "N0CALL-0"));
    g = stnstore_get(&st, 1); CHECK(g && !strcmp(g->call, "KP3M-7"));
    g = stnstore_get(&st, 2); CHECK(g && !strcmp(g->call, "N0CALL-7"));

    /* 4. fill to capacity, then overflow -> LRU eviction */
    stnstore_init(&st);
    for (i = 0; i < STN_MAX; i++) {
        char c[STN_CALL]; snprintf(c, sizeof c, "FAKE%u", i);
        s = mk(c, (long)i, (long)i, "x"); stnstore_add(&st, &s, 200 + i);
    }
    CHECK(stnstore_count(&st) == STN_MAX);
    /* oldest heard is "FAKE0" (added first); it sits at the back */
    g = stnstore_get(&st, STN_MAX - 1); CHECK(g && !strcmp(g->call, "FAKE0"));
    CHECK(stnstore_find(&st, "FAKE0") != NULL);
    /* add one more distinct -> evicts "FAKE0" (LRU), count stays at capacity */
    s = mk("NEWCALL", 1, 1, "y"); stnstore_add(&st, &s, 999);
    CHECK(stnstore_count(&st) == STN_MAX);
    CHECK(stnstore_find(&st, "FAKE0") == NULL);           /* evicted */
    CHECK(stnstore_find(&st, "NEWCALL") != NULL);
    g = stnstore_get(&st, 0); CHECK(g && !strcmp(g->call, "NEWCALL")); /* newest at front */
    /* the most-recently-heard survivor "FAKE{MAX-1}" should still be present */
    { char c[STN_CALL]; snprintf(c, sizeof c, "FAKE%u", STN_MAX - 1);
      CHECK(stnstore_find(&st, c) != NULL); }

    /* 5. re-hearing at capacity must NOT evict anyone (pick a mid survivor) */
    { char c[STN_CALL]; snprintf(c, sizeof c, "FAKE%u", STN_MAX / 2);
      s = mk(c, 7, 7, "z"); stnstore_add(&st, &s, 1000);
      CHECK(stnstore_count(&st) == STN_MAX);
      CHECK(stnstore_find(&st, c) != NULL);
      g = stnstore_get(&st, 0); CHECK(g && !strcmp(g->call, c)); }

    /* 6. merge semantics: a sparse repeat must not erase known position/comment */
    stnstore_init(&st);
    s = mk("N0CALL-9", 420000, -710000, "roaming"); stnstore_add(&st, &s, 300);
    g = stnstore_find(&st, "N0CALL-9");
    CHECK(g && g->has_pos && g->lat == 420000 && !strcmp(g->msg, "roaming"));
    /* repeat with NO position and NO comment (e.g. a status/ack packet) */
    s = mk("N0CALL-9", 0, 0, "");                  /* has_pos=0, msg="" */
    s.ptype = '>'; stnstore_add(&st, &s, 301);
    g = stnstore_find(&st, "N0CALL-9");
    CHECK(g && g->has_pos && g->lat == 420000);    /* old position retained */
    CHECK(g && !strcmp(g->msg, "roaming"));        /* old comment retained */
    CHECK(g && g->count == 2 && g->last_seen == 301 && g->ptype == '>'); /* still updated */
    /* repeat WITH a new position + comment -> updated */
    s = mk("N0CALL-9", 430000, -711000, "arrived"); stnstore_add(&st, &s, 302);
    g = stnstore_find(&st, "N0CALL-9");
    CHECK(g && g->lat == 430000 && !strcmp(g->msg, "arrived") && g->count == 3);

    /* 7. a fresh insert reusing an evicted slot must NOT inherit stale fields */
    stnstore_init(&st);
    for (i = 0; i < STN_MAX; i++) {               /* fill; slot 0 holds a positioned stn */
        char c[STN_CALL]; snprintf(c, sizeof c, "P%uQ", i);
        s = mk(c, 100000 + (long)i, 200000, "haspos"); stnstore_add(&st, &s, 400 + i);
    }
    /* overflow with a position-less station -> reuses an evicted slot */
    s = mk("NOPOS", 0, 0, ""); s.has_pos = 0; stnstore_add(&st, &s, 500);
    g = stnstore_find(&st, "NOPOS");
    CHECK(g && !g->has_pos && g->lat == 0 && g->msg[0] == 0);  /* no inherited data */

    if (fails == 0) printf("All station-store tests passed.\n");
    else printf("%d test(s) FAILED.\n", fails);
    return fails ? 1 : 0;
}
