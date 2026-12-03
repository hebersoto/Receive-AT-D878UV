/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Distance + 8-point bearing for the "Listen Stations" detail screen.
 *
 * Pure integer math (no libc, no float, 32/64-bit only) so it links into the
 * freestanding firmware. Positions are degrees*1e4, signed (N/E positive).
 * Host-testable via test_dist.c.
 */
#ifndef DIST_H
#define DIST_H

/* Great-circle-ish distance (equirectangular approximation) in METERS between
 * (lat1,lon1) and (lat2,lon2), each in degrees*1e4. Good to <0.5% over the
 * tens-of-km ranges APRS RX cares about. */
long dist_m(long lat1, long lon1, long lat2, long lon2);

/* 8-point compass direction FROM (lat1,lon1) TO (lat2,lon2).
 * Returns 0..7 = N,NE,E,SE,S,SW,W,NW ; returns -1 if the two points are the
 * same (no meaningful direction). */
int bearing8(long lat1, long lon1, long lat2, long lon2);

/* Short label ("N","NE",...,"NW") for a bearing8() index, or "--" for -1.
 * Always NUL-terminated, max 3 bytes incl. NUL. */
const char *dir8_name(int idx);

/* Parse the radio's OWN position out of a window of NMEA ASCII text (the firmware keeps the
 * live fix as "...,ddmm.mmmmm,N,dddmm.mmmm,W,..."; confirmed on-device, KB GPS-008). Scans
 * buf[0..len) for a "<lat>,N,"/"<lat>,S," field immediately followed by a "<lon>,E,"/"<lon>,W,"
 * field, validates ranges (lat<=90, lon<=180, minutes<60), and writes lat/lon in degrees*1e4
 * (N/E positive). Returns 1 on the first valid parse, 0 if none. Integer-only, no libc; the
 * caller supplies a RAM window pointer. */
int ownpos_parse(const char *buf, int len, long *lat_e4, long *lon_e4);

#endif
