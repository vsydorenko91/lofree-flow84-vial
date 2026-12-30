.syntax unified
.cpu arm7tdmi
.arm
/* Linked at 0x2020. The loader forwards IRQ to 0x2320 and FIQ to 0x2300 while
 * the word at 0x400000 is not 1. Neither is enabled here. */
.section .entry,"ax",%progbits
.global vectors, reset
vectors:
    b reset
    .rept 7
    b .
    .endr
reset:
    msr cpsr_c, #0xd3
    ldr sp, =_top
    mov r2, #0
    mov r0, #0x400000
    str r2, [r0]
    ldr r0, =_zero
    ldr r1, =_end
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    ldr r0, =_data
    ldr r1, =_data_end
    ldr r2, =_load
2:  cmp r0, r1
    ldrblo r3, [r2], #1
    strblo r3, [r0], #1
    blo 2b
    ldr r0, =main_loop
    bx r0
.ltorg
    .org vectors+0x2e0   /* 0x2300 */
    b .
    .org vectors+0x300   /* 0x2320 */
    b .

.text                    /* 64-bit product, which Thumb cannot do */
.global __aeabi_lmul
.type __aeabi_lmul,%function
__aeabi_lmul:
    mul ip, r1, r2
    mla ip, r0, r3, ip
    mov r3, r0
    umull r0, r1, r3, r2
    add r1, r1, ip
    bx lr
