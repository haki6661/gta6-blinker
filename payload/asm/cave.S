/* SPDX-License-Identifier: MIT
 * The chain cave: ten bytes that call our block and then jump on to the game's lock function,
 * so the call site behaves as before, only with our block in front of it.
 * Built by tools/mkxml.sh with --defsym BLOCK= and LOCKFN=.
 */
.intel_syntax noprefix
.text
.globl _start
_start:
    call BLOCK
    jmp  LOCKFN
