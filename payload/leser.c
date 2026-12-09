/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker-leser - sieht nach, **ohne etwas anzufassen**.
 *
 * Nach den zwei Abstuerzen am 09.12.2026 (beide rund eine Minute nach dem Einbau, der zweite
 * mit einem Block, der keine Spielfunktion ruft) sind drei Fragen offen, und zwei davon
 * beantwortet dieses Payload gefahrlos:
 *
 *   1. Was steht gerade an der Einhaengestelle, und worauf zeigt der Aufruf?
 *   2. Ist der Speicher, den der Mod benutzt, wirklich frei - und bleibt er es?
 *
 * Frage 2 laesst sich mit einem einzigen Blick nicht beantworten: steht dort eine 0, kann das
 * Spiel die Stelle trotzdem gelegentlich benutzen. Deshalb wird mehrfach gelesen und gemeldet,
 * ob sich etwas veraendert hat.
 *
 * Dieses Payload bindet nur gemein.h ein, und dort gibt es keine Schreibfunktion. Es kann das
 * Spiel also nicht veraendern, auch nicht aus Versehen. Lesen laeuft ueber den Kern und haengt
 * sich nicht in den Spieltakt ein.
 */
#define OUT_LOG OUT_DIR "/leser.log"
#include "gemein.h"

/* Die Stellen, die der Mod benutzt. */
#define FREI_VON  (IMG_BASE + 0x8F69340ULL)   /* Daten und Ketten-Cave, laut Landkarte frei */
#define FREI_LEN  0xC0                        /* bis 0x8F693FF einschliesslich */
#define BLOCK     (IMG_BASE + 0x8F6A000ULL)   /* der Code des Mods */
#define BLOCK_LEN 0x200

#define RUNDEN    20                          /* Leserunden ... */
#define PAUSE_MS  1000                        /* ... im Abstand von einer Sekunde */

/* Schreibt die Stellen, an denen sich a und b unterscheiden, ins Protokoll. */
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
    if (zahl > 16) out("  ... und %d weitere Byte", zahl - 16);
    return zahl;
}

