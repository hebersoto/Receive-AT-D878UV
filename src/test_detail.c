/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
#include <stdio.h>
#include <string.h>
#include "detail_view.h"

static int fails = 0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL %s:%d  %s\n",__FILE__,__LINE__,#c); fails++; } }while(0)

static void show(const char *title, const detailview_t *dv){
    printf("--- %s (%d lines) ---\n", title, dv->nlines);
    for (int i=0;i<dv->nlines;i++) printf("  |%s|\n", dv->line[i]);
}

int main(void){
    detailview_t dv;
    station_t g;

    /* own position (synthetic test values, deg*1e4) */
    long olat=300000, olon=-450000;

    /* 1. full station with wall-clock + position + comment */
    memset(&g,0,sizeof g);
    strcpy(g.call,"N0CALL-9");
    strcpy(g.msg,"Mobile test comment");
    g.lat=302000; g.lon=-450000; g.has_pos=1;         /* due north of own position */
    g.sym_table='/'; g.sym_code='>';
    g.year=2026; g.mon=11; g.day=27; g.hour=14; g.min=5;
    g.count=12;
    detailview_build(&dv,&g,1,olat,olon,1,0);
    show("full+pos+clock",&dv);
    CHECK(!strcmp(dv.line[0],"N0CALL-9  12x"));                       /* callsign + packet count */
    CHECK(!strcmp(dv.line[1],"11-27 14:05"));                        /* wall-clock, fits ~14 cols */
    CHECK(!strncmp(dv.line[2],"Dist ",5) && strstr(dv.line[2]," N"));   /* due north */
    CHECK(!strstr(dv.line[2],"/>"));                                 /* raw symbol id no longer shown */
    CHECK(!strcmp(dv.line[3],"Direct"));                             /* no digipeater -> Direct */
    CHECK(dv.nlines>=5);

    /* 2. no own fix -> Dist -- */
    detailview_build(&dv,&g,0,0,0,1,0);
    CHECK(!strncmp(dv.line[2],"Dist --",7));
    show("no own fix",&dv);

    /* 3. station without position -> Dist -- even with own fix */
    memset(&g,0,sizeof g);
    strcpy(g.call,"N0CALL");
    g.count=1; g.last_seen=0;
    detailview_build(&dv,&g,1,olat,olon,1,125);          /* 125s ago */
    CHECK(!strcmp(dv.line[0],"N0CALL"));                 /* count=1 -> no count suffix */
    CHECK(!strncmp(dv.line[2],"Dist --",7));
    CHECK(!strcmp(dv.line[1],"Heard 2m ago"));          /* relative age */
    show("no station pos, relative age",&dv);

    /* 4. no digipeater -> "Direct" on line 3; a long unbroken word hard-wraps at ~14 cols */
    memset(&g,0,sizeof g);
    strcpy(g.call,"N0CALL");
    strncpy(g.msg,"abcdefghijklmnopqrstuvwxyz0123",STN_MSG-1);
    detailview_build(&dv,&g,0,0,0,1,0);
    show("direct + long comment",&dv);
    CHECK(!strcmp(dv.line[3],"Direct"));
    CHECK(!strcmp(dv.line[4],"abcdefghijklmn"));                    /* first line: 14 chars, hard-broken */
    CHECK(!strcmp(dv.line[5],"opqrstuvwxyz01"));                    /* second wrapped line */
    CHECK(dv.nlines>=6);

    /* 4b. heard via a digipeater -> "Via <call>" on line 3 */
    memset(&g,0,sizeof g);
    strcpy(g.call,"KP3M-7");
    strcpy(g.path,"WIDE2-2");
    strcpy(g.msg,"short");
    detailview_build(&dv,&g,0,0,0,1,0);
    show("via digi",&dv);
    CHECK(!strcmp(dv.line[3],"Via WIDE2-2"));
    CHECK(!strcmp(dv.line[4],"short"));

    /* 5. very close station -> "<1 km" */
    memset(&g,0,sizeof g);
    strcpy(g.call,"LOCAL");
    g.lat=olat+5; g.lon=olon+5; g.has_pos=1;           /* ~a few meters */
    detailview_build(&dv,&g,1,olat,olon,1,0);
    CHECK(strstr(dv.line[2],"<1km"));
    show("very close",&dv);

    /* 6. imperial unit (metric=0) -> distance shown in statute miles, not km */
    memset(&g,0,sizeof g);
    strcpy(g.call,"MILES");
    g.lat=302000; g.lon=-450000; g.has_pos=1;          /* due north of own position */
    detailview_build(&dv,&g,1,olat,olon,0,0);          /* metric = 0 -> miles */
    CHECK(strstr(dv.line[2],"mi") && strstr(dv.line[2]," N"));
    CHECK(!strstr(dv.line[2],"km"));
    show("imperial miles",&dv);

    /* 6b. miles rounding at a boundary: due-north dlat=506 -> dist_m = 5632 m = 3.4996 mi,
     * which must round to 3 mi (the 1609-vs-1609.344 approximation would wrongly give 4). */
    memset(&g,0,sizeof g);
    strcpy(g.call,"BND");
    g.lat=olat+506; g.lon=olon; g.has_pos=1;
    detailview_build(&dv,&g,1,olat,olon,0,0);          /* metric = 0 -> miles */
    CHECK(strstr(dv.line[2],"3mi") && !strstr(dv.line[2],"4mi"));
    show("miles boundary 5632m->3mi",&dv);

    /* 7. multi-word comment word-wraps at the visible width with nothing lost (the on-device bug:
     * a 41-char comment was clipping instead of wrapping). */
    memset(&g,0,sizeof g);
    strcpy(g.call,"KP3M-7");
    strcpy(g.msg,"mobile station testing aprs rx on air");    /* synthetic multi-word comment */
    detailview_build(&dv,&g,0,0,0,1,0);
    show("word-wrapped comment",&dv);
    CHECK(!strcmp(dv.line[4],"mobile station"));
    CHECK(!strcmp(dv.line[5],"testing aprs"));
    CHECK(!strcmp(dv.line[6],"rx on air"));                    /* tail present, not truncated */

    /* 8. very large distance must not overflow the 32-bit miles conversion. own (0,-180) to
     * station (0,+180): dist_m ~= 40,073,975 m -> ~24901 mi (the old m*125 wrapped to a bogus value). */
    memset(&g,0,sizeof g);
    strcpy(g.call,"FAR");
    g.lat=0; g.lon=1800000; g.has_pos=1;
    detailview_build(&dv,&g,1,0,-1800000,0,0);                   /* metric=0 -> miles */
    CHECK(strstr(dv.line[2],"24901"));                           /* correct, not an overflow artifact */
    show("overflow guard (far miles)",&dv);

    /* 9. packet count over 99 is shown compactly as "99+" and stays within the visible width */
    memset(&g,0,sizeof g);
    strcpy(g.call,"N0CALL-12");                                  /* 9-char callsign (max) */
    g.count=150;
    detailview_build(&dv,&g,0,0,0,1,0);
    CHECK(!strcmp(dv.line[0],"N0CALL-12  99+"));                 /* 14 chars exactly, count capped */
    show("count cap 99+",&dv);

    if(fails){ printf("\n%d CHECK(s) FAILED\n",fails); return 1; }
    printf("\nAll detail-view tests passed.\n");
    return 0;
}
