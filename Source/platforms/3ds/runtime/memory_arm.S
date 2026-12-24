@ memcpy, memmove, memset and memcmp for the ARM11, in the place of newlib's C versions.
@
@ What the processor asks for: ldm and stm move two words a cycle from an address that
@ is a multiple of eight, and the last of four words is there four cycles after its ldm,
@ so a block is read whole before it is written. A store that misses the cache brings
@ its line in, unless the store buffer can fill all 32 bytes of it: what is written goes
@ in order and is never preloaded. A preload stays inside the source: the line after it
@ may be one the GPU or a DMA is writing.
@
@ Every access lies on its own size, and the words read at the ends of a source that is
@ not on words hold at least one of its bytes: uncached memory is as safe as before.
@ Outside of a copy of odd bytes lr stays the caller's, for the crash screen.
    .syntax unified
    .arm
    .section .text.memory_arm, "ax", %progbits

    .macro  function name
    .global \name
    .type   \name, %function
\name:
    .endm

    .global duskMemoryFunctions, duskMemoryFunctionsEnd
duskMemoryFunctions:                    @ to the end: Tools/3ds/check_memory_functions.py

    .equ    AHEAD, 64                   @ how far in front of a long copy its source is preloaded
    .equ    LONG, 128                   @ the shortest copy that preloads all the way

@ void* memcpy(void* to, const void* from, size_t n), and memmove: the GameCube's memcpy
@ copied backwards where the ranges ask for it, newlib's does not.
#ifdef DUSK_GAME_DIAGNOSTICS
    function memmove                    @ apart, for the count of the memcpys that do
    sub     r3, r0, r1
    cmp     r3, r2
    bhs     memcpy
    cmp     r0, r1
    bxeq    lr
    b       .Lmove_back
    .size   memmove, . - memmove
    .p2align 5
#else
    .p2align 5
    function memmove
