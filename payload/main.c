/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker - indicators that follow the navigation for GTA 6 on a jailbroken PS5.
 *
 * When the navigation says "turn left" or "turn right", the game itself sets the matching
 * indicator of the vehicle you are sitting in. For that, a small piece of our own code is
 * written into the running game (asm/blinker.S) and hooked into the game's script tick.
 * After that this payload is no longer needed: the mod runs inside the game.
 *
 * Loading once switches on, loading again switches off.
 *
 * If /data/gta6-blinker/percent contains a number, it is the fraction of the announcement
 * distance at which the indicator comes on (default 80). 0 switches off. Deliberately not a
 * number of metres: that would be wrong in a game set to feet and miles.
 */
#define OUT_LOG OUT_DIR "/blinker.log"
#include "gemein.h"
#include "blinker.h"
#include "messer.h"

/* Both blocks sit at the same place - only one is ever installed. */
_Static_assert(MESSER_ADDR == BLINKER_ADDR, "measuring block and indicator block need the same address");
_Static_assert(sizeof(MESSER_CODE) <= sizeof(BLINKER_CODE), "measuring block must not be the larger one");

/* Data, chain cave and block must all fit into the one page we make executable -
 * otherwise the mod ends up running in a page that is not executable. */
_Static_assert(BLINKER_ADDR + sizeof(BLINKER_CODE) <= CODE_SEITE + CODE_SEITE_LEN,
               "block no longer fits in the page that is made executable");
_Static_assert(BLINKER_ADDR == CAVE_VON, "the block must start at our text reservation");
_Static_assert(BLINKER_ADDR + sizeof(BLINKER_CODE) <= CAVE_BIS,
               "the block leaves our text reservation");
_Static_assert(MY_CAVE >= CAVE2_VON && MY_CAVE + MY_CAVE_LEN <= CAVE2_BIS,
               "the chain cave leaves its own gap");
_Static_assert(MY_CAVE >= CODE_SEITE && MY_CAVE + MY_CAVE_LEN <= CODE_SEITE + CODE_SEITE_LEN,
               "the chain cave is outside the page that is made executable");
_Static_assert(BLINKER_DATEN == ZUSTAND_VON, "the state must lie in our bss reservation");
_Static_assert(BLINKER_DATEN + 20 <= ZUSTAND_VON + ZUSTAND_LEN, "the state does not fit");
_Static_assert(BLINKER_SPERRE >= ZUSTAND_VON && BLINKER_SPERRE < ZUSTAND_VON + ZUSTAND_LEN,
               "the lock must not overwrite the chain cave");
_Static_assert(BLINKER_SPERRE % 4 == 0, "the lock must be aligned");
/* The block's data are 20 bytes (fraction, state, run-on, deadline, announcement distance).
 * The lock and the tick counter are passed in separately, so nothing but an assert keeps them
 * out of those 20 bytes - and in v1.2 the announcement distance (DATEN+16) and the lock sat on
 * the same address: the block overwrote its own lock with a distance, and the fraction never
 * triggered. Found while driving, on 09.12.2026. */
_Static_assert(BLINKER_SPERRE >= BLINKER_DATEN + 20, "the lock lies inside the block's data");
_Static_assert(BLINKER_TAKT >= BLINKER_SPERRE + 4, "the tick counter lies on the lock");
_Static_assert(BLINKER_TAKT + 4 <= ZUSTAND_VON + ZUSTAND_LEN, "the tick counter leaves our bss reservation");

/* Length of the thread table of the measuring build: eight slots of 16 bytes each (id, count).
 * With the indicator, only the tick counter sits at the same address, the remaining bytes are free. */
#define MESSER_TAB_LEN 128

/* Measuring build (asm/messer.S): calls nothing, only counts how many threads call the
 * hook site. Switched on by the file MESS_FILE. Background is the crash of 09.12.2026 - the
 * indicator block has no protection against concurrent entry, and whether it needs one
 * depends on exactly this number. */
static int g_messen = 0;
/* The block as this run installs it: BLINKER_CODE, with the two light numbers of the running
 * game written into the instruction that lifts the block on the indicators (see masken_pruefen). */
