/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * gta6-blinker - Blinker nach dem Navi fuer GTA 6 auf der gejailbreakten PS5.
 *
 * Sagt das Navi "links abbiegen" oder "rechts abbiegen", setzt das Spiel selbst den passenden
 * Blinker des Fahrzeugs, in dem man sitzt. Dafuer wird ein kleines Stueck eigener Code in das
 * laufende Spiel geschrieben (asm/blinker.S) und an der Stelle eingehaengt, an der das Spiel den
 * Controller ausliest. Danach braucht es dieses Payload nicht mehr: der Mod arbeitet im Spiel.
 *
 * Einmal laden schaltet ein, noch einmal laden schaltet aus.
 *
 * Steht in /data/gta6-blinker/meter eine Zahl, gilt die als Entfernung in Metern, ab der geblinkt
 * wird (Standard 110). 0 schaltet aus.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "blinker.h"
#include "messer.h"

/* Beide Bloecke liegen an derselben Stelle - es ist immer nur einer eingebaut. */
_Static_assert(MESSER_ADDR == BLINKER_ADDR, "Messblock und Blinker-Block brauchen dieselbe Adresse");
_Static_assert(sizeof(MESSER_CODE) <= sizeof(BLINKER_CODE), "Messblock darf nicht der groessere sein");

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

#define TITLE_ID "PPSA38500"
#define COMM     "eboot.bin"
#define OUT_DIR  "/data/gta6-blinker"
#define OUT_LOG  OUT_DIR "/blinker.log"
#define METER_FILE OUT_DIR "/meter"
#define MESS_FILE OUT_DIR "/messen"      /* vorhanden -> Messfassung statt Blinker */
#define SCHWELLE_STD 110.0f
/* Nachlauf in Takten des Skript-Takts: so lange bleibt der Blinker nach der Anweisung noch an.
 * Die Entfernung faellt schon an der Kreuzung auf 0, ohne Nachlauf ginge er dort aus statt
 * waehrend des Abbiegens zu laufen. Gemessen am 08.12.2026 ueber BLINKER_TAKT: die Stelle
 * laeuft rund 500 Mal je Sekunde, nicht einmal je Bild. 1000 Takte sind also etwa 2 s. */
#define NACHLAUF_STD 1000u

/* Alle Adressen absolut. GTA 6 01.002.001 laedt fest nach 0x400000; das wird geprueft. */
#define IMG_BASE    0x00400000ULL
/* Eingehaengt wird im Skript-Takt, nicht an der Controller-Abfrage: die Spielfunktion
 * "Figur des Spielers" (0x707C1D0) ruft bei 0x707C1FB die Sperrfunktion, und Spielfunktionen
 * lassen sich genau dort gefahrlos rufen - dieselbe Stelle benutzt ncall in gta6-phone. */
#define HOOK_SITE   (IMG_BASE + 0x6C7C1FBULL) /* call der Sperrfunktion, 5 Byte */
#define LOCKFN      (IMG_BASE + 0x0001050ULL) /* die Sperrfunktion: das Ziel im Original */
#define NCALL_CAVE  (IMG_BASE + 0x8F69880ULL) /* Code von gta6-phone (ncall): dahinter ketten wir uns */
#define MY_CAVE     (IMG_BASE + 0x8F69350ULL) /* unser Ketten-Cave, 10 Byte; frei bis 0x8F693FF */
#define MY_CAVE_LEN 0x0A
#define NAVI_ID     0x0B30AD00ULL /* Kennung der Navi-Anweisung: ungerade rechts, gerade links, 0 keine */
#define NAVI_DIST   0x0B30AD28ULL /* Entfernung zur Anweisung in Metern (float), genau 0 wenn keine laeuft */

/* Ein frisch gestartetes GTA 6 nicht anfassen: in gta6-phone starb es dreimal rund 37 s nach dem
 * Start, als wir zu frueh im Speicher lasen. */
#define SCHONFRIST 120

static FILE *g_log;
static void out(const char *fmt, ...)
{
    va_list a; char ts[32]; time_t t = time(NULL); struct tm tm;
    localtime_r(&t, &tm); strftime(ts, sizeof(ts), "%H:%M:%S", &tm);
    if (g_log) {
        fprintf(g_log, "%s ", ts);
        va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
        fputc('\n', g_log); fflush(g_log);
    }
}

typedef struct { char pad[45]; char message[3075]; } notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
static void notify(const char *fmt, ...)
{
    notify_request_t r; va_list a;
    memset(&r, 0, sizeof(r));
    va_start(a, fmt); vsnprintf(r.message, sizeof(r.message), fmt, a); va_end(a);
    out("Meldung: %s", r.message);
    sceKernelSendNotificationRequest(0, &r, sizeof(r), 0);
}

