/* Exception-entry wrappers + key hook for step2h1 (Listen Stations interactive).
 * st_hook must be first (image base). */
    .syntax unified
    .cpu cortex-m4
    .thumb
    .equ ST_ORIG, 0x08007ca9        /* firmware SysTick handler (thumb) */

    .section .text.entry,"ax",%progbits
    .align 2
    .global _start
    .thumb_func
_start:
    .global st_hook
    .thumb_func
st_hook:
    push    {r4, lr}
    bl      st_worker
    pop     {r4, lr}
    ldr     r12, =ST_ORIG
    bx      r12                     /* chain to firmware SysTick */

    .text
    .align 2
    .global t6_hook
    .thumb_func
t6_hook:
    push    {r4, lr}
    bl      t6_worker
    pop     {r4, lr}
    bx      lr                      /* return from exception (we own TIM6) */

    /* Key hook. The 6 "bl 0x8010f0a" key-handler call sites are repointed here
     * (build_image.py). At entry the decoded key code is live at 0x200001b0. We pass it
     * to kh_handle() (C). If kh_handle returns non-zero the key is CONSUMED: we must NOT run the
     * firmware handler at all - we return straight to the ORIGINAL caller (lr saved at entry).
     * [session 3, 2026-12-02, Codex-verified] The old code zeroed 0x200001b0 then STILL tail-called
     * FUN_08010f0a; with code 0 while our popup is up, that handler reaches the firmware DISMISS path
     * (FUN_080101d4) and tears our overlay down -> the "flash". Zeroing the code is not enough; the
     * only safe consume is to skip FUN_08010f0a entirely. See RE doc 6b.
     * When kh_handle returns 0 (list closed, or a key we don't own) we pass through = tail-call the
     * real handler exactly as before (lr unchanged), so normal operation is untouched.
     *
     * r0-r3 are caller-saved; we preserve them across kh_handle so the firmware handler (pass-through
     * path) still gets whatever it had (it re-reads the code from memory anyway). */
    .equ KEY_CODE,  0x200001b0
    .equ KEYH_ORIG, 0x08010f0a      /* real FUN_08010f0a (thumb) */
    .align 2
    .global keyhook_tramp
    .thumb_func
keyhook_tramp:
    push    {r0, r1, r2, r3, r4, lr} /* 6 words -> keeps SP 8-byte aligned (AAPCS) for the call */
    movw    r0, #(KEY_CODE & 0xffff)
    movt    r0, #(KEY_CODE >> 16)
    ldrb    r0, [r0]                /* r0 = live key code (arg to kh_handle) */
    bl      kh_handle               /* -> r0 = 1 to consume, 0 to pass through */
    cbz     r0, 2f                  /* 0 -> pass through to the firmware handler */
    /* CONSUME: swallow the key and return to the caller WITHOUT running FUN_08010f0a. */
    movw    r0, #(KEY_CODE & 0xffff)
    movt    r0, #(KEY_CODE >> 16)
    movs    r1, #0
    strb    r1, [r0]                /* clear the key code (defensive; firmware clears it too) */
    pop     {r0, r1, r2, r3, r4, lr}
    bx      lr                      /* return straight to the original caller */
2:
    pop     {r0, r1, r2, r3, r4, lr}
    ldr     r12, =KEYH_ORIG | 1
    bx      r12                     /* pass through: tail-call real handler; returns via lr */
