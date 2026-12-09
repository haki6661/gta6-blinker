/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-navi - watches the navigation fields and the mod's state, and writes nothing.
 *
 * Why it exists: on 09.12.2026 the mod was hooked and running (the tick counter climbed by
 * ~1000 per second) while the distance field stayed at exactly 0 through 20,000 passes, with
 * a destination set in the game. Twenty one-second samples cannot tell "no instruction is
 * running right now" from "this field is no longer the right one", so this one watches for
 * three minutes at 200 ms and logs every change.
 *
 * Like the reader it includes only gemein.h, which has no write function: it cannot change
 * the game, not even by accident.
 */
#define OUT_LOG OUT_DIR "/navi.log"
#include "gemein.h"

#define ZUSTAND  (IMG_BASE + 0x0E7C5520ULL) /* the mod's state: +4 side, +16 announcement */
#define PAUSE_MS 200
#define DAUER_S  180

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- navi watch started (read only): %d s at %d ms ---", DAUER_S, PAUSE_MS);

    const pid_t pid = spiel_holen("Navi watch");
    if (!pid) return 1;
    out("GTA 6 is pid %d; fields: id %llx, distance %llx", (int)pid,
        (unsigned long long)NAVI_ID, (unsigned long long)NAVI_DIST);

    const int runden = (DAUER_S * 1000) / PAUSE_MS;
    int32_t kennung = 0, k_alt = -12345;
    float dist = 0.0f, d_alt = -1.0f;
    uint32_t ansage = 0, seite = 0, takt = 0, takt0 = 0;
    int mit_entfernung = 0, zeilen = 0;
    float groesste = 0.0f;

    rd(pid, ZUSTAND + 0x18, &takt0, 4);
    for (int i = 0; i < runden; ++i) {
        usleep((unsigned)PAUSE_MS * 1000);
        if (rd(pid, NAVI_ID, &kennung, 4) != 0) { out("read failed - game gone?"); break; }
        rd(pid, NAVI_DIST, &dist, 4);
        rd(pid, ZUSTAND + 16, &ansage, 4);
        rd(pid, ZUSTAND + 4, &seite, 4);
        if (dist != 0.0f) { ++mit_entfernung; if (dist > groesste) groesste = dist; }
        if (dist != d_alt || kennung != k_alt) {
            if (++zeilen <= 300)
                out("%6.1f s  id %2d  distance %8.2f m  announcement %08x  side %u",
                    (double)i * PAUSE_MS / 1000.0, (int)kennung, (double)dist, ansage, seite);
            d_alt = dist; k_alt = kennung;
        }
    }
    rd(pid, ZUSTAND + 0x18, &takt, 4);
    out("Result: %d samples, %d of them with a distance, largest %.2f m, %d changes, "
        "block ran %u times meanwhile", runden, mit_entfernung, (double)groesste, zeilen,
        (unsigned)(takt - takt0));
    notify("Navi watch: %d of %d samples had a distance (max %.0f m)",
           mit_entfernung, runden, (double)groesste);
    return 0;
}
