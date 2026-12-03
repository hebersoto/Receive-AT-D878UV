/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* RAM store of received APRS stations for the custom "Listen Stations" list.
 *
 * A fixed-size, no-malloc store suitable for placement at a fixed RAM address in the
 * firmware. Stations are de-duplicated by callsign (incl. SSID): hearing a station again
 * UPDATES its entry (position/time/comment, bumps the heard count) and moves it to the
 * front (most-recent-first), exactly like the VII inbox. When full, the least-recently-
 * heard station is evicted. Pure data structure: host-testable (see test_station.c);
 * the demod fills a station_t and calls stnstore_add().
 */
#ifndef STATION_H
#define STATION_H

#define STN_MAX     5       /* capacity of the store (entries) */
#define STN_CALL    10      /* "CALL-SSID" + NUL (max 6 call + '-' + 2 ssid + NUL) */
#define STN_MSG     71      /* clean comment/message + NUL (70 visible chars = three DV_COLS-1 lines) */
#define STN_PATH    12      /* heard-via digipeater "CALL-SSID" + NUL (one callsign, not a full path) */

/* The D878UV MCU (GD32F303VGT6) has only 96 KB SRAM; the one window not used by the stack
 * (top 0x20015720, grows down) or firmware data (resumes at 0x20016008, binary-verified: see
 * KB RAM-005) is 0x20015800-0x20016000 (2 KB), shared with our RX buffers. The in-RAM store is
 * therefore small. Per the user's decision (2026-12-02) the store trades capacity for fuller
 * per-station info: STN_MAX == 5, with a 55-char comment AND the digipeater path stored so the
 * detail screen shows "all information received" (minus GPS -> distance). target.c carries
 * _Static_asserts that this struct and the store fit their fixed RAM slots (<= 0x20016000).
 * `count` is 16-bit. For a larger persistent inbox (surviving power-off) the list must live in
 * SPI flash. See StationsReceived-decisions.txt D9/D11 and KB RAM-003/RAM-004/RAM-005. */
typedef struct {
    char          call[STN_CALL];  /* "KP3M-7" (NUL-terminated); the dedup key */
    char          msg[STN_MSG];    /* clean comment/message (by APRS type) */
    char          path[STN_PATH];  /* digipeater path, comma-joined (empty if none) */
    long          lat;             /* position, degrees*1e4 (valid iff has_pos) */
    long          lon;
    unsigned char has_pos;         /* 1 if lat/lon valid */
    unsigned char sym_table;       /* APRS symbol table char ('/','\\' or overlay) */
    unsigned char sym_code;        /* APRS symbol code char */
    unsigned char ptype;           /* APRS packet type code (impl-defined) */
    /* captured wall-clock at receipt (filled from the radio RTC; 0 if unknown) */
    unsigned short year;
    unsigned char  mon, day, hour, min, sec;
    unsigned short count;          /* packets heard from this station (capped at 65535) */
    unsigned       last_seen;      /* caller monotonic tick (ordering / age) */
} station_t;

typedef struct {
    station_t     e[STN_MAX];           /* entry slots (indexed by order[]) */
    unsigned char order[STN_MAX];       /* slot indices, order[0] = most recent */
    unsigned      n;                    /* number of valid entries (0..STN_MAX) */
    unsigned      total;                /* total packets ingested (all stations) */
} stnstore_t;

/* Reset the store to empty. */
void stnstore_init(stnstore_t *st);

/* Insert a new station or update an existing one (matched by s->call), move it to the
 * front, and set its last_seen to `now`. If s->count is 0 the stored count is
 * incremented by 1 (first sighting -> 1, repeat -> +1); otherwise s->count is stored as
 * given (lets a caller carry an explicit count). Returns the slot index used. */
int stnstore_add(stnstore_t *st, const station_t *s, unsigned now);

/* Number of stored stations (0..STN_MAX). */
unsigned stnstore_count(const stnstore_t *st);

/* The i-th station in most-recent-first order (0 = newest). NULL if i >= count. */
const station_t *stnstore_get(const stnstore_t *st, unsigned i);

/* Find a station by callsign; NULL if absent. */
const station_t *stnstore_find(const stnstore_t *st, const char *call);

#endif
