/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-hebel - watches the two indicators of the car the character sits in for 90
 * seconds and writes down every change: on or off, blocked or free, and who switched last.
 * It reads only.
 *
 * For the question the mod's unblocking rests on: who sets the game's block on the indicators.
 * The light switch notes in every light who switched it last (a number the caller passes: 4 is
 * the script function the mod uses, 5 the driving AI, 3 was seen in the car that stayed dark).
 * Tap the indicator stalk while this runs and the log says which number the stalk is, whether
 * it sets the block, and whether signalling by hand still works in a car the mod has unblocked.
 */
#define OUT_LOG OUT_DIR "/hebel.log"
#include "gemein.h"
#include <time.h>

static double jetzt(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

#define SPIELER  0x0E0DBCB0ULL
#define H_LINKS  0xE91D4563u
#define H_RECHTS 0xF9C8D7FCu
#define STAND    (IMG_BASE + 0x0E7C5524ULL)   /* the mod's own state: 0 off, 1 left, 2 right */

static uint64_t q(pid_t pid, uint64_t a) { uint64_t v = 0; rd(pid, a, &v, 8); return v; }
static uint32_t d(pid_t pid, uint64_t a) { uint32_t v = 0; rd(pid, a, &v, 4); return v; }
static uint16_t w(pid_t pid, uint64_t a) { uint16_t v = 0; rd(pid, a, &v, 2); return v; }
static uint8_t  b(pid_t pid, uint64_t a) { uint8_t  v = 0; rd(pid, a, &v, 1); return v; }

static uint64_t aus_pool(pid_t pid, uint32_t idx, uint32_t art, uint64_t a_breite, uint64_t a_tab,
                         uint32_t spalte, uint64_t a_pool, uint32_t o_gr, uint32_t o_basis)
{
    if ((idx & 0x3E0000u) != art) return 0;
    const uint32_t i = (idx & 0x1FFFFu) * d(pid, a_breite) + spalte;
    const uint16_t platz = w(pid, q(pid, a_tab) + 2ULL * i);
    if (platz == 0xFFFF) return 0;
    const uint64_t pool = q(pid, a_pool);
    return (uint64_t)platz * q(pid, pool + o_gr) + q(pid, pool + o_basis);
}

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- stalk watch started (read only): 90 s, about 20 readings a second ---");
    const pid_t pid = spiel_holen("Stalk watch");
    if (!pid) return 1;

    const uint64_t sp = q(pid, SPIELER);
    const uint64_t figur = sp > 0x10000 ? aus_pool(pid, d(pid, sp + 0x9C), 0x60000u, 0x0E0ECE4CULL, 0x0E0ECE58ULL,
                                                   0x47, 0x0E0ECE68ULL, 0x478, 0x470) : 0;
    if (!figur) { out("no character"); return 0; }
    const uint64_t a = q(pid, figur + 0x8A8), c = q(pid, figur + 0x8B8);
    const uint64_t fzg = ((b(pid, figur + 0x10) >> 5) & 1 && a) ? a : c;
    if (fzg < 0x10000) { out("the character is in no car"); return 0; }
    const uint64_t obj = aus_pool(pid, d(pid, fzg + 0x9C), 0x40000u, 0x0E0DBC74ULL, 0x0E0DBC80ULL, 0x1C,
                                  0x0E0DBC90ULL, 0x1C8, 0x1C0);
    if (!obj || q(pid, obj + 0x08) != fzg) { out("no light object for car %llx", (unsigned long long)fzg); return 0; }

    uint64_t e_l = 0, e_r = 0;
    const uint32_t n = d(pid, obj + 0x6C);
    const uint64_t lst = q(pid, obj + 0x70);
    for (uint32_t i = 0; i < n && i < 64; ++i) {
        const uint32_t name = d(pid, q(pid, lst + 0x28ULL * i + 8) + 0x0C);
        if (name == H_LINKS) e_l = lst + 0x28ULL * i;
        if (name == H_RECHTS) e_r = lst + 0x28ULL * i;
    }
    out("car %llx, light object %llx; columns: left on/blocked/last switched by, right the same, mod state",
        (unsigned long long)fzg, (unsigned long long)obj);

    uint32_t alt = ~0u; int zeilen = 0;
    const double t0 = jetzt();
    while (jetzt() - t0 < 90.0) {
        const uint64_t z = q(pid, obj + 0x20), m = q(pid, obj + 0x28);
        const unsigned ql = e_l ? b(pid, e_l + 0x25) & 0xF : 0xF, qr = e_r ? b(pid, e_r + 0x25) & 0xF : 0xF;
        const unsigned st = d(pid, STAND) & 3;
        const uint32_t bild = (uint32_t)((z >> 14) & 3) | (uint32_t)(((m >> 14) & 3) << 2) | (ql << 4) | (qr << 8) | (st << 12);
        if (bild != alt && zeilen < 400) {
            out("  %5.2f s  left %d/%d/%u  right %d/%d/%u  mod %u", jetzt() - t0, (int)((z >> 15) & 1), (int)((m >> 15) & 1), ql,
                (int)((z >> 14) & 1), (int)((m >> 14) & 1), qr, st);
            ++zeilen;
        }
        alt = bild;
        usleep(40000);
    }
    out("watch ended after %d lines", zeilen);
    return 0;
}
