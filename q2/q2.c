/* q2a-miami: the game on the Shanling Q2 under Q2 Pod, as a card game. This is the platform layer;
 * the game is game/, unchanged but for its UEFI parts (marked q2-miami).
 *
 * Q2 Pod (github.com/DiamondBond/q2-pod, docs/internals.md "Card games") forks this binary from
 * Library -> Games when /mnt/mmc/.miami/q2app holds game=1. While it runs, demo stops painting and
 * the game owns the screen and input:
 *
 *   screen  /dev/fb0: the portrait panel, 320 x 375, 32 bpp, red at bit 16, two pages (320 x 750
 *           virtual). The UI's view is landscape, 375 x 320, the panel turned anticlockwise, so a
 *           view pixel (X, Y) is the panel's row X, column 319 - Y. Frames go to the hidden page,
 *           then FBIOPAN_DISPLAY, as q2video, demo and q2-doom do.
 *   input   text datagrams on /tmp/q2-miami.input.sock: "k d CODE" / "k u CODE", "t d|m|u X Y" (in
 *           the view's 375 x 320 px) and "w N" (the wheel's raw travel, 200 a turn, rising
 *           anticlockwise). Return held 700 ms is Q2 Pod's: it TERMs the game.
 *   pad     a controller through Devices (github.com/DiamondBond/q2-devices): reports on
 *           /tmp/q2-devices.pad, "p BUTTONS LX LY RX RY LT RT", while it's bound. Devices then
 *           presses none of the Q2's controls but the Xbox button (Return), and keeps Q2 Pod from
 *           ending the game as idle.
 *   sound   audio=1 is only so Play/Pause, Previous and Next come here; the game has no sound yet
 *           (its UEFI build had none), so the device arguments are logged and left alone.
 *
 * The game renders smaller than the view (see pick_size) on two threads, one a core of the
 * X2000, and each frame is scaled up and turned onto the panel. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "q2.h"

#define Q2A_VERSION "0.12"
#define APP_DIR "/mnt/mmc/.miami"
#define INPUT_SOCK "/tmp/q2-miami.input.sock"
#define PAD_SOCK "/tmp/q2-devices.pad"
#define LOG_FILE "miami.log"
#define FB_W 320 /* the portrait panel */
#define FB_H 375
#define MAX_THREADS 4
#define PEAK_MB 50      /* the most the game holds while it loads (host build's count) */
#define KEEP_MB 30      /* what it keeps once loaded */
#define MIN_AVAIL_MB 40 /* less free than this and it doesn't try */

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOPAN_DISPLAY 0x4606

/* ---------------------------------------------------------------------------------------------
 * Time, memory, log */

unsigned long long q2_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000u + (unsigned long long)(t.tv_nsec / 1000);
}

void q2_sleep_us(unsigned us) { usleep(us); }

static unsigned long allocated, peak;
static unsigned long long par_us, par_calls; /* time in q2_parallel, for the stats */
static unsigned long long async_work_us, async_wait_us; /* q2_async: its thread working, waits for it */
static int async_ok;
static unsigned long long waited_total; /* q2_async_waited_us */
#ifdef JOBTIMES
static struct { void (*fn)(int, int); unsigned long long us; int calls; } jt[16];
#endif
static int nthreads = 1;

void *q2_alloc(unsigned long bytes) {
    void *p = calloc(1, bytes);
    if (!p) fprintf(stderr, "Out of memory: %lu bytes wanted, %lu already\n", bytes, allocated);
    else if ((allocated += bytes) > peak) peak = allocated;
    if (getenv("Q2A_ALLOCS") && bytes >= (256u << 10)) printf("alloc %lu KB, %lu MB in all\n", bytes >> 10, allocated >> 20);
    return p;
}

void q2_free(void *p, unsigned long bytes) {
    if (p) free(p), allocated -= bytes;
}

void *q2_trim(void *p, unsigned long bytes, unsigned long keep) {
    if (!p || keep >= bytes) return p;
    void *q = realloc(p, keep ? keep : 1);
    if (!q) return p;
    allocated -= bytes - (keep ? keep : 1);
    return q;
}

