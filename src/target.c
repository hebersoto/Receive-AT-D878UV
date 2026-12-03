/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2026 KP3M */
/* step2h1 - "Listen Stations" INTERACTIVE (list + per-station detail), built on the proven
 * step2c/2f AFSK RX + custom screen-0x68 popup.
 *
 * WHAT'S NEW vs the clean-popup baseline (step2f1):
 *   - A small persistent RAM store of received stations (STN_MAX, most-recent-first).
 *   - An on-screen LIST and a per-station DETAIL screen, drawn on the same screen-0x68
 *     canvas as the popup (MODE selects which layout our_draw68 renders).
 *   - A key hook (wrap.S -> kh_handle) that drives navigation and, while the list is up,
 *     CONSUMES UP/DOWN/MENU so the radio's own menus don't also react.
 *
 * OPEN / CLOSE (interim, context-safe - needs NO unconfirmed key code):
 *   - The list opens ONLY by pressing MENU / UP / DOWN WHILE our RX popup is on screen
 *     (SCREEN==0x68 and our marker set). That context is entirely ours, so nothing the radio
 *     normally does is hijacked. When no popup is up, the hook is pure pass-through (safe).
 *   - EXIT/BACK is NOT consumed: the firmware handles it, leaves screen 0x68, and st_worker
 *     notices the screen changed and closes the list - so BACK works without knowing its code.
 *   - A ~20 s idle timeout also auto-closes the list, so a wrong key code can never trap you.
 *   When you give me the reserved direct-open PF-key code, enabling it is a 1-line change
 *   (set KEY_OPEN below and open on it regardless of popup context).
 *
 * KEY CODES (confirmed on-device via step2g1; edit here if any is wrong):
 *   UP=0x10  DOWN=0x0f  MENU/ENTER=0x0d.  (EXIT not needed - see above.)
 *
 * SAFETY: see StationsReceived-decisions.txt D11. The store + all our buffers live entirely
 * inside the one RAM window the firmware does not use (0x20015800-0x20016000, 96 KB-RAM part).
 * The store ends exactly at the firmware .bss boundary 0x20016000; nothing above is touched.
 */
#include "afsk.h"
#include "aprs_parse.h"
#include "station.h"
#include "list_view.h"
#include "detail_view.h"
#include "dist.h"

/* ---- key codes (from step2g1) ---- */
#define KEY_UP    0x10
#define KEY_DOWN  0x0f
#define KEY_MENU  0x0d
#define KEY_OPEN  0x16   /* PF2 short-press: opens the list from any screen (confirmed code) */

/* ---- MODE ---- */
#define M_NONE    0u
#define M_LIST    1u
#define M_DETAIL  2u

#define REG(a)   (*(volatile unsigned *)(a))
#define REG16(a) (*(volatile unsigned short *)(a))
#define REG8(a)  (*(volatile unsigned char *)(a))

/* ---- RAM layout (all inside the safe window 0x20015800-0x20016000; firmware data resumes at
 *      0x20016008, binary-verified - KB RAM-005) ----
 * BUF    0x20015800 [64]   status/version line
 * AF     0x20015840 [664]  afsk_t                        -> 0x20015AD8
 * (free  0x20015AD8 [104]  old SNAP slot, now unused)
 * scal   0x20015B40 [64]   scalars + listview_t          -> 0x20015B80
 * RCOLOR 0x20015B80 [16]   popup per-line colour
 * GROUP  0x20015B90 [16]   popup string-group (also our RX marker, by ADDRESS)
 * RLINE  0x20015BA0 [224]  popup drawable lines (reused as detail/list scratch) -> 0x20015C80
 * MSG    0x20015C80 [120]  popup full message            -> 0x20015CF8
 * SNAP   0x20015CF8 [128]  per-frame parsed station      -> 0x20015D78
 * STORE  0x20015D78 [...]  station store (STN_MAX=5)     -> < 0x20016000
 * The three regions after GROUP were re-placed when station_t grew (longer comment + path);
 * the _Static_asserts below make the compiler reject any layout that overflows a slot. */
