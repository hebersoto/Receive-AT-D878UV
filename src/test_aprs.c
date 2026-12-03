/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Host test for aprs_parse + store integration. Build/run:
 *   cc -O2 -Wall -o /tmp/test_aprs test_aprs.c aprs_parse.c station.c afsk.c -lm && /tmp/test_aprs
 */
#include <stdio.h>
#include <string.h>
#include "aprs_parse.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* write a 7-byte AX.25 address (call<=6 chars) */
static void put_addr(unsigned char *a, const char *call, int ssid, int last, int hbit)
{
    int i, L = (int)strlen(call);
    for (i = 0; i < 6; i++) {
        char c = (i < L) ? call[i] : ' ';
        a[i] = (unsigned char)(c << 1);
    }
    a[6] = (unsigned char)(0x60 | ((ssid & 0xf) << 1) | (last ? 1 : 0) | (hbit ? 0x80 : 0));
}

/* assemble dest+src+[digis]+ctrl+pid+info; returns length. digis is a list of
 * {call,ssid,hbit} as flat strings "CALL/SSID/H" is overkill -> pass count + arrays. */
static int build(unsigned char *f, const char *src, int sssid,
                 const char *const *digi, const int *dssid, const int *dh, int ndigi,
                 const char *info)
{
    int p = 0, i, L;
    put_addr(f + p, "APRS", 0, 0, 0); p += 7;                 /* dest */
    put_addr(f + p, src, sssid, ndigi ? 0 : 1, 0); p += 7;    /* src (last if no digis) */
    for (i = 0; i < ndigi; i++) { put_addr(f + p, digi[i], dssid[i], i == ndigi - 1, dh[i]); p += 7; }
    f[p++] = 0x03; f[p++] = 0xF0;                             /* control + PID */
    L = (int)strlen(info);
    memcpy(f + p, info, L); p += L;
    return p;
}

/* assemble a Mic-E frame: dest6 (<=6 chars) carries the latitude+bits, info holds the
 * type byte + longitude + speed/course + symbol. No digipeaters. */
static int build_mice(unsigned char *f, const char *dest6, const char *src, int sssid,
                      const unsigned char *info, int infolen)
{
    int p = 0;
    put_addr(f + p, dest6, 0, 0, 0); p += 7;             /* dest (Mic-E encoded) */
    put_addr(f + p, src, sssid, 1, 0); p += 7;           /* src, last (no digis) */
    f[p++] = 0x03; f[p++] = 0xF0;                        /* control + PID */
    memcpy(f + p, info, infolen); p += infolen;
    return p;
}

