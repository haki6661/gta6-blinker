/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-leuchten - walks the path the game's indicator function takes, by reading only.
 *
 * On 09.12.2026 the mod blinked in a car that belongs to the character and did nothing in a car
 * taken from the street. The game function (0x71B07F0) gives up in silence at several points, so
 * this payload follows it step by step in the memory of the running game and prints what it
 * finds at each of them:
 *
 *   character -> car               the way the block goes, 0x411560 done by hand
 *   car -> light object            0x1217640 done by hand: a slot table, a pool
 *   name of the light -> number    the table the light switch 0x68BF90 searches
 *   the light object itself        state mask (+0x20), blocking mask (+0x28), the list of lights
 *                                  this car has (+0x6C/+0x70) and the queue of requests (+0x14/+0x18)
 *
 * Run it once in a car that blinks and once in one that does not, and compare.
 * Only gemein.h, so there is no write function in it.
 */
#define OUT_LOG OUT_DIR "/leuchten.log"
#include "gemein.h"

#define SPIELER    0x0E0DBCB0ULL
#define H_LINKS    0xE91D4563u
#define H_RECHTS   0xF9C8D7FCu
#define H_WARN     0x45497C0Du

static uint64_t q(pid_t pid, uint64_t a) { uint64_t v = 0; rd(pid, a, &v, 8); return v; }
static uint32_t d(pid_t pid, uint64_t a) { uint32_t v = 0; rd(pid, a, &v, 4); return v; }
static uint16_t w(pid_t pid, uint64_t a) { uint16_t v = 0; rd(pid, a, &v, 2); return v; }
static uint8_t  b(pid_t pid, uint64_t a) { uint8_t  v = 0; rd(pid, a, &v, 1); return v; }

/* 0x411560 and 0x1217640 are the same few lines with different numbers: the index carries a kind
 * in bits 17..21, a slot table turns it into a slot, and the slot is an element of a pool. */
static uint64_t aus_pool(pid_t pid, uint32_t idx, uint32_t art, uint64_t a_breite, uint64_t a_tab,
                         uint32_t spalte, uint64_t a_pool, uint32_t o_gr, uint32_t o_basis, const char *was)
{
    if ((idx & 0x3E0000u) != art) {
        out("  %s: index %x has kind %x, the function wants %x -> it returns nothing", was, idx, idx & 0x3E0000u, art);
        return 0;
    }
    const uint32_t i = (idx & 0x1FFFFu) * d(pid, a_breite) + spalte;
    const uint16_t platz = w(pid, q(pid, a_tab) + 2ULL * i);
    if (platz == 0xFFFF) { out("  %s: index %x has no slot (0xFFFF) -> it returns nothing", was, idx); return 0; }
    const uint64_t pool = q(pid, a_pool);
    return (uint64_t)platz * q(pid, pool + o_gr) + q(pid, pool + o_basis);
}