#endif
    function memcpy
    sub     r3, r0, r1
    cmp     r3, r2                      @ LO: `to` lies inside the source
    orrhs   r3, r0, r1
    orrhs   r3, r3, r2
    tsths   r3, #3
    bne     .Lcopy_odd                  @ that, or not all on words
    subs    r2, r2, #32
    blo     .Lcopy_short
    pld     [r1]
    push    {r0, r4, r5, r6, r7, r8, r9, lr}
    cmp     r2, #LONG - 32
    bhs     .Lcopy_long
    add     ip, r1, r2
    pld     [ip, #31]                   @ the line of the last byte, while the first one comes
.Lcopy_blocks:
    ldmia   r1!, {r3, r4, r5, r6, r7, r8, r9, ip}
    subs    r2, r2, #32
    stmia   r0!, {r3, r4, r5, r6, r7, r8, r9, ip}
    bhs     .Lcopy_blocks
.Lcopy_rest:                            @ the low five bits of r2: 0 to 28 bytes more
    lsls    r2, r2, #28                 @ C: 16, N: 8
    ldmiacs r1!, {r3, r4, r5, r6}
    ldmiami r1!, {r7, r8}
    stmiacs r0!, {r3, r4, r5, r6}
    stmiami r0!, {r7, r8}
    lsls    r2, r2, #2                  @ C: 4
    ldrcs   r3, [r1]
    strcs   r3, [r0]
    pop     {r0, r4, r5, r6, r7, r8, r9, pc}

.Lcopy_short:                           @ r2: the length less 32
    adds    r3, r2, #16
    bne     1f
    ldmia   r1, {r1, r2, r3, ip}
    stmia   r0, {r1, r2, r3, ip}
    bx      lr
1:  bpl     .Lcopy_middle
    lsls    r3, r2, #29                 @ C: 8, N: 4
    and     r2, r2, #8
    ldrmi   r3, [r1, r2]
    ldmiacs r1, {r1, ip}
    strmi   r3, [r0, r2]
    stmiacs r0, {r1, ip}
    bx      lr
.Lcopy_middle:
    push    {r0, r4, r5, r6, r7, r8, r9, lr}
    b       .Lcopy_rest

.Lcopy_long:                            @ r2: the length less 32
    pld     [r1, #32]
    tst     r1, #4                      @ the source to a multiple of eight
    ldrne   r3, [r1], #4
    subne   r2, r2, #4
    strne   r3, [r0], #4
    sub     r2, r2, #AHEAD
1:  pld     [r1, #AHEAD]
    ldmia   r1!, {r3, r4, r5, r6}
    ldmia   r1!, {r7, r8, r9, ip}
    subs    r2, r2, #32
    stmia   r0!, {r3, r4, r5, r6}
    stmia   r0!, {r7, r8, r9, ip}
    bhs     1b
    add     r2, r2, #AHEAD
    b       .Lcopy_blocks

.Lcopy_odd:
    blo     .Lcopy_back
    push    {r0, r4, r5, r6, r7, r8, r9, lr}
    cmp     r2, #8
    blo     .Lcopy_bytes
1:  tst     r0, #3                      @ `to` to a word
    ldrbne  r3, [r1], #1
    subne   r2, r2, #1
    strbne  r3, [r0], #1
    bne     1b
    ands    r3, r1, #3
    bne     .Lcopy_shifted
    bic     r4, r2, #3                  @ the words as above, then the bytes behind them
    and     r5, r2, #3
    add     r6, r0, r4
    add     r7, r1, r4
    mov     r2, r4
    bl      memcpy
    mov     r0, r6
    mov     r1, r7
    mov     r2, r5
.Lcopy_bytes:                           @ r2: any number of bytes
    subs    r2, r2, #1
    ldrbhs  r3, [r1], #1
    strbhs  r3, [r0], #1
    bhi     .Lcopy_bytes
    pop     {r0, r4, r5, r6, r7, r8, r9, pc}

@ The source is \o bytes behind a word: every word written comes out of two that were
@ read, and ip hands the last one on.
    .macro  shifted o
    ldr     ip, [r1, #-\o]!
    add     r1, r1, #4
1:  cmp     r2, #AHEAD
    movlo   r7, #0
    pld     [r1, r7]
    lsr     r3, ip, #8 * \o
    ldmia   r1!, {r4, r5, r6, ip}
    subs    r2, r2, #16
    orr     r3, r3, r4, lsl #32 - 8 * \o
    lsr     r4, r4, #8 * \o
    orr     r4, r4, r5, lsl #32 - 8 * \o
    lsr     r5, r5, #8 * \o
    orr     r5, r5, r6, lsl #32 - 8 * \o
    lsr     r6, r6, #8 * \o
    orr     r6, r6, ip, lsl #32 - 8 * \o
    stmia   r0!, {r3, r4, r5, r6}
    bhs     1b
    sub     r1, r1, #4 - \o
    add     r2, r2, #16
    b       .Lcopy_bytes
    .endm
.Lcopy_shifted:
    subs    r2, r2, #16
    addlo   r2, r2, #16
    blo     .Lcopy_bytes
    mov     r7, #AHEAD
    cmp     r3, #2
    beq     .Lcopy_by_2
    bhi     .Lcopy_by_3
    shifted 1
.Lcopy_by_2:
    shifted 2
.Lcopy_by_3:
    shifted 3

.Lcopy_back:                            @ from the last byte to the first; not of no length
    cmp     r0, r1
    bxeq    lr
#ifdef DUSK_GAME_DIAGNOSTICS
    push    {r0, r1, r2, lr}
    mov     r3, lr
    bl      duskMemcpyOverlap           @ runtime/memory_overlap.cpp
    pop     {r0, r1, r2, lr}
.Lmove_back:
#endif
    add     r1, r1, r2
    add     ip, r0, r2
    eor     r3, r1, ip
    tst     r3, #3
    bne     3f
    cmp     r2, #20
    blo     3f
    push    {r4, r5, r6, r7}
1:  tst     ip, #3
    ldrbne  r3, [r1, #-1]!
    subne   r2, r2, #1
    strbne  r3, [ip, #-1]!
    bne     1b
    subs    r2, r2, #16
2:  ldmdb   r1!, {r4, r5, r6, r7}
    subs    r2, r2, #16
    stmdb   ip!, {r4, r5, r6, r7}
    bhs     2b
    adds    r2, r2, #16
    pop     {r4, r5, r6, r7}
    bxeq    lr
3:  ldrb    r3, [r1, #-1]!
    subs    r2, r2, #1
    strb    r3, [ip, #-1]!
    bne     3b
    bx      lr
    .size   memcpy, . - memcpy
#ifndef DUSK_GAME_DIAGNOSTICS
    .size   memmove, . - memmove
#endif

@ void* memset(void* to, int value, size_t n)
    .p2align 5
    function memset
    mov     ip, r0
    orr     r3, r0, r2
    tst     r3, #3
    bne     .Lset_ends
    ands    r1, r1, #255
    orrne   r1, r1, r1, lsl #8
    orrne   r1, r1, r1, lsl #16
.Lset_words:                            @ ip on a word, r2 a multiple of four
    mov     r3, r1
    subs    r2, r2, #32
    blo     .Lset_rest
    cmp     r2, #64
    bhs     .Lset_long
1:  stmia   ip!, {r1, r3}
    stmia   ip!, {r1, r3}
    stmia   ip!, {r1, r3}
    subs    r2, r2, #32
    stmia   ip!, {r1, r3}
    bhs     1b
.Lset_rest:                             @ the low five bits of r2: 0 to 28 bytes more
    lsls    r2, r2, #28                 @ C: 16, N: 8
    stmiacs ip!, {r1, r3}
    stmiacs ip!, {r1, r3}
    stmiami ip!, {r1, r3}
    lsls    r2, r2, #2                  @ C: 4
    strcs   r1, [ip]
    bx      lr
.Lset_long:                             @ r2: the length less 32
    push    {r4, r5}
    mov     r4, r1
    mov     r5, r1
    tst     ip, #4
    strne   r1, [ip], #4
    subne   r2, r2, #4
2:  stmia   ip!, {r1, r3, r4, r5}
    subs    r2, r2, #32
    stmia   ip!, {r1, r3, r4, r5}
    bhs     2b
    pop     {r4, r5}
    b       .Lset_rest
.Lset_ends:                             @ the odd bytes at both ends, then the words between
    and     r1, r1, #255
    orr     r1, r1, r1, lsl #8
    orr     r1, r1, r1, lsl #16
    cmp     r2, #8
    blo     5f
3:  tst     ip, #3
    strbne  r1, [ip], #1
    subne   r2, r2, #1
    bne     3b
    add     r3, ip, r2
4:  tst     r3, #3
    strbne  r1, [r3, #-1]!
    subne   r2, r2, #1
    bne     4b
    b       .Lset_words
5:  subs    r2, r2, #1                  @ at most 7
    strbhs  r1, [ip], #1
    bhi     5b
    bx      lr
    .size   memset, . - memset

@ int memcmp(const void* a, const void* b, size_t n): the first two bytes that differ,
@ one less the other, as newlib's.
    .p2align 5
    function memcmp
    orr     r3, r0, r1
    tst     r3, #3
    bne     .Lcompare_bytes
    push    {r4, r5, r6, r7, r8, r9, lr}
    subs    r2, r2, #16
    blo     2f
1:  ldmia   r0!, {r3, r4, r5, r6}
    ldmia   r1!, {r7, r8, r9, ip}
    cmp     r3, r7
    cmpeq   r4, r8
    cmpeq   r5, r9
    cmpeq   r6, ip
    bne     .Lcompare_four
    subs    r2, r2, #16
    bhs     1b
2:  adds    r2, r2, #16
    bne     .Lcompare_rest
.Lcompare_same:
    mov     r0, #0
    pop     {r4, r5, r6, r7, r8, r9, pc}
.Lcompare_rest:                         @ 1 to 15 bytes
    ldr     r3, [r0], #4
    ldr     r7, [r1], #4
    subs    r2, r2, #4
    blo     3f
    cmp     r3, r7
    bne     .Lcompare_word
    cmp     r2, #0
    bne     .Lcompare_rest
    b       .Lcompare_same
3:  rsb     r2, r2, #0                  @ the bytes behind the end out of both words
    lsl     r2, r2, #3
    lsl     r3, r3, r2
    lsl     r7, r7, r2
    cmp     r3, r7
    bne     .Lcompare_word
    b       .Lcompare_same
.Lcompare_four:                         @ which of the four pairs is the first to differ
    cmp     r3, r7
    moveq   r3, r4
    moveq   r7, r8
    cmpeq   r3, r7
    moveq   r3, r5
    moveq   r7, r9
    cmpeq   r3, r7
    moveq   r3, r6
    moveq   r7, ip
.Lcompare_word:                         @ r3 and r7 differ: the lowest byte that does
    rev     r3, r3
    rev     r7, r7
    eor     r2, r3, r7
    clz     r2, r2
    bic     r2, r2, #7
    lsl     r3, r3, r2
    lsl     r7, r7, r2
    lsr     r3, r3, #24
    sub     r0, r3, r7, lsr #24
    pop     {r4, r5, r6, r7, r8, r9, pc}
.Lcompare_bytes:                        @ not both on words
    mov     r3, #0
    b       5f
4:  ldrb    r3, [r0], #1
    ldrb    ip, [r1], #1
    subs    r3, r3, ip
    bne     6f
5:  subs    r2, r2, #1
    bhs     4b
6:  mov     r0, r3
    bx      lr
    .size   memcmp, . - memcmp
duskMemoryFunctionsEnd:

    .section .note.GNU-stack, "", %progbits
