/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-leser - looks, **without touching anything**.
 *
 * After the two crashes on 09.12.2026 (both about a minute after installation, the second
 * with a block that calls no game function) three questions are open, and this payload
 * answers two of them safely:
 *
 *   1. What is at the hook site right now, and what does the call point to?
 *   2. Is the memory the mod uses really free - and does it stay that way?
 *
 * Question 2 cannot be answered with a single look: if a 0 is there, the game may still
 * use the spot now and then. So it reads several times and reports
 * whether anything has changed.
 *
 * This payload includes only gemein.h, and there is no write function there. So it cannot
 * modify the game, not even by accident. Reading goes through the kernel and does not hook
 * into the game tick.
 */
#define OUT_LOG OUT_DIR "/leser.log"
#include "gemein.h"

/* The locations the mod uses. */
#define FREI_VON  (IMG_BASE + 0x0E7C5518ULL) /* our bss reservation: state */
#define FREI_LEN  0xC0                        /* up to and including 0xE7C55D7 */
#define BLOCK     (IMG_BASE + 0x8F6A940ULL)   /* our text reservation: the code of the mod */
#define BLOCK_LEN 0x220

#define RUNDEN    20                          /* read rounds ... */
#define PAUSE_MS  1000                        /* ... one second apart */

/* Writes the places where a and b differ to the log. */
static int zeige_unterschiede(const char *was, uint64_t basis,
                              const uint8_t *a, const uint8_t *b, size_t len)
{
    int zahl = 0;
    for (size_t i = 0; i < len; ++i) {
        if (a[i] == b[i]) continue;
        if (++zahl <= 16)
            out("  %s +%03zx (%llx): %02x -> %02x", was, i,
                (unsigned long long)(basis + i), a[i], b[i]);
    }
    if (zahl > 16) out("  ... and %d more bytes", zahl - 16);
    return zahl;
}

/* Writes the bytes that are not 0 to the log. Returning 0 means: all 0. */
static int zeige_belegt(const char *was, uint64_t basis, const uint8_t *d, size_t len)
{
    int zahl = 0;
    for (size_t i = 0; i < len; ++i) if (d[i]) ++zahl;
    if (!zahl) { out("  %s: all %zu bytes are 0", was, len); return 0; }
    out("  %s: %d of %zu bytes are not 0:", was, zahl, len);
    for (size_t z = 0; z < len; z += 16) {
        int leer = 1;
        for (size_t i = z; i < z + 16 && i < len; ++i) if (d[i]) leer = 0;
        if (leer) continue;
        char zeile[80]; size_t p = 0;
        for (size_t i = z; i < z + 16 && i < len; ++i)
            p += (size_t)snprintf(zeile + p, sizeof(zeile) - p, "%02x ", d[i]);
        out("    %llx  %s", (unsigned long long)(basis + z), zeile);
    }
    return zahl;
}

/* Searches backwards and forwards from the mod's page for the nearest place where
 * anything at all is stored. That tells you what kind of area this is: if the mod lies in a
 * large desert of zeros, it is more likely unused data area; if instructions sit right next
 * to it, it is the end of a code section. Whether the page is executable by itself depends
 * on that. */
static void zeige_nachbarschaft(pid_t pid, uint64_t seite)
{
    uint8_t probe[64];
    for (int richtung = -1; richtung <= 1; richtung += 2) {
        for (int schritt = 1; schritt <= 64; ++schritt) {   /* up to 256 KiB in 4 KiB steps */
            const uint64_t a = seite + (uint64_t)((int64_t)richtung * schritt * 0x1000);
            if (a < 0x400000ULL) break;
            if (rd(pid, a, probe, sizeof(probe)) != 0) {
                out("  %s: %llx is not readable - the mapping ends there",
                    richtung < 0 ? "backwards" : "forwards", (unsigned long long)a);
                break;
            }
            int leer = 1;
            for (size_t i = 0; i < sizeof(probe); ++i) if (probe[i]) leer = 0;
            if (leer) continue;
            char zeile[80]; size_t p = 0;
            for (size_t i = 0; i < 16; ++i)
                p += (size_t)snprintf(zeile + p, sizeof(zeile) - p, "%02x ", probe[i]);
            out("  %s: the next content is at %llx (%d KiB away): %s",
                richtung < 0 ? "backwards" : "forwards", (unsigned long long)a,
                schritt * 4, zeile);
            break;
        }
    }
}