#define BUF      ((volatile char *)0x20015800)
#define AF       ((afsk_t *)0x20015840)
#define SNAP     ((station_t *)0x20015CF8)
#define STORE    ((stnstore_t *)0x20015D78)

#define MAGIC    REG(0x20015B40)
#define LASTCYC  REG(0x20015B44)
#define PREVSC   REG(0x20015B48)
#define SCNT     REG(0x20015B4C)
#define LASTPKT  REG(0x20015B50)
#define SHOWING  REG(0x20015B54)
#define TSHOW    REG(0x20015B58)
#define RNLINES  REG(0x20015B5C)
#define SECS     REG(0x20015B60)
#define KLAST    REG(0x20015B64)
#define KEVT     REG(0x20015B68)
#define MODE     REG(0x20015B6C)
#define IDLECYC  REG(0x20015B70)
#define LV       ((listview_t *)0x20015B74)   /* rows,top,sel = 3 words -> 0x20015B80 */
#define MAGICV   0x6e310001u                  /* bumped each build to force RAM re-init */

/* ---- DIAGNOSTIC scalars (step2h2 only), placed in the free region above the stack top
 * (0x20015720, below our BUF at 0x20015800 - never touched by stack or firmware). They make
 * the popup key path observable: DIAGARM is set each time a popup is shown; the FIRST key
 * that then reaches kh_handle latches DIAGK (the code), DIAGSC (SCREEN at that instant) and
 * DIAGF (gate bits), and DIAGARM clears. If no key ever reaches us on the popup, DIAGK stays
 * 0 -> the popup bypasses the hooked key handler. */
#define DIAGARM  REG(0x20015720)
#define DIAGK    REG(0x20015724)
#define DIAGF    REG(0x20015728)
#define DIAGSC   REG(0x2001572C)
/* Popup-context open is retired: PF2 (KEY_OPEN) is the sole opener, driven from kh_handle (thread). */
#define OPEN_ENABLE 0
/* DIAGNOSTIC counters (free RAM): confirm the key-open renders (E/D should go non-zero in j1). */
#define OPENCNT  REG(0x20015734)   /* times kh_handle opened the list (MODE=M_LIST) */
#define DRAWCNT  REG(0x20015738)   /* times our_draw68 drew the list (draw_list entered) */
#define LASTSCR  REG(0x2001573C)   /* SCREEN byte seen by st_worker while MODE!=M_NONE */
#define ENTCNT   REG(0x20015740)   /* times our_draw68 was entered (any branch) while open */
#define GRPCNT   REG(0x20015744)   /* times our_draw68 took the grp!=GROUP branch while open */
#define CLCNT    REG(0x20015748)   /* times the list close branch ran (EXIT/other on the list) */
#define CLK      REG(0x2001574C)   /* the key code that triggered the last close */

/* step2u1 unit-locate diagnostic (read-only). Scan RAM for the APRS-config signature that
 * surrounds the alt/distance unit flag (codeplug offset 0x953a, KB UNIT-001): a 10-byte prefix,
 * then the 1-byte flag, then 14 bytes ending in the ASCII tocall "APAT81". No personal data. */
#define UFOUND   REG(0x20015750)   /* number of signature matches found in RAM */
#define UADDR    REG(0x20015754)   /* RAM address of the flag byte (first match) */
#define UVAL     REG(0x20015758)   /* value of the flag byte at UADDR (0=Feet/imperial,1=Meter/metric) */

#define RCOLOR   ((volatile unsigned short *)0x20015B80)  /* 7 entries */
#define GROUP    ((volatile unsigned *)0x20015B90)        /* 4 string pointers */
#define RLINE(i) ((char *)(0x20015BA0 + (i)*24))          /* 7 lines x 24 bytes (168 <= 224) */
#define ROWBUF   ((char *)0x20015BA0)                     /* list/detail scratch (reuses RLINE) */
#define MSG      ((char *)0x20015C80)                     /* popup full message (120) */
#define DETAIL   ((detailview_t *)0x20015BA0)             /* reuses RLINE/scratch region (<=224) */

