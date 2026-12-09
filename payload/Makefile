# SPDX-License-Identifier: GPL-3.0-or-later
ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif
ELF    := gta6-blinker.elf
LESER  := gta6-blinker-leser.elf
NAVI   := gta6-blinker-navi.elf
FAHRZ  := gta6-blinker-fahrzeug.elf
LEUCHT := gta6-blinker-leuchten.elf
ENTSP  := gta6-blinker-entsperren.elf
HEBEL  := gta6-blinker-hebel.elf
CFLAGS := -std=gnu11 -Wall -Wextra -O2
all: $(ELF) $(LESER) $(NAVI) $(FAHRZ) $(LEUCHT) $(ENTSP) $(HEBEL)
$(ELF): main.c gemein.h blinker.h messer.h
	$(CC) $(CFLAGS) -o $@ main.c
# The reader includes only gemein.h and therefore has no write function.
$(LESER): leser.c gemein.h
	$(CC) $(CFLAGS) -o $@ leser.c
# The navi watch also includes only gemein.h: read only.
$(NAVI): navi.c gemein.h
	$(CC) $(CFLAGS) -o $@ navi.c
# The vehicle check also includes only gemein.h: read only.
$(FAHRZ): fahrzeug.c gemein.h
	$(CC) $(CFLAGS) -o $@ fahrzeug.c
# The light check walks the game function's path by reading: gemein.h only.
$(LEUCHT): leuchten.c gemein.h
	$(CC) $(CFLAGS) -o $@ leuchten.c
# TEST, writes one byte into the game: lifts the block on the indicators and watches.
$(ENTSP): entsperren.c gemein.h
	$(CC) $(CFLAGS) -o $@ entsperren.c
# The stalk watch logs every change of the two indicators for 90 s: gemein.h only, read only.
$(HEBEL): hebel.c gemein.h
	$(CC) $(CFLAGS) -o $@ hebel.c
clean:
	rm -f $(ELF) $(LESER) $(NAVI) $(FAHRZ) $(LEUCHT) $(ENTSP) $(HEBEL)
