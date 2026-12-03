/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* Parse a decoded AX.25 UI frame into a station_t. See aprs_parse.h.
 * Freestanding; depends only on the demod's aprs_message() for the clean comment. */
#include "aprs_parse.h"
#include "afsk.h"      /* aprs_message() */

/* ---- AX.25 address helpers ---- */

/* index just past the AX.25 address field (0 if malformed); mirrors afsk.c */
static int addr_end_of(const unsigned char *f, int n)
{
    int j;
    if (n < 15) return 0;
    if (f[13] & 1) return 14;                 /* no digipeaters (source has the ext bit) */
    j = 14;
    while (j + 7 <= n) { j += 7; if (f[j - 1] & 1) return j; }  /* terminating ext bit found */
    return 0;                                 /* unterminated address chain -> malformed */
}

/* AX.25 7-byte address at a -> "CALL-SSID" into out (cap STN_CALL); returns length */
static int emit_call(char *out, const unsigned char *a)
{
    int i, w = 0, ssid;
    for (i = 0; i < 6 && w < STN_CALL - 4; i++) {
        char c = (char)(a[i] >> 1);
        if (c != ' ') out[w++] = c;
    }
    ssid = (a[6] >> 1) & 0x0f;
    if (ssid) {
        out[w++] = '-';
        if (ssid >= 10) { out[w++] = '1'; ssid -= 10; }
        out[w++] = (char)('0' + ssid);
    }
    out[w] = 0;
    return w;
}

/* ---- coordinate decode (degrees * 1e4, signed) ---- */

/* uncompressed latitude  "DDMM.hhN/S" (8 bytes at s) */
static long dec_lat(const unsigned char *s)
{
    int dd = (s[0] - '0') * 10 + (s[1] - '0');
    long mm = (s[2] - '0') * 1000L + (s[3] - '0') * 100 + (s[5] - '0') * 10 + (s[6] - '0');
    long deg = dd * 10000L + mm * 10000L / 6000L;      /* mm = minutes*100 -> *1e4 deg */
    if (s[7] == 'S') deg = -deg;
    return deg;
}

/* uncompressed longitude "DDDMM.hhE/W" (9 bytes at s) */
static long dec_lon(const unsigned char *s)
{
    int dd = (s[0] - '0') * 100 + (s[1] - '0') * 10 + (s[2] - '0');
    long mm = (s[3] - '0') * 1000L + (s[4] - '0') * 100 + (s[6] - '0') * 10 + (s[7] - '0');
    long deg = dd * 10000L + mm * 10000L / 6000L;
    if (s[8] == 'W') deg = -deg;
    return deg;
}

/* base-91 value of 4 compressed bytes (each 0x21..0x7b); max ~68.6e6, fits 32-bit */
static unsigned long b91_4(const unsigned char *s)
{
    return (unsigned long)(s[0] - 33) * 753571UL + (unsigned long)(s[1] - 33) * 8281UL +
           (unsigned long)(s[2] - 33) * 91UL + (unsigned long)(s[3] - 33);
}

/* compute v*10000/div using only 32-bit division (target has no 64-bit divide/libgcc).
 * v < 2^27 and div in {190463,380926}, so r*10000 < 3.81e9 fits an unsigned long. */
static unsigned long scale10k_div(unsigned long v, unsigned long div)
{
    unsigned long q = v / div, r = v % div;
    return q * 10000UL + (r * 10000UL) / div;
}

/* ---- Mic-E decode (APRS101 "Mic-E Data Format") ----
 * Latitude is packed in the 6-byte AX.25 destination address (each byte already <<1 in the frame);
 * longitude + symbol are in the info field. One de-shifted destination char -> latitude digit
 * (0-9, or 0 for the K/L/Z ambiguity chars) and its bit (1 for A-K and P-Z, else 0). The bit on
 * dest[3]/[4]/[5] carries N/S, longitude-offset and W/E. Returns 0 for a non-Mic-E dest char. */
static int mice_dest_char(unsigned char c, int *digit, int *bit, int *ambig)
{
    *ambig = 0;
    if (c >= '0' && c <= '9') { *digit = c - '0'; *bit = 0; return 1; }
    if (c >= 'A' && c <= 'J') { *digit = c - 'A'; *bit = 1; return 1; }
    if (c >= 'P' && c <= 'Y') { *digit = c - 'P'; *bit = 1; return 1; }
    if (c == 'K' || c == 'Z') { *digit = 0;       *bit = 1; *ambig = 1; return 1; }  /* ambiguity */
    if (c == 'L')             { *digit = 0;       *bit = 0; *ambig = 1; return 1; }  /* ambiguity */
    return 0;
}

/* ---- main ---- */

