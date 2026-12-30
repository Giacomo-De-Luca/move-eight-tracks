/*
 * 8 Tracks -- raises MoveOriginal's audio-engine track maximum from 4 to 8.
 *
 * Move 2.1.6 hands its engine controller an optional<int> "max tracks" = 4; the
 * engine builds no sound layer for a track whose index is not below it. This
 * finds the one live controller and stores 8. Nothing on disk is changed, and a
 * restart of Move brings the 4 back.
 *
 * It writes only if ALL of these hold: exact firmware build id, a Schwung version
 * it was tested with, the expected instructions in memory, exactly one controller
 * found, and its value is 4.
 * Every access goes through process_vm_readv/writev on our own pid, so a bad
 * address is an error return instead of a crash.
 *
 * It also makes tracks 1-4 and 5-8 swap places on Move's screen. The UI's two
 * "track number i" lookups each copy i with `mov x20, x1`; showing 5-8 replaces
 * that with a branch to a stub that uses i^4 when the Set has exactly 8 tracks
 * and i otherwise, so a 4-track Set is unaffected.
 *
 * Minus shows 5-8 and plus shows 1-4, both here and in Move's Session view. For
 * that, this library stays loaded and its worker keeps running after the module
 * is closed. A new build therefore needs a restart of Move to take effect.
 *
 * Two more branches to stubs: one where Move works out its button lights, which
 * notes the open view and the Set's track count for the worker (Schwung's own
 * record of the view is blank after a Set opens), and one in the "Can only use
 * tracks 1-4" warning, which has its own text for Sets of exactly 8 tracks. In
 * Session view Move leaves the minus and plus lights off, so the worker sends
 * them, and turns off what it lit when that view closes.
 *
 * That warning closes after 2 seconds instead of Move's usual 4.
 *
 * After minus or plus in Session view, where only the lights change, it says which
 * tracks show through Schwung's screen reader, which is off unless turned on.
 *
 * New Sets get 8 tracks. Move makes one by running a loop once per track, which
 * takes a colour and a random sound from the track's own entry in two tables of
 * four. The loop now runs 8 times; tracks 5-8 get colours of their own, and a
 * lead, a bass and two melodic sounds.
 *
 * create_instance runs on Schwung's loader thread, off the audio callback. Only
 * the worker changes the view, never set_param.
 */
#include "plugin_api_v1.h"

/* Resolved from the libc already loaded in the process. */
typedef struct { void *base; size_t len; } iov_t;
extern long process_vm_readv(int, const iov_t *, unsigned long, const iov_t *, unsigned long, unsigned long);
extern long process_vm_writev(int, const iov_t *, unsigned long, const iov_t *, unsigned long, unsigned long);
extern int getpid(void);
extern void *fopen(const char *, const char *);
extern char *fgets(char *, int, void *);
extern int fclose(void *);
extern void *malloc(size_t);
extern void free(void *);
extern char *strstr(const char *, const char *);
extern int memcmp(const void *, const void *, size_t);
extern int strcmp(const char *, const char *);
extern int snprintf(char *, size_t, const char *, ...);
extern int mprotect(void *, size_t, int);
extern int getpagesize(void);
extern int usleep(unsigned);
extern void *mmap(void *, size_t, int, int, int, long);
extern int munmap(void *, size_t);
extern int open(const char *, int, ...);
extern int close(int);
extern void *dlopen(const char *, int);
extern int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
extern int pthread_join(unsigned long, void **);
extern int sched_setscheduler(int, int, const int *);
extern int sched_setaffinity(int, size_t, const void *);

#define NEW_MAX        8
/* The bytes used in Schwung's shared files have no version of their own, so any
 * other Schwung is refused. Keep in step with SCHWUNG_OK in entry.sh. */