static int nummer(pid_t pid, uint32_t hash)
{
    const uint32_t gruppen = d(pid, 0x0D056528ULL);
    const uint64_t daten = q(pid, 0x0D056530ULL);
    for (uint32_t g = 0; g < gruppen && g < 64; ++g)
        for (int k = 0; k < 16; ++k)
            if (b(pid, daten + g * 0x90ULL + k) == (hash & 0x7F) &&
                d(pid, daten + g * 0x90ULL + 0x10 + 8ULL * k) == hash)
                return (int)d(pid, daten + g * 0x90ULL + 0x14 + 8ULL * k);
    return -1;
}

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- light check started (read only) ---");
    const pid_t pid = spiel_holen("Light check");
    if (!pid) return 1;

    const uint64_t sp = q(pid, SPIELER);
    if (sp < 0x10000) { out("no player object"); return 0; }
    const uint32_t h_figur = d(pid, sp + 0x9C);
    const uint64_t figur = aus_pool(pid, h_figur, 0x60000u, 0x0E0ECE4CULL, 0x0E0ECE58ULL, 0x47,
                                    0x0E0ECE68ULL, 0x478, 0x470, "character");
    if (!figur) return 0;
    const uint64_t a = q(pid, figur + 0x8A8), c = q(pid, figur + 0x8B8);
    const uint64_t fzg = ((b(pid, figur + 0x10) >> 5) & 1 && a) ? a : c;
    out("character %llx (index %x), car %llx (+8A8 %llx, +8B8 %llx)", (unsigned long long)figur, h_figur,
        (unsigned long long)fzg, (unsigned long long)a, (unsigned long long)c);
    if (fzg < 0x10000) { out("the character is in no car"); return 0; }

    const uint32_t idx = d(pid, fzg + 0x9C);
    out("car: vtable %llx, kind byte +30 = %u, +B0 = %02x, index +9C = %x, extension list +10 = %llx",
        (unsigned long long)q(pid, fzg), b(pid, fzg + 0x30), b(pid, fzg + 0xB0), idx,
        (unsigned long long)q(pid, fzg + 0x10));

    const int n_l = nummer(pid, H_LINKS), n_r = nummer(pid, H_RECHTS), n_w = nummer(pid, H_WARN);
    out("light numbers: left %d, right %d, hazard %d", n_l, n_r, n_w);

    const uint64_t obj = aus_pool(pid, idx, 0x40000u, 0x0E0DBC74ULL, 0x0E0DBC80ULL, 0x1C,
                                  0x0E0DBC90ULL, 0x1C8, 0x1C0, "light object");
    if (!obj) { out("RESULT: this car has no light object - the game function returns before the switch"); return 0; }

    const uint64_t zust = q(pid, obj + 0x20), sperr = q(pid, obj + 0x28);
    const uint32_t n_lst = d(pid, obj + 0x6C), n_q = d(pid, obj + 0x14);
    const uint64_t lst = q(pid, obj + 0x70), qu = q(pid, obj + 0x18);
    out("light object %llx: owner +8 = %llx, flags +60 = %llx, game time %u", (unsigned long long)obj,
        (unsigned long long)q(pid, obj + 0x08), (unsigned long long)q(pid, obj + 0x60), d(pid, SPIELZEIT));
    out("  state mask +20 = %016llx, blocking mask +28 = %016llx", (unsigned long long)zust, (unsigned long long)sperr);
    if (n_l >= 0 && n_r >= 0)
        out("  left: on %d, blocked %d   right: on %d, blocked %d", (int)((zust >> n_l) & 1), (int)((sperr >> n_l) & 1),
            (int)((zust >> n_r) & 1), (int)((sperr >> n_r) & 1));

    int hat_l = 0, hat_r = 0;
    out("  lights of this car: %u", n_lst);
    for (uint32_t i = 0; i < n_lst && i < 64; ++i) {
        const uint64_t e = lst + 0x28ULL * i, def = q(pid, e + 8);
        const uint32_t hash = d(pid, def + 0x0C);
        if (hash == H_LINKS) hat_l = 1;
        if (hash == H_RECHTS) hat_r = 1;
        if (hash == H_LINKS || hash == H_RECHTS || hash == H_WARN || i < 4)
            out("    %2u: name %08x%s, def flags +24 = %x, time +20 = %u, +25 = %02x, +26 = %02x", i, hash,
                hash == H_LINKS ? " (left)" : hash == H_RECHTS ? " (right)" : hash == H_WARN ? " (hazard)" : "",
                d(pid, def + 0x24), d(pid, e + 0x20), b(pid, e + 0x25), b(pid, e + 0x26));
    }
    out("  has a left indicator: %s, a right one: %s", hat_l ? "yes" : "NO", hat_r ? "yes" : "NO");

    out("  requests waiting: %u (room for %u)", n_q, d(pid, obj + 0x10));
    for (uint32_t i = 0; i < n_q && i < 16; ++i) {
        const uint64_t e = qu + 0x78ULL * i;
        const uint8_t f = b(pid, e);
        out("    %2u: name %08x, flags %02x (on %d, source %d, wait-for-light %d), due at %u", i, d(pid, e + 0x74), f,
            f & 1, f >> 4, (f >> 3) & 1, d(pid, e + 0x70));
    }
    return 0;
}
