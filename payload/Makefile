# SPDX-License-Identifier: GPL-3.0-or-later
ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif
ELF    := gta6-blinker.elf
LESER  := gta6-blinker-leser.elf
CFLAGS := -std=gnu11 -Wall -Wextra -O2
all: $(ELF) $(LESER)
$(ELF): main.c gemein.h blinker.h messer.h
	$(CC) $(CFLAGS) -o $@ main.c
# Der Leser bindet nur gemein.h ein und hat damit keine Schreibfunktion.
$(LESER): leser.c gemein.h
	$(CC) $(CFLAGS) -o $@ leser.c
clean:
	rm -f $(ELF) $(LESER)