#define SCHWUNG_OK     "1.12.0"
#define SCHWUNG_FILE   "/data/UserData/schwung/host/version.txt"
#define VA_BUILD_ID    0x34c      /* 20 id bytes, after the 16-byte note header */
#define VA_SET_MAX     0x74fb2c   /* mov w9, #4 */
#define VA_CHECK_MAX   0x106e1a0  /* the engine's "past the maximum?" test */
#define VA_CTRL_VTABLE 0x1d466f8  /* callback vtable stored at controller+0x30 */
#define CTRL_MAX       0xa8       /* optional<int>: value, then "set" flag at +4 */
#define CHUNK          (1u << 20)
#define OP_NORMAL      0xaa0103f4u /* mov x20, x1 */
#define OP_SWAPPED_V2  0xd27e0034u /* eor x20, x1, #4: left by version 0.0.2 */
#define VA_COUNT       0xde10f0    /* number of tracks; takes the same x0 as the lookups */
/* Schwung 1.12.0 shared state (shadow_control_t): 1 session, 2 note, 3 set overview */
#define CTL_SIZE       256
#define CTL_DISPLAY    0           /* a Schwung screen is showing */
#define CTL_OVERTAKE   22
#define CTL_UI_MODE    46
#define VA_LIGHTS      0x79962c    /* ldr w24, [x8, #0x1de0]: view 0 note, 1 session, 2 sets */
#define OP_LIGHTS      0xb95de118u
#define VA_WARNING     0x969534    /* mov w1, #37: length of the warning; x26 = tracks - 1 */
#define OP_WARNING     0x528004a1u
/* /dev/shm/schwung-surface-live: value last sent to each CC light */
#define SURF_SIZE      2232
#define SURF_CC_LED    280
/* /dev/shm/schwung-midi-out: uint16 write_idx, uint16 read_idx, 4096 bytes */
#define RING_SIZE      4100
#define VOICE_SIZE     72          /* the start of a bigger file; our texts are short */
#define VOICE_PAUSE    140         /* rounds of the worker, about 0.1 s */
#define LIT            25          /* Move's own dim white is 24; one off tells ours apart */
#define VA_MESSAGE     0x969560    /* bl VA_SHOW_4S, for that warning; x26 = tracks - 1 */
#define OP_MESSAGE     0x97fdfe5bu
#define VA_SHOW_4S     0x8e8ecc    /* (model **, message *): shows it for 4000 ms through VA_SHOW */
#define VA_SHOW        0x8e86a0    /* (screen, message *, now, optional ms *) */
/* The loop that makes a new Set's tracks; x28 = track, from 0 */
#define VA_NEW_COLOUR  0x957fec    /* ldr w8, [x8, x28, lsl #2] */
#define OP_NEW_COLOUR  0xb87c7908u
#define VA_NEW_SOUNDS  0x958000    /* add x25, x8, x28, lsl #5: this track's sound_list */
#define OP_NEW_SOUNDS  0x8b1c1519u
#define VA_NEW_COUNT   0x958274    /* cmp x28, #4 */
#define OP_NEW_COUNT   0xf100139fu
#define OP_NEW_COUNT_8 0xf100239fu
#define SOUND_SIZE     0xd0        /* one sound in a list; its path is a {pointer, length} at +0x18 */
static const uint32_t VA_LOOKUP[2] = { 0xde12b8, 0xde13e8 };

static const uint8_t BUILD_ID[20] = {
    0x11,0x15,0xf1,0x56,0x80,0xb9,0xa8,0xd0,0xf1,0x34,
    0xe1,0x20,0x8d,0xc9,0xe5,0xf3,0x04,0x71,0xed,0x66 };
/* ldrb w9,[x20,#4]; ldr x8,[x20,#0x10]; cbz w9; ldr x9,[x20,#8]; ldr w10,[x20]; ldr w9,[x9]; cmp w10,w9 */
static const uint32_t CHECK_CODE[7] = {
    0x39401289, 0xf9400a88, 0x340000c9, 0xf9400689, 0xb940028a, 0xb9400129, 0x6b09015f };

static char g_status[128] = "Not run";
static const host_api_v1_t *g_host;
static uint64_t g_base;            /* set only once the firmware checks pass */
static volatile int g_want, g_stop;  /* g_want: 0 nothing, 1 show 1-4, 2 show 5-8 */
static unsigned long g_thread;
static int g_has_thread, g_keep, g_raised; /* g_raised: the maximum is 8 */
static uint32_t g_branch[2];       /* the branch to each stub, once built */
static const volatile uint8_t *g_ctl;
static const volatile uint8_t *g_surf;
static uint8_t *g_ring;
static uint8_t *g_voice;           /* what Schwung's screen reader says next: count, time, text */
static const volatile uint32_t *g_seen; /* [0] view | tracks << 8, [1] times noted; by the lights stub */
static int g_showing;              /* 1 = 1-4, 2 = 5-8; worker's copy of view_state() */
static char g_view[2][64] = { "", "" };
static const char *volatile g_view_now = g_view[0];

