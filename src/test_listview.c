/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Host test for the list render model. Build/run:
 *   cc -O2 -Wall -o /tmp/test_listview test_listview.c list_view.c station.c && /tmp/test_listview
 */
#include <stdio.h>
#include <string.h>
#include "list_view.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void add(stnstore_t *st, const char *call, unsigned when)
{
    station_t s; memset(&s, 0, sizeof s);
    snprintf(s.call, sizeof s.call, "%s", call);
    s.sym_table = '/'; s.sym_code = '>';
    stnstore_add(st, &s, when);
}

int main(void)
{
    stnstore_t st;
    listview_t v;
    char line[40]; unsigned char tab, code; int sel;
    unsigned i;

    /* STN_MAX (5) stations, newest first = S5..S1 in order[] */
    stnstore_init(&st);
    for (i = 1; i <= STN_MAX; i++) { char c[8]; snprintf(c, sizeof c, "S%u", i); add(&st, c, i); }

    listview_init(&v, 4);                 /* 4-row window */
    CHECK(v.rows == 4 && v.top == 0 && v.sel == 0);

    /* header reflects selection/count */
    listview_header(&v, &st, line, sizeof line);
    CHECK(!strcmp(line, "Listen Stations 1/5"));

    /* row 0 is the newest (S5), selected; rows show the 4-row window */
    CHECK(listview_row(&v, &st, 0, 100, line, sizeof line, &tab, &code, &sel) == 1);
    CHECK(!strncmp(line, "S5 ", 3) && sel == 1 && tab == '/' && code == '>');
    CHECK(listview_row(&v, &st, 3, 100, line, sizeof line, &tab, &code, &sel) == 1 && !strncmp(line, "S2", 2) && sel == 0);
    CHECK(listview_row(&v, &st, 4, 100, line, sizeof line, &tab, &code, &sel) == 0); /* out of window */

    /* scroll down past the window bottom -> window follows (5 items, 4 rows -> max top=1) */
    for (i = 0; i < 4; i++) listview_down(&v, &st);   /* sel 0->4 */
    CHECK(v.sel == 4 && v.top == 1);                  /* window scrolled by 1 */
    listview_header(&v, &st, line, sizeof line);
    CHECK(!strcmp(line, "Listen Stations 5/5"));
    CHECK(listview_row(&v, &st, 0, 100, line, sizeof line, &tab, &code, &sel) == 1 && !strncmp(line, "S4", 2));

    /* scroll to the very bottom -> clamp, last full page, no blank rows */
    for (i = 0; i < 10; i++) listview_down(&v, &st);
    CHECK(v.sel == 4 && v.top == 1);                  /* 5 items, 4 rows -> top=1 */
    CHECK(listview_row(&v, &st, 3, 100, line, sizeof line, &tab, &code, &sel) == 1 && !strncmp(line, "S1", 2) && sel == 1);

    /* scroll back up to the top */
    for (i = 0; i < 20; i++) listview_up(&v, &st);
    CHECK(v.sel == 0 && v.top == 0);

    /* empty store: header 0/0, no rows */
    stnstore_init(&st);
    listview_init(&v, 4);
    listview_clamp(&v, &st);
    listview_header(&v, &st, line, sizeof line);
    CHECK(!strcmp(line, "Listen Stations 0/0"));
    CHECK(listview_row(&v, &st, 0, 100, line, sizeof line, &tab, &code, &sel) == 0 && line[0] == 0);

    /* age formatting (no wall-clock): last_seen=100, now=100+... */
    stnstore_init(&st);
    add(&st, "AGE", 100);
    listview_init(&v, 4);
    listview_row(&v, &st, 0, 100 + 5, line, sizeof line, &tab, &code, &sel);    /* 5 s */
    CHECK(strstr(line, "5s"));
    listview_row(&v, &st, 0, 100 + 125, line, sizeof line, &tab, &code, &sel);  /* 2 m */
    CHECK(strstr(line, "2m"));
    listview_row(&v, &st, 0, 100 + 7200, line, sizeof line, &tab, &code, &sel); /* 2 h */
    CHECK(strstr(line, "2h"));

    /* date formatting (wall-clock present) */
    {
        station_t s; memset(&s, 0, sizeof s);
        snprintf(s.call, sizeof s.call, "DAT");
        s.year = 2026; s.mon = 11; s.day = 25; s.hour = 9; s.min = 7;
        stnstore_init(&st); stnstore_add(&st, &s, 1);
        listview_init(&v, 4);
        listview_row(&v, &st, 0, 999, line, sizeof line, &tab, &code, &sel);
        CHECK(strstr(line, "11-25 09:07"));
    }

    if (fails == 0) printf("All list-view tests passed.\n");
    else printf("%d test(s) FAILED.\n", fails);
    return fails ? 1 : 0;
}