/* Compiler-verified RAM-slot fit: any overflow of a fixed slot (or past the firmware ceiling
 * 0x20016000) fails the build instead of corrupting adjacent firmware/our state at runtime. */
_Static_assert(sizeof(detailview_t) <= 0x20015C80u - 0x20015BA0u, "detailview_t overflows scratch slot");
_Static_assert(7 * 24 <= (int)(0x20015C80u - 0x20015BA0u),        "RLINE popup lines overflow scratch slot");
_Static_assert(0x20015C80u + 120u <= 0x20015CF8u,                 "MSG overflows into SNAP slot");
_Static_assert(sizeof(station_t)  <= 0x20015D78u - 0x20015CF8u,   "station_t overflows SNAP slot");
_Static_assert((unsigned long)STORE + sizeof(stnstore_t) <= 0x20016000u, "store overflows the firmware RAM ceiling");

/* firmware text foreground colour global (RGB565); background is 0x2000094e. */
#define FGCOLOR  0x2000094c
#define C_WHITE  0xFFFF
#define C_YELLOW 0xFFE0
#define C_GREEN  0x07E0
#define C_RED    0xF800
#define C_CYAN   0x07FF

#define MAXLN    6u
#define ICONLN   3u
#define WRAPCH   14u
#define Y0       24
#define PITCH    12
#define FONT_SM  0x0c
#define FONT_STD 0x10
#define XL       0x0d
#define XW       0x81

#define HOLD_CYC (5u*ONESEC)               /* 5 s popup window to press MENU and open the list */
#define IDLE_CYC (20u*ONESEC)              /* 20 s list/detail idle auto-close */

#define SCREEN   0x2000090c
#define POPGRP   0x20000918
#define POPID    0x68

#define ADC_PC0  0x20001048
#define DEMCR    0xE000EDFC
#define DWTCTRL  0xE0001000
#define CYCCNT   0xE0001004
#define ONESEC   120000000u

#define RCC_APB1EN 0x4002101C
#define T6_CR1   0x40001000
#define T6_DIER  0x4000100C
#define T6_SR    0x40001010
#define T6_EGR   0x40001014
#define T6_PSC   0x40001028
#define T6_ARR   0x4000102C
#define NVIC_ISER1 0xE000E104
#define NVIC_IPR54 0xE000E436

/* own-position for distance: the radio keeps its live GPS fix as NMEA ASCII text
 * ("...,ddmm.mmmmm,N,dddmm.mmmm,W,...") in a RAM buffer around 0x20005d3c (confirmed on-device,
 * KB GPS-008). We locate+parse it with ownpos_parse() over a bounded window, so we never hardcode
 * the exact field address (robust to drift / small layout shifts). "Dist --" shows if no valid
 * fix is found in the window. Distance unit is km for now; CPS-unit matching is a follow-up. */
#define OWNPOS_WIN   0x20005000u
#define OWNPOS_LEN   0x1000            /* 4 KB window; contains the ~0x20005d3c position buffer */

typedef void (*draw_t)(int x, int y, int w, int h, int y2, int font, int s);
#define DRAWFN ((draw_t)(0x080305e2u | 1u))

/* The station store is written ONLY by stnstore_add() in the SysTick worker (st_hook). The
 * list/detail readers run in thread context (UI draw + key handler) and can be preempted
 * mid-read, seeing a torn order[]/entry. These briefly mask interrupts around the (fast)
 * store READ so the SysTick writer cannot run during it. Kept OFF the slow DRAWFN calls. */
static inline void irq_off(void) { __asm volatile ("cpsid i" ::: "memory"); }
static inline void irq_on(void)  { __asm volatile ("cpsie i" ::: "memory"); }

static void draw_line(int y, int font, int h, const char *s)
{
    DRAWFN(XL, y, XW, h, y, font, (int)s);
}

/* ---------- list / detail rendering (UI-task context, called from our_draw68) ---------- */