static int rd(uint64_t a, void *out, size_t n) {
    iov_t l = { out, n }, r = { (void *)a, n };
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (long)n;
}
static int wr32(uint64_t a, int32_t v) {
    iov_t l = { &v, 4 }, r = { (void *)a, 4 };
    return process_vm_writev(getpid(), &l, 1, &r, 1, 0) == 4;
}
static uint64_t hex(const char **p) {
    uint64_t v = 0;
    for (;; (*p)++) {
        char c = **p;
        if (c >= '0' && c <= '9') v = v * 16 + (uint64_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (uint64_t)(c - 'a' + 10);
        else return v;
    }
}

/* A controller holds the vtable at +0x30, itself at +0x38, and &(+0x30) at +0x50. */
static int is_controller(uint64_t o, uint64_t vt) {
    uint64_t v[5];
    return rd(o + 0x30, v, sizeof v) && v[0] == vt && v[1] == o && v[4] == o + 0x30;
}

static int schwung_ok(void) {
    char v[32] = "";
    void *f = fopen(SCHWUNG_FILE, "r");
    if (!f) return 0;
    if (!fgets(v, sizeof v, f)) v[0] = 0;
    fclose(f);
    for (int i = 0; v[i]; i++) if (v[i] == '\n' || v[i] == '\r' || v[i] == ' ') { v[i] = 0; break; }
    return !strcmp(v, SCHWUNG_OK);
}

static void run(void) {
    char line[512];
    uint64_t base = 0, found = 0;
    int count = 0;
    void *f = fopen("/proc/self/maps", "r");
    if (!f) { snprintf(g_status, sizeof g_status, "Cannot read maps|Nothing changed"); return; }
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "/MoveOriginal")) { const char *p = line; base = hex(&p); break; }
    }
    fclose(f);

    uint8_t id[20]; uint32_t code[7], set = 0;
    if (!base || !rd(base + VA_BUILD_ID, id, sizeof id) || memcmp(id, BUILD_ID, sizeof id) ||
        !rd(base + VA_SET_MAX, &set, 4) || set != 0x52800089 ||
        !rd(base + VA_CHECK_MAX, code, sizeof code) || memcmp(code, CHECK_CODE, sizeof code)) {
        snprintf(g_status, sizeof g_status, "Not Move 2.1.6|Nothing changed"); return;
    }

    if (!schwung_ok()) { snprintf(g_status, sizeof g_status, "Needs Schwung " SCHWUNG_OK "|Nothing changed"); return; }

    g_base = base;

    const uint64_t vt = base + VA_CTRL_VTABLE;
    uint64_t *buf = malloc(CHUNK);
    if (!buf) { snprintf(g_status, sizeof g_status, "No memory|Nothing changed"); return; }
    f = fopen("/proc/self/maps", "r");
    while (f && fgets(line, sizeof line, f)) {
        const char *p = line;
        uint64_t lo = hex(&p); if (*p++ != '-') continue;
        uint64_t hi = hex(&p); if (*p++ != ' ') continue;
        if (p[0] != 'r' || p[1] != 'w' || p[3] != 'p') continue;
        if (strstr(line, "/") || (strstr(line, "[") && !strstr(line, "[heap]"))) continue;
        for (uint64_t a = lo; a < hi; a += CHUNK) {
            size_t n = hi - a < CHUNK ? (size_t)(hi - a) : CHUNK;
            if (!rd(a, buf, n)) continue;
            for (size_t i = 0; i < n / 8; i++) {
                if (buf[i] != vt) continue;
                uint64_t o = a + i * 8 - 0x30;
                if (is_controller(o, vt)) { found = o; count++; }
            }
        }
    }
    if (f) fclose(f);
    free(buf);

    int32_t v[2] = { 0, 0 };
    if (count != 1 || !rd(found + CTRL_MAX, v, sizeof v) || (v[1] & 0xff) != 1) {
        snprintf(g_status, sizeof g_status, "Engine not found (%d)|Nothing changed", count); return;
    }
    if (v[0] == NEW_MAX) { g_raised = 1; snprintf(g_status, sizeof g_status, "Maximum is already 8"); return; }
    if (v[0] != 4) { snprintf(g_status, sizeof g_status, "Maximum is %d, not 4|Nothing changed", v[0]); return; }
    if (!is_controller(found, vt) || !wr32(found + CTRL_MAX, NEW_MAX) ||
        !rd(found + CTRL_MAX, v, sizeof v) || v[0] != NEW_MAX) {
        snprintf(g_status, sizeof g_status, "Write failed (%d)", v[0]); return;
    }
    g_raised = 1;
    snprintf(g_status, sizeof g_status, "Maximum: 4 -> 8");
}

/* Replaces `mov x20, x1`. x0, x1, x8 and x9 are live there; x16 and x17 are free. */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden stub_begin\n.hidden stub_end\n.globl stub_begin\n.globl stub_end\n"
    "stub_begin:\n"
    " stp x0, x1, [sp, #-48]!\n stp x8, x9, [sp, #16]\n str x30, [sp, #32]\n"
    " ldr x16, 1f\n blr x16\n cmp x0, #8\n"
    " ldr x30, [sp, #32]\n ldp x8, x9, [sp, #16]\n ldp x0, x1, [sp], #48\n"
    " eor x17, x1, #4\n csel x20, x17, x1, eq\n"
    " ldr x16, 2f\n br x16\n"
    ".balign 8\n1: .quad 0\n2: .quad 0\n"
    "stub_end:\n.popsection\n");
