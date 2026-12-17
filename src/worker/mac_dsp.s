// wrapped in int64_t mac_dsp(const int16_t *a, const int16_t *b, uint32_t count);
// returns the sum of a[i] * b[i]. limitations: count must be even and non-zero. core instruction leveraging SMLALD for the MAC operations in ARM-DSP core. Using dual 16 bit SMLALD
    .syntax unified
    .thumb
    .text
    .global mac_dsp
    .type mac_dsp, %function // define wrapper function this is associated with in c to make sure compiler keeps in the same memory space
mac_dsp:
    push    {r4, r5} // pull registers r4 and r5 from scratch to stack. output register has to be clear, see line 19. 32 bits total split across 16 bit registers
    movs    r3, #0              // r3 : sum low word, clear registers
    mov     r12, #0             // r12 : sum high word, clear registers. r3 + r12 is 64 bits
1:  ldr     r4, [r0], #4        // a[i], a[i+1], r0 : array a from function, load to r4, shift by 4. define loopback point 
    ldr     r5, [r1], #4        // b[i], b[i+1], array b from function, same as above on r5
    smlald  r3, r12, r4, r5     // sum += a[i]*b[i] + a[i+1]*b[i+1], multiply high times low and sum. paralell 16 bit registers
    subs    r2, #2 // remove numbers from r2: count of numbers remaining in r4, r5
    bne     1b // loop back to break point 1:
    mov     r0, r3 // move lower word into r0. c function expects return in r0
    mov     r1, r12 // move upper word into r1. c function expects upper word return in r1
    pop     {r4, r5} // deallocate r4 and r5 from stack.
    bx      lr // return to c
    .size mac_dsp, . - mac_dsp // measures size of function, i think its used by the debugger or something
