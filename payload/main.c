/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker - Blinker nach dem Navi fuer GTA 6 auf der gejailbreakten PS5.
 *
 * Sagt das Navi "links abbiegen" oder "rechts abbiegen", setzt das Spiel selbst den passenden
 * Blinker des Fahrzeugs, in dem man sitzt. Dafuer wird ein kleines Stueck eigener Code in das
 * laufende Spiel geschrieben (asm/blinker.S) und im Skript-Takt des Spiels eingehaengt.
 * Danach braucht es dieses Payload nicht mehr: der Mod arbeitet im Spiel.
 *
 * Einmal laden schaltet ein, noch einmal laden schaltet aus.
 *
 * Steht in /data/gta6-blinker/meter eine Zahl, gilt die als Entfernung in Metern, ab der geblinkt
 * wird (Standard 110). 0 schaltet aus.
 */
#define OUT_LOG OUT_DIR "/blinker.log"
#include "gemein.h"
#include "blinker.h"
#include "messer.h"

/* Beide Bloecke liegen an derselben Stelle - es ist immer nur einer eingebaut. */
_Static_assert(MESSER_ADDR == BLINKER_ADDR, "Messblock und Blinker-Block brauchen dieselbe Adresse");
_Static_assert(sizeof(MESSER_CODE) <= sizeof(BLINKER_CODE), "Messblock darf nicht der groessere sein");

/* Daten, Ketten-Cave und Block muessen zusammen in die eine Seite passen, die wir
 * ausfuehrbar machen - sonst laeuft der Mod in eine Seite, die es nicht ist. */
_Static_assert(BLINKER_ADDR + sizeof(BLINKER_CODE) <= CODE_SEITE + CODE_SEITE_LEN,
               "Block passt nicht mehr in die Seite, die ausfuehrbar gemacht wird");
_Static_assert(BLINKER_DATEN >= CODE_SEITE, "die Daten liegen vor der Seite");
_Static_assert(BLINKER_SPERRE >= MY_CAVE + MY_CAVE_LEN,
               "die Sperre darf den Ketten-Cave nicht ueberschreiben");
_Static_assert(BLINKER_SPERRE % 4 == 0, "die Sperre muss ausgerichtet liegen");

/* Laenge der Strangtabelle der Messfassung: acht Plaetze zu je 16 Byte (Kennung, Anzahl).
 * Beim Blinker liegt an derselben Adresse nur der Takt-Zaehler, die restlichen Byte sind frei. */
#define MESSER_TAB_LEN 128

/* Messfassung (asm/messer.S): ruft nichts, zaehlt nur, von wie vielen Straengen die
 * Einhaengestelle gerufen wird. Angeschaltet durch die Datei MESS_FILE. Hintergrund ist der
 * Absturz vom 09.12.2026 - der Blinker-Block hat keine Absicherung gegen gleichzeitiges
 * Betreten, und ob er eine braucht, haengt genau an dieser Zahl. */
static int g_messen = 0;
static const uint8_t *g_code = BLINKER_CODE;
static size_t g_code_len = sizeof(BLINKER_CODE);

#define METER_FILE OUT_DIR "/meter"
#define MESS_FILE OUT_DIR "/messen"      /* vorhanden -> Messfassung statt Blinker */
#define SCHWELLE_STD 110.0f
/* Nachlauf in Takten des Skript-Takts: so lange bleibt der Blinker nach der Anweisung noch an.
 * Die Entfernung faellt schon an der Kreuzung auf 0, ohne Nachlauf ginge er dort aus statt
 * waehrend des Abbiegens zu laufen. Gemessen am 08.12.2026 ueber BLINKER_TAKT: die Stelle
 * Nachlauf in **Millisekunden** echter Spielzeit (Zaehler SPIELZEIT), nicht in Takten: die
 * Aufrufstelle laeuft je nach Last zwischen 640 und 1400 Mal je Sekunde, ein Takt-Zaehler
 * waere also keine verlaessliche Zeit. */
#define NACHLAUF_STD 1000u

static int wr(pid_t pid, uint64_t addr, const void *src, size_t len)
{
    if (pid <= 0 || addr < 0x10000) return -1;
    return kernel_proc_copyin(pid, (void *)src, (intptr_t)addr, len);
}