static void draw_list(void)
{
    unsigned short saved = REG16(FGCOLOR);
    DRAWCNT++;                                         /* step2i4 diag: list draw actually ran */
    char hdr[28];
    unsigned i, rows = LV->rows;
    irq_off(); listview_header(LV, STORE, hdr, sizeof hdr); irq_on();
    REG16(FGCOLOR) = C_CYAN;
    draw_line(12, FONT_SM, PITCH, hdr);
    for (i = 0; i < rows; i++) {
        unsigned char stab, scode; int sel = 0, ok;
        irq_off();                                        /* atomic read of store -> ROWBUF */
        ok = listview_row(LV, STORE, i, SECS, ROWBUF, 24, &stab, &scode, &sel);
        irq_on();
        REG16(FGCOLOR) = sel ? C_YELLOW : C_WHITE;
        draw_line(26 + PITCH * (int)i, FONT_SM, PITCH, ok ? ROWBUF : "");
    }
    REG16(FGCOLOR) = saved;
}

/* Read-only scan of SRAM [0x20000000,0x20018000) for the APRS-config signature around the
 * unit flag. Match = 10-byte prefix, 1 wildcard (the flag), then 14 bytes ending in "APAT81".
 * Records the match count and the first match's flag address/value into diag slots. */
static void unit_scan(void)
{
    static const unsigned char PRE[10]  = {0x90,0x00,0x0c,0x00,0x00,0x13,0x00,0x1f,0x08,0x00};
    static const unsigned char POST[14] = {0x12,0x07,0x4c,0x00,0x42,0x0a,0x1f,0x01,
                                            0x41,0x50,0x41,0x54,0x38,0x31}; /* ...APAT81 */
    const unsigned char *base = (const unsigned char *)0x20000000u;
    const unsigned char *end  = (const unsigned char *)0x20018000u;
    unsigned cnt = 0, first = 0;
    const unsigned char *p;
    for (p = base; p + 25 <= end; p++) {
        int i, ok = 1;
        for (i = 0; i < 10; i++) if (p[i] != PRE[i]) { ok = 0; break; }
        if (!ok) continue;
        for (i = 0; i < 14; i++) if (p[11 + i] != POST[i]) { ok = 0; break; }
        if (!ok) continue;
        if (!first) first = (unsigned)(p + 10);   /* flag byte sits right after the prefix */
        cnt++;
    }
    UFOUND = cnt;
    UADDR  = first;
    UVAL   = first ? REG8(first) : 0xff;
}

static void draw_detail(void)
{
    unsigned short saved = REG16(FGCOLOR);
    const station_t *g;
    int i, metric;
    long olat = 0, olon = 0;
    int have_own;
    unit_scan();                                           /* locate the APRS-config unit flag in RAM */
    metric = (UVAL == 0) ? 0 : 1;                          /* flag 0 = Feet/imperial -> miles; else km */
    have_own = ownpos_parse((const char *)OWNPOS_WIN, OWNPOS_LEN, &olat, &olon);
    irq_off();                                             /* atomic read of store -> DETAIL copy */
    g = stnstore_get(STORE, LV->sel);
    if (g) detailview_build(DETAIL, g, have_own, olat, olon, metric, SECS);
    irq_on();
    if (!g) { REG16(FGCOLOR) = C_WHITE; draw_line(Y0, FONT_SM, PITCH, "(no station)"); REG16(FGCOLOR)=saved; return; }
    for (i = 0; i < DETAIL->nlines; i++) {
        unsigned short col = C_WHITE;
        if (i == 0) col = C_YELLOW;                        /* callsign row highlighted */
        else if (i == 3)                                   /* heard-via line: match the popup */
            col = (DETAIL->line[3][0] == 'V') ? C_RED : C_GREEN;  /* "Via ..." red / "Direct" green */
        REG16(FGCOLOR) = col;
        draw_line(12 + PITCH * i, FONT_SM, PITCH, DETAIL->line[i]);
    }
    REG16(FGCOLOR) = saved;
}

