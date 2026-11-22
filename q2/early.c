// q2a-miami: what the game needs before its own files, on the Q2. Part of game/main.c's
// translation unit (no libc here): memory and threads come from q2/q2.c through q2/q2.h.

static u32 *pool(usize bytes) { return (u32 *)q2_alloc(bytes); }

// run_job: the same split as UEFI's cores (mp.c), on q2.c's threads
static int nwork = 1;
// the two frames in flight (q2/post.c): one the main core is working out, one the drawing core is
// finishing; each with its own colour, depth and stencil buffers, the finished picture, and the
// fog colour and glow its triangles were lit with
typedef struct { u32 *fb, *out; float *zb; u8 *sb; u32 fog, glow; int main_finish; } FSet;
static FSet fset[2];
static int draw_set; // the one the main core is filling
static void q2_frame_done(void);
static void raster_drain(void);
static void run_job(void (*fn)(int, int)) {
    raster_drain(); // the queues handed over (gfx.c flush_queue) are drawn first
    q2_parallel(fn);
}

// the triangle queues: eight of 2000 x 128 bytes instead of one of 70000; full ones are drawn on
// the other core while the next fills (gfx.c flush_queue)
#define QCAP 2000

// room for the ground runs and walls: Miami fills 72000 and 30000 (the UEFI build has 400000 and
// 300000); what is left over is trimmed after loading (q2/memory.c)
#define RUNS_CAP 160000
#define WALLS_CAP 80000

// people: the UEFI build's distances are for a PC's screen. At 250 x 213 a person at 24 units is
// about 10 px tall, where the flat cutout looks the same as a 300-triangle mesh
#define HUMAN_LOD0 4
#define HUMAN_LOD1 9
#define HUMAN_FAR 24

// the fog: 65 units out instead of 85, about a third less to draw, the same look on this screen
#define FOG_NEAR 20
#define FOG_FAR 65

// triangles that would draw nothing (facing away, or off the screen) are dropped before any work
// is done for them (gfx.c clip_draw); the frame is the same to the bit (test/run.sh)
#ifndef NO_EARLY_CULL // test/run.sh builds without it, to compare
#define EARLY_CULL
#endif

// room for the glass's rounded corners, in render px (set in miami_main from the render size)
static int hud_r, hud_t, hud_l, hud_b;
#define HUD_R hud_r
#define HUD_T hud_t
#define HUD_L hud_l
#define HUD_B hud_b

// the HUD at the smallest the 5 x 7 font goes, one render pixel a font pixel (1.5 view px; the
// UEFI build's would be 2), WASTED and BUSTED at 3, and the radar (its size kept) bottom right
#define HUD_PX 1
#define BIG_PX 3
#define RADAR_RIGHT 1
#define STAR_SPRITE
#define HUD_TOP_ROW       // the clock top left, the money and health top right
#define STARS_ABOVE_RADAR // the wanted stars in a row over the radar
#define HUD_TOP_X hud_top_x // set in q2/loop.c: as high as the glass's corners allow
#define HUD_TOP_Y hud_top_y
static int hud_top_x, hud_top_y;

// the edge smoothing (gfx.c aa_job): edges past 256 (of the 2040 its contrast goes to) blended 25%
// instead of past 160 at 50%, and the rest sharpened a little, as an upscale softens
#define AA_EDGE 256
#define AA_SHARPEN (W < Q2_VIEW_W ? 6 : 3) // half as much at the screen's own size

// the hints name the Q2's controls (README.md has them all)
#define TAXI_HINT "PRESS NEXT FOR TAXI FARES"
#define MAP_HELP "PLAY CLEARS  RETURN CLOSES"
#define MAP_HELP2 "WHEEL ZOOMS  TAP WAYPOINT"
