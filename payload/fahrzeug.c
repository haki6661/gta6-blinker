/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-fahrzeug - looks at the car the mod hands to the game function, and writes nothing.
 *
 * On 09.12.2026 the block was hooked, ran ~800 times a second, decided correctly and called the
 * game function once (the test build's counter proves the call returned) - and no indicator came
 * on. The game function itself does little: it resolves the handle, checks that the object is a
 * vehicle, and only then throws the light switch. If the check fails it returns in silence, which
 * looks exactly like this.
 *
 * So this payload reads the two fields in the vehicle object that were measured on 08.12.2026
 * while Henk was indicating by hand. If they are set, the game function did its work and the
 * trouble lies further down; if they are not, it returned early.
 *
 * Only gemein.h, so there is no write function in it.
 */
#define OUT_LOG OUT_DIR "/fahrzeug.log"
#include "gemein.h"

#define DIAG      (IMG_BASE + 0x0E7C5560ULL) /* the test build's diagnostic area */
#define D_VEH_A   0x08
#define D_FAHRZ   0x20
#define D_HANDLE  0x28
#define D_RUFE    0x48

#define BL_FLAG   0xC6    /* bit 2: the indicator is running (off 1, on 5) */
#define BL_SIDE   0xA7E   /* 10 = left, 11 = right */
#define BL_ANZ    0x2C6   /* follows the state, does not drive the lamp */

static void dump(pid_t pid, uint64_t von, size_t len, const char *was)
{
    uint8_t b[64];
    if (len > sizeof(b)) len = sizeof(b);
    if (rd(pid, von, b, len) != 0) { out("  %s (%llx): not readable", was, (unsigned long long)von); return; }
    char z[3*64+1]; size_t p = 0;
    for (size_t i = 0; i < len; ++i) p += (size_t)snprintf(z + p, sizeof(z) - p, "%02x ", b[i]);
    out("  %s (%llx): %s", was, (unsigned long long)von, z);
}

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- vehicle check started (read only) ---");

    const pid_t pid = spiel_holen("Vehicle check");
    if (!pid) return 1;

    uint64_t veh_a = 0, fahrz = 0, h_lo = 0, h_hi = 0;
    uint32_t rufe = 0;
    rd(pid, DIAG + D_VEH_A, &veh_a, 8);
    rd(pid, DIAG + D_FAHRZ, &fahrz, 8);
    rd(pid, DIAG + D_HANDLE, &h_lo, 8);
    rd(pid, DIAG + D_HANDLE + 8, &h_hi, 8);
    rd(pid, DIAG + D_RUFE, &rufe, 4);
    out("What the block noted: first pointer %llx, vehicle handed over %llx",
        (unsigned long long)veh_a, (unsigned long long)fahrz);
    out("  handle %016llx %016llx, game function returned %u time(s)",
        (unsigned long long)h_lo, (unsigned long long)h_hi, (unsigned)rufe);
    if (fahrz < 0x10000) { out("no vehicle noted - the test build has not run in a car"); return 0; }

    uint8_t flag = 0, anz = 0; uint16_t seite = 0;
    int ok = rd(pid, fahrz + BL_FLAG, &flag, 1) == 0
          && rd(pid, fahrz + BL_SIDE, &seite, 2) == 0
          && rd(pid, fahrz + BL_ANZ,  &anz, 1) == 0;
    if (!ok) { out("the vehicle is not readable at %llx - the pointer is stale", (unsigned long long)fahrz); return 0; }
    out("In the vehicle: +0xC6 = %02x (bit 2 %s), +0xA7E = %u (%s), +0x2C6 = %02x",
        flag, (flag & 4) ? "SET: the indicator is running" : "clear: it is not running",
        (unsigned)seite, seite == 10 ? "left" : seite == 11 ? "right" : "neither", anz);
    dump(pid, fahrz + 0xC0, 16, "around +0xC0");
    dump(pid, fahrz + 0xA78, 16, "around +0xA78");
    dump(pid, fahrz + 0x2C0, 16, "around +0x2C0");
    notify("Vehicle check: +0xC6 = %02x, side %u - see fahrzeug.log", flag, (unsigned)seite);
    return 0;
}
