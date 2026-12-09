/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Shared scaffolding of this project's payloads: log, notifications, finding GTA 6,
 * addresses in the game and **reading** from game memory.
 *
 * There is deliberately no write function here. Whoever wants to write brings their own
 * (main.c). That makes leser.c harmless simply by including nothing else - it
 * cannot touch the game, not even by accident.
 *
 * Each program sets its own OUT_LOG before including and opens g_log itself.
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

/* All addresses absolute. GTA 6 01.002.001 loads at a fixed 0x400000; that is checked. */
#define IMG_BASE    0x00400000ULL
/* Hooking happens in the script tick: the game function "player character" (0x707C1D0) calls
 * the lock function at 0x707C1FB, and game functions can be called safely exactly there -
 * ncall in gta6-phone uses the same spot. */
#define HOOK_SITE   (IMG_BASE + 0x6C7C1FBULL) /* call of the lock function, 5 bytes */
#define LOCKFN      (IMG_BASE + 0x0001050ULL) /* the lock function: the target in the original */
/* Only the rel32 behind the E8 is redirected. That these four bytes lie at an address
 * divisible by 4 is the reason the game does not need to be stopped for it. */
_Static_assert((HOOK_SITE + 1) % 4 == 0, "the rel32 of the call site must lie at an address divisible by 4");
#define NCALL_CAVE  (IMG_BASE + 0x8F69880ULL) /* code of gta6-phone (ncall): we chain behind it */

/* Where the mod lives. Until 09.12.2026 the block sat at 0x8F6A000 and its data at 0x8F69340.
 * Both are reserved for other mods in the modding scene's shared map (src/caves.map in
 * ZiZc3/VI-Patch): First person, Own block loader, No clothing, rawaim - and CheatRunner
 * claims 0x8F69300..0x8F6A7B0 as a whole, which is every byte we used, on a console where
 * CheatRunner actually runs.
 *
 * Now: code in the one text gap that no reservation touches and that lies ABOVE CheatRunner's
 * range, state in the bss padding where nothing at all is claimed. Both are reserved for this
 * mod here, so a later patch can be registered in that map.
 *
 *   text gap 0x8F6A940..0x8F6AB60  544 bytes - block (504) + chain cave (10)
 *   bss  gap 0xE7C5518..0xE7C5600  232 bytes - our 32 bytes of state at 0xE7C5520
 *
 * Still unavoidable here, as for every mod in this area: ViceTuner, LPZ Framegen,
 * vice-mod-menu-ps5, rawaim and GTA VI TR claim large parts of the text tail wholesale. */
#define CAVE_VON    (IMG_BASE + 0x8F6A940ULL) /* start of our text reservation */
#define CAVE_BIS    (IMG_BASE + 0x8F6AB60ULL) /* first byte that is not ours any more */
/* The chain cave sits in a gap of its own, between "Custom radio" and "Freecam" in the shared
 * map, so the block can have all 544 bytes of the reservation above. Both lie in the same
 * 16 KiB page, so one mprotect still covers them. */
#define CAVE2_VON   (IMG_BASE + 0x8F6AFE0ULL)
#define CAVE2_BIS   (IMG_BASE + 0x8F6B000ULL)
#define MY_CAVE     CAVE2_VON                 /* our chain cave, 10 bytes */
#define MY_CAVE_LEN 0x0A
#define ZUSTAND_VON (IMG_BASE + 0x0E7C5520ULL) /* our 24 bytes of state in the bss padding */
#define ZUSTAND_LEN 0x20
/* The block has to be executable. It is .text, so it already is; the mod nevertheless sets the
 * page, because until 09.12.2026 it relied on another payload having done so. */
#define CODE_SEITE     (CAVE_VON & ~0x3FFFULL)
#define CODE_SEITE_LEN 0x4000
#define NAVI_ID     0x0B30AD00ULL /* id of the navigation instruction: odd right, even left, 0 none */
#define SPIELZEIT   0x0EB99610ULL /* millisecond counter of the game; found via GTA6-Remote-Engine-Start */
#define NAVI_DIST   0x0B30AD28ULL /* distance to the instruction in meters (float), exactly 0 when none is running */

/* Do not touch a freshly started GTA 6: in gta6-phone it died three times about 37 s after
 * start when we read memory too early. */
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
    out("Notification: %s", r.message);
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

/* Finds GTA 6 and returns via start when it was started. */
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

/* Reading goes through the kernel and does not hook into the game tick - that is safe. */
static int rd(pid_t pid, uint64_t addr, void *dst, size_t len)
{
    if (pid <= 0 || addr < 0x10000) return -1;
    return kernel_proc_copyout(pid, (intptr_t)addr, dst, len);
}

/* Waits for GTA 6, observes the grace period and checks the load address.
 * Returns the pid, or 0 - then the reason is already in the log and as a notification. */
static pid_t spiel_holen(const char *wer)
{
    pid_t pid = 0; long start = 0;
    for (int i = 0; i < 120 && !pid; ++i) {     /* wait up to 10 minutes for GTA 6 */
        pid = find_game(&start);
        if (!pid) sleep(5);
    }
    if (!pid) { notify("%s: GTA 6 is not running", wer); return 0; }

    const long jetzt = (long)time(NULL);
    if (jetzt - start < SCHONFRIST) {
        const int rest = (int)(SCHONFRIST - (jetzt - start));
        out("Game is only %ld s old, waiting another %d s", jetzt - start, rest);
        notify("%s: waiting %d s, the game has just started", wer, rest);
        sleep((unsigned)rest);
    }

    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, COMM, &handle) != 0) handle = 0;
    const intptr_t base = kernel_dynlib_mapbase_addr(pid, handle);
    if ((uint64_t)base != IMG_BASE) {
        out("Load address %llx instead of %llx", (unsigned long long)base, (unsigned long long)IMG_BASE);
        notify("%s: unexpected load address %llx - nothing changed", wer,
               (unsigned long long)base);
        return 0;
    }
    return pid;
}

#endif /* GEMEIN_H */
