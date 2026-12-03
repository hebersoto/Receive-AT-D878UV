/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Parse a decoded AX.25 UI frame into a station_t for the "Listen Stations" store.
 * Fills call (source), msg (clean comment via the demod's aprs_message), ptype (APRS
 * data-type char), and, when a position is present,
 * lat/lon (+has_pos) and the APRS symbol (table+code). Handles UNCOMPRESSED,
 * COMPRESSED and Mic-E position reports (Mic-E latitude from the destination field,
 * longitude+symbol from the info field; ambiguous/truncated/malformed Mic-E leaves
 * has_pos=0). Freestanding/host-testable. count/last_seen/time are left 0 for
 * the caller to set before stnstore_add().
 */
#ifndef APRS_PARSE_H
#define APRS_PARSE_H
#include "station.h"

/* Returns 1 if a source callsign was parsed (frame usable), else 0. */
int aprs_parse_station(const unsigned char *f, int n, station_t *out);

#endif