extern const uint32_t stub_begin[], stub_end[];

/* Replaces `ldr w24, [x8, #0x1de0]`; x8 is Move's model. Only x8, x9 and the
 * callee-saved registers are live there: a call has just returned. The track
 * count is taken in Session view only, when a Set is certainly open. */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden lights_begin\n.hidden lights_end\n.globl lights_begin\n.globl lights_end\n"
    "lights_begin:\n"
    " ldr w24, [x8, #0x1de0]\n"
    " stp x8, x9, [sp, #-32]!\n str x30, [sp, #16]\n"
    " mov w0, #0\n cmp w24, #1\n b.ne 3f\n"
    " ldr x10, [x8, #0x1f20]\n cbz x10, 3f\n"
    " mov w11, #0x13f0\n add x10, x10, x11\n str x10, [sp, #24]\n add x0, sp, #24\n"
    " ldr x16, 1f\n blr x16\n"
    "3: orr w0, w24, w0, lsl #8\n ldr x16, 4f\n str w0, [x16]\n"
    " ldr w1, [x16, #4]\n add w1, w1, #1\n str w1, [x16, #4]\n"
    " ldr x30, [sp, #16]\n ldp x8, x9, [sp], #32\n"
    " ldr x16, 2f\n br x16\n"
    ".balign 8\n4: .quad 0\n1: .quad 0\n2: .quad 0\n"
    "lights_end:\n.popsection\n");
extern const uint32_t lights_begin[], lights_end[];

/* Replaces `mov w1, #37`; x0 is the text. x3, x8 and the rest are left alone. */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden warn_begin\n.hidden warn_end\n.globl warn_begin\n.globl warn_end\n"
    "warn_begin:\n"
    " mov w1, #37\n cmp x26, #7\n b.ne 3f\n ldr x0, 1f\n ldr w1, 4f\n"
    "3: ldr x16, 2f\n br x16\n"
    ".balign 8\n4: .quad 0\n1: .quad 0\n2: .quad 0\n"
    "warn_end:\n.popsection\n");
extern const uint32_t warn_begin[], warn_end[];
/* Goes through Move's formatter: no braces. */
static const char WARNING[] = "8 tracks: press\n- or + to switch\n1-4 and 5-8";

/* Replaces `bl VA_SHOW_4S` and returns to its caller. For 8 tracks it does what
 * that function does, with 2000 ms; the caller frees the message either way. */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden msg_begin\n.hidden msg_end\n.globl msg_begin\n.globl msg_end\n"
    "msg_begin:\n"
    " cmp x26, #7\n b.eq 3f\n ldr x16, 1f\n br x16\n"
    "3: sub sp, sp, #32\n str x30, [sp, #16]\n"
    " mov x9, #2000\n mov x10, #1\n stp x9, x10, [sp]\n"
    " ldr x9, [x0]\n ldr x2, [x9, #0x730]\n mov w10, #0x1d50\n add x0, x9, x10\n mov x3, sp\n"
    " ldr x16, 2f\n blr x16\n"
    " ldr x30, [sp, #16]\n add sp, sp, #32\n ret\n"
    ".balign 8\n1: .quad 0\n2: .quad 0\n"
    "msg_end:\n.popsection\n");
extern const uint32_t msg_begin[], msg_end[];

/* Replaces `ldr w8, [x8, x28, lsl #2]`. A call has just returned, so only x8 and
 * the callee-saved registers are live. Tracks 5-8 ask extra_colour(). */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden colour_begin\n.hidden colour_end\n.globl colour_begin\n.globl colour_end\n"
    "colour_begin:\n"
    " cmp x28, #4\n b.hs 3f\n ldr w8, [x8, x28, lsl #2]\n b 4f\n"
    "3: mov x0, x8\n mov x1, x28\n ldr x16, 1f\n blr x16\n mov w8, w0\n"
    "4: ldr x16, 2f\n br x16\n"
    ".balign 8\n1: .quad 0\n2: .quad 0\n"
    "colour_end:\n.popsection\n");
extern const uint32_t colour_begin[], colour_end[];

/* Replaces `add x25, x8, x28, lsl #5`. A call has just returned, so only x8 and
 * the callee-saved registers are live. Tracks 5-8 ask extra_sounds(). */
