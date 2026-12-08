#!/bin/bash
# Baut ein Stueck Spiel-Code aus payload/phone/asm/<name>.S fuer eine feste Adresse und legt es als C-Feld ab.
#   tools/asm.sh <name> <adresse> [SYMBOL=wert ...]      -> payload/phone/<name>.h, zeigt die Zerlegung
set -euo pipefail
cd "$(dirname "$0")/../payload"
name="$1"; addr="$2"; shift 2
defs=(); for d in "$@"; do defs+=(--defsym "$d"); done
t=$(mktemp -d)
as "${defs[@]}" -o "$t/o.o" "asm/$name.S"
ld -Ttext="$addr" --defsym _start="$addr" -o "$t/o.elf" "$t/o.o" 2>/dev/null || ld -Ttext="$addr" -o "$t/o.elf" "$t/o.o"
objcopy -O binary -j .text "$t/o.elf" "$t/o.bin"
objdump -d -M intel "$t/o.elf" | sed -n '7,$p' | cut -f1,3
up=$(echo "$name" | tr a-z A-Z)
{
  echo "/* Erzeugt von tools/asm.sh aus asm/$name.S - nicht von Hand aendern. */"
  echo "#define ${up}_ADDR ${addr}ULL"
  for d in "$@"; do echo "#define ${up}_${d%%=*} ${d#*=}ULL"; done
  echo "static const uint8_t ${up}_CODE[] = {$(xxd -p "$t/o.bin" | tr -d '\n' | sed 's/../0x&,/g')};"
} > "$name.h"
echo "$(stat -c %s "$t/o.bin") Byte -> $name.h"
rm -rf "$t"
