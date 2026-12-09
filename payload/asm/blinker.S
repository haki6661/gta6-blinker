/* SPDX-License-Identifier: MIT
 * This block depends on no SDK header and is therefore under MIT:
 * build it into your own trainers and mod menus as you like. A mention would be nice.
 */
/* Navigation indicators for GTA 6 01.002.001.
 *
 * Runs as its own block in the game. It is hooked into the script tick: the game function
 * "player character" (0x707C1D0) calls the lock function at 0x707C1FB, and that call
 * points to a chain cave instead, which goes first here and then on to the previous
 * target. ncall uses the same spot, because game functions can be called safely exactly
 * there. After installation no payload is needed any more.
 *
 * The indicator is set through the game native, not by writing into vehicle fields:
 *   0x71B07F0  SET_VEHICLE_INDICATOR_LIGHTS(handle[2 slots], side, on)
 *              side 1 = left, side 0 = right;  "off" needs both sides
 * This is the way confirmed on screen on 08.12.2026. **One call is enough**, the game
 * keeps blinking by itself. So this block only calls when the target state changes.
 * Writing to +0xA7E / +0xC6 was the wrong way: visible in memory, no effect on screen
 * (checked on the evening of 08.12.2026).
 *
 * Path to the vehicle, copied from "vehicle of the character" (0x719F040):
 *   [0xE0DBCB0] -> holder, +0x9C is the handle of the player character
 *   0x411560(handle) -> player character
 *   bit 5 in +0x10 and +0x8A8 not 0 -> vehicle in +0x8A8, otherwise in +0x8B8
 *   0xC962F0(vehicle, &out16, 2) -> the 16-byte handle the native needs
 *
 * Navigation fields (fixed addresses):
 *   0xB30AD00 int32 id of the instruction: odd = right, even = left, 0 = none
 *   0xB30AD28 float distance to the instruction, exactly 0 while none is running. The unit is
 *             not relied on anywhere: the mod blinks at a fraction of the distance at which the
 *             instruction was announced, so it is right in metric and in imperial games alike.
 *
 * Own data (DATEN, 20 bytes):
 *   +0x00 u32 the fraction, as a subtraction in the bit domain. 0 switches the mod off.
 *   +0x04 u32 state: 0 off, 1 left, 2 right. Only on a change is a call made.
 *   +0x08 u32 run-on in ticks: this long the indicator stays on after the instruction.
 *             The distance drops to 0 already at the junction; without run-on the
 *             indicator would go off there instead of running during the turn. 0 = no run-on.
 *   +0x0C u32 game time at which the run-on ends. 0 = no run-on running.
 *   +0x10 u32 float bits of the distance at which the running instruction was announced.
 *             0 while no instruction is running.
 * TAKT: u32, runs freely as long as the mod is on - lets you measure from outside
 *       how many ticks a second has (the hook sits in the script tick, not in the frame).
 *
 * All registers are saved, rdi too: the chain cave then jumps on to the
 * lock function, which expects rdi.
 *
 * Protection against concurrent entry (SPERRE, 4 bytes): measured on 09.12.2026 that
 * the hook site is called by three threads (stacks 7ee9/7eea/7eeb, 90k/478k/6
 * passes in just under seven minutes). If two run through the block at once, both see
 * the same change and both call the native. Whoever does not get the lock does nothing
 * this time - the next tick comes in milliseconds. The ncall of gta6-phone does the same
 * at the same spot.
 *
 * Build: tools/asm.sh blinker 0x936A000 DATEN=0x9369340 TAKT=0x9369380 SPERRE=0x9369360
 */