int q2_framecheck(const unsigned *frame, int w, int h) {
    const char *path = getenv("Q2A_FRAMECHECK");
    FILE *f = path ? fopen(path, "wb") : 0;
    if (!f) return 0;
    fwrite(frame, 4, (size_t)w * h, f);
    fclose(f);
    return 1;
}

void q2_log(const char *msg) { printf("%s\n", msg); }
void q2_lognum(const char *what, long n) { printf("%s: %ld\n", what, n); }
void q2_logmem(const char *phase) { if (getenv("Q2A_ALLOCS")) printf("%s: %lu MB, %lu at most\n", phase, allocated >> 20, peak >> 20); }

void q2_stats(int frames, int steps, unsigned long long draw_us, unsigned long long step_us) {
    static unsigned long long at;
    static int f0, s0;
    static unsigned long long d0, u0;
    unsigned long long now = q2_us();
    if (!at) at = now, f0 = frames, s0 = steps, d0 = draw_us, u0 = step_us;
    if (now - at < 10000000) return;
    int f = frames - f0;
    /* in 32 bits: a 10 s window's microseconds fit, and MIPS has no libgcc here for 64-bit doubles */
    int st = steps - s0;
    unsigned el = (unsigned)(now - at), dr = (unsigned)(draw_us - d0), su = (unsigned)(step_us - u0);
    printf("%.1f fps, %d steps a second, %.1f ms a frame drawing (%.1f of it on %d threads, %d jobs), %.2f ms a step\n",
           f * 1e6 / el, (int)(st * 1e6 / el), f ? dr / 1000.0 / f : 0.0, f ? (unsigned)par_us / 1000.0 / f : 0.0,
           nthreads, f ? (int)(par_calls / f) : 0, st ? su / 1000.0 / st : 0.0);
    if (async_ok)
        printf("  drawing thread: %.1f ms a frame of triangles, the main thread waited %.1f ms for it\n",
               f ? (unsigned)async_work_us / 1000.0 / f : 0.0, f ? (unsigned)async_wait_us / 1000.0 / f : 0.0);
#ifdef JOBTIMES
    for (int i = 0; i < 16 && jt[i].fn; i++) {
        printf("  job %p: %.2f ms a frame (%d calls)\n", (void *)jt[i].fn, f ? (unsigned)jt[i].us / 1000.0 / f : 0.0, f ? jt[i].calls / f : 0);
        jt[i].us = 0, jt[i].calls = 0;
    }
#endif
    par_us = par_calls = 0;
    async_work_us = async_wait_us = 0;
    at = now, f0 = frames, s0 = steps, d0 = draw_us, u0 = step_us;
}

static volatile sig_atomic_t quit_asked;
int q2_quit_asked(void) { return quit_asked; }
static void on_term(int sig) {
    (void)sig;
    quit_asked = 1;
}

/* ---------------------------------------------------------------------------------------------
 * Threads: run_job's split of a frame's work. Worker w waits on go[w], runs the job, posts done. */

static void (*volatile job)(int, int);
static sem_t go[MAX_THREADS], done;

static void *worker(void *arg) {
    int w = (int)(intptr_t)arg;
    for (;;) {
        sem_wait(&go[w]);
        job(w, nthreads);
        sem_post(&done);
    }
    return 0;
}

/* q2_async: calls run in order on a thread of their own, up to AQ waiting, while the caller goes
 * on. It never runs beside q2_parallel's workers: run_job drains it first. With one thread, a call
 * just runs. Counted by the caller's side: submitted and those seen finished (one sem_post each). */
#define AQ 32
static struct { void (*fn)(int); int arg; } aq[AQ];
static unsigned aq_head, aq_tail;        /* the next to run, the next free; under aq_lock */
static pthread_mutex_t aq_lock = PTHREAD_MUTEX_INITIALIZER;
static sem_t aq_items, aq_finished;
static unsigned aq_submitted, aq_seen;