/* Schreibt und liest zurueck; bei Code-Seiten notfalls mit gelockertem Seitenschutz. */
static int wr_checked(pid_t pid, uint64_t addr, const uint8_t *src, size_t len, const char *was)
{
    uint8_t ist[512];
    if (len > sizeof(ist)) return -1;
    for (int versuch = 0; versuch < 2; ++versuch) {
        const intptr_t seite = (intptr_t)(addr & ~0x3FFFULL);
        const size_t spanne = (size_t)((addr + len) - (uint64_t)seite);
        if (versuch == 1) {
            out("%s - Schreiben kam nicht an, lockere den Seitenschutz", was);
            kernel_mprotect(pid, seite, spanne, PROT_READ | PROT_WRITE | PROT_EXEC);
        }
        const int rc = wr(pid, addr, src, len);
        const int rr = rd(pid, addr, ist, len);
        if (versuch == 1) kernel_mprotect(pid, seite, spanne, PROT_READ | PROT_EXEC);
        if (rr == 0 && memcmp(ist, src, len) == 0) return 0;
        out("%s - Schreiben %d, Zuruecklesen %d, Inhalt stimmt nicht", was, rc, rr);
    }
    return -1;
}

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

/* Der Ketten-Cave, 10 Byte: erst unser Blinker-Block, dann weiter zum bisherigen Ziel.
 * Der Block sichert alle Register, auch rdi, das die Sperrfunktion erwartet. Der Sprung
 * laesst die Ruecksprungadresse der Aufrufstelle stehen, das Ziel laeuft also wie zuvor. */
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

/* Liest die Aufrufstelle und sagt, worauf sie zeigt. */
static int site_read(pid_t pid, uint8_t site[5], uint64_t *ziel)
{
    if (rd(pid, HOOK_SITE, site, 5) != 0) return -1;
    if (site[0] != 0xE8) return -2;
    int32_t rel; memcpy(&rel, site + 1, 4);
    *ziel = HOOK_SITE + 5 + (uint64_t)(int64_t)rel;
    return 0;
}

/* Sagt, welcher Block an der Codestelle steht: 1 Messfassung, 0 Blinker, -1 unklar.
 * Damit richtet sich das Aushaengen nach dem Spiel und nicht nach der Schalterdatei - sonst
 * koennte die Messfassung geraeumt werden, als waere sie der Blinker, oder umgekehrt. */
static int welcher_block(pid_t pid)
{
    uint8_t blk[sizeof(BLINKER_CODE)];
    if (rd(pid, BLINKER_ADDR, blk, sizeof(blk)) != 0) return -1;
    if (memcmp(blk, BLINKER_CODE, sizeof(blk)) == 0) return 0;
    int rest_leer = 1;
    for (size_t i = sizeof(MESSER_CODE); i < sizeof(blk); ++i) if (blk[i]) rest_leer = 0;
    if (rest_leer && memcmp(blk, MESSER_CODE, sizeof(MESSER_CODE)) == 0) return 1;
    return -1;
}

/* Nullt den Takt-Zaehler des Blinkers bzw. die ganze Strangtabelle der Messfassung. */
static void zaehler_nullen(pid_t pid)
{
    static const uint8_t leer[MESSER_TAB_LEN] = {0};
    wr(pid, BLINKER_TAKT, leer, g_messen ? MESSER_TAB_LEN : 4);
}

/* Liest die Zaehler der Messfassung und schreibt sie ins Protokoll. So kommt man an das
 * Ergebnis, ohne im Spielspeicher lesen zu muessen: einmal laden, fahren, wieder laden. */