__asm__(
    ".pushsection .text\n.balign 8\n"
    ".hidden sounds_begin\n.hidden sounds_end\n.globl sounds_begin\n.globl sounds_end\n"
    "sounds_begin:\n"
    " add x25, x8, x28, lsl #5\n cmp x28, #4\n b.lo 3f\n"
    " mov x0, x8\n mov x1, x28\n ldr x16, 1f\n blr x16\n mov x25, x0\n"
    "3: ldr x16, 2f\n br x16\n"
    ".balign 8\n1: .quad 0\n2: .quad 0\n"
    "sounds_end:\n.popsection\n");
extern const uint32_t sounds_begin[], sounds_end[];

/* Move's four colour groups. It gives tracks 1-4 one random colour each, every one
 * from another group, and then the main track one that those four do not have. */
static const uint8_t COLOURS[4][8] = { /* 0 = end */
    { 11, 10, 12, 9, 8, 6, 7 }, { 2, 5, 4, 3, 1 }, { 15, 16, 17, 18, 20, 21, 19 }, { 13, 14, 23, 25, 22, 24 } };

static int colour_group(uint32_t colour) {
    for (int g = 0; g < 4; g++)
        for (int i = 0; COLOURS[g][i]; i++) if (COLOURS[g][i] == colour) return g;
    return 0;
}

/* own: the colours of tracks 1-4 and the main track. Track 5 gets one from track
 * 3's group, 6 from 4's, 7 from 1's and 8 from 2's: all different, and never a
 * shade of the track in the same place on the other page. Runs on Move's thread. */
static uint32_t extra_colour(const uint32_t *own, uint64_t track) {
    static uint32_t extra[4];
    if (track == 4) {
        uint64_t rnd;
        __asm__ volatile("mrs %0, cntvct_el0" : "=r"(rnd));
        for (int k = 0; k < 4; k++) {
            const uint8_t *group = COLOURS[colour_group(own[k ^ 2])];
            uint32_t n = 0, i;
            while (group[n]) n++;
            rnd = (rnd ^ rnd >> 29) * 0xbf58476d1ce4e5b9ull + 0x9e3779b97f4a7c15ull;
            i = (uint32_t)(rnd >> 32) % n;
            /* at most two are taken: by that track and the main track */
            while (group[i] == own[k ^ 2] || group[i] == own[4]) i = (i + 1) % n;
            extra[k] = group[i];
        }
    }
    return extra[track & 3];
}

/* Move's vector of sounds, and a value it gives to the track. */
typedef struct { uint64_t first, end, room; uint32_t value, pad; } sound_list;

/* Move's lists: drums, bass, melodic, melodic. The last is filled folder by
 * folder, so the leads in it are one run. Runs on Move's own thread. */
static const sound_list *extra_sounds(const sound_list *lists, uint64_t track) {
    static sound_list lead;
    if (track != 4) return lists + (track & 3);
    const sound_list *all = lists + 3;
    uint64_t first = 0, end = 0;
    for (uint64_t s = all->first; s < all->end; s += SOUND_SIZE) {
        uint64_t path[2]; char text[256];
        if (!rd(s + 0x18, path, sizeof path) || !path[1] || path[1] >= sizeof text || !rd(path[0], text, path[1])) continue;
        text[path[1]] = 0;
        if (!strstr(text, "/Synth Lead/") && !strstr(text, "/Synth%20Lead/")) { if (first) break; continue; }
        if (!first) first = s;
        end = s + SOUND_SIZE;
    }
    if (g_host && g_host->log) {
        char m[80]; snprintf(m, sizeof m, "eight-tracks: New Set, %d leads for track 5", (int)((end - first) / SOUND_SIZE));
        g_host->log(m);
    }
    if (!first) return all;
    lead = *all;
    lead.first = first;
    lead.end = lead.room = end;
    return &lead;
}

static void flush(uint64_t a, size_t n) {
    for (uint64_t p = a & ~15ull; p < a + n; p += 16)
        __asm__ volatile("dc cvau, %0\n dsb ish\n ic ivau, %0\n dsb ish" :: "r"(p) : "memory");
    __asm__ volatile("isb");
}

static uint32_t branch_to(uint64_t site, const void *stub) {
    return 0x14000000u | ((uint32_t)(((int64_t)(uint64_t)stub - (int64_t)site) >> 2) & 0x3ffffffu);
}

/* Copy a stub and fill in the quads at its end. */
static void place(uint8_t *to, const uint32_t *begin, const uint32_t *end, const uint64_t *q, size_t nq) {
    const size_t words = (size_t)(end - begin);
    for (size_t k = 0; k < words; k++) ((uint32_t *)to)[k] = begin[k];
    __builtin_memcpy(to + words * 4 - nq * 8, q, nq * 8);
}

/* Swap one instruction of Move's for another. Its page stays executable
 * throughout: other threads may be running it. */