/* Schreibt die Byte, die nicht 0 sind, ins Protokoll. 0 zurueck heisst: alles 0. */
static int zeige_belegt(const char *was, uint64_t basis, const uint8_t *d, size_t len)
{
    int zahl = 0;
    for (size_t i = 0; i < len; ++i) if (d[i]) ++zahl;
    if (!zahl) { out("  %s: alle %zu Byte stehen auf 0", was, len); return 0; }
    out("  %s: %d von %zu Byte sind nicht 0:", was, zahl, len);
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

/* Sucht von der Seite des Mods aus rueckwaerts und vorwaerts die naechste Stelle, an der
 * ueberhaupt etwas steht. Damit laesst sich erkennen, was fuer eine Gegend das ist: liegt der
 * Mod in einer grossen Wueste aus Nullen, ist es eher unbenutzter Datenbereich; stehen gleich
 * daneben Befehle, ist es das Ende eines Code-Abschnitts. Davon haengt ab, ob die Seite von
 * sich aus ausfuehrbar ist. */
static void zeige_nachbarschaft(pid_t pid, uint64_t seite)
{
    uint8_t probe[64];
    for (int richtung = -1; richtung <= 1; richtung += 2) {
        for (int schritt = 1; schritt <= 64; ++schritt) {   /* bis 256 KiB in 4-KiB-Schritten */
            const uint64_t a = seite + (uint64_t)((int64_t)richtung * schritt * 0x1000);
            if (a < 0x400000ULL) break;
            if (rd(pid, a, probe, sizeof(probe)) != 0) {
                out("  %s: %llx ist nicht lesbar - dort endet die Zuordnung",
                    richtung < 0 ? "rueckwaerts" : "vorwaerts", (unsigned long long)a);
                break;
            }
            int leer = 1;
            for (size_t i = 0; i < sizeof(probe); ++i) if (probe[i]) leer = 0;
            if (leer) continue;
            char zeile[80]; size_t p = 0;
            for (size_t i = 0; i < 16; ++i)
                p += (size_t)snprintf(zeile + p, sizeof(zeile) - p, "%02x ", probe[i]);
            out("  %s: der naechste Inhalt steht bei %llx (%d KiB entfernt): %s",
                richtung < 0 ? "rueckwaerts" : "vorwaerts", (unsigned long long)a,
                schritt * 4, zeile);
            break;
        }
    }
}

/* Sagt, worauf der Aufruf an der Einhaengestelle zeigt. */
static const char *ziel_name(uint64_t ziel)
{
    if (ziel == LOCKFN)     return "die Sperrfunktion (Original)";
    if (ziel == MY_CAVE)    return "unseren Ketten-Cave - der Mod ist eingehaengt";
    if (ziel == NCALL_CAVE) return "ncall von gta6-phone";
    return "fremden Code";
}

int main(void)
{
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- gta6-blinker-leser gestartet (liest nur) ---");

    const pid_t pid = spiel_holen("Leser");
    if (!pid) return 1;
    out("GTA 6 ist pid %d, Ladeadresse wie erwartet", (int)pid);

    /* 1. Die Einhaengestelle */
    uint8_t site[5] = {0};
    if (rd(pid, HOOK_SITE, site, sizeof(site)) != 0) {
        out("Aufrufstelle nicht lesbar");
    } else {
        out("Aufrufstelle %llx: %02x %02x %02x %02x %02x",
            (unsigned long long)HOOK_SITE, site[0], site[1], site[2], site[3], site[4]);
        if (site[0] != 0xE8) {
            out("  kein call (%02x) - da hat etwas anderes die Stelle ueberschrieben", site[0]);
        } else {
            int32_t rel; memcpy(&rel, site + 1, 4);
            const uint64_t ziel = HOOK_SITE + 5 + (uint64_t)(int64_t)rel;
            out("  call nach %llx: %s", (unsigned long long)ziel, ziel_name(ziel));
        }
        out("  rel32 liegt bei %llx, durch 4 teilbar: %s - ein einziger Schreibzugriff auf diese "
            "vier Byte genuegt also, das E8 muss nicht angefasst werden",
            (unsigned long long)(HOOK_SITE + 1), (HOOK_SITE + 1) % 4 == 0 ? "ja" : "NEIN");
    }

    /* 2. Was im Original an der Sperrfunktion steht - nur zur Kenntnis */
    uint8_t lock[16] = {0};
    if (rd(pid, LOCKFN, lock, sizeof(lock)) == 0) {
        char zeile[64]; size_t p = 0;
        for (size_t i = 0; i < sizeof(lock); ++i)
            p += (size_t)snprintf(zeile + p, sizeof(zeile) - p, "%02x ", lock[i]);
        out("Sperrfunktion %llx: %s", (unsigned long long)LOCKFN, zeile);
    }

    /* 3. Ist der Speicher des Mods frei? */
    static uint8_t frei0[FREI_LEN], frei1[FREI_LEN];
    static uint8_t blk0[BLOCK_LEN], blk1[BLOCK_LEN];
    if (rd(pid, FREI_VON, frei0, sizeof(frei0)) != 0 ||
        rd(pid, BLOCK, blk0, sizeof(blk0)) != 0) {
        out("Die Stellen des Mods sind nicht lesbar - Abbruch");
        notify("Leser: Speicher des Mods nicht lesbar");
        return 1;
    }
    out("Erster Blick auf die Stellen, die der Mod benutzt:");
    const int frei_belegt = zeige_belegt("Daten und Cave", FREI_VON, frei0, sizeof(frei0));
    const int blk_belegt = zeige_belegt("Codestelle", BLOCK, blk0, sizeof(blk0));

    out("Was fuer eine Gegend ist das? Seite des Mods ist %llx:",
        (unsigned long long)(FREI_VON & ~0x3FFFULL));
    zeige_nachbarschaft(pid, FREI_VON & ~0x3FFFULL);

    /* 4. Bleibt es so? Mehrfach nachsehen, ohne etwas zu tun. */
    out("Jetzt %d Runden im Abstand von %d ms, um zu sehen, ob sich dort etwas bewegt.",
        RUNDEN, PAUSE_MS);
    int runden = 0, aenderungen = 0;
    for (int i = 0; i < RUNDEN; ++i) {
        usleep((unsigned)PAUSE_MS * 1000);
        if (rd(pid, FREI_VON, frei1, sizeof(frei1)) != 0 ||
            rd(pid, BLOCK, blk1, sizeof(blk1)) != 0) {
            out("Runde %d: nicht lesbar - das Spiel ist vermutlich weg", i + 1);
            break;
        }
        ++runden;
        if (memcmp(frei0, frei1, sizeof(frei0)) != 0) {
            out("Runde %d: Daten und Cave haben sich geaendert!", i + 1);
            aenderungen += zeige_unterschiede("Daten und Cave", FREI_VON, frei0, frei1, sizeof(frei0));
            memcpy(frei0, frei1, sizeof(frei0));
        }
        if (memcmp(blk0, blk1, sizeof(blk0)) != 0) {
            out("Runde %d: die Codestelle hat sich geaendert!", i + 1);
            aenderungen += zeige_unterschiede("Codestelle", BLOCK, blk0, blk1, sizeof(blk0));
            memcpy(blk0, blk1, sizeof(blk0));
        }
    }

    /* 5. Dass Lesen ueberhaupt richtige Werte liefert, am Navi gegengeprueft */
    int32_t kennung = 0; float dist = 0.0f;
    rd(pid, NAVI_ID, &kennung, 4);
    rd(pid, NAVI_DIST, &dist, 4);
    out("Navi zur Gegenprobe: Kennung %d, Entfernung %.2f m", (int)kennung, (double)dist);

    out("Ergebnis: %d Runden gelesen, %d veraenderte Byte. Beim ersten Blick waren %d Byte in "
        "Daten und Cave und %d Byte an der Codestelle belegt.",
        runden, aenderungen, frei_belegt, blk_belegt);
    if (runden == RUNDEN && aenderungen == 0 && frei_belegt == 0 && blk_belegt == 0)
        notify("Leser: Speicher des Mods ist frei und bleibt es (%d Runden)", runden);
    else
        notify("Leser: %d Byte belegt, %d Aenderungen in %d Runden - siehe leser.log",
               frei_belegt + blk_belegt, aenderungen, runden);
    return 0;
}
