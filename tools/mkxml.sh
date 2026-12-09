#!/bin/bash
# Builds the XML patch of the mod, in the format of VI-Patch / ps-patch-system.
#   tools/mkxml.sh
# Writes PPSA38500_gta6_blinker.xml (a complete patch file) and
# PPSA38500_gta6_blinker_block.xml (just the <Metadata> block, to paste into an existing file).
#
# Every jump distance is computed by the assembler, never by hand: the three pieces are
# assembled at their final addresses and their bytes are taken as they are.
set -euo pipefail
cd "$(dirname "$0")/.."

BLOCK=0x936A940          # our text reservation, 0x8F6A940 + image base
CAVE=0x936AFE0           # the chain cave, in a gap of its own between two other mods
SITE=0x707C1FB           # the call of the lock function in the script tick
LOCKFN=0x401050          # the lock function: where the call pointed originally
# The fraction at which the indicator comes on, as the amount the block takes off the float's
# bit pattern - see abzug_aus_prozent() in payload/main.c. 0x280000 is the difference between
# the bits of 100.0f and 80.0f, so: 80 percent of the distance at which the turn was announced.
# Not a number of metres on purpose, so the patch is right in metric and imperial games alike.
ABZUG=0x280000
NACHLAUF=1000            # run-on in milliseconds of game time

bytes() {                # bytes <asm file> <address> [SYMBOL=value ...] -> hex on stdout
  local src="$1" addr="$2"; shift 2
  local defs=(); for d in "$@"; do defs+=(--defsym "$d"); done
  local t; t=$(mktemp -d)
  as "${defs[@]}" -o "$t/o.o" "payload/asm/$src"
  ld -Ttext="$addr" --defsym _start="$addr" -o "$t/o.elf" "$t/o.o" 2>/dev/null \
    || ld -Ttext="$addr" -o "$t/o.elf" "$t/o.o"
  objcopy -O binary -j .text "$t/o.elf" "$t/o.bin"
  xxd -p "$t/o.bin" | tr -d '\n'
  rm -rf "$t"
}

B=$(bytes blinker.S "$BLOCK" DATEN=0xEBC5520 TAKT=0xEBC5538 SPERRE=0xEBC5534 \
          FEST=1 VOR_ABZUG="$ABZUG" VOR_NACHLAUF="$NACHLAUF")
C=$(bytes cave.S "$CAVE" BLOCK="$BLOCK" LOCKFN="$LOCKFN")
S=$(bytes site.S "$SITE" CAVE="$CAVE")

[ ${#C} -eq 20 ] || { echo "chain cave is ${#C} nibbles, expected 20" >&2; exit 1; }
[ ${#S} -eq 10 ] || { echo "call site is ${#S} nibbles, expected 10" >&2; exit 1; }
# The block must stay inside our reservation: it has to end before the chain cave.
[ $(( BLOCK + ${#B} / 2 )) -le $(( CAVE )) ] \
  || { echo "block of $(( ${#B} / 2 )) bytes runs into the chain cave" >&2; exit 1; }

NOTE="When the navigation announces a turn, the car's own indicator comes on once four fifths of the way to it have been covered, and goes off again one second after the instruction is gone. Set by the game's own function, so it blinks, ticks and cancels like it does for traffic. Single player only. Do not enable together with mods that use the same free code space: ViceTuner, LPZ Framegen, vice-mod-menu-ps5, rawaim or GTA VI TR."

block() {
  printf '  <Metadata Title="Grand Theft Auto VI" Name="Indicator follows the navigation" Note="%s" Author="Henk" PatchVer="1.0" AppVer="01.002.001" AppElf="eboot.bin">\n' "$NOTE"
  printf '    <PatchList>\n'
  printf '      <Line Type="bytes" Address="0x%08x" Value="%s" />\n' "$BLOCK" "$B"
  printf '      <Line Type="bytes" Address="0x%08x" Value="%s" />\n' "$CAVE" "$C"
  printf '      <Line Type="bytes" Address="0x%08x" Value="%s" />\n' "$SITE" "$S"
  printf '    </PatchList>\n'
  printf '  </Metadata>\n'
}

block > PPSA38500_gta6_blinker_block.xml
{ printf '<?xml version="1.0" encoding="utf-8"?>\n<Patch>\n'; block; printf '</Patch>\n'; } \
  > PPSA38500_gta6_blinker.xml

echo "block $(( ${#B} / 2 )) bytes at $BLOCK, cave 10 at $CAVE, site 5 at $SITE"
echo "-> PPSA38500_gta6_blinker.xml and PPSA38500_gta6_blinker_block.xml"