static int patch(uint64_t va, uint32_t old, uint32_t new) {
    const uint64_t ps = (uint64_t)getpagesize(), a = g_base + va;
    void *page = (void *)(a & ~(ps - 1));
    uint32_t now;
    if (!rd(a, &now, 4) || now != old || mprotect(page, ps, 7)) return 0;
    __atomic_store_n((uint32_t *)a, new, __ATOMIC_RELEASE);
    flush(a, 4);
    mprotect(page, ps, 5);
    return 1;
}

/* All stubs go in one page within branch range (128 MB) of Move's code, with a
 * writable page after it for what the lights stub notes. Neither is ever freed. */
static uint32_t g_lights_branch, g_warning_branch, g_message_branch, g_colour_branch, g_sounds_branch;
static int build_stubs(void) {
    const uint64_t ps = (uint64_t)getpagesize();
    uint8_t *page = 0;
    for (uint64_t a = (g_base & ~(ps - 1)) - (1u << 20); a > g_base - (96u << 20); a -= 1u << 20) {
        void *p = mmap((void *)a, 2 * ps, 3, 0x100022 /* private, anonymous, no replace */, -1, 0);
        if (p == (void *)a) { page = p; break; }
        if (p != (void *)-1) munmap(p, 2 * ps);
    }
    if (!page) return 0;
    for (int i = 0; i < 2; i++) {
        const uint64_t site = g_base + VA_LOOKUP[i], q[2] = { g_base + VA_COUNT, site + 4 };
        place(page + i * 256, stub_begin, stub_end, q, 2);
        g_branch[i] = branch_to(site, page + i * 256);
    }
    const uint64_t lq[3] = { (uint64_t)(page + ps), g_base + VA_COUNT, g_base + VA_LIGHTS + 4 };
    place(page + 512, lights_begin, lights_end, lq, 3);
    g_lights_branch = branch_to(g_base + VA_LIGHTS, page + 512);
    const uint64_t wq[3] = { sizeof WARNING - 1, (uint64_t)(page + 1024), g_base + VA_WARNING + 4 };
    place(page + 768, warn_begin, warn_end, wq, 3);
    g_warning_branch = branch_to(g_base + VA_WARNING, page + 768);
    __builtin_memcpy(page + 1024, WARNING, sizeof WARNING);
    const uint64_t mq[2] = { g_base + VA_SHOW_4S, g_base + VA_SHOW };
    place(page + 1280, msg_begin, msg_end, mq, 2);
    g_message_branch = branch_to(g_base + VA_MESSAGE, page + 1280) | 0x80000000u; /* bl */
    const uint64_t cq[2] = { (uint64_t)extra_colour, g_base + VA_NEW_COLOUR + 4 };
    place(page + 1536, colour_begin, colour_end, cq, 2);
    g_colour_branch = branch_to(g_base + VA_NEW_COLOUR, page + 1536);
    const uint64_t sq[2] = { (uint64_t)extra_sounds, g_base + VA_NEW_SOUNDS + 4 };
    place(page + 1792, sounds_begin, sounds_end, sq, 2);
    g_sounds_branch = branch_to(g_base + VA_NEW_SOUNDS, page + 1792);
    flush((uint64_t)page, 2048);
    if (mprotect(page, ps, 5)) { munmap(page, 2 * ps); g_branch[0] = 0; return 0; }
    g_seen = (const volatile uint32_t *)(page + ps);
    return 1;
}

/* 1 = showing 1-4, 2 = showing 5-8, 3 = 5-8 by version 0.0.2, 0 = unknown code, leave alone */
static int view_state(void) {
    uint32_t a, b;
    if (!g_base || !rd(g_base + VA_LOOKUP[0], &a, 4) || !rd(g_base + VA_LOOKUP[1], &b, 4)) return 0;
    if (a == OP_NORMAL && b == OP_NORMAL) return 1;
    if (g_branch[0] && a == g_branch[0] && b == g_branch[1]) return 2;
    return a == OP_SWAPPED_V2 && b == OP_SWAPPED_V2 ? 3 : 0;
}

static void say(const char *t) {
    char *b = g_view_now == g_view[0] ? g_view[1] : g_view[0];
    snprintf(b, sizeof g_view[0], "%s", t);
    g_view_now = b;
    if (g_host && g_host->log) {
        char m[96]; snprintf(m, sizeof m, "eight-tracks: %s", t); g_host->log(m);
    }
}

