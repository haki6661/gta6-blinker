/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Gemeinsames Geruest der Payloads dieses Projekts: Protokoll, Meldungen, GTA 6 finden,
 * Adressen im Spiel und **Lesen** aus dem Spielspeicher.
 *
 * Hier steht mit Absicht keine Schreibfunktion. Wer schreiben will, bringt sie selbst mit
 * (main.c). So ist leser.c schon dadurch harmlos, dass es nichts anderes einbindet - es
 * kann das Spiel nicht anfassen, auch nicht aus Versehen.
 *
 * Jedes Programm setzt vor dem Einbinden sein eigenes OUT_LOG und oeffnet g_log selbst.
 */
#ifndef GEMEIN_H
#define GEMEIN_H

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

#define TITLE_ID "PPSA38500"
#define COMM     "eboot.bin"
#define OUT_DIR  "/data/gta6-blinker"

/* Alle Adressen absolut. GTA 6 01.002.001 laedt fest nach 0x400000; das wird geprueft. */
#define IMG_BASE    0x00400000ULL
/* Eingehaengt wird im Skript-Takt: die Spielfunktion "Figur des Spielers" (0x707C1D0) ruft
 * bei 0x707C1FB die Sperrfunktion, und Spielfunktionen lassen sich genau dort gefahrlos
 * rufen - dieselbe Stelle benutzt ncall in gta6-phone. */
#define HOOK_SITE   (IMG_BASE + 0x6C7C1FBULL) /* call der Sperrfunktion, 5 Byte */
#define LOCKFN      (IMG_BASE + 0x0001050ULL) /* die Sperrfunktion: das Ziel im Original */
/* Umgebogen wird nur das rel32 hinter dem E8. Dass diese vier Byte an einer durch 4 teilbaren
 * Adresse liegen, ist der Grund, warum das Spiel dafuer nicht angehalten werden muss. */
_Static_assert((HOOK_SITE + 1) % 4 == 0, "das rel32 der Aufrufstelle muss durch 4 teilbar liegen");
#define NCALL_CAVE  (IMG_BASE + 0x8F69880ULL) /* Code von gta6-phone (ncall): dahinter ketten wir uns */
#define MY_CAVE     (IMG_BASE + 0x8F69350ULL) /* unser Ketten-Cave, 10 Byte; frei bis 0x8F693FF */
#define MY_CAVE_LEN 0x0A
/* Daten, Ketten-Cave, der Block des Mods und das ncall von gta6-phone liegen alle in **einer**
 * 16-KiB-Seite: 0x9369340, 0x9369350, 0x9369880 und 0x936A000 ergeben mit & ~0x3FFF alle
 * 0x9368000. Das ist der Grund, warum der Mod gestern mitlief, als das Handy-Payload die Seite
 * fuer sein ncall ausfuehrbar gemacht hatte - und warum er allein nicht lief. */
#define CODE_SEITE     (MY_CAVE & ~0x3FFFULL)
#define CODE_SEITE_LEN 0x4000
#define NAVI_ID     0x0B30AD00ULL /* Kennung der Navi-Anweisung: ungerade rechts, gerade links, 0 keine */
#define SPIELZEIT   0x0EB99610ULL /* Millisekunden-Zaehler des Spiels; gefunden ueber GTA6-Remote-Engine-Start */
#define NAVI_DIST   0x0B30AD28ULL /* Entfernung zur Anweisung in Metern (float), genau 0 wenn keine laeuft */

/* Ein frisch gestartetes GTA 6 nicht anfassen: in gta6-phone starb es dreimal rund 37 s nach
 * dem Start, als wir zu frueh im Speicher lasen. */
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

/* Lesen laeuft ueber den Kern und haengt sich nicht in den Spieltakt ein - das ist gefahrlos. */
static int rd(pid_t pid, uint64_t addr, void *dst, size_t len)
{
    if (pid <= 0 || addr < 0x10000) return -1;
    return kernel_proc_copyout(pid, (intptr_t)addr, dst, len);
}

/* Wartet auf GTA 6, haelt die Schonfrist ein und prueft die Ladeadresse.
 * Gibt die pid zurueck, oder 0 - dann steht der Grund schon im Protokoll und als Meldung. */
static pid_t spiel_holen(const char *wer)
{
    pid_t pid = 0; long start = 0;
    for (int i = 0; i < 120 && !pid; ++i) {     /* bis zu 10 Minuten auf GTA 6 warten */
        pid = find_game(&start);
        if (!pid) sleep(5);
    }
    if (!pid) { notify("%s: GTA 6 laeuft nicht", wer); return 0; }

    const long jetzt = (long)time(NULL);
    if (jetzt - start < SCHONFRIST) {
        const int rest = (int)(SCHONFRIST - (jetzt - start));
        out("Spiel ist erst %ld s alt, warte noch %d s", jetzt - start, rest);
        notify("%s: warte %d s, das Spiel ist frisch gestartet", wer, rest);
        sleep((unsigned)rest);
    }

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, COMM, &handle) != 0) handle = 0;
    const intptr_t base = kernel_dynlib_mapbase_addr(pid, handle);
    if ((uint64_t)base != IMG_BASE) {
        out("Ladeadresse %llx statt %llx", (unsigned long long)base, (unsigned long long)IMG_BASE);
        notify("%s: unerwartete Ladeadresse %llx - nichts geaendert", wer,
               (unsigned long long)base);
        return 0;
    }
    return pid;
}

#endif /* GEMEIN_H */