static void *async_main(void *arg) {
    (void)arg;
    for (;;) {
        sem_wait(&aq_items);
        pthread_mutex_lock(&aq_lock);
        void (*fn)(int) = aq[aq_head % AQ].fn;
        int a = aq[aq_head % AQ].arg;
        aq_head++;
        pthread_mutex_unlock(&aq_lock);
        unsigned long long t0 = q2_us();
        fn(a);
        async_work_us += q2_us() - t0;
        sem_post(&aq_finished);
    }
    return 0;
}

void q2_parallel_run(void (*fn)(int, int));

static void threads_start(int want) {
    if (want > MAX_THREADS) want = MAX_THREADS;
    sem_init(&done, 0, 0);
    nthreads = 1;
    for (int w = 1; w < want; ++w) {
        pthread_t t;
        sem_init(&go[w], 0, 0);
        if (pthread_create(&t, 0, worker, (void *)(intptr_t)w)) break;
        nthreads = w + 1;
    }
    if (nthreads > 1) {
        pthread_t t;
        sem_init(&aq_items, 0, 0);
        sem_init(&aq_finished, 0, 0);
        async_ok = !pthread_create(&t, 0, async_main, 0);
    }
}

int q2_workers(void) { return nthreads; }

static unsigned in_flight(void) { return aq_submitted - aq_seen; }

void q2_async_wait_left(unsigned left) {
    if (in_flight() <= left) return;
    unsigned long long t0 = q2_us();
    while (in_flight() > left) sem_wait(&aq_finished), aq_seen++;
    async_wait_us += q2_us() - t0;
    waited_total += q2_us() - t0;
}

void q2_async(void (*fn)(int), int arg) {
    if (!async_ok) {
        fn(arg);
        return;
    }
    q2_async_wait_left(AQ - 1); /* room in the queue */
    pthread_mutex_lock(&aq_lock);
    aq[aq_tail % AQ].fn = fn;
    aq[aq_tail % AQ].arg = arg;
    aq_tail++;
    pthread_mutex_unlock(&aq_lock);
    aq_submitted++;
    sem_post(&aq_items);
}

unsigned q2_async_submitted(void) { return aq_submitted; }

unsigned long long q2_async_waited_us(void) { return waited_total; }

void q2_parallel(void (*fn)(int, int)) {
    unsigned long long t0 = q2_us();
    q2_parallel_run(fn);
    unsigned long long d = q2_us() - t0;
    par_us += d, par_calls++;
#ifdef JOBTIMES
    for (int i = 0; i < 16; i++)
        if (jt[i].fn == fn || !jt[i].fn) { jt[i].fn = fn; jt[i].us += d; jt[i].calls++; break; }
#endif
}

void q2_parallel_run(void (*fn)(int, int)) {
    if (nthreads == 1) {
        fn(0, 1);
        return;
    }
    job = fn;
    __sync_synchronize();
    for (int w = 1; w < nthreads; ++w) sem_post(&go[w]);
    fn(0, nthreads);
    for (int w = 1; w < nthreads; ++w) sem_wait(&done);
    __sync_synchronize();
}

/* ---------------------------------------------------------------------------------------------
 * Screen */

static struct {
    int fd;
    unsigned var[40], fix[17]; /* fb_var_screeninfo, fb_fix_screeninfo */
    unsigned char *mem;
    unsigned line;     /* bytes a panel row */
    unsigned y0, back; /* demo's page when we started, the page we draw next */
    int open;
} fb = { .fd = -1 };

static int src_w = Q2_VIEW_W, src_h = Q2_VIEW_H; /* the game's render size */

/* view column -> source column, view row -> source row, for the current source size */
static struct {
    int w, h;
    uint16_t col[Q2_VIEW_W], row[Q2_VIEW_H];
} map;