.intel_syntax noprefix
.set NAVI_ID,    0x0B30AD00
.set NAVI_DIST,  0x0B30AD28
.set SPIELER,    0x0E0DBCB0
.set AUFLOESER,  0x00411560     /* handle -> object; table lookup, no stack */
.set ZUHANDLE,   0x00C962F0     /* object -> 16-byte handle: (rdi=obj, rsi=&out16, edx=2) */
.set SPIELZEIT,  0x0EB99610     /* millisecond counter of the game (u32, wraps around) */
.set NATIVE,     0x071B07F0     /* SET_VEHICLE_INDICATOR_LIGHTS */
.set LEUCHTEN,   0x01217640     /* index of the car -> its light object; table lookup, no stack */
.set L_SPERRE,   0x28           /* in the light object: mask of the lights that are blocked */
.set FREI,       -0xC001        /* all ones but bits 14 (right) and 15 (left), as a signed imm32 */
.set ABZUG,      DATEN
.set STAND,      DATEN+4
.set NACHLAUF,   DATEN+8
.set ABLAUF,     DATEN+12     /* game time at which the run-on ends; 0 = no run-on */
.set ANSAGE,     DATEN+16     /* distance at which the running instruction was announced */
.set P_HANDLE,   0x9C
.set P_FLAG,     0x10
.set P_BIT,      0x20
.set P_VEH_A,    0x8A8
.set P_VEH_B,    0x8B8
/* Space on the stack. Nothing may live in registers across a call. */
.set L_HANDLE,   0x00           /* 16 bytes vehicle handle                      */
.set L_ARGS,     0x10           /* four argument slots of 8 bytes               */
.set L_ERG,      0x30           /* 16 bytes result                              */
.set L_KTX,      0x40           /* pointer args, pointer result, count          */
.set L_SOLL,     0x58           /* u32 target state                             */
.set L_REST,     0x5C           /* u32 calls still pending                      */
.globl _start
_start:
    push rax
    push rcx
    push rdx
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    sub  rsp, 0x68              /* 9*8 + 0x68 = 176, the stack stays aligned */

    /* Take the lock. If another thread holds it right now, this pass does
     * nothing at all - the tick is not counted either. */
    xor  eax, eax
    mov  ecx, 1
    lock cmpxchg dword ptr ds:[SPERRE], ecx
    jne  raus                   /* someone is already in */

    /* Two builds from this one source. The payload writes threshold and run-on into our bss
     * before the block starts, and can change them later through the settings file. An XML patch
     * writes code only and cannot write the bss, so there the two values are immediates - the
     * patch is then fixed, and "off" is the patch list rather than a fraction of 0. */
.ifdef FEST
    mov  r10d, VOR_ABZUG
.else
    mov  r10d, ds:[ABZUG]
.endif
    test r10d, r10d
    je   fertig                 /* mod off */
    inc  dword ptr ds:[TAKT]

    /* Target state: 0 off, 1 left, 2 right.
     * Both navigation values are non-negative floats; for those the integer
     * comparison behaves like the float comparison, so no SSE. */
.ifdef ZWANG
    /* Test build (tools/asm.sh ... ZWANG=2 DIAG=<address>): no navigation at all, the target
     * state is forced. The decision logic is left out, and the bytes it saves pay for the
     * diagnostic stores below - the block must stay inside its 544 reserved bytes. */
    mov  edx, ZWANG
.else
    mov  edx, ds:[NAVI_DIST]
    test edx, edx
    je   keine_anweisung        /* exactly 0: no instruction is running */

    /* The indicator comes on at a FRACTION of the distance at which this instruction was
     * announced, not at a fixed number of metres. That way the mod is right whether the game
     * shows metres or feet, because it never needs to know the unit. ANSAGE keeps the largest
     * distance seen while this instruction runs, which is the announcement distance.
     *
     * Dividing by a constant is a subtraction here: for positive floats the bit pattern is a
     * piecewise linear approximation of the logarithm, so taking a fixed amount off the bits
     * multiplies the value by a fixed factor. The approximation makes the factor wander by a
     * few percent within each binade - at an announcement of 130 to 145 it is a metre or two,
     * and it costs three instructions instead of SSE. */
    mov  eax, ds:[ANSAGE]
    cmp  edx, eax
    jbe  ansage_steht
    mov  ds:[ANSAGE], edx       /* farther than before: this is the announcement distance */
    mov  eax, edx
ansage_steht:
    sub  eax, r10d              /* the fraction, in the bit domain */
    cmp  edx, eax
    ja   aus                    /* still farther away than the fraction */
    mov  edx, ds:[NAVI_ID]
    test edx, edx
    jle  aus                    /* no valid id */
    and  edx, 1
    add  edx, 1                 /* even -> 1 left, odd -> 2 right */
    jmp  vergleich
keine_anweisung:
    and  dword ptr ds:[ANSAGE], 0   /* and, not mov: three bytes shorter, flags are free here */
aus:
    xor  edx, edx
.endif
vergleich:
    test edx, edx
    je   kein_soll
    and  dword ptr ds:[ABLAUF], 0    /* indicator should be on: a running deadline lapses */
    cmp  edx, ds:[STAND]
    je   fertig                 /* nothing changed: no call, the game keeps blinking by itself */
    jmp  handeln
kein_soll:
    cmp  dword ptr ds:[STAND], 0
    je   fertig                 /* already off */
    /* Run-on by real game time, not by ticks: the call site runs between
     * 640 and 1400 times per second depending on load, so a tick counter would not be a second. */
    mov  eax, ds:[ABLAUF]
    test eax, eax
    jnz  frist_pruefen
    mov  eax, ds:[SPIELZEIT]
.ifdef FEST
    add  eax, VOR_NACHLAUF
.else
    add  eax, ds:[NACHLAUF]
.endif
    jnz  frist_setzen
    inc  eax                    /* 0 means "no deadline", so step aside */
frist_setzen:
    mov  ds:[ABLAUF], eax
    jmp  fertig                 /* run-on begins, indicator stays on */