void our_draw68(void)
{
    unsigned grp = REG(POPGRP);
    if (MODE != M_NONE) ENTCNT++;                            /* diag: draw hook entered while open */
    if (grp != (unsigned)GROUP) {
        volatile unsigned *g = (volatile unsigned *)grp;    /* TX popup / screen 0x38 */
        if (MODE != M_NONE) GRPCNT++;                        /* diag: wrong branch while open */
        if (g) {
            draw_line(0x41, FONT_STD, 0x10, (const char *)g[0]);
            draw_line(0x54, FONT_STD, 0x10, (const char *)g[1]);
        }
        return;
    }
    if (MODE == M_LIST)   { draw_list();   return; }
    if (MODE == M_DETAIL) { draw_detail(); return; }
    /* else: the RX popup (small-font multi-line, contiguous from the top) */
    {
        unsigned n = RNLINES, ndraw, i;
        unsigned short saved = REG16(FGCOLOR);
        if (n > MAXLN) n = MAXLN;
        ndraw = (n < ICONLN) ? ICONLN : n;
        for (i = 0; i < ndraw; i++) {
            REG16(FGCOLOR) = (i < n) ? RCOLOR[i] : C_WHITE;
            draw_line(Y0 + PITCH * (int)i, FONT_SM, PITCH, (i < n) ? RLINE(i) : "");
        }
        REG16(FGCOLOR) = saved;
    }
}

static void tim6_init(void)
{
    REG(RCC_APB1EN) |= 0x10;
    REG(T6_PSC) = 0;
    REG(T6_ARR) = 12499;
    REG(T6_EGR) = 1;
    REG(T6_SR)  = 0;
    REG(T6_DIER) = 1;
    REG8(NVIC_IPR54) = 0x80;
    REG(NVIC_ISER1) = 0x00400000;
    REG(T6_CR1) = 1;
}

void t6_worker(void)
{
    int s = REG(ADC_PC0) & 0xFFF;
    SCNT++;
    afsk_sample(AF, s);
    REG(T6_SR) = 0;
}

/* ---------- popup build (unchanged from the proven baseline) ---------- */

static unsigned put_line(unsigned li, const char *s, unsigned short color)
{
    char *p = RLINE(li), *e = p + 23;
    while (*s && p < e) *p++ = *s++;
    *p = 0;
    RCOLOR[li] = color;
    return li + 1;
}

static void build_lines(void)
{
    char *p, *e;
    const char *s, *m;
    unsigned li;

    li = put_line(0, AF->src, C_YELLOW);
    if (AF->heard[0]) {
        li = put_line(li, "Via", C_RED);
        li = put_line(li, AF->heard, C_YELLOW);
    } else {
        li = put_line(li, "Direct", C_GREEN);
    }
    p = MSG; e = MSG + 118;
    s = AF->msg; while (*s && p < e) *p++ = *s++;
    *p = 0;

    m = MSG;
    while (*m && li < MAXLN) {
        unsigned n, take, k;
        int lastsp;
        const char *start;
        while (*m == ' ') m++;
        if (!*m) break;
        start = m;
        n = 0; lastsp = -1;
        while (start[n] && n < WRAPCH) { if (start[n] == ' ') lastsp = (int)n; n++; }
        if (!start[n]) take = n;
        else if (lastsp > 0) take = (unsigned)lastsp;
        else take = WRAPCH;
        p = RLINE(li);
        for (k = 0; k < take; k++) p[k] = start[k];
        p[take] = 0;
        RCOLOR[li] = C_WHITE;
        m += take;
        li++;
    }
    RNLINES = li;
}

#define SCR_CFG   0x20000930
#define SCR_B34   0x20000934
#define SCR_B35   0x20000935
#define SCR_W38   0x20000938
#define DIRTY     0x2000095c
#define POPTMR    0x20000914
#define POP_TABLE 0x080ab034
#define DIRTY_BITS 0x70000000u