static void mess_bericht(pid_t pid)
{
    uint32_t m[4] = {0};
    uint64_t tab[MESSER_TAB_LEN / 8] = {0};
    if (rd(pid, MESSER_MESS, m, sizeof(m)) != 0 || rd(pid, MESSER_TAB, tab, sizeof(tab)) != 0) {
        out("Messwerte nicht lesbar");
        return;
    }
    int straenge = 0;
    unsigned long long summe = 0;
    for (int i = 0; i < 8; ++i) {
        if (!tab[i * 2]) continue;
        ++straenge;
        summe += (unsigned long long)tab[i * 2 + 1];
        out("  Strang %d: Stapel %llx, %llu Durchlaeufe", straenge,
            (unsigned long long)tab[i * 2], (unsigned long long)tab[i * 2 + 1]);
    }
    out("Messung: %d Strang/Straenge, %u Takte, %u mal Sperre belegt, %u mal Tabelle voll",
        straenge, m[1], m[2], m[3]);
    if (summe != (unsigned long long)m[1])
        out("Summe der Strang-Zaehler %llu weicht von %u ab - das Zaehlen je Strang ist nicht atomar",
            summe, m[1]);
    notify("Messblock: %d Strang/Straenge, %u Takte, %u Kollisionen", straenge, m[1], m[2]);
}