frist_pruefen:
    mov  ecx, ds:[SPIELZEIT]
    sub  ecx, eax
    js   fertig                 /* deadline not reached; overflow-safe thanks to the sign test */
    and  dword ptr ds:[ABLAUF], 0
handeln:
    mov  [rsp+L_SOLL], edx

    /* Find the vehicle */
    mov  r11, ds:[SPIELER]
    test r11, r11
    je   fertig
    mov  edi, [r11+P_HANDLE]
    call AUFLOESER
    test rax, rax
    je   fertig
.ifdef DIAG
    mov  r8, [rax+P_VEH_A]
    mov  qword ptr ds:[DIAG+0x08], r8       /* the first of the two vehicle pointers */
.endif
    mov  r11, [rax+P_VEH_A]
    test byte ptr [rax+P_FLAG], P_BIT
    je   zweites
    test r11, r11
    jne  gefunden
zweites:
    mov  r11, [rax+P_VEH_B]
gefunden:
    test r11, r11
    jne  nimm_handle
    and  dword ptr ds:[STAND], 0   /* in no vehicle: just remember */
    and  dword ptr ds:[ABLAUF], 0
    jmp  fertig
nimm_handle:
.ifdef DIAG
    mov  qword ptr ds:[DIAG+0x20], r11      /* the vehicle we hand to the game function */
.endif
    /* Lift the block on the two indicators first. The light switch behind the native
     * (0x68BF90) drops every ordinary request for a light whose bit is set in the mask at
     * +0x28 of the car's light object, in silence, and the native makes ordinary requests. The
     * game sets those bits itself - seen on 10.12.2026 in a car from the street, where both
     * indicators were off and blocked and the mod's calls went nowhere, and seen again within
     * two seconds of clearing them by hand. So they are cleared here, right before the call.
     * LEUCHTEN is the lookup the native itself uses. It touches eax, edi and rcx only (read
     * from its bytes), which is why r11 may live across this one call. */
    mov  edi, [r11+P_HANDLE]
    call LEUCHTEN
    test rax, rax
    je   ohne_leuchten
    lock and qword ptr [rax+L_SPERRE], FREI
ohne_leuchten:
    mov  rdi, r11
    lea  rsi, [rsp+L_HANDLE]
    push 2
    pop  rdx
    call ZUHANDLE

    /* Call frame of the native: pointer to the arguments, pointer to the result, count */
    lea  rax, [rsp+L_ARGS]
    mov  [rsp+L_KTX+0x00], rax
    lea  rax, [rsp+L_ERG]
    mov  [rsp+L_KTX+0x08], rax
    mov  dword ptr [rsp+L_KTX+0x10], 4

    /* "on" needs one call, "off" two - first side 1, then side 0 */
    xor  eax, eax
    cmp  dword ptr [rsp+L_SOLL], 0
    sete al
    inc  eax
    mov  [rsp+L_REST], eax

schleife:
    mov  eax, [rsp+L_SOLL]
    test eax, eax
    je   seite_aus
    mov  r9d, 1                 /* on */
    mov  ecx, 1                 /* 1 = left */
    cmp  eax, 2
    jne  fuellen
    xor  ecx, ecx               /* 0 = right */
    jmp  fuellen
seite_aus:
    xor  r9d, r9d
    mov  ecx, [rsp+L_REST]
    dec  ecx                    /* rest 2 -> side 1, rest 1 -> side 0 */
fuellen:
    /* The native overwrites the argument slots, so refill before every call. */
    mov  rax, [rsp+L_HANDLE]
    mov  [rsp+L_ARGS+0x00], rax
    mov  rax, [rsp+L_HANDLE+8]
    mov  [rsp+L_ARGS+0x08], rax
    mov  [rsp+L_ARGS+0x10], rcx
    mov  [rsp+L_ARGS+0x18], r9
    lea  rdi, [rsp+L_KTX]
.ifdef DIAG
    mov  r8, [rsp+L_HANDLE]
    mov  qword ptr ds:[DIAG+0x28], r8       /* the 16-byte handle, as passed */
    mov  r8, [rsp+L_HANDLE+8]
    mov  qword ptr ds:[DIAG+0x30], r8
.endif
    call NATIVE
.ifdef DIAG
    inc  dword ptr ds:[DIAG+0x48]           /* the game function returned this often */
.endif
    mov  eax, [rsp+L_REST]
    dec  eax
    mov  [rsp+L_REST], eax
    jnz  schleife

    mov  eax, [rsp+L_SOLL]
    mov  ds:[STAND], eax
fertig:
    mov  dword ptr ds:[SPERRE], 0   /* release the lock */
raus:
    add  rsp, 0x68
    pop  r11
    pop  r10
    pop  r9
    pop  r8
    pop  rdi
    pop  rsi
    pop  rdx
    pop  rcx
    pop  rax
    ret