/* Firmware dirty-setter FUN_08042828 (thumb entry 0x08042829): ORs bits into DIRTY *and* posts the
 * render-task mailbox, which copies the bits into the ACTIVE mask 0x20000958 and dispatches the
 * screen body. [session 3, Codex-verified, RE doc 6b] Setting DIRTY alone (show_canvas) never wakes
 * that task, so the 0x68 body (our_draw68) is never called -> the key-open "flash". We MUST issue
 * this notify to render deterministically. CONTEXT: this posts to the RTOS mailbox and is only safe
 * from THREAD context (the key hook) - NOT from the SysTick ISR (st_worker runs before the stock
 * handler bumps the nesting byte 0x200012fd). So call NOTIFY() only from kh_handle, never st_worker. */
#define NOTIFY() ((void(*)(unsigned))0x08042829u)(DIRTY_BITS)

/* Firmware-UI readiness gate [session 3, Codex-verified]: 4 of the 6 key sites also run in STARTUP
 * screen loops BEFORE the RTOS/render task exists. Opening/NOTIFYing there posts to a null render
 * mailbox (pointer at 0x20000988 still 0) and the popup-timer dismiss isn't registered yet. Only open
 * once the UI is up: running flag 0x2000130a==1 (also the renderer's own semaphore gate) AND the
 * mailbox pointer 0x20000988 != 0. See RE doc / KB UI-002, KEY-005. */
#define FW_UI_READY() (REG8(0x2000130a) == 1 && REG(0x20000988) != 0)

/* Trigger a redraw of our screen-0x68 canvas (common to popup/list/detail). `hold16` is the
 * firmware popup auto-dismiss countdown we leave in place. Plain memory writes only (ISR-safe);
 * callers in THREAD context must follow with NOTIFY() to actually dispatch the draw. */
static void show_canvas(unsigned hold16)
{
    REG(POPGRP)  = (unsigned)GROUP;            /* our RX marker (our_draw68 checks the ADDRESS) */
    REG8(SCREEN) = POPID;
    REG(SCR_CFG) = REG(POP_TABLE + POPID * 4);
    REG8(SCR_B34) = 0x20;
    REG8(SCR_B35) = 0x20;
    REG(SCR_W38) = 0x800;
    REG(DIRTY)  |= DIRTY_BITS;
    REG16(POPTMR) = (unsigned short)hold16;
}

static void show_popup(void)
{
    GROUP[0] = (unsigned)RLINE(0);
    GROUP[1] = (unsigned)RLINE(1);
    GROUP[2] = (unsigned)RLINE(0);
    GROUP[3] = (unsigned)RLINE(1);
    show_canvas(0xC8);
    SHOWING = 1;
    DIAGARM = 1; DIAGK = 0; DIAGF = 0; DIAGSC = 0;   /* arm: capture the first key after this popup */
}

/* ---------- key navigation (called from wrap.S keyhook_tramp, UI/key-task context) ----------
 * Returns 1 to CONSUME the key (hook zeroes the key code so the firmware ignores it), 0 to
 * pass it through. Engages when: (a) the dedicated open key KEY_OPEN (PF2) is pressed on ANY
 * screen (opens the list), or (b) our list/detail is already up (drives nav + close). When the
 * list is closed and the key is not KEY_OPEN, it returns 0 (pure pass-through, safe). */