typedef struct { uint8_t raw[256]; } app_info_buf_t;
int sceKernelGetAppInfo(pid_t pid, app_info_buf_t *info);
static int has_title(pid_t pid)
{
    app_info_buf_t info; const size_t n = strlen(TITLE_ID);
    memset(&info, 0, sizeof(info));
    if (sceKernelGetAppInfo(pid, &info) != 0) return 0;
    for (size_t i = 0; i + n <= sizeof(info.raw); ++i)
        if (memcmp(info.raw + i, TITLE_ID, n) == 0) return 1;
    return 0;
}

/* Sucht GTA 6 und gibt ueber start zurueck, wann es gestartet wurde. */
static pid_t find_game(long *start)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t size = 0; pid_t found = 0;
    if (sysctl(mib, 4, NULL, &size, NULL, 0) != 0) return 0;
    size += size / 4;
    uint8_t *buf = malloc(size);
    if (!buf) return 0;
    if (sysctl(mib, 4, buf, &size, NULL, 0) != 0) { free(buf); return 0; }
    for (uint8_t *p = buf; p + sizeof(struct kinfo_proc) <= buf + size;) {
        const struct kinfo_proc *ki = (const struct kinfo_proc *)p;
        if (ki->ki_structsize <= 0) break;
        p += ki->ki_structsize;
        if (ki->ki_pid == getpid() || strcmp(ki->ki_comm, COMM) != 0) continue;
        if (!has_title(ki->ki_pid)) continue;
        found = ki->ki_pid; *start = (long)ki->ki_start.tv_sec; break;
    }
    free(buf);
    return found;
}

static int rd(pid_t pid, uint64_t addr, void *dst, size_t len)
{
    if (pid <= 0 || addr < 0x10000) return -1;
    return kernel_proc_copyout(pid, (intptr_t)addr, dst, len);
}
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

    /* Erst die Daten, dann der Code: so laeuft der Block nie mit unklaren Werten an. */
    uint8_t daten[16] = {0};
    if (!g_messen) {
        const uint32_t nachlauf = NACHLAUF_STD;
        memcpy(daten, &schwelle, 4);
        memcpy(daten + 8, &nachlauf, 4);
    }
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

    uint8_t neu[5] = {0xE8, 0, 0, 0, 0};
    put32(neu + 1, (uint32_t)(int32_t)((int64_t)MY_CAVE - (int64_t)(HOOK_SITE + 5)));
    const int angehalten = kill(pid, SIGSTOP) == 0;
    if (angehalten) usleep(20000);
    int rc = wr_checked(pid, HOOK_SITE, neu, 5, "Aufruf");
    if (rc != 0) wr_checked(pid, HOOK_SITE, site, 5, "Aufruf zurueck");
    if (angehalten) kill(pid, SIGCONT);
    if (rc != 0) { snprintf(msg, mlen, "Aufruf liess sich nicht schreiben - wiederhergestellt"); return -1; }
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
    uint8_t alt[5] = {0xE8, 0, 0, 0, 0};
    put32(alt + 1, (uint32_t)(int32_t)((int64_t)zurueck - (int64_t)(HOOK_SITE + 5)));
    const int angehalten = kill(pid, SIGSTOP) == 0;
    if (angehalten) usleep(20000);
    const int rc = wr_checked(pid, HOOK_SITE, alt, 5, "Aufruf zurueck");
    if (angehalten) kill(pid, SIGCONT);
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

    pid_t pid = 0; long start = 0;
    for (int i = 0; i < 120 && !pid; ++i) {     /* bis zu 10 Minuten auf GTA 6 warten */
        pid = find_game(&start);
        if (!pid) sleep(5);
    }
    if (!pid) { notify("Blinker: GTA 6 laeuft nicht"); return 1; }

    const long jetzt = (long)time(NULL);
    if (jetzt - start < SCHONFRIST) {
        const int rest = (int)(SCHONFRIST - (jetzt - start));
        out("Spiel ist erst %ld s alt, warte noch %d s", jetzt - start, rest);
        notify("Blinker: warte %d s, das Spiel ist frisch gestartet", rest);
        sleep((unsigned)rest);
    }

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, COMM, &handle) != 0) handle = 0;
    const intptr_t base = kernel_dynlib_mapbase_addr(pid, handle);
    if ((uint64_t)base != IMG_BASE) {
        out("Ladeadresse %llx statt %llx", (unsigned long long)base, (unsigned long long)IMG_BASE);
        notify("Blinker: unerwartete Ladeadresse %llx - nichts geaendert", (unsigned long long)base);
        return 1;
    }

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
