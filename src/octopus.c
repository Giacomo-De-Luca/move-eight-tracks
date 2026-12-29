/*
 * octopus -- shows the start-up animation in the black gap before Schwung's logo.
 * Started by entry.sh; needs no libraries.
 *
 * Part 1: from the end of the start-up menu until Move needs the screen, this
 * program sends the picture to the screen itself. Only one program can have the
 * screen open, and Move does not start if it finds it taken. So it lets go at the
 * earlier of two times: LIMIT_MS after its own start, or AFTER_SHIM_MS after Schwung
 * has loaded inside Move, which is well before Move opens the screen. If it hangs,
 * a timer ends it, and that closes the screen too.
 *
 * Part 2: Schwung now shows the picture in /dev/shm/schwung-display, so the rest goes
 * there, until Schwung draws its logo over it.
 *
 * If Schwung's files are already there, this is not a fresh start: it does nothing.
 */
#include <stddef.h>
#include <stdint.h>
#include "octopus-frames.h" /* made by make-frames.py: FRAMES[38][1024] */

enum { LIMIT_MS = 1450, AFTER_SHIM_MS = 750, KILL_MS = 1600, END_MS = 6000,
       POSE = 10, POSE_EARLY_MS = 60, LAST = 37, STEP_MS = 40, SETTLE = 30,
       POSE_AT = 1350, FIRST_MIN = 250 }; /* POSE_AT: all of STAY together */
/* How long frames 0-9 stay; frame 10 stands still in between: sunglasses on, no pad lit. */
static const uint16_t STAY[POSE] = { 450, 85, 85, 85, 85, 85, 85, 190, 100, 100 };

/* The outside world: system calls below, a simulation in the tests. */
static int64_t now_ms(void);
static void nap_ms(int ms);
static void kill_after(int ms);
static int64_t file_size(const char *name);      /* in /dev/shm; -1 = not there */
static uint8_t *screen_open(void);               /* 0 = not available */
static int screen_transfer(void);                /* waits for one, about 2.9 ms; < 0 = failed */
static void screen_close(void);
static uint8_t *shm_map(const char *name, size_t size, int write);

static struct { int64_t start, shim, released, first, logo; int frame; } g_log;

static void copy(uint8_t *to, const uint8_t *from, size_t n) {
    volatile uint8_t *t = to;
    while (n--) *t++ = *from++;
}

/* When Schwung loads early there is less time before the pose, so no frame has to be
 * skipped: frame 0 ends sooner, and frames 1-9 share what is left evenly. */
static struct { int64_t hold, from, room; } g_squeeze; /* room = 0: normal speed */

static void squeeze(int64_t ms, int64_t room) { /* at ms, the pose has to be there at room */
    if (room >= POSE_AT) return;
    int64_t hold = ms, from = ms;
    if (ms < STAY[0]) {
        from = STAY[0];
        hold = room - (POSE_AT - from);
        if (hold < FIRST_MIN) hold = FIRST_MIN;
        if (hold < ms) hold = ms;
    }
    if (room <= hold) return;
    g_squeeze.hold = hold;
    g_squeeze.from = from;
    g_squeeze.room = room;
}

static int first_frame(int64_t ms) {
    int f = 0;
    if (g_squeeze.room && ms >= g_squeeze.hold)
        ms = g_squeeze.from + (ms - g_squeeze.hold) * (POSE_AT - g_squeeze.from) / (g_squeeze.room - g_squeeze.hold);
    while (f < POSE && ms >= STAY[f]) ms -= STAY[f++];
    return f;
}

/* After the pose: 12, then 14 to the end. 11 and 13 only fade the sparkle. */
static int last_frames(int64_t ms) {
    const int64_t step = ms / STEP_MS;
    return step == 0 ? 12 : step < LAST - 13 ? 13 + (int)step : LAST;
}