static void set_view(int want) {
    int now = view_state();
    if (!now) { say("Unknown code, no change"); return; }
    if (now != want) {
        const uint64_t ps = (uint64_t)getpagesize();
        const uint64_t lo = (g_base + VA_LOOKUP[0]) & ~(ps - 1);
        const uint64_t hi = (g_base + VA_LOOKUP[1] + 4 + ps - 1) & ~(ps - 1);
        /* Stays executable throughout: other threads may be running this page. */
        if (mprotect((void *)lo, hi - lo, 7)) { say("Move refused the change"); return; }
        for (int i = 0; i < 2; i++) {
            const uint64_t a = g_base + VA_LOOKUP[i];
            __atomic_store_n((uint32_t *)a, want == 2 ? g_branch[i] : OP_NORMAL, __ATOMIC_RELEASE);
            flush(a, 4);
        }
        mprotect((void *)lo, hi - lo, 5);
        now = view_state();
    }
    g_showing = now;
    say(now == 2 ? "Showing tracks 5-8" : now == 1 ? "Showing tracks 1-4" : "Change failed, restart");
}

/* Minus and plus as Move itself receives them, in Session view only. While a
 * Schwung screen is open Move does not get them, so they are not seen here.
 * A frame lasts 2.9 ms; if a press is missed, its release still counts. */
static int in_session(void) {
    if (!g_seen || !g_seen[1]) return g_ctl && g_ctl[CTL_UI_MODE] == 1; /* not noted yet */
    return g_seen[0] == (1 | NEW_MAX << 8);
}
static int session_button(void) {
    static int seen[2];
    static uint32_t last_release[2];
    if (!g_host || !g_host->mapped_memory) return 0;
    const volatile uint8_t *e = g_host->mapped_memory + 2048;
    for (int i = 0; i < 31; i++, e += 8) {
        if (e[0] != 0x0B || e[1] != 0xB0 || (e[2] != 54 && e[2] != 55)) continue;
        const int k = e[2] - 54;
        const uint32_t ts = e[4] | (uint32_t)e[5] << 8 | (uint32_t)e[6] << 16 | (uint32_t)e[7] << 24;
        int act = 0;
        if (e[3]) { act = !seen[k]; seen[k] = 1; }
        else if (ts != last_release[k]) { act = !seen[k]; seen[k] = 0; last_release[k] = ts; }
        if (act && in_session()) return k ? 1 : 2;
    }
    return 0;
}

/* One light, through the ring shadow_ui uses. That process may add to it at the
 * same moment, hence the compare-and-swap; what still goes missing is sent again. */