static uint8_t g_blinker[sizeof(BLINKER_CODE)];
static const uint8_t *g_code = g_blinker;
static size_t g_code_len = sizeof(BLINKER_CODE);

#define UHR_WARTEN_S 120                    /* how long the install waits for a paused game */
#define PROZENT_FILE OUT_DIR "/percent"
#define MESS_FILE OUT_DIR "/measure"     /* present -> measuring build instead of indicator */
#define PROZENT_STD 80u
/* Run-on in ticks of the script tick: this long the indicator stays on after the instruction.
 * The distance drops to 0 already at the junction, without run-on it would go off there instead
 * of running during the turn. Measured on 08.12.2026 via BLINKER_TAKT: the site
 * Run-on in **milliseconds** of real game time (counter SPIELZEIT), not in ticks: the
 * call site runs between 640 and 1400 times per second depending on load, so a tick counter
 * would not be a reliable time. */
#define NACHLAUF_STD 1000u

static int wr(pid_t pid, uint64_t addr, const void *src, size_t len)
{
    if (pid <= 0 || addr < 0x10000) return -1;
    return kernel_proc_copyin(pid, (void *)src, (intptr_t)addr, len);
}

/* Writes and reads back; for code pages, if necessary with relaxed page protection. */
static int wr_checked(pid_t pid, uint64_t addr, const uint8_t *src, size_t len, const char *was)
{
    /* As large as the biggest thing this payload writes: the block itself. A fixed 512 was
     * enough until the block grew past it in v1.2 - then every install failed at this guard,
     * before writing anything, with "code could not be written". */
    uint8_t ist[sizeof(BLINKER_CODE)];
    if (len > sizeof(ist)) return -1;
    for (int versuch = 0; versuch < 2; ++versuch) {
        const intptr_t seite = (intptr_t)(addr & ~0x3FFFULL);
        const size_t spanne = (size_t)((addr + len) - (uint64_t)seite);
        if (versuch == 1) {
            out("%s - write did not land, relaxing page protection", was);
            kernel_mprotect(pid, seite, spanne, PROT_READ | PROT_WRITE | PROT_EXEC);
        }
        const int rc = wr(pid, addr, src, len);
        const int rr = rd(pid, addr, ist, len);
        if (versuch == 1) kernel_mprotect(pid, seite, spanne, PROT_READ | PROT_EXEC);
        if (rr == 0 && memcmp(ist, src, len) == 0) return 0;
        out("%s - write %d, readback %d, content does not match", was, rc, rr);
    }
    return -1;
}

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

/* The chain cave, 10 bytes: first our indicator block, then on to the existing target.
 * The block saves all registers, including rdi, which the lock function expects. The jump
 * leaves the return address of the call site in place, so the target runs as before. */
static void cave_build(uint8_t c[MY_CAVE_LEN], uint64_t ziel)
{
    static const uint8_t t[MY_CAVE_LEN] = {
        0xE8, 0, 0, 0, 0, /* 00 call blinker  */
        0xE9, 0, 0, 0, 0, /* 05 jmp ziel      */
    };
    memcpy(c, t, MY_CAVE_LEN);
    put32(c + 0x01, (uint32_t)(int32_t)((int64_t)BLINKER_ADDR - (int64_t)(MY_CAVE + 5)));
    put32(c + 0x06, (uint32_t)(int32_t)((int64_t)ziel - (int64_t)(MY_CAVE + MY_CAVE_LEN)));
}

/* Reads the call site and says what it points to. */
static int site_read(pid_t pid, uint8_t site[5], uint64_t *ziel)
{
    if (rd(pid, HOOK_SITE, site, 5) != 0) return -1;
    if (site[0] != 0xE8) return -2;
    int32_t rel; memcpy(&rel, site + 1, 4);
    *ziel = HOOK_SITE + 5 + (uint64_t)(int64_t)rel;
    return 0;
}

/* Says which block is at the code location: 1 measuring build, 0 indicator, -1 unclear.
 * That way unhooking follows the game and not the switch file - otherwise the measuring
 * build could be cleared as if it were the indicator, or the other way round. */