static void part1(void) {
    const int64_t start = g_log.start;
    int64_t until = start + LIMIT_MS;
    int frame = 0;
    uint8_t *m = screen_open();
    if (!m) return;
    for (int n = 0; screen_transfer() >= 0; n++) {
        const int64_t t = now_ms();
        if (!g_log.shim && n % 4 == 0 && file_size("schwung_jack") >= 0) {
            g_log.shim = t;
            if (t + AFTER_SHIM_MS < until) until = t + AFTER_SHIM_MS;
            squeeze(t - start, until - POSE_EARLY_MS - start);
        }
        if (t >= until) break;
        /* The screen asks for one of six slices at a time, by number. */
        const uint32_t slice = *(volatile uint32_t *)(m + 2048 + 248);
        if (slice < 1 || slice > 6) continue;
        if (slice == 1) frame = t >= until - POSE_EARLY_MS ? POSE : first_frame(t - start);
        *(volatile uint32_t *)(m + 80) = slice;
        copy(m + 84, FRAMES[frame] + (slice - 1) * 172, slice == 6 ? 164 : 172);
    }
    *(volatile uint32_t *)(m + 80) = 0;
    screen_close();
    g_log.released = now_ms();
}

static int same(const volatile uint8_t *a, const uint8_t *b) { /* b = 0: is it black? */
    for (int i = 0; i < 1024; i++) if (a[i] != (b ? b[i] : 0)) return 0;
    return 1;
}

static void part2(void) {
    const int64_t end = g_log.start + END_MS;
    uint8_t *screen = 0, *control = 0;
    int frame = POSE, seen = 0;
    int64_t moving = 0;
    for (; now_ms() < end; nap_ms(4)) {
        if (!screen) screen = shm_map("schwung-display", 1024, 1);
        if (!control) control = shm_map("schwung-control", 57, 0);
        if (!screen || !control) continue;
        /* Byte 0: Schwung has the screen. Bytes 16-19 count Move's transfers. */
        if (*(volatile uint8_t *)control) seen = 1;
        else if (seen) break;
        const uint32_t count = *(volatile uint32_t *)(control + 16);
        const int64_t t = now_ms();
        if (count && !g_log.first) g_log.first = t;
        if (count >= SETTLE && !moving) moving = t;
        const int black = same(screen, 0);
        if (!black && !same(screen, FRAMES[frame])) { g_log.logo = t; break; }
        const int next = moving ? last_frames(t - moving) : POSE;
        if (black || next != frame) copy(screen, FRAMES[next], 1024);
        frame = next;
    }
    g_log.frame = frame;
}

static int run(void) {
    g_log.start = now_ms();
    if (file_size("schwung-control") >= 0) return 0;
    kill_after(KILL_MS);
    part1();
    kill_after(END_MS);
    part2();
    return 1;
}

#ifndef SIMULATION
enum { SYS_ioctl = 29, SYS_openat = 56, SYS_close = 57, SYS_write = 64, SYS_newfstatat = 79, SYS_exit_group = 94,
       SYS_nanosleep = 101, SYS_setitimer = 103, SYS_clock_gettime = 113, SYS_rt_sigaction = 134,
       SYS_rt_sigprocmask = 135, SYS_munmap = 215, SYS_mmap = 222 };
enum { AT_FDCWD = -100, O_RDONLY = 0, O_WRONLY = 1, O_RDWR = 2, O_CREAT = 0100, O_TRUNC = 01000, O_CLOEXEC = 02000000 };