static void map_for(int w, int h) {
    if (map.w == w && map.h == h) return;
    map.w = w, map.h = h;
    for (int x = 0; x < Q2_VIEW_W; ++x) map.col[x] = (uint16_t)(x * w / Q2_VIEW_W);
    for (int y = 0; y < Q2_VIEW_H; ++y) map.row[y] = (uint16_t)(y * h / Q2_VIEW_H);
}

/* src (w x h XRGB) filling the view, onto a portrait page: view (X, Y) is panel row X,
 * column 319 - Y. Each panel row is one view column, written in order. */
void q2_blit_cols(unsigned char *page, unsigned line, const unsigned *src, int w, int x0, int x1) {
    for (int x = x0; x < x1; ++x) {
        uint32_t *out = (uint32_t *)(page + (unsigned)x * line) + (FB_W - 1);
        const unsigned *in = src + map.col[x];
        for (int y = 0; y < Q2_VIEW_H; ++y) out[-y] = in[map.row[y] * w] | 0xff000000u;
    }
}

void q2_blit(unsigned char *page, unsigned line, const unsigned *src, int w, int h) {
    map_for(w, h);
    q2_blit_cols(page, line, src, w, 0, Q2_VIEW_W);
}

/* the same, a share of the view's columns on each thread (q2_present) */
static struct { unsigned char *page; const unsigned *src; int w; } blit_args;
static void blit_job(int k, int n) {
    q2_blit_cols(blit_args.page, fb.line, blit_args.src, blit_args.w, Q2_VIEW_W * k / n, Q2_VIEW_W * (k + 1) / n);
}

static int fb_open(void) {
    fb.fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fb.fd < 0 || ioctl(fb.fd, FBIOGET_VSCREENINFO, fb.var) ||
        ioctl(fb.fd, FBIOGET_FSCREENINFO, fb.fix))
        return 0;
    fb.line = fb.fix[11];
    /* the Q2's panel, or nothing: xres, yres, yres_virtual, bpp, red's offset */
    if (fb.var[0] != FB_W || fb.var[1] != FB_H || fb.var[3] < 2 * FB_H || fb.var[6] != 32 ||
        fb.var[8] != 16 || fb.line < FB_W * 4 || 2 * FB_H * fb.line > fb.fix[5])
        return 0;
    fb.mem = mmap(0, fb.fix[5], PROT_READ | PROT_WRITE, MAP_SHARED, fb.fd, 0);
    if (fb.mem == MAP_FAILED) return 0;
    fb.y0 = fb.var[5];
    fb.back = fb.y0 ? 0 : FB_H;
    fb.open = 1;
    return 1;
}

static void show(const unsigned *frame, int w, int h) {
    if (!fb.open) return;
    map_for(w, h);
    blit_args.page = fb.mem + fb.back * fb.line, blit_args.src = frame, blit_args.w = w;
    q2_parallel(blit_job);
    fb.var[5] = fb.back;
    ioctl(fb.fd, FBIOPAN_DISPLAY, fb.var);
    fb.back = fb.back ? 0 : FB_H;
}

void q2_present(const unsigned *frame) { show(frame, src_w, src_h); }

static void fb_close(void) {
    if (!fb.open) return;
    if (fb.var[5] != fb.y0) fb.var[5] = fb.y0, ioctl(fb.fd, FBIOPAN_DISPLAY, fb.var);
    fb.open = 0; /* demo repaints the whole screen once we have gone */
}

/* ---------------------------------------------------------------------------------------------
 * Messages: a 5 x 7 font, for errors and the start-up screen, drawn at the view's size. */