int aprs_parse_station(const unsigned char *f, int n, station_t *out)
{
    int addr_end, info, p, j;
    unsigned char t;

    /* clear the output (freestanding, no memset dependency) */
    {
        unsigned char *b = (unsigned char *)out;
        unsigned i; for (i = 0; i < sizeof(*out); i++) b[i] = 0;
    }

    addr_end = addr_end_of(f, n);
    if (addr_end < 14 || addr_end + 2 >= n) return 0;

    emit_call(out->call, f + 7);                       /* source callsign */
    if (out->call[0] == 0) return 0;

    /* "Heard via" digipeater: the LAST digipeater whose has-been-repeated H-bit is set is the
     * station we actually received this packet through; if none is set it was heard direct and
     * path is left empty. Matches the live popup (afsk.c aprs_path / AF->heard) exactly. */
    {
        int a = 14, best = -1, l;
        while (a + 7 <= addr_end) { if (f[a + 6] & 0x80) best = a; a += 7; }
        if (best >= 0) { l = emit_call(out->path, f + best); out->path[l] = 0; }
        else out->path[0] = 0;
    }

    aprs_message(f, n, out->msg, STN_MSG);             /* clean comment via the demod */

    info = addr_end + 2;                               /* skip control + PID */
    t = f[info];
    out->ptype = t;

    if (t == '!' || t == '=' || t == '@' || t == '/') {
        p = info + 1;
        if (t == '@' || t == '/') p += 7;              /* DHM timestamp */
        if (p < n && f[p] >= '0' && f[p] <= '9') {     /* uncompressed */
            if (p + 19 <= n) {
                unsigned char ns = f[p + 7], ew = f[p + 17];
                if ((ns == 'N' || ns == 'S') && (ew == 'E' || ew == 'W')) {
                    out->lat = dec_lat(f + p);
                    out->sym_table = f[p + 8];
                    out->lon = dec_lon(f + p + 9);
                    out->sym_code = f[p + 18];
                    out->has_pos = 1;
                }
            }
        } else if (p < n && (f[p] == '/' || f[p] == '\\' ||
                             (f[p] >= 'A' && f[p] <= 'Z') || (f[p] >= 'a' && f[p] <= 'j'))) {
            /* compressed: symtab + 4 lat + 4 lon (0x21..0x7b) + symcode + cs + ctype */
            if (p + 13 <= n) {
                int ok = 1;
                for (j = 1; j <= 8; j++)
                    if (f[p + j] < 0x21 || f[p + j] > 0x7b) { ok = 0; break; }
                if (ok) {
                    unsigned long yl = b91_4(f + p + 1);
                    unsigned long xl = b91_4(f + p + 5);
                    out->sym_table = f[p];
                    out->lat = 900000L - (long)scale10k_div(yl, 380926UL);   /* 90 - y/380926 */
                    out->lon = -1800000L + (long)scale10k_div(xl, 190463UL); /* -180 + x/190463 */
                    out->sym_code = f[p + 9];
                    out->has_pos = 1;
                }
            }
        }
    } else if (t == 0x60 || t == 0x27 || t == 0x1c || t == 0x1d) {
        /* Mic-E: latitude in the 6-byte destination (f[0..5], each <<1); longitude in info[1..3]
         * (each byte +28), symbol in info[7..8]. APRS101 requires a >=9-byte info field (type +
         * 3 longitude + 3 speed/course + 2 symbol); shorter is ignored. */
        if (info + 8 < n) {
            int dg[6], bt[6], am, ok = 1;
            for (j = 0; j < 6; j++) {
                unsigned char c = (unsigned char)(f[j] >> 1);
                if (!mice_dest_char(c, &dg[j], &bt[j], &am)) { ok = 0; break; }
                if (am) { ok = 0; break; }                        /* position ambiguity -> no precise fix */
                if (j >= 3 && c >= 'A' && c <= 'K') { ok = 0; break; }  /* A-K invalid in dir bytes 4-6 */
            }
            if (ok) {
                unsigned char rd = f[info + 1], rm = f[info + 2], rh = f[info + 3];
                /* reject raw longitude bytes outside the Mic-E printable ranges (catches corrupt
                 * values that would otherwise pass the post-transform range check) */
                if (rd >= 38 && rd <= 127 && rm >= 38 && rm <= 97 && rh >= 28 && rh <= 127) {
                    int dd = dg[0] * 10 + dg[1];       /* latitude degrees */
                    int mm = dg[2] * 10 + dg[3];       /* latitude minutes */
                    int hh = dg[4] * 10 + dg[5];       /* latitude 1/100 minutes */
                    int ld = (int)rd - 28;             /* longitude degrees */
                    int lm = (int)rm - 28;             /* longitude minutes */
                    int lh = (int)rh - 28;             /* longitude 1/100 minutes */
                    if (bt[4]) ld += 100;              /* dest[4] = longitude +100 offset */
                    if (ld >= 180 && ld <= 189) ld -= 80;
                    else if (ld >= 190 && ld <= 199) ld -= 190;
                    if (lm >= 60) lm -= 60;
                    if (dd <= 89 && mm <= 59 && hh <= 99 &&
                        ld >= 0 && ld <= 179 && lm >= 0 && lm <= 59 && lh >= 0 && lh <= 99) {
                        long latdeg = dd * 10000L + (long)(mm * 100 + hh) * 10000L / 6000L;
                        long londeg = ld * 10000L + (long)(lm * 100 + lh) * 10000L / 6000L;
                        out->lat = bt[3] ? latdeg : -latdeg;   /* dest[3] bit: 1 = North */
                        out->lon = bt[5] ? -londeg : londeg;   /* dest[5] bit: 1 = West  */
                        out->sym_code  = f[info + 7];
                        out->sym_table = f[info + 8];
                        out->has_pos = 1;
                    }
                }
            }
        }
    }
    return 1;
}
