/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Host test for ownpos_parse (own-position NMEA extraction). Build/run:
 *   cc -O2 -Wall -o /tmp/test_ownpos test_ownpos.c dist.c -lm && /tmp/test_ownpos
 * All coordinates below are synthetic test values (no real location).
 */
#include <stdio.h>
#include <string.h>
#include "dist.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
/* within +/- tol (deg*1e4) */
#define NEAR(a,b,tol) CHECK((long)((a)>(b)?(a)-(b):(b)-(a)) <= (tol))

int main(void)
{
    long lat, lon;

    /* 1. a well-formed fix embedded in a longer sentence: 3000.00000,N,04500.0000,W */
    {
        const char *buf = "xx,123456.00,3000.00000,N,04500.0000,W,1,08,0.9,yy";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 1);
        NEAR(lat,  300000L, 2);          /* 30 deg 00.00000' = 30.0 deg */
        NEAR(lon, -450000L, 2);          /* -(45 deg 00.0000') = -45.0 deg */
    }

    /* 2. southern / eastern hemisphere signs */
    {
        const char *buf = ",2000.0000,S,03000.0000,E,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 1);
        NEAR(lat, -200000L, 2);          /* 20 deg, S -> negative */
        NEAR(lon,  300000L, 2);          /* 30 deg, E -> positive */
    }

    /* 3. fewer fractional digits (4) still parse */
    {
        const char *buf = ",3000.0000,N,04500.0000,W,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 1);
        NEAR(lat, 300000L, 3);
    }

    /* 4. no valid pattern -> 0 */
    {
        const char *buf = "no coordinates here, just text,N,more";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 5. lat present but longitude field malformed (no E/W) -> reject */
    {
        const char *buf = ",3000.0000,N,04500.0000,Q,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 6. out-of-range minutes (>=60) -> reject that candidate */
    {
        const char *buf = ",3060.0000,N,04500.0000,W,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 7. equator/prime-meridian zeros */
    {
        const char *buf = ",0000.0000,N,00000.0000,E,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 1);
        CHECK(lat == 0 && lon == 0);
    }

    /* 8. malformed latitude with two dots -> field not fully consumed -> reject (Codex P2) */
    {
        const char *buf = ",3000.0.0,N,04500.0000,W,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 9. latitude glued to a sign/char on the left -> not comma-delimited -> reject */
    {
        const char *buf = "-3000.00000,N,04500.0000,W,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 10. hemisphere not a single delimited char ("West") -> reject */
    {
        const char *buf = ",3000.0000,N,04500.0000,West,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    /* 11. trailing junk on latitude field ("3000.00000x") -> reject */
    {
        const char *buf = ",3000.00000x,N,04500.0000,W,";
        CHECK(ownpos_parse(buf, (int)strlen(buf), &lat, &lon) == 0);
    }

    if (fails == 0) printf("All ownpos tests passed.\n");
    else printf("%d test(s) FAILED.\n", fails);
    return fails ? 1 : 0;
}