static const char glyph_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:;!?'-/()_\"=+%";
static const unsigned char glyphs[][7] = {
    { 14, 17, 17, 31, 17, 17, 17 }, { 30, 17, 17, 30, 17, 17, 30 }, { 14, 17, 16, 16, 16, 17, 14 },
    { 30, 17, 17, 17, 17, 17, 30 }, { 31, 16, 16, 30, 16, 16, 31 }, { 31, 16, 16, 30, 16, 16, 16 },
    { 14, 17, 16, 23, 17, 17, 15 }, { 17, 17, 17, 31, 17, 17, 17 }, { 14, 4, 4, 4, 4, 4, 14 },
    { 7, 2, 2, 2, 2, 18, 12 },      { 17, 18, 20, 24, 20, 18, 17 }, { 16, 16, 16, 16, 16, 16, 31 },
    { 17, 27, 21, 21, 17, 17, 17 }, { 17, 17, 25, 21, 19, 17, 17 }, { 14, 17, 17, 17, 17, 17, 14 },
    { 30, 17, 17, 30, 16, 16, 16 }, { 14, 17, 17, 17, 21, 18, 13 }, { 30, 17, 17, 30, 20, 18, 17 },
    { 15, 16, 16, 14, 1, 1, 30 },   { 31, 4, 4, 4, 4, 4, 4 },       { 17, 17, 17, 17, 17, 17, 14 },
    { 17, 17, 17, 17, 17, 10, 4 },  { 17, 17, 17, 21, 21, 21, 10 }, { 17, 17, 10, 4, 10, 17, 17 },
    { 17, 17, 10, 4, 4, 4, 4 },     { 31, 1, 2, 4, 8, 16, 31 },     { 14, 17, 19, 21, 25, 17, 14 },
    { 4, 12, 4, 4, 4, 4, 14 },      { 14, 17, 1, 2, 4, 8, 31 },     { 31, 2, 4, 2, 1, 17, 14 },
    { 2, 6, 10, 18, 31, 2, 2 },     { 31, 16, 30, 1, 1, 17, 14 },   { 6, 8, 16, 30, 17, 17, 14 },
    { 31, 1, 2, 4, 8, 8, 8 },       { 14, 17, 17, 14, 17, 17, 14 }, { 14, 17, 17, 15, 1, 2, 12 },
    { 0, 0, 0, 0, 0, 12, 12 },      { 0, 0, 0, 0, 12, 4, 8 },       { 0, 12, 12, 0, 12, 12, 0 },
    { 0, 12, 12, 0, 12, 4, 8 },     { 4, 4, 4, 4, 4, 0, 4 },        { 14, 17, 1, 2, 4, 0, 4 },
    { 4, 4, 8, 0, 0, 0, 0 },        { 0, 0, 0, 31, 0, 0, 0 },       { 1, 1, 2, 4, 8, 16, 16 },
    { 2, 4, 8, 8, 8, 4, 2 },        { 8, 4, 2, 2, 2, 4, 8 },        { 0, 0, 0, 0, 0, 0, 31 },
    { 10, 10, 0, 0, 0, 0, 0 },      { 0, 0, 31, 0, 31, 0, 0 },      { 0, 4, 4, 31, 4, 4, 0 },
    { 24, 25, 2, 4, 8, 19, 3 },
};

static void draw_char(unsigned *dst, int x, int y, char ch, unsigned colour) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    const char *at = strchr(glyph_chars, ch);
    if (!at || !ch) return;
    const unsigned char *g = glyphs[at - glyph_chars];
    for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 5; ++c)
            if (g[r] >> (4 - c) & 1 && x + c >= 0 && x + c < Q2_VIEW_W && y + r >= 0 && y + r < Q2_VIEW_H)
                dst[(y + r) * Q2_VIEW_W + x + c] = colour;
}

/* title, then body word-wrapped, onto a black view-sized frame, clear of the corners */
void q2_text_frame(unsigned *dst, const char *title, const char *body) {
    enum { X0 = 40, COLS = (Q2_VIEW_W - 2 * X0) / 6, LINE = 10 };
    memset(dst, 0, Q2_VIEW_W * Q2_VIEW_H * 4);
    int y = 40;
    for (int i = 0; title[i] && i < COLS; ++i) draw_char(dst, X0 + 6 * i, y, title[i], 0xffff6ab4u);
    y += 2 * LINE;
    const char *p = body;
    while (*p && y < Q2_VIEW_H - 40) {
        while (*p == ' ') ++p;
        int n = 0, cut = -1;
        while (p[n] && p[n] != '\n' && n < COLS) {
            if (p[n] == ' ') cut = n;
            ++n;
        }
        if (p[n] && p[n] != '\n' && cut > 0) n = cut;
        for (int i = 0; i < n; ++i) draw_char(dst, X0 + 6 * i, y, p[i], 0xffd0d0d8u);
        p += n;
        if (*p == '\n') ++p;
        y += LINE;
    }
}