/* Prueft alles lesend, schreibt dann erst den Code und zuletzt den Aufruf. */
static int einhaengen(pid_t pid, float schwelle, char *msg, size_t mlen)
{
    uint8_t site[5], cave[0x20], code[MY_CAVE_LEN] = {0}, blk[sizeof(BLINKER_CODE)];
    const size_t clen = g_code_len;     /* Laenge des Blocks, der eingebaut werden soll */
    uint64_t ziel = 0;
    const int sr = site_read(pid, site, &ziel);
    if (sr == -1) { snprintf(msg, mlen, "Aufrufstelle nicht lesbar"); return -1; }
    if (sr == -2) { snprintf(msg, mlen, "an der Aufrufstelle steht kein Aufruf (%02x)", site[0]); return -1; }
    if (ziel != LOCKFN && ziel != NCALL_CAVE && ziel != MY_CAVE) {
        snprintf(msg, mlen, "Aufruf zeigt auf fremden Code %llx", (unsigned long long)ziel); return -1;
    }
    if (rd(pid, MY_CAVE, cave, sizeof(cave)) != 0 || rd(pid, BLINKER_ADDR, blk, sizeof(blk)) != 0) {
        snprintf(msg, mlen, "Codestellen nicht lesbar"); return -1;
    }
    if (ziel != MY_CAVE) cave_build(code, ziel);

    /* Die Codestelle: leer oder genau der Block, den wir einbauen wollen - sonst Finger weg.
     * Auch hinter dem Block muss alles auf 0 stehen, sonst liegt dort ein laengerer Vorgaenger. */
    int bleer = 1, unser_blk = memcmp(blk, g_code, clen) == 0;
    for (size_t i = 0; i < sizeof(blk); ++i) if (blk[i]) bleer = 0;
    for (size_t i = clen; i < sizeof(blk); ++i) if (blk[i]) unser_blk = 0;
    if (!bleer && !unser_blk) {
        snprintf(msg, mlen, "Codestelle ist belegt und nicht unser Code"); return -1;
    }

    /* Der Ketten-Cave: leer, oder unser Code (dann bleibt das bisherige Kettenziel stehen). */
    if (ziel != MY_CAVE) {
        int leer = 1, unser = cave[0] == 0xE8 && cave[5] == 0xE9 &&
                              memcmp(cave + 1, code + 1, 4) == 0;
        for (size_t i = 0; i < sizeof(cave); ++i) if (cave[i]) leer = 0;
        for (size_t i = MY_CAVE_LEN; i < sizeof(cave); ++i) if (cave[i]) unser = 0;
        if (!leer && !unser) { snprintf(msg, mlen, "Ketten-Cave ist belegt und nicht unser Code"); return -1; }
    }

    /* Die Seite muss ausfuehrbar sein, **bevor** der Aufruf dorthin zeigt. Bis zum 09.12.2026
     * hat der Mod darauf gehofft, dass sie es schon ist: wr_checked schreibt im ersten Versuch
     * ueber den Kern, und der umgeht den Seitenschutz, lockert ihn also nie. Gestern lief der
     * Block trotzdem - vermutlich, weil das Handy-Payload die Seite fuer sein ncall ausfuehrbar
     * gemacht hatte und unser Block Mitnutzer war. Allein ging es zweimal schief.
     * Zurueckgesetzt wird das nicht: der Block muss ausfuehrbar bleiben, und was vorher dort
     * stand, wissen wir nicht. */
    if (kernel_mprotect(pid, (intptr_t)CODE_SEITE, CODE_SEITE_LEN,
                        PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        snprintf(msg, mlen, "Seite %llx liess sich nicht ausfuehrbar machen",
                 (unsigned long long)CODE_SEITE);
        return -1;
    }
    out("Seite %llx auf lesen/schreiben/ausfuehren gesetzt",
        (unsigned long long)CODE_SEITE);

    /* Der Nachlauf haengt am Millisekunden-Zaehler des Spiels. Bevor wir uns darauf verlassen,
     * zweimal lesen: laeuft er nicht wie eine Uhr, ist die Adresse falsch (andere Spielversion)
     * und der Blinker wuerde nach dem Abbiegen nie wieder ausgehen. Dann lieber nicht
     * einhaengen. */
    if (!g_messen) {
        uint32_t t0 = 0, t1 = 0;
        if (rd(pid, SPIELZEIT, &t0, 4) != 0) {
            snprintf(msg, mlen, "Spielzeit-Zaehler nicht lesbar - unveraendert"); return -1;
        }
        usleep(300 * 1000);
        if (rd(pid, SPIELZEIT, &t1, 4) != 0) {
            snprintf(msg, mlen, "Spielzeit-Zaehler nicht lesbar - unveraendert"); return -1;
        }
        const uint32_t gelaufen = t1 - t0;      /* u32, ueberlaufsicher */
        if (gelaufen < 150u || gelaufen > 600u) {
            out("Spielzeit %llx: %u -> %u, in 300 ms um %u gelaufen - keine Uhr",
                (unsigned long long)SPIELZEIT, t0, t1, gelaufen);
            snprintf(msg, mlen,
                     "Spielzeit-Zaehler laeuft nicht wie erwartet (%u statt ~300 in 300 ms) -"
                     " falsche Spielversion? Nicht eingehaengt", gelaufen);
            return -1;
        }
        out("Spielzeit laeuft: in 300 ms um %u Millisekunden weiter", gelaufen);
    }

    /* Erst die Daten, dann der Code: so laeuft der Block nie mit unklaren Werten an. */
    uint8_t daten[16] = {0};
    if (!g_messen) {
        const uint32_t nachlauf = NACHLAUF_STD;
        memcpy(daten, &schwelle, 4);
        memcpy(daten + 8, &nachlauf, 4);
    }
    /* Die Sperre muss auf 0 stehen, sonst laeuft der Block nie an. Sie liegt ausserhalb der
     * 16 Byte Daten, wird also eigens genullt. */
    { const uint8_t null4[4] = {0}; wr(pid, BLINKER_SPERRE, null4, 4); }
    zaehler_nullen(pid);
    if (wr_checked(pid, BLINKER_DATEN, daten, sizeof(daten), "Daten") != 0) {
        snprintf(msg, mlen, "Daten liessen sich nicht schreiben"); return -1;
    }
    if (bleer && wr_checked(pid, BLINKER_ADDR, g_code, clen,
                            g_messen ? "Messblock" : "Blinker-Code") != 0) {
        snprintf(msg, mlen, "Code liess sich nicht schreiben"); return -1;
    }
    if (ziel == MY_CAVE) {
        snprintf(msg, mlen, g_messen ? "stand schon im Spiel, Zaehler genullt"
                                     : "stand schon im Spiel, Schwelle neu gesetzt");
        return 0;
    }
    if (wr_checked(pid, MY_CAVE, code, MY_CAVE_LEN, "Ketten-Cave") != 0) {
        snprintf(msg, mlen, "Ketten-Cave liess sich nicht schreiben - Aufruf unveraendert"); return -1;
    }

    /* Nur das rel32 umbiegen, das E8 bleibt stehen. Die vier Byte liegen an einer durch 4
     * teilbaren Adresse (gemein.h sichert das zu), ein Strang sieht also immer entweder das
     * alte oder das neue Ziel - nie eine halb geschriebene Anweisung. Deshalb muss das Spiel
     * dafuer nicht angehalten werden: ein kurz angehaltenes Spiel mit 60 Threads und offenen
     * GPU-Auftraegen war nach den Abstuerzen vom 09.12.2026 selbst ein Verdaechtiger.
     * Misslingt das Schreiben, hat sich nichts geaendert - wr_checked liest zurueck. */
    uint8_t rel_neu[4];
    put32(rel_neu, (uint32_t)(int32_t)((int64_t)MY_CAVE - (int64_t)(HOOK_SITE + 5)));
    if (wr_checked(pid, HOOK_SITE + 1, rel_neu, 4, "Ziel des Aufrufs") != 0) {
        snprintf(msg, mlen, "Aufruf liess sich nicht umbiegen - unveraendert"); return -1;
    }
    snprintf(msg, mlen, "%s eingehaengt, kettet vor %s",
             g_messen ? "Messblock" : "Blinker",
             ziel == LOCKFN ? "der Sperrfunktion" : "ncall von gta6-phone");
    return 0;
}

/* Biegt den Aufruf auf das Ziel zurueck, das unser Cave aufruft. Der Code bleibt liegen. */
static int aushaengen(pid_t pid, char *msg, size_t mlen)
{
    uint8_t site[5], code[MY_CAVE_LEN]; uint64_t ziel = 0;
    const uint8_t null[8] = {0};
    if (site_read(pid, site, &ziel) != 0 || rd(pid, MY_CAVE, code, sizeof(code)) != 0) {
        snprintf(msg, mlen, "nicht lesbar"); return -1;
    }
    if (ziel != MY_CAVE) { snprintf(msg, mlen, "war nicht eingehaengt"); return 0; }
    /* Den Blinker selbst ausschalten lassen: mit einer winzigen Schwelle liegt jede Entfernung
     * darueber, der Block nimmt also den Zweig "aus" und ruft das Native fuer beide Seiten.
     * Eine Schwelle von 0 wuerde ihn stattdessen stilllegen und den Blinker anlassen.
     * Der Nachlauf muss vorher weg, sonst wartet der Block damit bis zu zwei Sekunden. */
    if (!g_messen) {
        const float winzig = 1e-6f; uint8_t w[4];
        memcpy(w, &winzig, 4);
        wr(pid, BLINKER_DATEN + 8, null, 8);
        wr(pid, BLINKER_DATEN, w, 4);
        usleep(200000);                 /* rund ein Dutzend Takte */
        wr(pid, BLINKER_DATEN, null, 8);
        wr(pid, BLINKER_DATEN + 8, null, 8);
    } else {
        wr(pid, BLINKER_DATEN, null, 8);
        wr(pid, BLINKER_DATEN + 8, null, 8);
    }
    int32_t rel; memcpy(&rel, code + 6, 4);
    const uint64_t zurueck = MY_CAVE + MY_CAVE_LEN + (uint64_t)(int64_t)rel;
    if (zurueck != LOCKFN && zurueck != NCALL_CAVE) {
        snprintf(msg, mlen, "unser Cave kettet auf %llx - nicht zurueckgebogen", (unsigned long long)zurueck);
        return -1;
    }
    uint8_t rel_alt[4];     /* wieder nur die vier Byte des Ziels, ohne SIGSTOP */
    put32(rel_alt, (uint32_t)(int32_t)((int64_t)zurueck - (int64_t)(HOOK_SITE + 5)));
    const int rc = wr_checked(pid, HOOK_SITE + 1, rel_alt, 4, "Ziel des Aufrufs zurueck");
    if (rc == 0) {
        /* Aufraeumen, damit sich spaeter auch eine geaenderte Fassung einspielen laesst:
         * der Einbau besteht darauf, dass die Codestellen leer sind oder genau unser Code.
         * Erst eine halbe Sekunde warten - danach ruft nichts mehr in den Block hinein. */
        static const uint8_t leer[256] = {0};
        usleep(500000);
        for (size_t o = 0; o < sizeof(BLINKER_CODE); o += sizeof(leer)) {
            const size_t n = sizeof(BLINKER_CODE) - o < sizeof(leer) ? sizeof(BLINKER_CODE) - o : sizeof(leer);
            wr(pid, BLINKER_ADDR + o, leer, n);
        }
        wr(pid, MY_CAVE, leer, MY_CAVE_LEN);
        wr(pid, BLINKER_TAKT, leer, MESSER_TAB_LEN);   /* Takt-Zaehler bzw. Strangtabelle */
        out("Code geraeumt: Block, Ketten-Cave und Takt-Zaehler stehen wieder auf 0");
    }
    snprintf(msg, mlen, rc == 0 ? "ausgehaengt, Aufruf zeigt wieder auf %llx"
                                : "Zurueckschreiben fehlgeschlagen (%llx)", (unsigned long long)zurueck);
    return rc;
}

static float schwelle_lesen(void)
{
    FILE *f = fopen(METER_FILE, "r");
    float m = SCHWELLE_STD;
    if (!f) return m;
    if (fscanf(f, "%f", &m) != 1) m = SCHWELLE_STD;
    fclose(f);
    if (m < 0.0f) m = 0.0f;
    if (m > 2000.0f) m = 2000.0f;
    return m;
}

int main(void)
{
    char msg[200] = "";
    mkdir(OUT_DIR, 0777);
    g_log = fopen(OUT_LOG, "a");
    out("--- gta6-blinker gestartet ---");
    if (access(MESS_FILE, F_OK) == 0) {
        g_messen = 1;
        g_code = MESSER_CODE;
        g_code_len = sizeof(MESSER_CODE);
        out("Messfassung: der Block ruft nichts, er zaehlt nur die Straenge");
    }

    const pid_t pid = spiel_holen("Blinker");
    if (!pid) return 1;

    /* Einmal laden schaltet ein, noch einmal laden schaltet aus. */
    uint8_t site[5]; uint64_t ziel = 0;
    const int sr = site_read(pid, site, &ziel);
    if (sr != 0) { notify("Blinker: Aufrufstelle nicht lesbar"); return 1; }

    const float schwelle = schwelle_lesen();

    /* Steht schon etwas von uns im Spiel, entscheidet der Speicher, was es ist. */
    if (ziel == MY_CAVE) {
        const int drin = welcher_block(pid);
        if (drin < 0) {
            out("An der Codestelle steht weder der Blinker noch die Messfassung - "
                "es wird nur der Aufruf zurueckgebogen, nichts geraeumt");
        } else if (drin != g_messen) {
            out("Im Spiel steht %s - danach richtet sich dieser Lauf",
                drin ? "die Messfassung" : "der Blinker");
            g_messen = drin;
            g_code = drin ? MESSER_CODE : BLINKER_CODE;
            g_code_len = drin ? sizeof(MESSER_CODE) : sizeof(BLINKER_CODE);
        }
        if (g_messen) mess_bericht(pid);
    }
    if (ziel == MY_CAVE && schwelle > 0.0f) {
        const int rc = aushaengen(pid, msg, sizeof(msg));
        out("aus: %s", msg);
        notify(rc == 0 ? (g_messen ? "Messblock aus" : "Blinker aus") : "Blinker: %s", msg);
        return rc == 0 ? 0 : 1;
    }
    if (schwelle <= 0.0f) {
        const int rc = aushaengen(pid, msg, sizeof(msg));
        out("aus (Schwelle 0): %s", msg);
        notify(rc == 0 ? "Blinker aus (0 in meter)" : "Blinker: %s", msg);
        return rc == 0 ? 0 : 1;
    }
    const int rc = einhaengen(pid, schwelle, msg, sizeof(msg));
    out("an: %s", msg);
    if (rc == 0) {
        int32_t kennung = 0; float dist = 0.0f;
        rd(pid, NAVI_ID, &kennung, 4);
        rd(pid, NAVI_DIST, &dist, 4);
        out("Navi gerade: Kennung %d, Entfernung %.2f m", (int)kennung, (double)dist);
        if (g_messen) notify("Messblock an - ruft nichts, zaehlt nur die Straenge");
        else notify("Blinker an, ab %.0f m", (double)schwelle);
    } else {
        notify("Blinker: %s", msg);
    }
    return rc == 0 ? 0 : 1;
}