static int welcher_block(pid_t pid)
{
    uint8_t blk[sizeof(BLINKER_CODE)];
    if (rd(pid, BLINKER_ADDR, blk, sizeof(blk)) != 0) return -1;
    if (memcmp(blk, g_blinker, sizeof(blk)) == 0) return 0;
    if (memcmp(blk, BLINKER_CODE, sizeof(blk)) == 0) return 0;   /* as built, from another run */
    int rest_leer = 1;
    for (size_t i = sizeof(MESSER_CODE); i < sizeof(blk); ++i) if (blk[i]) rest_leer = 0;
    if (rest_leer && memcmp(blk, MESSER_CODE, sizeof(MESSER_CODE)) == 0) return 1;
    return -1;
}

/* Zeroes the indicator's tick counter, or the whole thread table of the measuring build. */
static void zaehler_nullen(pid_t pid)
{
    static const uint8_t leer[MESSER_TAB_LEN] = {0};
    wr(pid, BLINKER_TAKT, leer, g_messen ? MESSER_TAB_LEN : 4);
}

/* Reads the counters of the measuring build and writes them to the log. That gets you the
 * result without reading game memory yourself: load once, drive, load again. */
static void mess_bericht(pid_t pid)
{
    uint32_t m[4] = {0};
    uint64_t tab[MESSER_TAB_LEN / 8] = {0};
    if (rd(pid, MESSER_MESS, m, sizeof(m)) != 0 || rd(pid, MESSER_TAB, tab, sizeof(tab)) != 0) {
        out("Measurement values not readable");
        return;
    }
    int straenge = 0;
    unsigned long long summe = 0;
    for (int i = 0; i < 8; ++i) {
        if (!tab[i * 2]) continue;
        ++straenge;
        summe += (unsigned long long)tab[i * 2 + 1];
        out("  Thread %d: stack %llx, %llu passes", straenge,
            (unsigned long long)tab[i * 2], (unsigned long long)tab[i * 2 + 1]);
    }
    out("Measurement: %d thread(s), %u ticks, lock busy %u times, table full %u times",
        straenge, m[1], m[2], m[3]);
    if (summe != (unsigned long long)m[1])
        out("Sum of the per-thread counters %llu differs from %u - counting per thread is not atomic",
            summe, m[1]);
    notify("Measuring block: %d thread(s), %u ticks, %u collisions", straenge, m[1], m[2]);
}