void q2_message(const char *title, const char *body) {
    static unsigned frame[Q2_VIEW_W * Q2_VIEW_H];
    q2_text_frame(frame, title, body);
    show(frame, Q2_VIEW_W, Q2_VIEW_H);
    show(frame, Q2_VIEW_W, Q2_VIEW_H); /* both pages */
}

/* ---------------------------------------------------------------------------------------------
 * Input */

static int sock = -1;

int q2_event(int *kind, int *a, int *b, int *c) {
    char m[64], ch = 0;
    ssize_t n;
    while (sock >= 0 && (n = recv(sock, m, sizeof m - 1, MSG_DONTWAIT)) > 0) {
        m[n] = 0;
        int x = 0, y = 0;
        if (sscanf(m, "k %c %d", &ch, &x) == 2 && (ch == 'd' || ch == 'u')) {
            *kind = 'k', *a = ch == 'd', *b = x, *c = 0;
            return 1;
        }
        if (sscanf(m, "t %c %d %d", &ch, &x, &y) == 3 && (ch == 'd' || ch == 'm' || ch == 'u')) {
            *kind = 't', *a = ch, *b = x, *c = y;
            return 1;
        }
        if (sscanf(m, "w %d", &x) == 1) {
            *kind = 'w', *a = x, *b = *c = 0;
            return 1;
        }
    }
    return 0;
}

/* the controller: Devices' last report, kept until the next */
static int pad_sock = -1, pad_seen;
static unsigned pad_buttons;
static int pad_axes[6];

int q2_pad(unsigned *buttons, int *axes) {
    char m[96];
    ssize_t n;
    while (pad_sock >= 0 && (n = recv(pad_sock, m, sizeof m - 1, MSG_DONTWAIT)) > 0) {
        m[n] = 0;
        unsigned b;
        int a[6];
        if (sscanf(m, "p %x %d %d %d %d %d %d", &b, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 7) continue;
        pad_buttons = b;
        memcpy(pad_axes, a, sizeof a);
        pad_seen = 1;
    }
    *buttons = pad_buttons;
    memcpy(axes, pad_axes, sizeof pad_axes);
    return pad_seen;
}

static void pad_open(void) {
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, PAD_SOCK);
    pad_sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    unlink(PAD_SOCK);
    if (pad_sock < 0 || bind(pad_sock, (const struct sockaddr *)&addr, sizeof addr)) {
        fprintf(stderr, "No controller socket at %s (errno %d)\n", PAD_SOCK, errno);
        if (pad_sock >= 0) close(pad_sock), pad_sock = -1;
    }
}

static int input_open(void) {
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, INPUT_SOCK);
    sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    unlink(INPUT_SOCK);
    return sock >= 0 && !bind(sock, (const struct sockaddr *)&addr, sizeof addr);
}

/* ---------------------------------------------------------------------------------------------
 * Start and end */

static void cleanup(void) {
    fb_close();
    if (sock >= 0) close(sock), sock = -1, unlink(INPUT_SOCK);
    /* closed and gone: Devices drives the Q2 again */
    if (pad_sock >= 0) close(pad_sock), pad_sock = -1, unlink(PAD_SOCK);
}

static int exists(const char *path) { return access(path, R_OK) == 0; }

/* /proc/meminfo's MemAvailable in KB; -1 unknown */
static long mem_available_kb(void) {
    FILE *f = fopen("/proc/meminfo", "r");
    char line[96];
    long kb = -1;
    while (f && fgets(line, sizeof line, f))
        if (sscanf(line, "MemAvailable: %ld", &kb) == 1) break;
    if (f) fclose(f);
    return kb;
}

