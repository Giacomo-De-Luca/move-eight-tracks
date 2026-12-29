/*
 * Runs the real logic of src/octopus.c through simulated start-ups on a virtual clock.
 * What matters most: the screen is always free again before Move opens it.
 *
 *   python3 src/make-frames.py && cc -O2 tests/octopus_test.c -o octopus_test && ./octopus_test
 */
#define SIMULATION
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/octopus.c"

#define START 10360.0        /* when octopus starts, in ms since the system started */
#define TRANSFER_MS 2.9024   /* one screen transfer, measured on a Move */
#define NEVER 1e9

/* One start-up: when each thing happens. */
static struct {
    double shim;             /* Schwung is loaded inside Move */
    double files;            /* Schwung's screen and control files exist */
    double open;             /* Move opens the screen */
    double first;            /* Move's first transfer */
    double logo;             /* Schwung draws its logo */
    double stall;            /* from here on, a transfer never ends; 0 = no */
    int busy;                /* the screen cannot be opened */
    int fail;                /* transfers fail */
    int running;             /* Schwung was already running */
} S;

static double g_now, g_kill, g_closed;
static int g_killed, g_open, g_opens, g_slice, g_gap, g_torn, g_logo_drawn, g_logo_touched;
static uint8_t g_dev[4096], g_panel[1024], g_display[1024], g_control[256], g_logo[1024];
static int g_shown[64], g_n;
static double g_when[64];
static jmp_buf g_end;

static int frame_of(const uint8_t *b) {
    for (int i = 0; i <= LAST; i++) if (!memcmp(b, FRAMES[i], 1024)) return i;
    return -1;
}

static void pass(double ms) {
    g_now += ms;
    if (g_now >= S.files) {
        const uint32_t count = g_now < S.first ? 0 : (uint32_t)((g_now - S.first) / TRANSFER_MS);
        g_control[0] = 1;
        memcpy(g_control + 16, &count, 4);
    }
    if (g_now >= S.logo) {
        if (g_logo_drawn && memcmp(g_display, g_logo, 1024)) g_logo_touched = 1;
        memcpy(g_display, g_logo, 1024);
        g_logo_drawn = 1;
    }
    if (g_kill && g_now >= g_kill) { /* the timer ends the program, which closes the screen */
        g_now = g_kill;
        g_killed = 1;
        if (g_open) { g_open = 0; g_closed = g_now; }
        longjmp(g_end, 1);
    }
}

static int64_t now_ms(void) { return (int64_t)g_now; }
static void nap_ms(int ms) { pass(ms + 0.1); }
static void kill_after(int ms) { g_kill = g_now + ms; }
static int64_t file_size(const char *name) {
    if (S.running) return 4096;
    if (!strcmp(name, "schwung_jack")) return g_now >= S.shim ? 4096 : -1;
    return g_now >= S.files ? 1024 : -1;
}
static uint8_t *screen_open(void) {
    if (S.busy) return 0;
    g_open = 1;
    g_opens++;
    return g_dev;
}
static int screen_transfer(void) {
    uint32_t slice;
    if (S.fail) return -1;
    if (S.stall && g_now >= S.stall) pass(NEVER);
    memcpy(&slice, g_dev + 80, 4); /* the answer prepared last time goes out now */
    if (slice >= 1 && slice <= 6) memcpy(g_panel + (slice - 1) * 172, g_dev + 84, slice == 6 ? 164 : 172);
    if (slice == 6) {
        const int f = frame_of(g_panel);
        if (f < 0) g_torn = 1;
        if (g_n < 64 && (!g_n || g_shown[g_n - 1] != f)) { g_when[g_n] = g_now - START; g_shown[g_n++] = f; }
    }
    pass(TRANSFER_MS);
    if (g_slice == 6) {
        if (++g_gap >= 2) g_gap = g_slice = 0;
        slice = 0;
    } else slice = (uint32_t)++g_slice;
    memcpy(g_dev + 2048 + 248, &slice, 4);
    return 0;
}
static void screen_close(void) { g_open = 0; g_closed = g_now; }
static uint8_t *shm_map(const char *name, size_t size, int write) {
    (void)size; (void)write;
    return g_now < S.files ? 0 : !strcmp(name, "schwung-display") ? g_display : g_control;
}