int main(void)
{
    unsigned char f[340];
    station_t s;
    stnstore_t st;
    int n;

    /* 1. uncompressed position report (synthetic coords) */
    n = build(f, "KP3M", 7, 0, 0, 0, 0, "=3000.00N/04500.00W>On route");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(!strcmp(s.call, "KP3M-7"));
    CHECK(s.has_pos && s.lat == 300000 && s.lon == -450000);
    CHECK(s.sym_table == '/' && s.sym_code == '>');
    CHECK(!strcmp(s.msg, "On route"));
    CHECK(s.ptype == '=');

    /* 2. timestamped position (@DHMz) -> same coords, timestamp skipped */
    n = build(f, "N0CALL", 0, 0, 0, 0, 0, "@092345z3000.00N/04500.00W>qrv");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(!strcmp(s.call, "N0CALL") && s.has_pos && s.lat == 300000 && s.lon == -450000);
    CHECK(!strcmp(s.msg, "qrv"));

    /* 3. message packet: no position, comment captured */
    n = build(f, "N0CALL", 7, 0, 0, 0, 0, ":KP3M-7   :hello there{1");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(!strcmp(s.call, "N0CALL-7") && !s.has_pos);
    CHECK(!strcmp(s.msg, "hello there{1"));

    /* 4. compressed position: "/NN!!NN!!" decodes to lat 0, lon 0 (exact) */
    n = build(f, "N0CALL", 0, 0, 0, 0, 0, "=/NN!!NN!!>  A comment");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(s.has_pos && s.lat == 0 && s.lon == 0);
    CHECK(s.sym_table == '/' && s.sym_code == '>');

    /* 5. frame through digis: path stores ONLY the LAST digipeater whose H-bit is set (the
     * station we were actually heard via). Both used here -> last repeater is WIDE2-2. */
    {
        const char *digi[2] = { "WIDE1", "WIDE2" };
        int dssid[2] = { 1, 2 }, dh[2] = { 1, 1 };   /* both repeated; last used = WIDE2-2 */
        n = build(f, "N0CALL", 2, digi, dssid, dh, 2, "!3000.00N/04500.00W-home");
        CHECK(aprs_parse_station(f, n, &s) == 1);
        CHECK(!strcmp(s.call, "N0CALL-2"));
        CHECK(s.has_pos && s.sym_code == '-');
        CHECK(!strcmp(s.path, "WIDE2-2"));
    }

    /* 5b. no digipeaters -> heard direct -> empty path */
    n = build(f, "KP3M", 7, 0, 0, 0, 0, "=3000.00N/04500.00W>x");
    CHECK(aprs_parse_station(f, n, &s) == 1 && s.path[0] == 0);

    /* 5c. digipeaters present but NONE repeated (no H-bit) -> heard direct -> empty path */
    {
        const char *digi[2] = { "WIDE1", "WIDE2" };
        int dssid[2] = { 1, 1 }, dh[2] = { 0, 0 };
        n = build(f, "KP3M", 7, digi, dssid, dh, 2, "=3000.00N/04500.00W>x");
        CHECK(aprs_parse_station(f, n, &s) == 1 && s.path[0] == 0);
    }

    /* 7. Mic-E: altitude field ("NNN}") is skipped so the comment is the clean text, and the
     * digipeater path is captured. Generic Mic-E packet shape. has_pos stays 0 (Mic-E
     * destination-encoded position is not decoded). */
    {
        const char *digi[2] = { "WIDE1", "WIDE2" };
        int dssid[2] = { 1, 2 }, dh[2] = { 0, 1 };   /* heard via the last repeater WIDE2-2 */
        n = build(f, "KP3M", 7, digi, dssid, dh, 2,
                  "`ABCDEFGH\"8R}On route, APRS test beacon comment, 73._0");
        CHECK(aprs_parse_station(f, n, &s) == 1);
        CHECK(!strcmp(s.call, "KP3M-7"));
        CHECK(!strcmp(s.path, "WIDE2-2"));
        /* trailing "_0" is the Mic-E device code (Yaesu FT1D), stripped like aprs.fi does */
        CHECK(!strcmp(s.msg, "On route, APRS test beacon comment, 73."));
    }

    /* 6. store integration: two distinct + a repeat of the first */
    stnstore_init(&st);
    n = build(f, "N0CALL", 1, 0, 0, 0, 0, "=3000.00N/04500.00W>one");
    aprs_parse_station(f, n, &s); stnstore_add(&st, &s, 10);
    n = build(f, "N0CALL", 2, 0, 0, 0, 0, "=3100.00N/04600.00W>two");
    aprs_parse_station(f, n, &s); stnstore_add(&st, &s, 11);
    n = build(f, "N0CALL", 1, 0, 0, 0, 0, ">status only");       /* repeat, no position */
    aprs_parse_station(f, n, &s); stnstore_add(&st, &s, 12);
    CHECK(stnstore_count(&st) == 2);                           /* deduped */
    {
        const station_t *g = stnstore_get(&st, 0);            /* N0CALL moved to front */
        CHECK(g && !strcmp(g->call, "N0CALL-1") && g->count == 2);
        CHECK(g && g->has_pos && g->lat == 300000);           /* position retained */
        CHECK(g && !strcmp(g->msg, "status only"));           /* comment updated (non-empty) */
    }

    /* 8. malformed AX.25: address chain with no terminating ext bit -> rejected (no bogus record) */
    {
        unsigned char g[19];
        put_addr(g + 0, "APRS", 0, 0, 0);          /* dest, not last */
        put_addr(g + 7, "KP3M", 7, 0, 0);          /* src, ext bit CLEAR -> digis expected */
        memset(g + 14, 0x40, 5);                   /* 5 bytes: incomplete digi, no terminator */
        CHECK(aprs_parse_station(g, 19, &s) == 0); /* unterminated chain -> parse fails */
    }

    /* 9. Mic-E comment with a leading space before the altitude field still decodes cleanly */
    n = build(f, "KP3M", 7, 0, 0, 0, 0, "`ABCDEFGH \"4T}hello");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(!strcmp(s.msg, "hello"));

    /* 10. Mic-E POSITION decode (synthetic). dest "123T5V" => lat 12 34.56'N; info bytes
     * 126/95/93 => lon 98 07.65'W (minutes 7 encoded +88 per spec, no +100 offset); sym 'k' '/'.
     * lat = 120000 + 3456*10000/6000 = 125760 ; lon = -(980000 + 765*10000/6000) = -981275 */
    {
        unsigned char info[] = { 0x60, 126, 95, 93, 0x20, 0x20, 0x20, 'k', '/' };
        n = build_mice(f, "123T5V", "N0CALL", 9, info, (int)sizeof(info));
        CHECK(aprs_parse_station(f, n, &s) == 1);
        CHECK(s.has_pos && s.lat == 125760 && s.lon == -981275);
        CHECK(s.sym_code == 'k' && s.sym_table == '/');
    }

    /* 11. Mic-E with the longitude +100 offset bit set. dest "551RSP" => lat 55 12.30'N,
     * N/S+offset+W/E bits all 1; info 51/73/88 => lon 123 45.60'W.
     * lat = 550000 + 1230*10000/6000 = 552050 ; lon = -(1230000 + 4560*10000/6000) = -1237600 */
    {
        unsigned char info[] = { 0x60, 51, 73, 88, 0x20, 0x20, 0x20, '>', '/' };
        n = build_mice(f, "551RSP", "N0CALL", 0, info, (int)sizeof(info));
        CHECK(aprs_parse_station(f, n, &s) == 1);
        CHECK(s.has_pos && s.lat == 552050 && s.lon == -1237600);
    }

    /* 12. Mic-E position ambiguity (K/L/Z in dest) -> no precise fix (has_pos stays 0) */
    {
        unsigned char info[] = { 0x60, 126, 95, 93, 0x20, 0x20, 0x20, 'k', '/' };
        n = build_mice(f, "123T5Z", "N0CALL", 0, info, (int)sizeof(info));   /* pos5 = 'Z' ambiguous */
        CHECK(aprs_parse_station(f, n, &s) == 1 && !s.has_pos);
    }

    /* 13. Mic-E info field shorter than 9 bytes -> ignored (has_pos stays 0) */
    {
        unsigned char info[] = { 0x60, 126, 95, 93 };                        /* only 4 bytes */
        n = build_mice(f, "123T5V", "N0CALL", 0, info, (int)sizeof(info));
        CHECK(aprs_parse_station(f, n, &s) == 1 && !s.has_pos);
    }

    /* 14. Mic-E with A-J in a direction byte (pos 4) -> rejected (has_pos stays 0) */
    {
        unsigned char info[] = { 0x60, 126, 95, 93, 0x20, 0x20, 0x20, 'k', '/' };
        n = build_mice(f, "123TBV", "N0CALL", 0, info, (int)sizeof(info));   /* pos4 = 'B' (A-J) */
        CHECK(aprs_parse_station(f, n, &s) == 1 && !s.has_pos);
    }

    /* 15. Mic-E comment with a Yaesu device code tail ("_\"" = FTM-350): info = type + 8 binary
     * bytes + '`' device prefix + comment + "_\"". The leading '`' and the trailing "_\"" are both
     * protocol metadata; only the human comment (synthetic here) remains. */
    n = build(f, "N0CALL", 8, 0, 0, 0, 0, "`^aJl \x1c-\\`SYNTHETIC COMMENT_\"");
    CHECK(aprs_parse_station(f, n, &s) == 1);
    CHECK(!strcmp(s.call, "N0CALL-8"));
    CHECK(!strcmp(s.msg, "SYNTHETIC COMMENT"));

    /* 16. truncation must not let the device-code strip eat real text: the suffix is removed from
     * the frame end BEFORE the bounded copy, so a tiny output buffer keeps the real "_" chars.
     * Mic-E comment "AB_CD_0": "_0" is the device code; "AB_CD" copied into a 5-byte buffer -> "AB_C". */
    {
        extern void aprs_message(const unsigned char *fr, int nn, char *o, int om);
        char small[5];
        n = build(f, "N0CALL", 0, 0, 0, 0, 0, "`ABCDEFGHAB_CD_0");
        aprs_message(f, n, small, (int)sizeof small);
        CHECK(!strcmp(small, "AB_C"));   /* "_C" NOT mistaken for a device suffix after truncation */
    }

    if (fails == 0) printf("All aprs-parse tests passed.\n");
    else printf("%d test(s) FAILED.\n", fails);
    return fails ? 1 : 0;
}
