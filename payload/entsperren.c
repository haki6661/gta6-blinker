/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-entsperren - TEST: lifts the game's block on the two indicators of the car the
 * character sits in, once, and watches for 20 seconds whether the game puts it back.
 *
 * On 10.12.2026 a car from the street stayed dark, and the light check showed why: in its light
 * object the bits of both indicators were set in the mask at +0x28. The light switch 0x68BF90
 * drops every ordinary request for a light whose bit is set there, in silence - only a caller
 * that passes its override flag gets through, and the indicator function does not.
 *
 * This payload answers the two questions a fix depends on: does the indicator work once the two
 * bits are gone, and does the game set them again. It writes ONE byte (the one holding bits 14
 * and 15 of the mask) and nothing else.
 */
#define OUT_LOG OUT_DIR "/entsperren.log"
#include "gemein.h"

#define SPIELER 0x0E0DBCB0ULL
#define BITS    0xC0   /* bits 14 and 15 of the mask, seen from its second byte */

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
    out("--- unblock test started ---");
    const pid_t pid = spiel_holen("Unblock test");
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

    const uint64_t vor = q(pid, obj + 0x28);
    out("car %llx, light object %llx: blocking mask %016llx, state %016llx", (unsigned long long)fzg,
        (unsigned long long)obj, (unsigned long long)vor, (unsigned long long)q(pid, obj + 0x20));
    if (!((vor >> 8) & BITS)) { out("neither indicator is blocked - nothing to do"); return 0; }

    uint8_t neu = (uint8_t)((vor >> 8) & (uint8_t)~BITS);
    const int rc = kernel_proc_copyin(pid, &neu, (intptr_t)(obj + 0x29), 1);
    out("one byte written at %llx (rc %d): mask now %016llx", (unsigned long long)(obj + 0x29), rc,
        (unsigned long long)q(pid, obj + 0x28));

    uint64_t alt_m = ~0ULL, alt_z = ~0ULL;
    for (int i = 0; i < 100; ++i) {                 /* 20 s at 200 ms */
        const uint64_t m = q(pid, obj + 0x28), z = q(pid, obj + 0x20);
        if (m != alt_m || z != alt_z)
            out("  %4.1f s  mask %016llx  state %016llx  (left on %d blocked %d, right on %d blocked %d)", i * 0.2,
                (unsigned long long)m, (unsigned long long)z, (int)((z >> 15) & 1), (int)((m >> 15) & 1),
                (int)((z >> 14) & 1), (int)((m >> 14) & 1));
        alt_m = m; alt_z = z;
        usleep(200000);
    }
    out("watch ended: mask %016llx", (unsigned long long)q(pid, obj + 0x28));
    return 0;
}
