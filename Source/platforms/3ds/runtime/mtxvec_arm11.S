/* Scalar ARMv6K/VFPv2 matrix-vector kernels, AAPCS hard-float.
 * Exact GCC -O3 -fno-math-errno operation order for mtxvec.c:
 * each component is (((y*m[r][1] + x*m[r][0]) + z*m[r][2]) + m[r][3]).
 * VMLA on VFPv2 is non-fused (two roundings), matching the C baseline.
 * All inputs are loaded before the output store so dst may alias src or m.
 * Array kernels preload the matrix once and keep only the output accumulators
 * in callee-saved d8-d9; SP stays 8-byte aligned.
 */
.syntax unified
.arch armv6k
.fpu vfp
.arm

.section .text.DuskMtxMultVecArm11,"ax",%progbits
.balign 4
.global DuskMtxMultVecArm11
.hidden DuskMtxMultVecArm11
.type DuskMtxMultVecArm11,%function
DuskMtxMultVecArm11:
    .fnstart
    vldmia r1, {s0-s2}
    vldmia r0!, {s4-s7}
    vmul.f32 s8, s1, s5
    vmla.f32 s8, s0, s4
    vmla.f32 s8, s2, s6
    vadd.f32 s8, s8, s7
    vldmia r0!, {s4-s7}
    vmul.f32 s9, s1, s5
    vmla.f32 s9, s0, s4
    vmla.f32 s9, s2, s6
    vadd.f32 s9, s9, s7
    vldmia r0!, {s4-s7}
    vmul.f32 s10, s1, s5
    vmla.f32 s10, s0, s4
    vmla.f32 s10, s2, s6
    vadd.f32 s10, s10, s7
    vstmia r2, {s8-s10}
    bx lr
    .fnend
.size DuskMtxMultVecArm11, .-DuskMtxMultVecArm11

.section .text.DuskMtxMultVecSRArm11,"ax",%progbits
.balign 4
.global DuskMtxMultVecSRArm11
.hidden DuskMtxMultVecSRArm11
.type DuskMtxMultVecSRArm11,%function
DuskMtxMultVecSRArm11:
    .fnstart
    vldmia r1, {s0-s2}
    vldmia r0!, {s4-s7}
    vmul.f32 s8, s1, s5
    vmla.f32 s8, s0, s4
    vmla.f32 s8, s2, s6
    vldmia r0!, {s4-s7}
    vmul.f32 s9, s1, s5
    vmla.f32 s9, s0, s4
    vmla.f32 s9, s2, s6
    vldmia r0!, {s4-s7}
    vmul.f32 s10, s1, s5
    vmla.f32 s10, s0, s4
    vmla.f32 s10, s2, s6
    vstmia r2, {s8-s10}
    bx lr
    .fnend
.size DuskMtxMultVecSRArm11, .-DuskMtxMultVecSRArm11

.section .text.DuskMtxMultVecArrayArm11,"ax",%progbits
.balign 4
.global DuskMtxMultVecArrayArm11
.hidden DuskMtxMultVecArrayArm11
.type DuskMtxMultVecArrayArm11,%function
DuskMtxMultVecArrayArm11:
    .fnstart
    vpush {d8-d9}
    .vsave {d8-d9}
    vldmia r0, {s4-s15}
    cmp r3, #0
    beq .Lmultvec_array_done
.Lmultvec_array_loop:
    vldmia r1!, {s0-s2}
    vmul.f32 s16, s1, s5
    vmla.f32 s16, s0, s4
    vmla.f32 s16, s2, s6
    vadd.f32 s16, s16, s7
    vmul.f32 s17, s1, s9
    vmla.f32 s17, s0, s8
    vmla.f32 s17, s2, s10
    vadd.f32 s17, s17, s11
    vmul.f32 s18, s1, s13
    vmla.f32 s18, s0, s12
    vmla.f32 s18, s2, s14
    vadd.f32 s18, s18, s15
    vstmia r2!, {s16-s18}
    subs r3, r3, #1
    bne .Lmultvec_array_loop
.Lmultvec_array_done:
    vpop {d8-d9}
    bx lr
    .fnend
.size DuskMtxMultVecArrayArm11, .-DuskMtxMultVecArrayArm11

.section .text.DuskMtxMultVecArraySRArm11,"ax",%progbits
.balign 4
.global DuskMtxMultVecArraySRArm11
.hidden DuskMtxMultVecArraySRArm11
.type DuskMtxMultVecArraySRArm11,%function
DuskMtxMultVecArraySRArm11:
    .fnstart
    vpush {d8-d9}
    .vsave {d8-d9}
    vldmia r0, {s4-s15}
    cmp r3, #0
    beq .Lmultvec_sr_array_done
.Lmultvec_sr_array_loop:
    vldmia r1!, {s0-s2}
    vmul.f32 s16, s1, s5
    vmla.f32 s16, s0, s4
    vmla.f32 s16, s2, s6
    vmul.f32 s17, s1, s9
    vmla.f32 s17, s0, s8
    vmla.f32 s17, s2, s10
    vmul.f32 s18, s1, s13
    vmla.f32 s18, s0, s12
    vmla.f32 s18, s2, s14
    vstmia r2!, {s16-s18}
    subs r3, r3, #1
    bne .Lmultvec_sr_array_loop
.Lmultvec_sr_array_done:
    vpop {d8-d9}
    bx lr
    .fnend
.size DuskMtxMultVecArraySRArm11, .-DuskMtxMultVecArraySRArm11

.section .text.DuskMtxROMultVecArrayArm11,"ax",%progbits
.balign 4
.global DuskMtxROMultVecArrayArm11
.hidden DuskMtxROMultVecArrayArm11
.type DuskMtxROMultVecArrayArm11,%function
DuskMtxROMultVecArrayArm11:
    .fnstart
    vpush {d8-d9}
    .vsave {d8-d9}
    vldmia r0, {s4-s15}
    cmp r3, #0
    beq .Lromultvec_array_done
.Lromultvec_array_loop:
    vldmia r1!, {s0-s2}
    vmul.f32 s16, s1, s7
    vmla.f32 s16, s0, s4
    vmla.f32 s16, s2, s10
    vadd.f32 s16, s16, s13
    vmul.f32 s17, s1, s8
    vmla.f32 s17, s0, s5
    vmla.f32 s17, s2, s11
    vadd.f32 s17, s17, s14
    vmul.f32 s18, s1, s9
    vmla.f32 s18, s0, s6
    vmla.f32 s18, s2, s12
    vadd.f32 s18, s18, s15
    vstmia r2!, {s16-s18}
    subs r3, r3, #1
    bne .Lromultvec_array_loop
.Lromultvec_array_done:
    vpop {d8-d9}
    bx lr
    .fnend
.size DuskMtxROMultVecArrayArm11, .-DuskMtxROMultVecArrayArm11

.section .note.GNU-stack,"",%progbits
