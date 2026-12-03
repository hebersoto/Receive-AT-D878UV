/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Distance + 8-point bearing. Freestanding (no libc/float/64-bit-divide-by-var).
 * See dist.h. */
#include "dist.h"

/* cos(latitude) in Q15, indexed by |latitude| in whole degrees 0..90. */
static const unsigned short COS_Q15[91] = {
  32767, 32762, 32747, 32722, 32687, 32642, 32587, 32523, 32448, 32364,
  32269, 32165, 32051, 31927, 31794, 31650, 31498, 31335, 31163, 30982,
  30791, 30591, 30381, 30162, 29934, 29697, 29451, 29196, 28932, 28659,
  28377, 28087, 27788, 27481, 27165, 26841, 26509, 26169, 25821, 25465,
  25101, 24730, 24351, 23964, 23571, 23170, 22762, 22347, 21925, 21497,
  21062, 20621, 20173, 19720, 19260, 18794, 18323, 17846, 17364, 16876,
  16384, 15886, 15383, 14876, 14364, 13848, 13328, 12803, 12275, 11743,
  11207, 10668, 10126,  9580,  9032,  8481,  7927,  7371,  6813,  6252,
   5690,  5126,  4560,  3993,  3425,  2856,  2286,  1715,  1144,   572,
      0,
};

/* integer sqrt of a 64-bit value */
static unsigned long long isqrt64(unsigned long long x){
  unsigned long long r = 0, b = 1ULL << 62;
  while (b > x) b >>= 2;
  while (b){ if (x >= r + b){ x -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
  return r;
}

/* cos(|lat deg|) in Q15, lat in degrees*1e4. */
static unsigned cos_q15_of(long lat_e4){
  int la = (int)(lat_e4 / 10000);
  if (la < 0) la = -la;
  if (la > 90) la = 90;
  return COS_Q15[la];
}

long dist_m(long lat1, long lon1, long lat2, long lon2){
  long dlat = lat2 - lat1, dlon = lon2 - lon1;
  unsigned c = cos_q15_of((lat1 + lat2) / 2);
  long long dlon_s = ((long long)dlon * c) >> 15;         /* east component, deg*1e4 */
  unsigned long long h64 = isqrt64((long long)dlat * dlat + dlon_s * dlon_s);
  unsigned h = (unsigned)h64;        /* fits 32-bit: max hypotenuse ~4e6 deg*1e4 */
  /* 1e-4 deg of latitude = 11.132 m. Avoid a 64-bit divide (no libgcc): split
   * h*11132/1000 = h*11 + (h*132)/1000, both terms within 32 bits. */
  return (long)(h * 11u + (h * 132u) / 1000u);
}

/* 8-point compass. e = east component, n = north component (both deg*1e4, east
 * scaled by cos(lat) so the plane is locally conformal). Octant boundaries at
 * 22.5 deg (tan = 0.41421) and 67.5 deg (tan = 2.41421). We avoid trig by
 * comparing |e| and |n| against those ratios with integer cross-multiplies.
 * tan(22.5) ~= 41421/100000. */
int bearing8(long lat1, long lon1, long lat2, long lon2){
  long dlat = lat2 - lat1, dlon = lon2 - lon1;
  unsigned c = cos_q15_of((lat1 + lat2) / 2);
  long long n = dlat;
  long long e = ((long long)dlon * c) >> 15;
  long long an = n < 0 ? -n : n;
  long long ae = e < 0 ? -e : e;
  if (an == 0 && ae == 0) return -1;                      /* same spot */
  /* near the vertical (N/S) axis: |e| < |n| * tan(22.5) */
  if (ae * 100000LL < an * 41421LL) return n > 0 ? 0 : 4; /* N : S */
  /* near the horizontal (E/W) axis: |n| < |e| * tan(22.5) */
  if (an * 100000LL < ae * 41421LL) return e > 0 ? 2 : 6; /* E : W */
  /* diagonal quadrant */
  if (n > 0) return e > 0 ? 1 : 7;                        /* NE : NW */
  return e > 0 ? 3 : 5;                                   /* SE : SW */
}

const char *dir8_name(int idx){
  static const char *N[8] = { "N","NE","E","SE","S","SW","W","NW" };
  if (idx < 0 || idx > 7) return "--";
  return N[idx];
}

/* Parse one NMEA "ddmm.fffff" coordinate (variable digit count) from s[0..n) to degrees*1e4.
 * The integer part's last two digits are arc-minutes; the rest are whole degrees. Returns 1 on
 * success (magnitude only; the caller applies the N/S/E/W sign and range check). */
static int nmea_coord_e4(const char *s, int n, long *out){
  long ip = 0; int i = 0, ndig = 0;
  while (i < n && s[i] >= '0' && s[i] <= '9') { ip = ip*10 + (s[i]-'0'); i++; ndig++;
    if (ip > 100000) return 0; }
  if (ndig < 3) return 0;                       /* need at least d + mm */
  long frac5 = 0; int fd = 0;
  if (i < n && s[i] == '.') {
    i++;
    while (i < n && s[i] >= '0' && s[i] <= '9' && fd < 5) { frac5 = frac5*10 + (s[i]-'0'); i++; fd++; }
    while (fd < 5) { frac5 *= 10; fd++; }        /* normalize to 5 decimal places */
    while (i < n && s[i] >= '0' && s[i] <= '9') i++;  /* consume any extra fractional digits */
  }
  if (i != n) return 0;                          /* whole field must be digits + one optional dot
                                                  * (rejects "3000.0.0", trailing junk, etc.) */
  long deg = ip / 100, mins_int = ip % 100;
  if (mins_int >= 60) return 0;
  long minutes_e5 = mins_int * 100000 + frac5;  /* arc-minutes * 1e5 */
  *out = deg * 10000 + (minutes_e5 + 300) / 600;/* deg*1e4, rounded (1e-4 deg per 0.6 min*1e4) */
  return 1;
}

int ownpos_parse(const char *buf, int len, long *lat_e4, long *lon_e4){
  int i;
  for (i = 1; i + 1 < len; i++) {
    char h = buf[i];
    if ((h != 'N' && h != 'S') || buf[i-1] != ',' || buf[i+1] != ',') continue;
    /* latitude digit/dot run ends just before the comma at i-1 */
    int e = i - 2, s;
    if (e < 0) continue;
    s = e;
    while (s >= 0 && ((buf[s] >= '0' && buf[s] <= '9') || buf[s] == '.')) s--;
    s++;
    if (s > e) continue;
    if (s > 0 && buf[s-1] != ',') continue;      /* latitude field must be comma-delimited on the left */
    long lat;
    if (!nmea_coord_e4(buf + s, e - s + 1, &lat)) continue;
    if (lat > 900000L) continue;                 /* |lat| <= 90 deg */
    if (h == 'S') lat = -lat;
    /* longitude field begins right after the comma at i+1 */
    int ls = i + 2, le = ls;
    while (le < len && ((buf[le] >= '0' && buf[le] <= '9') || buf[le] == '.')) le++;
    if (le + 2 >= len || buf[le] != ',') continue;
    char hw = buf[le+1];
    if ((hw != 'E' && hw != 'W') || buf[le+2] != ',') continue;  /* single-char hemisphere, delimited */
    long lon;
    if (!nmea_coord_e4(buf + ls, le - ls, &lon)) continue;
    if (lon > 1800000L) continue;                /* |lon| <= 180 deg */
    if (hw == 'W') lon = -lon;
    *lat_e4 = lat; *lon_e4 = lon;
    return 1;
  }
  return 0;
}
