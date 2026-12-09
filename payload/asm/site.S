/* SPDX-License-Identifier: MIT
 * The five bytes of the call site, redirected to our chain cave. In the original they are
 * "call <lock function>". Built by tools/mkxml.sh with --defsym CAVE=.
 */
.intel_syntax noprefix
.text
.globl _start
_start:
    call CAVE
