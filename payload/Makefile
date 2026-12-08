# SPDX-License-Identifier: GPL-3.0-or-later
ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif
ELF := gta6-blinker.elf
CFLAGS := -std=gnu11 -Wall -Wextra -O2
all: $(ELF)
$(ELF): main.c blinker.h
	$(CC) $(CFLAGS) -o $@ main.c
clean:
	rm -f $(ELF)