int kh_handle(unsigned code)
{
    KLAST = code;                                  /* keep the diagnostic latch for the status line */
    if (code == 0) return 0;

    /* DIAG: latch the first key that reaches us after a popup was shown, with gate state at
     * this instant. This fires BEFORE any gating/consume so it records even keys we pass on. */
    if (DIAGARM) {
        DIAGARM = 0;
        DIAGK  = code;
        DIAGSC = REG8(SCREEN);
        DIAGF  = ((REG8(SCREEN) == POPID) ? 1u : 0u)
               | ((REG(POPGRP) == (unsigned)GROUP) ? 2u : 0u)
               | (SHOWING ? 4u : 0u);
    }

    if (MODE == M_NONE) {
        /* The retired popup-context open has been removed (dead code); PF2 (KEY_OPEN) is the sole
         * opener, handled below in thread context. */
#if KEY_OPEN
        if (code == KEY_OPEN) {
            /* Open HERE, in thread context (not the ISR). show_canvas sets screen state; MODE set
             * before NOTIFY so the renderer sees M_LIST; NOTIFY posts the render mailbox so the 0x68
             * body is actually dispatched. [session 3, Codex-verified: ISR posting is unsafe, and the
             * missing notify was why the ISR open never drew.] The trampoline no longer tail-calls the
             * firmware handler on consume, so this open is not dismissed. */
            if (!FW_UI_READY()) return 0;           /* boot-time loop: pass the key through, don't open */
            listview_init(LV, 5);
            irq_off(); listview_clamp(LV, STORE); irq_on();
            SHOWING = 0;
            IDLECYC = REG(CYCCNT);
            show_canvas(0xFFFF);
            MODE = M_LIST;
            OPENCNT++;                              /* diag: open happened */
            NOTIFY();
            return 1;
        }
#endif
        return 0;
    }

    /* MODE != M_NONE: the list/detail is up. We now CONSUME every key here and manage close
     * ourselves (proven: our hook fires on screen 0x68, so EXIT reaches us too). Consuming all
     * keys stops the firmware's own key/popup logic from navigating away under us. `ours` may be
     * momentarily false right after open (firmware's one-shot popup-dismiss); st_worker re-asserts
     * our canvas, so we do NOT close on that - we drive close only from here or the idle timer. */
    IDLECYC = REG(CYCCNT);                          /* any key resets the idle timer */

    /* All redraws here run in thread context: show_canvas + NOTIFY() so the body is dispatched.
     * Close: set the firmware popup timer short so its own timer-dismiss repaints the underlying
     * screen (same mechanism the RX popup uses to auto-dismiss) - no ISR notify needed. */

    /* Ignore the OPEN key (PF2) while the list/detail is up: a short PF2 tap's release/repeat was
     * closing the list immediately ("shows briefly; need long press"). Treat it as a no-op re-assert
     * (redraw) so the opening tap cannot close us. EXIT and the idle timer still close. */
    if (code == KEY_OPEN) { show_canvas(0xFFFF); NOTIFY(); return 1; }

    if (MODE == M_LIST) {
        /* UP/DOWN inverted on-device (user report): the UP key moved the selection down. Map the
         * UP key to listview_down and the DOWN key to listview_up so the highlight tracks the key. */
        if (code == KEY_UP)   { irq_off(); listview_down(LV, STORE); irq_on(); show_canvas(0xFFFF); NOTIFY(); return 1; }
        if (code == KEY_DOWN) { irq_off(); listview_up(LV, STORE);   irq_on(); show_canvas(0xFFFF); NOTIFY(); return 1; }
        if (code == KEY_MENU) { MODE = M_DETAIL;          show_canvas(0xFFFF); NOTIFY(); return 1; }
        CLCNT++; CLK = code;                                                   /* diag: what closed us */
        irq_off(); MODE = M_NONE; SHOWING = 0; REG16(POPTMR) = 2; irq_on(); return 1;  /* EXIT/other -> close popup */
    }
    if (MODE == M_DETAIL) {
        /* Hierarchical back: in detail, UP/DOWN stay in detail; MENU and EXIT (and any other key)
         * return to the LIST, not all the way out. From the list, EXIT/other closes the popup. */
        if (code == KEY_UP || code == KEY_DOWN) { show_canvas(0xFFFF); NOTIFY(); return 1; } /* stay in detail */
        MODE = M_LIST; show_canvas(0xFFFF); NOTIFY(); return 1;                              /* MENU/EXIT/other -> list */
    }
    return 0;
}

/* ---------- status line ---------- */

/* Status line, COMPACT (line clips ~15 chars): no RX/=/spaces; non-hex letters label fields:
 * "4h3S<n>M<mode>K<lastkey>", e.g. "4h3S1M0K0d".
 *   S = stations stored
 *   M = nav mode (0 none / 1 list / 2 detail)
 *   K = last key code our hook saw */