static void typical(void) {
    memset(&S, 0, sizeof S);
    S.shim = 11200; S.files = 12500; S.open = 12560; S.first = 12870; S.logo = 13970;
}
static void go(void) {
    g_now = START;
    g_kill = g_closed = 0;
    g_killed = g_open = g_opens = g_slice = g_gap = g_torn = g_logo_drawn = g_logo_touched = g_n = 0;
    memset(g_dev, 0, sizeof g_dev);
    memset(g_panel, 0, sizeof g_panel);
    memset(g_display, 0, sizeof g_display);
    memset(g_control, 0, sizeof g_control);
    memset(g_logo, 0x5a, sizeof g_logo);
    memset(&g_log, 0, sizeof g_log);
    memset(&g_squeeze, 0, sizeof g_squeeze);
    if (!setjmp(g_end)) run();
}

static int g_checks, g_failed;
static void ok(const char *what, int good) {
    g_checks++;
    g_failed += !good;
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
}
static double between(double a, double b) { return a + (b - a) * (rand() / (double)RAND_MAX); }

int main(void) {
    typical(); go();
    int all = g_n == POSE + 1;
    for (int i = 0; i < g_n; i++) all &= g_shown[i] == i;
    printf("     typical start: screen free %.0f ms before Move opens it; pictures:", S.open - g_closed);
    for (int i = 0; i < g_n; i++) printf(" %d@%.0f", g_shown[i], g_when[i]);
    puts("");
    ok("typical: every picture up to the pose is shown, in order", all && !g_torn);
    ok("typical: the screen is free at least 0.5 s before Move opens it", !g_open && g_closed <= S.open - 500);
    ok("typical: the last picture is reached before the logo", g_log.frame == LAST);
    ok("typical: the logo is left alone", g_logo_drawn && !g_logo_touched);

    int sum = 0;
    for (int i = 0; i < POSE; i++) sum += STAY[i];
    ok("POSE_AT is the sum of STAY", sum == POSE_AT);
    typical(); S.shim = 10683; S.open = 12668; S.files = 12600; S.first = 13015; go(); /* a real start */
    printf("     early start: screen free %.0f ms before Move opens it; pictures:", S.open - g_closed);
    for (int i = 0; i < g_n; i++) printf(" %d@%.0f", g_shown[i], g_when[i]);
    puts("");
    ok("early: every picture up to the pose is shown", g_n == POSE + 1 && !g_torn);

    int skipped = 0, late = 0, no_pose = 0, torn = 0, back = 0, killed = 0, touched = 0;
    double least = NEVER;
    srand(7);
    for (int i = 0; i < 20000; i++) {
        memset(&S, 0, sizeof S);
        S.shim = START + between(100, 2500);
        S.open = S.shim + between(900, 2500); /* 1360 and 1990 were measured on a Move */
        S.files = S.open + between(5, 600);
        S.first = S.open + between(5, 900);
        S.logo = S.files + between(100, 2500);
        go();
        if (S.open - g_closed < least) least = S.open - g_closed;
        late += g_open || S.open - g_closed < 100;
        no_pose += frame_of(g_panel) != POSE;
        torn += g_torn;
        skipped += g_n != POSE + 1;
        for (int k = 1; k < g_n; k++) back += g_shown[k] < g_shown[k - 1];
        killed += g_killed && S.logo < START + END_MS;
        touched += g_logo_touched;
    }
    printf("     20,000 random starts: the smallest margin is %.0f ms\n", least);
    ok("random: the screen is free at least 0.1 s before Move opens it", !late);
    ok("random: the pose is the last picture sent", !no_pose);
    ok("random: every picture up to the pose is shown", !skipped);
    ok("random: no torn picture, and pictures never go back", !torn && !back);
    ok("random: the program ends by itself", !killed);
    ok("random: the logo is left alone", !touched);

    typical(); S.stall = START + 440; go();
    ok("a transfer that never ends: the timer frees the screen in time", g_killed && !g_open && g_closed <= START + KILL_MS && g_closed < S.open);
    typical(); S.busy = 1; go();
    ok("the screen is taken: only the second part plays", !g_opens && g_log.frame == LAST);
    typical(); S.fail = 1; go();
    ok("a transfer fails: the screen is freed at once", g_opens == 1 && !g_open && g_closed < START + 10);
    typical(); S.running = 1; go();
    ok("Schwung is already running: nothing happens", !g_opens && g_now == START);
    typical(); S.shim = S.files = S.open = S.first = S.logo = NEVER; go();
    ok("Schwung never comes: the screen is freed and the program ends", !g_open && g_closed < START + LIMIT_MS + 10 && g_now <= START + KILL_MS + END_MS);
    typical(); S.logo = NEVER; go();
    ok("no logo: the program ends", g_log.frame == LAST && g_now <= START + KILL_MS + END_MS);

    if (g_failed) printf("FAILED %d of %d\n", g_failed, g_checks);
    else printf("ALL PASSED %d\n", g_checks);
    return g_failed != 0;
}