/* Checks everything read-only, then writes the code first and the call last. */
static int einhaengen(pid_t pid, uint32_t abzug, char *msg, size_t mlen)
{
    uint8_t site[5], cave[0x20], code[MY_CAVE_LEN] = {0}, blk[sizeof(BLINKER_CODE)];
    const size_t clen = g_code_len;     /* length of the block to be installed */
    uint64_t ziel = 0;
    const int sr = site_read(pid, site, &ziel);
    if (sr == -1) { snprintf(msg, mlen, "call site not readable"); return -1; }
    if (sr == -2) { snprintf(msg, mlen, "no call at the call site (%02x)", site[0]); return -1; }
    if (ziel != LOCKFN && ziel != NCALL_CAVE && ziel != MY_CAVE) {
        snprintf(msg, mlen, "call points to foreign code %llx", (unsigned long long)ziel); return -1;
    }
    if (rd(pid, MY_CAVE, cave, sizeof(cave)) != 0 || rd(pid, BLINKER_ADDR, blk, sizeof(blk)) != 0) {
        snprintf(msg, mlen, "code locations not readable"); return -1;
    }
    if (ziel != MY_CAVE) cave_build(code, ziel);

    /* The code location: empty or exactly the block we want to install - otherwise hands off.
     * Behind the block everything must be 0 too, otherwise a longer predecessor sits there. */
    int bleer = 1, unser_blk = memcmp(blk, g_code, clen) == 0;
    for (size_t i = 0; i < sizeof(blk); ++i) if (blk[i]) bleer = 0;
    for (size_t i = clen; i < sizeof(blk); ++i) if (blk[i]) unser_blk = 0;
    if (!bleer && !unser_blk) {
        snprintf(msg, mlen, "code location is occupied and not our code"); return -1;
    }

    /* The chain cave: empty, or our code (then the existing chain target stays). */
    if (ziel != MY_CAVE) {
        int leer = 1, unser = cave[0] == 0xE8 && cave[5] == 0xE9 &&
                              memcmp(cave + 1, code + 1, 4) == 0;
        for (size_t i = 0; i < sizeof(cave); ++i) if (cave[i]) leer = 0;
        for (size_t i = MY_CAVE_LEN; i < sizeof(cave); ++i) if (cave[i]) unser = 0;
        if (!leer && !unser) { snprintf(msg, mlen, "chain cave is occupied and not our code"); return -1; }
    }

    /* The page must be executable **before** the call points there. Until 09.12.2026
     * the mod hoped it already was: wr_checked writes via the kernel on the first try,
     * which bypasses page protection and so never relaxes it. Yesterday the block ran
     * anyway - probably because the phone payload had made the page executable for its ncall
     * and our block was a co-user. Alone it went wrong twice.
     * This is not reverted: the block must stay executable, and we do not know what was
     * there before. */
    if (kernel_mprotect(pid, (intptr_t)CODE_SEITE, CODE_SEITE_LEN,
                        PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        snprintf(msg, mlen, "page %llx could not be made executable",
                 (unsigned long long)CODE_SEITE);
        return -1;
    }
    out("page %llx set to read/write/execute",
        (unsigned long long)CODE_SEITE);

    /* The run-on depends on the game's millisecond counter. Before we rely on it, read it
     * twice: if it does not run like a clock, the address is wrong (other game version)
     * and the indicator would never go off again after the turn. Better not to hook
     * then. */
    if (!g_messen) {
        /* A counter that stands still is not a wrong address: the game is paused, in a menu,
         * or in the background - as it always is when this payload is started from Payload
         * Manager on the console itself. So wait for it instead of giving up: up to
         * UHR_WARTEN_S seconds, measuring once a second. A counter that moves, but not like
         * a clock, is still refused at once. */
        uint32_t gelaufen = 0; int gesagt = 0;
        for (int versuch = 0; ; ++versuch) {
            uint32_t t0 = 0, t1 = 0;
            if (rd(pid, SPIELZEIT, &t0, 4) != 0) {
                snprintf(msg, mlen, "game time counter not readable - unchanged"); return -1;
            }
            usleep(300 * 1000);
            if (rd(pid, SPIELZEIT, &t1, 4) != 0) {
                snprintf(msg, mlen, "game time counter not readable - unchanged"); return -1;
            }
            gelaufen = t1 - t0;                 /* u32, overflow-safe */
            if (gelaufen >= 150u && gelaufen <= 600u) break;
            if (gelaufen != 0) {
                out("Game time %llx: %u -> %u, advanced by %u in 300 ms - not a clock",
                    (unsigned long long)SPIELZEIT, t0, t1, gelaufen);
                snprintf(msg, mlen,
                         "game time counter does not run as expected (%u instead of ~300 in 300 ms) -"
                         " wrong game version? Not hooked", gelaufen);
                return -1;
            }
            if (versuch >= UHR_WARTEN_S) {
                out("Game time %llx stood still at %u for %d s - the game stayed paused",
                    (unsigned long long)SPIELZEIT, t1, UHR_WARTEN_S);
                snprintf(msg, mlen, "the game stayed paused for %d s - not hooked. Load again while playing",
                         UHR_WARTEN_S);
                return -1;
            }
            if (!gesagt) {
                gesagt = 1;
                out("Game time %llx stands still at %u - the game is paused or in the background, waiting up to %d s",
                    (unsigned long long)SPIELZEIT, t1, UHR_WARTEN_S);
                notify("Indicators: waiting for the game to run (paused or in the background) - go back into the game");
            }
            usleep(700 * 1000);
        }
        out("Game time running: advanced %u milliseconds in 300 ms", gelaufen);
    }

    /* Data first, then the code: that way the block never starts with undefined values. */
    uint8_t daten[20] = {0};
    if (!g_messen) {
        const uint32_t nachlauf = NACHLAUF_STD;
        memcpy(daten, &abzug, 4);
        memcpy(daten + 8, &nachlauf, 4);
        /* +0x10 stays 0: no instruction has been announced yet. */
    }
    /* The lock must be 0, otherwise the block never starts. It lies outside the
     * 16 bytes of data, so it is zeroed separately. */
    { const uint8_t null4[4] = {0}; wr(pid, BLINKER_SPERRE, null4, 4); }
    zaehler_nullen(pid);
    if (wr_checked(pid, BLINKER_DATEN, daten, sizeof(daten), "Data") != 0) {
        snprintf(msg, mlen, "data could not be written"); return -1;
    }
    if (bleer && wr_checked(pid, BLINKER_ADDR, g_code, clen,
                            g_messen ? "Measuring block" : "Indicator code") != 0) {
        snprintf(msg, mlen, "code could not be written"); return -1;
    }
    if (ziel == MY_CAVE) {
        snprintf(msg, mlen, g_messen ? "already in the game, counters zeroed"
                                     : "already in the game, fraction set anew");
        return 0;
    }
    if (wr_checked(pid, MY_CAVE, code, MY_CAVE_LEN, "Chain cave") != 0) {
        snprintf(msg, mlen, "chain cave could not be written - call unchanged"); return -1;
    }

    /* Only redirect the rel32, the E8 stays. The four bytes lie at an address divisible by 4
     * (gemein.h guarantees that), so a thread always sees either the old or the new target -
     * never a half-written instruction. That is why the game does not need to be stopped
     * for this: a briefly stopped game with 60 threads and open GPU jobs was itself a suspect
     * after the crashes of 09.12.2026.
     * If the write fails, nothing has changed - wr_checked reads back. */
    uint8_t rel_neu[4];
    put32(rel_neu, (uint32_t)(int32_t)((int64_t)MY_CAVE - (int64_t)(HOOK_SITE + 5)));
    if (wr_checked(pid, HOOK_SITE + 1, rel_neu, 4, "Call target") != 0) {
        snprintf(msg, mlen, "call could not be redirected - unchanged"); return -1;
    }
    snprintf(msg, mlen, "%s hooked, chained ahead of %s",
             g_messen ? "measuring block" : "indicators",
             ziel == LOCKFN ? "the lock function" : "ncall from gta6-phone");
    return 0;
}

/* Redirects the call back to the target our cave calls. The code stays in place. */
static int aushaengen(pid_t pid, char *msg, size_t mlen)
{
    uint8_t site[5], code[MY_CAVE_LEN]; uint64_t ziel = 0;
    const uint8_t null[8] = {0};
    if (site_read(pid, site, &ziel) != 0 || rd(pid, MY_CAVE, code, sizeof(code)) != 0) {
        snprintf(msg, mlen, "not readable"); return -1;
    }
    if (ziel != MY_CAVE) { snprintf(msg, mlen, "was not hooked"); return 0; }
    /* Let the indicator switch itself off: with a tiny threshold every distance lies
     * above it, so the block takes the "off" branch and calls the native for both sides.
     * A threshold of 0 would instead shut it down and leave the indicator on.
     * The run-on must go first, otherwise the block waits up to two seconds with it. */
    if (!g_messen) {
        const float winzig = 1e-6f; uint8_t w[4];
        memcpy(w, &winzig, 4);
        wr(pid, BLINKER_DATEN + 8, null, 8);
        wr(pid, BLINKER_DATEN, w, 4);
        usleep(200000);                 /* about a dozen ticks */
        wr(pid, BLINKER_DATEN, null, 8);
        wr(pid, BLINKER_DATEN + 8, null, 8);
    } else {
        wr(pid, BLINKER_DATEN, null, 8);
        wr(pid, BLINKER_DATEN + 8, null, 8);
    }
    int32_t rel; memcpy(&rel, code + 6, 4);
    const uint64_t zurueck = MY_CAVE + MY_CAVE_LEN + (uint64_t)(int64_t)rel;
    if (zurueck != LOCKFN && zurueck != NCALL_CAVE) {
        snprintf(msg, mlen, "our cave chains to %llx - not redirected back", (unsigned long long)zurueck);
        return -1;
    }
    uint8_t rel_alt[4];     /* again only the four bytes of the target, without SIGSTOP */
    put32(rel_alt, (uint32_t)(int32_t)((int64_t)zurueck - (int64_t)(HOOK_SITE + 5)));
    const int rc = wr_checked(pid, HOOK_SITE + 1, rel_alt, 4, "Call target restored");
    if (rc == 0) {
        /* Clean up so that a changed build can be installed later too:
         * the installer insists that the code locations are empty or exactly our code.
         * Wait half a second first - after that nothing calls into the block any more. */
        static const uint8_t leer[256] = {0};
        usleep(500000);
        for (size_t o = 0; o < sizeof(BLINKER_CODE); o += sizeof(leer)) {
            const size_t n = sizeof(BLINKER_CODE) - o < sizeof(leer) ? sizeof(BLINKER_CODE) - o : sizeof(leer);
            wr(pid, BLINKER_ADDR + o, leer, n);
        }
        wr(pid, MY_CAVE, leer, MY_CAVE_LEN);
        wr(pid, BLINKER_TAKT, leer, MESSER_TAB_LEN);   /* tick counter or thread table */
        out("Code cleared: block, chain cave and tick counter are 0 again");
    }
    snprintf(msg, mlen, rc == 0 ? "unhooked, call points to %llx again"
                                : "write-back failed (%llx)", (unsigned long long)zurueck);
    return rc;
}

/* The fraction, as the amount the block takes off the float's bit pattern. For positive floats
 * that pattern is a piecewise linear approximation of the logarithm, so the difference between
 * the bits of 100 and the bits of the percentage is log2(100/percent) in the block's own units.
 * No math library needed, and exact wherever the ratio is a power of two: 50 percent gives
 * exactly a half. Deliberately not a distance - a distance would be wrong in an imperial game. */
static uint32_t abzug_aus_prozent(unsigned p)
{
    if (p == 0u) return 0u;              /* 0 means off, and the block tests exactly that */
    if (p >= 100u) return 1u;            /* as early as possible, but never the off value */
    const float hundert = 100.0f, teil = (float)p;
    uint32_t a = 0, b = 0;
    memcpy(&a, &hundert, 4);
    memcpy(&b, &teil, 4);
    return a - b;
}

static unsigned prozent_lesen(void)
{
    FILE *f = fopen(PROZENT_FILE, "r");
    unsigned p = PROZENT_STD;
    if (!f) return p;
    if (fscanf(f, "%u", &p) != 1) p = PROZENT_STD;
    fclose(f);
    if (p > 100u) p = 100u;
    return p;
}

/* The block clears two bits in the game's mask of blocked lights, and which two is the game's
 * business: it numbers its lights in a table of its own. They were 14 (right) and 15 (left) on
 * 08.12. and on 10.12.2026, and that is what the block is built with - but nothing says they
 * must be. So the numbers are looked up in the running game, by reading, and written into the
 * instruction if they differ. The XML build cannot do this and relies on the two numbers.
 * Returns 0, or -1 when the block must not be installed. */
#define LEUCHTE_LINKS  0x0A259478ULL   /* the two names the indicator function itself passes on */
#define LEUCHTE_RECHTS 0x0A25947CULL
#define LEUCHTEN_ANZ   0x0D056528ULL   /* the table of the light switch: groups, then the data */
#define LEUCHTEN_TAB   0x0D056530ULL

static int leuchten_nummer(pid_t pid, uint32_t name)
{
    uint32_t gruppen = 0; uint64_t daten = 0;
    if (rd(pid, LEUCHTEN_ANZ, &gruppen, 4) != 0 || rd(pid, LEUCHTEN_TAB, &daten, 8) != 0) return -1;
    for (uint32_t g = 0; g < gruppen && g < 64; ++g) {
        uint8_t grp[0x90];
        if (rd(pid, daten + g * 0x90ULL, grp, sizeof(grp)) != 0) return -1;
        for (int k = 0; k < 16; ++k) {
            uint32_t n, nr;
            memcpy(&n, grp + 0x10 + 8 * k, 4);
            memcpy(&nr, grp + 0x14 + 8 * k, 4);
            if (grp[k] == (name & 0x7F) && n == name) return (int)nr;
        }
    }
    return -1;
}

static int masken_pruefen(pid_t pid)
{
    static const uint8_t befehl[] = { 0xF0, 0x48, 0x81, 0x60, 0x28 };   /* lock and qword [rax+0x28], imm32 */
    size_t ort = 0; int treffer = 0;
    for (size_t i = 0; i + sizeof(befehl) + 4 <= sizeof(g_blinker); ++i)
        if (memcmp(g_blinker + i, befehl, sizeof(befehl)) == 0) { ort = i + sizeof(befehl); ++treffer; }
    if (treffer != 1) { out("Light numbers: the instruction is in the block %d times - block left as built", treffer); return 0; }

    uint32_t links = 0, rechts = 0;
    rd(pid, LEUCHTE_LINKS, &links, 4);
    rd(pid, LEUCHTE_RECHTS, &rechts, 4);
    const int nl = leuchten_nummer(pid, links), nr = leuchten_nummer(pid, rechts);
    if (nl < 0 || nr < 0) {
        out("Light numbers: not found in the game's table (left %d, right %d) - block left as built", nl, nr);
        return 0;
    }
    if (nl > 30 || nr > 30) {
        out("Light numbers: left %d, right %d do not fit the instruction", nl, nr);
        return -1;
    }
    uint32_t ist; memcpy(&ist, g_blinker + ort, 4);
    const uint32_t soll = ~((1u << nl) | (1u << nr));
    if (ist == soll) { out("Light numbers: left %d, right %d - as the block is built", nl, nr); return 0; }
    memcpy(g_blinker + ort, &soll, 4);
    out("Light numbers: left %d, right %d - NOT the 15 and 14 the block is built with, mask adapted to %08x", nl, nr, soll);
    return 0;
}

int main(void)
{
    char msg[200] = "";
    memcpy(g_blinker, BLINKER_CODE, sizeof(g_blinker));
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- gta6-blinker started ---");
    if (access(MESS_FILE, F_OK) == 0) {
        g_messen = 1;
        g_code = MESSER_CODE;
        g_code_len = sizeof(MESSER_CODE);
        out("Measuring build: the block calls nothing, it only counts the threads");
    }

    const pid_t pid = spiel_holen("Indicators");
    if (!pid) return 1;
    if (masken_pruefen(pid) != 0) { notify("Indicators: light numbers do not fit, not installed"); return 1; }

    /* Loading once switches on, loading again switches off. */
    uint8_t site[5]; uint64_t ziel = 0;
    const int sr = site_read(pid, site, &ziel);
    if (sr != 0) { notify("Indicators: call site not readable"); return 1; }

    const unsigned prozent = prozent_lesen();
    const uint32_t abzug = abzug_aus_prozent(prozent);

    /* If something of ours is already in the game, memory decides what it is. */
    if (ziel == MY_CAVE) {
        const int drin = welcher_block(pid);
        if (drin < 0) {
            out("At the code location there is neither the indicator nor the measuring build - "
                "only the call is redirected back, nothing is cleared");
        } else if (drin != g_messen) {
            out("The game contains %s - this run follows that",
                drin ? "the measuring build" : "the indicator");
            g_messen = drin;
            g_code = drin ? MESSER_CODE : g_blinker;
            g_code_len = drin ? sizeof(MESSER_CODE) : sizeof(BLINKER_CODE);
        }
        if (g_messen) mess_bericht(pid);
    }
    if (ziel == MY_CAVE && abzug != 0) {
        const int rc = aushaengen(pid, msg, sizeof(msg));
        out("off: %s", msg);
        notify(rc == 0 ? (g_messen ? "Measuring block off" : "Indicators off") : "Indicators: %s", msg);
        return rc == 0 ? 0 : 1;
    }
    if (abzug == 0) {
        const int rc = aushaengen(pid, msg, sizeof(msg));
        out("off (0 percent): %s", msg);
        notify(rc == 0 ? "Indicators off (0 in percent)" : "Indicators: %s", msg);
        return rc == 0 ? 0 : 1;
    }
    const int rc = einhaengen(pid, abzug, msg, sizeof(msg));
    out("on: %s", msg);
    if (rc == 0) {
        int32_t kennung = 0; float dist = 0.0f;
        rd(pid, NAVI_ID, &kennung, 4);
        rd(pid, NAVI_DIST, &dist, 4);
        out("Navigation now: id %d, distance %.2f m", (int)kennung, (double)dist);
        if (g_messen) notify("Measuring block on - calls nothing, only counts the threads");
        else notify("Indicators on, from %u%% of the announced distance", prozent);
    } else {
        notify("Indicators: %s", msg);
    }
    return rc == 0 ? 0 : 1;
}
