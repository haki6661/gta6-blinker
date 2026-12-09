/* SPDX-License-Identifier: MIT
 * This block depends on no SDK header and is therefore under MIT:
 * build it into your own trainers and mod menus as you like. A mention would be nice.
 */
/* Measuring build for gta6-blinker - calls NOTHING.
 *
 * After the crash of 09.12.2026 the question is whether the hook site
 * (0x707C1FB, call of the lock function in "player character") is called by several threads
 * at once. It was measured to run about 500 times per second, so
 * about 17 times per frame - that can be one thread that runs often, or several.
 *
 * Whether the indicator block needs protection depends on it: if two threads
 * run through it at once, both can see the same change and both call the native.
 * ncall deliberately has a "lock cmpxchg" at the same spot.
 *
 * This block touches only its own addresses. No game function, no game field, no writing
 * outside MESS and TAB. It cannot kill the game, except by its mere presence
 * at the hook site.
 *
 * How to tell the threads apart: each thread has its own stack. The upper bits of rsp
 * (without the lowest 20, i.e. in steps of 1 MiB) are therefore an id of the thread.
 * Eight slots, each with the id and how often it came by.
 *
 * MESS:
 *   +0x00 u32 lock (0 free, 1 taken) - only for counting, the block holds it for a tiny moment
 *   +0x04 u32 ticks in total
 *   +0x08 u32 how often the lock was already taken
 *   +0x0C u32 how often the table was full (more than eight threads)
 * TAB: eight pairs of 16 bytes - id of the thread, count
 *
 * Build: tools/asm.sh messer 0x936A000 MESS=0x9369340 TAB=0x9369380
 */
.intel_syntax noprefix
.globl _start
_start:
    pushfq
    push rax
    push rcx
    push rdx

    inc  dword ptr ds:[MESS+4]       /* ticks in total */

    /* Register thread: the id is rsp without the lowest 20 bits */
    mov  rax, rsp
    shr  rax, 20
    mov  ecx, TAB
    mov  edx, 8
suche:
    cmp  [rcx], rax
    je   gefunden
    cmp  qword ptr [rcx], 0
    je   neuer_strang
    add  rcx, 16
    dec  edx
    jnz  suche
    inc  dword ptr ds:[MESS+12]      /* table full */
    jmp  sperre
neuer_strang:
    mov  [rcx], rax
gefunden:
    inc  qword ptr [rcx+8]

    /* Take the lock and release it again right away. That anything collides here is
     * unlikely, because the window is tiny - the thread table is the
     * real answer. The counter costs nothing and can only confirm. */
sperre:
    xor  eax, eax
    mov  ecx, 1
    lock cmpxchg dword ptr ds:[MESS], ecx
    jne  besetzt
    mov  dword ptr ds:[MESS], 0
    jmp  fertig
besetzt:
    lock inc dword ptr ds:[MESS+8]
fertig:
    pop  rdx
    pop  rcx
    pop  rax
    popfq
    ret