/* until a key goes down, a TERM, or us microseconds */
static void wait_key(unsigned long long us) {
    unsigned long long until = q2_us() + us;
    int kind, a, b, c;
    while (!quit_asked && q2_us() < until) {
        while (q2_event(&kind, &a, &b, &c))
            if (kind == 'k' && a) return;
        usleep(20000);
    }
}

int q2_option(const char *file) { return exists(file); }

/* The render size. The renderer is all floats on the CPU, so the X2000's two 1.2 GHz cores
 * draw a smaller frame that is scaled up: 250 x 213 (1.5x) unless a file in the app's folder
 * says otherwise. Each keeps the view's 375:320 shape. */
static void pick_size(int *w, int *h) {
    if (exists("quality-high")) *w = 375, *h = 320;      /* every view pixel */
    else if (exists("quality-low")) *w = 188, *h = 160;  /* 2x */
    else *w = 250, *h = 213;                              /* 1.5x */
}

int main(int argc, char **argv) {
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGHUP, on_term);
    signal(SIGPIPE, SIG_IGN);

    char dir[256];
    snprintf(dir, sizeof dir, "%s", argv[0]);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    else snprintf(dir, sizeof dir, "%s", APP_DIR);
    chdir(dir);
    if (freopen(LOG_FILE, "w", stdout)) setvbuf(stdout, 0, _IONBF, 0);
    if (freopen(LOG_FILE, "a", stderr)) setvbuf(stderr, 0, _IONBF, 0);
    printf("q2a-miami %s: started in %s, audio args %s %s (no sound yet)\n", Q2A_VERSION, dir,
           argc > 1 ? argv[1] : "-", argc > 2 ? argv[2] : "-");

    if (!fb_open()) {
        fprintf(stderr, "No Q2 framebuffer: fd %d, %u x %u, virtual %u, %u bpp, red at %u, line %u, "
                        "%u bytes (errno %d)\n", fb.fd, fb.var[0], fb.var[1], fb.var[3], fb.var[6],
                fb.var[8], fb.fix[11], fb.fix[5], errno);
        return 1;
    }
    if (!input_open()) fprintf(stderr, "No input socket at %s (errno %d)\n", INPUT_SOCK, errno);
    pad_open();
    /* If memory runs out, the kernel should end the game, never Q2 Pod (demo) */
    FILE *oom = fopen("/proc/self/oom_score_adj", "w");
    if (oom) fputs("1000", oom), fclose(oom);
    long avail = mem_available_kb();
    printf("MemAvailable: %ld KB (loading takes about %d MB at most, then %d)\n", avail, PEAK_MB, KEEP_MB);
    if (avail >= 0 && avail < MIN_AVAIL_MB * 1024) {
        char body[320];
        snprintf(body, sizeof body, "The game needs about %d MB of free memory to load and only %ld MB is "
                 "free now.\n\nStop other card apps (Streaming) and try again.\n\nPress any key to go back.",
                 PEAK_MB, avail / 1024);
        q2_message("NOT ENOUGH MEMORY", body);
        wait_key(30000000);
        cleanup();
        return 0;
    }
    q2_message("MIAMI", "Loading the city...");

    const char *t = getenv("Q2A_THREADS"); /* host benchmarks */
    threads_start(t ? atoi(t) : 2);
    pick_size(&src_w, &src_h);
    printf("Rendering %d x %d on %d threads, page %u shown\n", src_w, src_h, nthreads, fb.y0);

    unsigned long long t0 = q2_us();
    int status = miami_main(src_w, src_h);
    printf("Ended after %llu s, %lu MB allocated\n", (q2_us() - t0) / 1000000, allocated >> 20);
    cleanup();
    return status;
}

/* the game's memory, once it has loaded */
void q2_loaded(unsigned long long since_us) {
    printf("Loaded in %llu ms, %lu MB allocated (%lu MB at most)\n", (q2_us() - since_us) / 1000, allocated >> 20, peak >> 20);
}
