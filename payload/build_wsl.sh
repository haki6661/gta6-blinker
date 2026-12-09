#!/usr/bin/env bash
# Builds both payloads in WSL with the ps5-payload-dev SDK. Loads nothing onto the console.
set -euo pipefail
export PS5_PAYLOAD_SDK="$HOME/ps5/sdk/ps5-payload-sdk"
if [ -z "${LLVM_CONFIG:-}" ]; then
    for v in 20 19 18 17 16 15; do
        if command -v "llvm-config-$v" >/dev/null 2>&1; then export LLVM_CONFIG="$(command -v "llvm-config-$v")"; break; fi
    done
fi
cd "$(dirname "$0")/.."
bash tools/asm.sh blinker 0x936A940 DATEN=0xEBC5520 TAKT=0xEBC5534 SPERRE=0xEBC5530 >/dev/null
bash tools/asm.sh messer  0x936A940 MESS=0xEBC5520  TAB=0xEBC5540  >/dev/null
cd payload
make clean >/dev/null
make
ls -la gta6-blinker.elf gta6-blinker-leser.elf