/* Says what the call at the hook site points to. */
static const char *ziel_name(uint64_t ziel)
{
    if (ziel == LOCKFN)     return "the lock function (original)";
    if (ziel == MY_CAVE)    return "our chain cave - the mod is hooked";
    if (ziel == NCALL_CAVE) return "ncall from gta6-phone";
    return "foreign code";
}

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- gta6-blinker-leser started (read only) ---");

    const pid_t pid = spiel_holen("Reader");
    if (!pid) return 1;
    out("GTA 6 is pid %d, load address as expected", (int)pid);

    /* 1. The hook site */
    uint8_t site[5] = {0};
    if (rd(pid, HOOK_SITE, site, sizeof(site)) != 0) {
        out("Call site not readable");
    } else {
        out("Call site %llx: %02x %02x %02x %02x %02x",
            (unsigned long long)HOOK_SITE, site[0], site[1], site[2], site[3], site[4]);
        if (site[0] != 0xE8) {
            out("  no call (%02x) - something else overwrote the spot", site[0]);
        } else {
            int32_t rel; memcpy(&rel, site + 1, 4);
            const uint64_t ziel = HOOK_SITE + 5 + (uint64_t)(int64_t)rel;
            out("  call to %llx: %s", (unsigned long long)ziel, ziel_name(ziel));
        }
        out("  rel32 is at %llx, divisible by 4: %s - a single write access to these "
            "four bytes is enough, the E8 does not need to be touched",
            (unsigned long long)(HOOK_SITE + 1), (HOOK_SITE + 1) % 4 == 0 ? "yes" : "NO");
    }

    /* 2. What the original has at the lock function - for information only */
    uint8_t lock[16] = {0};
    if (rd(pid, LOCKFN, lock, sizeof(lock)) == 0) {
        char zeile[64]; size_t p = 0;
        for (size_t i = 0; i < sizeof(lock); ++i)
            p += (size_t)snprintf(zeile + p, sizeof(zeile) - p, "%02x ", lock[i]);
        out("Lock function %llx: %s", (unsigned long long)LOCKFN, zeile);
    }

    /* 3. Is the mod's memory free? */
    static uint8_t frei0[FREI_LEN], frei1[FREI_LEN];
    static uint8_t blk0[BLOCK_LEN], blk1[BLOCK_LEN];
    if (rd(pid, FREI_VON, frei0, sizeof(frei0)) != 0 ||
        rd(pid, BLOCK, blk0, sizeof(blk0)) != 0) {
        out("The mod's locations are not readable - aborting");
        notify("Reader: mod memory not readable");
        return 1;
    }
    out("First look at the locations the mod uses:");
    const int frei_belegt = zeige_belegt("Data and cave", FREI_VON, frei0, sizeof(frei0));
    const int blk_belegt = zeige_belegt("Code location", BLOCK, blk0, sizeof(blk0));

    out("What kind of area is this? The mod's page is %llx:",
        (unsigned long long)(FREI_VON & ~0x3FFFULL));
    zeige_nachbarschaft(pid, FREI_VON & ~0x3FFFULL);

    /* 4. Does it stay that way? Look several times, without doing anything. */
    out("Now %d rounds %d ms apart, to see whether anything moves there.",
        RUNDEN, PAUSE_MS);
    int runden = 0, aenderungen = 0;
    for (int i = 0; i < RUNDEN; ++i) {
        usleep((unsigned)PAUSE_MS * 1000);
        if (rd(pid, FREI_VON, frei1, sizeof(frei1)) != 0 ||
            rd(pid, BLOCK, blk1, sizeof(blk1)) != 0) {
            out("Round %d: not readable - the game is probably gone", i + 1);
            break;
        }
        ++runden;
        if (memcmp(frei0, frei1, sizeof(frei0)) != 0) {
            out("Round %d: data and cave have changed!", i + 1);
            aenderungen += zeige_unterschiede("Data and cave", FREI_VON, frei0, frei1, sizeof(frei0));
            memcpy(frei0, frei1, sizeof(frei0));
        }
        if (memcmp(blk0, blk1, sizeof(blk0)) != 0) {
            out("Round %d: the code location has changed!", i + 1);
            aenderungen += zeige_unterschiede("Code location", BLOCK, blk0, blk1, sizeof(blk0));
            memcpy(blk0, blk1, sizeof(blk0));
        }
    }

    /* 5. Cross-checked against the navigation that reading returns correct values at all */
    int32_t kennung = 0; float dist = 0.0f;
    rd(pid, NAVI_ID, &kennung, 4);
    rd(pid, NAVI_DIST, &dist, 4);
    out("Navigation as cross-check: id %d, distance %.2f m", (int)kennung, (double)dist);

    out("Result: %d rounds read, %d changed bytes. At the first look %d bytes in "
        "data and cave and %d bytes at the code location were occupied.",
        runden, aenderungen, frei_belegt, blk_belegt);
    if (runden == RUNDEN && aenderungen == 0 && frei_belegt == 0 && blk_belegt == 0)
        notify("Reader: mod memory is free and stays so (%d rounds)", runden);
    else
        notify("Reader: %d bytes occupied, %d changes in %d rounds - see leser.log",
               frei_belegt + blk_belegt, aenderungen, runden);
    return 0;
}