static void send_light(uint8_t cc, uint8_t value) {
    uint16_t *write = (uint16_t *)g_ring, w = __atomic_load_n(write, __ATOMIC_ACQUIRE);
    const uint16_t used = (uint16_t)(w - __atomic_load_n(write + 1, __ATOMIC_ACQUIRE));
    if (used > 4096 - 8) return;
    const uint8_t p[4] = { 0x0B, 0xB0, cc, value };
    __builtin_memcpy(g_ring + 4 + (w & 4095), p, 4);
    __atomic_compare_exchange_n(write, &w, (uint16_t)(w + 4), 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

/* Minus lit while 1-4 show, plus while 5-8 show. Sends only on a difference with
 * what the lights last got. The pause gives Move and the ring time to act first,
 * so a light Move sets itself on leaving Session view is left alone. */
static void lights(void) {
    static int pause, was_on;
    if (!g_ctl || !g_surf || !g_ring || !g_seen || !g_seen[1]) return;
    if (g_ctl[CTL_DISPLAY] || g_ctl[CTL_OVERTAKE]) return; /* a Schwung screen has the lights */
    const int on = in_session();
    if (on != was_on) { was_on = on; pause = 70; }
    if (pause) { pause--; return; }
    for (int k = 0; k < 2; k++) {
        const uint8_t now = g_surf[SURF_CC_LED + 54 + k];
        const uint8_t want = on && g_showing == k + 1 ? LIT : 0;
        if (now == want || (!on && now != LIT)) continue;
        send_light((uint8_t)(54 + k), want);
        pause = 40;
    }
}

/* The page in ui.js speaks for itself, so this is only for presses in Session view.
 * Schwung hears its own words come back and repeats them if the text has changed by
 * then, so quick presses are spoken once, when they stop. */
static void speak(int pressed) {
    static int wait;
    if (pressed) { wait = VOICE_PAUSE; return; }
    if (!wait || --wait || !g_voice) return;
    snprintf((char *)g_voice + 8, VOICE_SIZE - 8, "%s", g_showing == 2 ? "Showing tracks 5 to 8" :
             g_showing == 1 ? "Showing tracks 1 to 4" : g_view_now);
    __atomic_fetch_add((uint32_t *)g_voice, 1, __ATOMIC_RELEASE);
}

static void *map(const char *path, int size, int write) {
    const int fd = open(path, write ? 2 : 0);
    void *p = fd < 0 ? (void *)-1 : mmap(0, (size_t)size, write ? 3 : 1, 1, fd, 0);
    if (fd >= 0) close(fd);
    return p == (void *)-1 ? 0 : p;
}

static void *worker(void *u) {
    (void)u;
    const int prio = 0; const unsigned long cores = 7; /* 0-2; core 3 is for audio */
    sched_setscheduler(0, 0, &prio);
    sched_setaffinity(0, sizeof cores, &cores);
    int noted = 0;
    while (!g_stop) {
        const int asked = __atomic_exchange_n(&g_want, 0, __ATOMIC_ACQ_REL);
        const int pressed = session_button();
        if (asked) set_view(asked);
        const int change = !asked && pressed && pressed != view_state();
        if (change) set_view(pressed);
        speak(change);
        lights();
        if (!noted && g_seen && g_seen[1]) { noted = 1; if (g_host->log) g_host->log("eight-tracks: Reading Move's view"); }
        usleep(700);
    }
    return 0;
}

static void start(const char *dir) {
    if (!g_base || !build_stubs()) { say("No view change here"); return; }
    const int now = view_state();
    if (!now) { say("Unknown code, no change"); return; }
    set_view(now == 1 ? 1 : 2);
    if (!g_ctl) g_ctl = map("/dev/shm/schwung-control", CTL_SIZE, 0);
    if (!g_surf) g_surf = map("/dev/shm/schwung-surface-live", SURF_SIZE, 0);
    if (g_surf && memcmp((const void *)g_surf, "SURFLV1\0\1\0\0", 12)) g_surf = 0;
    if (!g_ring) g_ring = map("/dev/shm/schwung-midi-out", RING_SIZE, 1);
    if (!g_voice) g_voice = map("/dev/shm/schwung-screenreader", VOICE_SIZE, 1);
    char path[300];
    snprintf(path, sizeof path, "%s/dsp.so", dir ? dir : "");
    g_keep = dlopen(path, 2 | 4 | 0x1000 /* now, only if loaded, never unload */) != 0;
    /* These run Move's code through our page for good, which does not need this library. */
    if (!patch(VA_WARNING, OP_WARNING, g_warning_branch)) say("Warning text not changed");
    if (!patch(VA_MESSAGE, OP_MESSAGE, g_message_branch)) say("Warning time not changed");
    if (!patch(VA_LIGHTS, OP_LIGHTS, g_lights_branch)) say("Cannot read Move's view");
    /* extra_colour() and extra_sounds() are in this library, so it has to stay. The count goes last:
     * until then the other two act as Move's own code did. */
    if (!g_keep || !g_raised || !patch(VA_NEW_COLOUR, OP_NEW_COLOUR, g_colour_branch) ||
        !patch(VA_NEW_SOUNDS, OP_NEW_SOUNDS, g_sounds_branch) || !patch(VA_NEW_COUNT, OP_NEW_COUNT, OP_NEW_COUNT_8))
        say("New Sets keep 4 tracks");
    g_has_thread = pthread_create(&g_thread, 0, worker, 0) == 0;
}

static void *create(const char *dir, const char *json) {
    (void)json;
    run();
    /* Nothing else is changed unless the maximum is 8. It may already be running, from an earlier time. */
    if (g_raised && !g_has_thread) start(dir);
    if (g_host && g_host->log) {
        char m[160]; snprintf(m, sizeof m, "eight-tracks: %s", g_status); g_host->log(m);
    }
    return g_status;
}
static void destroy(void *i) {
    (void)i;
    if (g_has_thread && !g_keep) { g_stop = 1; pthread_join(g_thread, 0); g_has_thread = 0; g_stop = 0; }
}
static void on_midi(void *i, const uint8_t *m, int n, int s) { (void)i; (void)m; (void)n; (void)s; }
static void set_param(void *i, const char *k, const char *v) {
    (void)i;
    if (!strcmp(k, "show")) g_want = !strcmp(v, "5-8") ? 2 : 1;
}
static int get_param(void *i, const char *k, char *b, int n) {
    (void)i;
    return strcmp(k, "status") ? -1 : snprintf(b, (size_t)n, "%s|%s", g_status, g_view_now);
}
static int get_error(void *i, char *b, int n) { (void)i; (void)b; (void)n; return 0; }
static void render(void *i, int16_t *out, int frames) {
    (void)i;
    for (int k = 0; k < frames * 2; k++) out[k] = 0;
}

static plugin_api_v2_t g_api = {
    .api_version = 2, .create_instance = create, .destroy_instance = destroy, .on_midi = on_midi,
    .set_param = set_param, .get_param = get_param, .get_error = get_error, .render_block = render,
};

__attribute__((visibility("default"))) plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *host) {
    g_host = host;
    return &g_api;
}