static void write_status(void)
{
    char *p = (char *)BUF;                 /* release: Radio Info shows the version label only */
    const char *v = "RX4.0b";
    while (*v) *p++ = *v++;
    *p = 0;
}

void st_worker(void)
{
    unsigned now;

    if (MAGIC != MAGICV) {
        MAGIC = MAGICV;
        REG(DEMCR)   |= 0x01000000;
        REG(DWTCTRL) |= 1;
        afsk_init(AF);
        AF->stnsnap = SNAP;
        stnstore_init(STORE);
        SCNT = 0; PREVSC = 0; SECS = 0;
        LASTPKT = 0; SHOWING = 0; MODE = M_NONE;
        KLAST = 0; KEVT = 0; IDLECYC = 0;
        DIAGARM = 0; DIAGK = 0; DIAGF = 0; DIAGSC = 0;
        OPENCNT = 0; DRAWCNT = 0; LASTSCR = 0;        /* diag counters */
        ENTCNT = 0; GRPCNT = 0; CLCNT = 0; CLK = 0;
        UFOUND = 0; UADDR = 0; UVAL = 0xff;           /* step2u1 unit-locate diag slots */
        write_status();
        LASTCYC = REG(CYCCNT);
    }
    if (SCNT == PREVSC) tim6_init();
    PREVSC = SCNT;

    now = REG(CYCCNT);

    /* The list open now happens in kh_handle (THREAD context) where the render-mailbox NOTIFY() is
     * safe and deterministic. st_worker no longer opens the list. [session 3, Codex-verified: posting
     * from this ISR hook is not RTOS-safe, and the ISR open never drew because it lacked the notify.] */

    if (AF->pkt != LASTPKT) {                       /* new valid frame (SNAP already parsed) */
        unsigned p = AF->pkt;
        int valid = (SNAP->call[0] != 0);
        if (MODE == M_NONE) build_lines();           /* build popup only when not navigating */
        if (AF->pkt == p) {                          /* seqlock: snapshots stayed consistent */
            LASTPKT = p;
            /* FREEZE the store while the list/detail is open: stnstore_add reorders order[]
             * (most-recent to front) and can evict, but LV->sel/top are absolute indices into
             * order[] - a background reorder would make them point at the wrong station. So we
             * only add/reorder when no view is up. Packets heard during the brief browse window
             * are not stored (acceptable; the 20 s idle bounds it). Re-hear-to-top is seen on
             * reopen. (Addresses the step2i1 code-review finding.) */
            if (valid && MODE == M_NONE) stnstore_add(STORE, SNAP, SECS);
            if (MODE == M_NONE) { show_popup(); TSHOW = now; }
        }
    }

    if (MODE != M_NONE) {                            /* list/detail is up */
        LASTSCR = REG8(SCREEN);                       /* step2i4 diag: is firmware keeping 0x68? */
        if ((unsigned)(now - IDLECYC) >= IDLE_CYC) {
            MODE = M_NONE;                            /* idle timeout -> dismiss our canvas */
            REG16(POPTMR) = 2;
        } else if (REG8(SCREEN) != POPID || REG(POPGRP) != (unsigned)GROUP) {
            show_canvas(0xFFFF);                      /* firmware tried to navigate away -> force */
        } else {                                      /* our canvas back (fixes the open-dismiss */
            REG16(POPTMR) = 0xFFFF;                   /* race). Close is driven by kh_handle only. */
        }
    } else if (SHOWING) {                            /* popup hold / dismiss */
        if (REG8(SCREEN) != POPID) {
            SHOWING = 0;
        } else {
            unsigned elapsed = (unsigned)(now - TSHOW);
            REG16(POPTMR) = 0xC8;
            if (elapsed >= HOLD_CYC) { REG16(POPTMR) = 2; SHOWING = 0; }
        }
    }

    if ((unsigned)(now - LASTCYC) >= ONESEC) {
        SECS++;
        write_status();
        LASTCYC = now;
    }
}
