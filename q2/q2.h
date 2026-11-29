/* q2a-miami: the interface between the game (game/main.c and everything it includes, one
 * freestanding translation unit with no libc headers, as on UEFI) and the Q2 platform layer
 * (q2/q2.c, which has libc: the screen, the input socket, threads, time and memory).
 *
 * Only plain C types cross it, so the game's names (text, rect, clock, mix, ...) never meet
 * libc's. */
#ifndef Q2A_H
#define Q2A_H

#define Q2_VIEW_W 375 /* the UI's landscape view: the portrait panel turned */
#define Q2_VIEW_H 320
#define Q2_CORNER 80  /* the glass's rounded corners, view px */

/* Q2 Pod's AWTK key codes */
#define Q2K_RETURN 170
#define Q2K_PLAY 171
#define Q2K_CENTRE 218
#define Q2K_PREV 222
#define Q2K_NEXT 223

/* q2.c */
void *q2_alloc(unsigned long bytes);      /* zeroed; 0 on failure (logged) */
void q2_free(void *p, unsigned long bytes);
void *q2_trim(void *p, unsigned long bytes, unsigned long keep); /* p cut to keep bytes */
unsigned long long q2_us(void);           /* monotonic microseconds */
void q2_sleep_us(unsigned us);
int q2_workers(void);                     /* threads run_job splits work across, this one included */
void q2_parallel(void (*fn)(int, int));   /* fn(w, n) for w = 0..n-1 at once, then returns */
void q2_async(void (*fn)(int), int arg);  /* fn(arg) on the second core, after those before it */
void q2_async_wait_left(unsigned left);   /* until at most left q2_async calls are unfinished */
unsigned q2_async_submitted(void);        /* q2_async calls so far */
unsigned long long q2_async_waited_us(void); /* all the time spent waiting for q2_async calls */
void q2_present(const unsigned *frame);   /* the render-sized XRGB frame onto the panel */
int q2_quit_asked(void);                  /* a TERM from Q2 Pod */
int q2_option(const char *file);          /* whether the app's folder holds this file */
void q2_log(const char *msg);
int q2_framecheck(const unsigned *frame, int w, int h); /* with Q2A_FRAMECHECK=file: the frame written there, 1 */
void q2_logmem(const char *phase); /* with Q2A_ALLOCS set */
void q2_lognum(const char *what, long n); /* "what: n" */
void q2_stats(int frames, int steps, unsigned long long draw_us, unsigned long long step_us); /* logged every 10 s */
void q2_message(const char *title, const char *body); /* a full-screen note (no renderer needed) */

/* An input event from Q2 Pod's datagrams. 0: none waiting.
 *   'k': a = 1 down / 0 up, b = key code
 *   't': a = 'd' / 'm' / 'u', b = x, c = y, in view px (375 x 320)
 *   'w': a = wheel travel (200 a turn, rising anticlockwise) */
int q2_event(int *kind, int *a, int *b, int *c);

/* the controller (Devices): 0 until a report has come; then its buttons (A 1, B 2, X 4, Y 8, LB 10,
 * RB 20, View 40, Menu 80, Xbox 100, LS 200, RS 400, D-pad up 800 down 1000 left 2000 right 4000)
 * and axes LX LY RX RY (-32768 to 32767, y rising down) LT RT (0 to 1023), as last sent */
int q2_pad(unsigned *buttons, int *axes);

/* game/main.c: the game, rendering at w x h; returns when it should end */
int miami_main(int w, int h);
#endif