static long sys(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c,
                  x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
void *memset(void *p, int v, size_t n) { volatile uint8_t *q = p; while (n--) *q++ = (uint8_t)v; return p; }
void *memcpy(void *p, const void *s, size_t n) { copy(p, s, n); return p; }

static const char *g_device = "/dev/ablspi0.0", *g_shm = "/dev/shm/", *g_out = 0;
static int g_fd = -1;
static uint8_t *g_map;

static int64_t now_ms(void) { /* since the system started */
    int64_t t[2] = { 0, 0 };
    sys(SYS_clock_gettime, 7, (long)t, 0, 0, 0, 0);
    return t[0] * 1000 + t[1] / 1000000;
}
static void nap_ms(int ms) {
    int64_t t[2] = { ms / 1000, (ms % 1000) * 1000000 };
    sys(SYS_nanosleep, (long)t, 0, 0, 0, 0, 0);
}
/* SIGALRM ends the program, whatever its parent had set for that signal. */
static void kill_after(int ms) {
    int64_t none[4] = { 0, 0, 0, 0 }, t[4] = { 0, 0, ms / 1000, (ms % 1000) * 1000 };
    sys(SYS_rt_sigaction, 14, (long)none, 0, 8, 0, 0);
    sys(SYS_rt_sigprocmask, 2, (long)none, 0, 8, 0, 0);
    sys(SYS_setitimer, 0, (long)t, 0, 0, 0, 0);
}
static const char *path(const char *name) {
    static char p[128];
    int n = 0;
    for (const char *s = g_shm; *s && n < 90; ) p[n++] = *s++;
    while (*name && n < 127) p[n++] = *name++;
    p[n] = 0;
    return p;
}
static int64_t file_size(const char *name) {
    int64_t st[32];
    return sys(SYS_newfstatat, AT_FDCWD, (long)path(name), (long)st, 0, 0, 0) < 0 ? -1 : st[6];
}
static uint8_t *map(int fd, size_t size, int prot) {
    const long p = sys(SYS_mmap, 0, (long)size, prot, 1, fd, 0);
    return p < 0 && p > -4096 ? 0 : (uint8_t *)p;
}
static uint8_t *screen_open(void) {
    g_fd = (int)sys(SYS_openat, AT_FDCWD, (long)g_device, O_RDWR | O_CLOEXEC, 0, 0, 0);
    if (g_fd < 0) return 0;
    g_map = map(g_fd, 4096, 3);
    if (!g_map) { sys(SYS_close, g_fd, 0, 0, 0, 0, 0); return 0; }
    memset(g_map, 0, 4096);
    sys(SYS_ioctl, g_fd, 11, 20000000, 0, 0, 0);
    return g_map;
}
static int screen_transfer(void) {
#ifdef TEST_WAIT /* for tests: no screen, only a wait of so many ms */
    nap_ms(TEST_WAIT);
    return 0;
#endif
    return (int)sys(SYS_ioctl, g_fd, 10, 768, 0, 0, 0);
}
static void screen_close(void) {
    sys(SYS_munmap, (long)g_map, 4096, 0, 0, 0, 0);
    sys(SYS_close, g_fd, 0, 0, 0, 0, 0);
}
static uint8_t *shm_map(const char *name, size_t size, int write) {
    if (file_size(name) < (int64_t)size) return 0;
    const int fd = (int)sys(SYS_openat, AT_FDCWD, (long)path(name), (write ? O_RDWR : O_RDONLY) | O_CLOEXEC, 0, 0, 0);
    if (fd < 0) return 0;
    uint8_t *m = map(fd, size, write ? 3 : 1);
    sys(SYS_close, fd, 0, 0, 0, 0, 0);
    return m;
}
static char *put(char *p, const char *s, int64_t v) {
    char d[24];
    int n = 0;
    while (*s) *p++ = *s++;
    do d[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *p++ = d[--n];
    return p;
}

__attribute__((used)) static void start_c(long *sp) {
    const long argc = sp[0];
    const char **argv = (const char **)(sp + 1);
    if (argc > 1) g_out = argv[1];
    if (argc > 3) { g_device = argv[2]; g_shm = argv[3]; } /* for tests */
    const int ran = run();
    if (g_out) { /* what happened in this start, in ms since the system started */
        char b[256], *p = put(b, ran ? "start " : "skipped ", g_log.start);
        p = put(p, " shim ", g_log.shim);
        p = put(p, " released ", g_log.released);
        p = put(p, " first_transfer ", g_log.first);
        p = put(p, " logo ", g_log.logo);
        p = put(p, " last_frame ", g_log.frame);
        *p++ = '\n';
        const long fd = sys(SYS_openat, AT_FDCWD, (long)g_out, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644, 0, 0);
        if (fd >= 0) sys(SYS_write, fd, (long)b, p - b, 0, 0, 0);
    }
    sys(SYS_exit_group, 0, 0, 0, 0, 0, 0);
}
__asm__(".globl _start\n_start: mov x0, sp\n and sp, x0, #-16\n b start_c\n");
#endif
