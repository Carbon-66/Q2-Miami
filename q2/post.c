// q2a-miami: a frame's passes on the drawing core, a frame behind the main core. Part of
// game/main.c's translation unit, after the game's files.
//
// draw_world ends with q2_frame_done: the frame's last triangles go to the drawing core, then
// post_frame, which on that core does the sky, then the clouds and the edges (main.c sky_job and
// cloud_job, gfx.c aa_job) into the frame's finished picture and clears its depth and stencil for
// its next use (finish_frame) - unless the main core spent the last frame waiting for the drawing
// core, when the main core does finish_frame itself, in show_frame, instead of waiting again. Meanwhile the main core goes on to the next frame's game steps and triangles, into
// the other frame's buffers, then (q2/loop.c show_frame) puts the HUD on this one and shows it.
//
// The main core changes the camera and the time of day's colours for the next frame while this
// one's passes run, so the passes read a copy taken when the frame's triangles were done
// (SkySnap). The functions below are main.c's sky_col, haze_col, sky_job and cloud_job, and
// gfx.c's aa_job with the Q2's sharpening, reading that copy and the frame's buffers. test/run.sh
// checks the picture is the same to the bit as the passes run in place.

typedef struct {
    V3 cam, cam_f, cam_u, cam_r, sun_true;
    float cam_pitch, night_k, sun_vis;
    u32 fog_col;
    C3 c_zen, c_near, c_far, c_sun, c_cdark, c_clit;
} SkySnap;
static SkySnap snap[2];
static const SkySnap *sk; // the frame post_frame is on

static C3 haze_col_s(V3 d) {
    float w = (dot(d, sk->sun_true) + 1) * 0.5f;
    w = w * w * w;
    C3 hor = lerp3(sk->c_far, sk->c_near, w * 0.7f);
    C3 low = {hor.r * 0.62f, hor.g * 0.64f, hor.b * 0.7f};
    return lerp3(hor, low, clampf(-d.z * 5, 0, 1) * 0.6f + 0.25f);
}

static C3 sky_col_s(V3 d) {
    V3 sun_true_ = sk->sun_true;
    float night_k_ = sk->night_k;
    float mu = dot(d, sun_true_), w = (mu + 1) * 0.5f;
    w = w * w * w;
    C3 hor = lerp3(sk->c_far, sk->c_near, w);
    if (d.z <= 0) return haze_col_s(d);
    float t = minf(1, sqrtf_(d.z * 1.3f));
    C3 c = lerp3(hor, sk->c_zen, t);
    float gv = clampf((sun_true_.z + 0.1f) / 0.12f, 0, 1);
    if (mu > 0 && gv > 0) {
        float m2 = mu * mu, m8 = m2 * m2; m8 *= m8;
        float m64 = m8 * m8; m64 *= m64; m64 *= m64;
        float g = (m8 * 0.22f + m64 * 0.5f) * gv;
        c.r += sk->c_sun.r * g; c.g += sk->c_sun.g * g; c.b += sk->c_sun.b * g;
        if (mu > 0.9989f) {
            float k = clampf((mu - 0.9989f) / 0.0004f, 0, 1) * gv;
            c.r += (1.4f) * k; c.g += (0.9f + sk->c_sun.g) * k; c.b += (0.4f + sk->c_sun.b) * k;
        }
    }
    if (night_k_ > 0) {
        V3 md = v3(-sun_true_.x, -sun_true_.y, -sun_true_.z + 0.3f);
        md = norm(md);
        float mm = dot(d, md);
        if (mm > 0.9992f) { float k = clampf((mm - 0.9992f) / 0.0002f, 0, 1) * night_k_; c.r += 0.75f * k; c.g += 0.76f * k; c.b += 0.72f * k; }
        else if (mm > 0.99f) { float k = (mm - 0.99f) * 8 * night_k_; c.r += 0.05f * k; c.g += 0.06f * k; c.b += 0.09f * k; }
        if (d.z > 0.04f) {
            float q = 1 / (d.z + 0.35f);
            u32 h = hash2((int)(d.x * q * 260), (int)(d.y * q * 260));
            if ((h & 1023) < 3) { float k = night_k_ * (0.35f + (h >> 10 & 255) / 400.0f) * minf(1, d.z * 6); c.r += k; c.g += k; c.b += k * 1.05f; }
        }
    }
    return c;
}

static void sky_s(void) {
    for (int y = 0; y < H; y++) {
        u32 *r = pfb + y * W;
        float *z = pzb + y * W;
        float fy = (y + 0.5f - half_h) / focal;
        V3 d0 = sub(sk->cam_f, scl(sk->cam_u, fy));
        for (int x = 0; x < W; x += 2) {
            if (z[x] != 0 && (x + 1 >= W || z[x + 1] != 0)) continue;
            float fx = (x + 1.0f - half_w) / focal;
            V3 d = norm(add(d0, scl(sk->cam_r, fx)));
            u32 c = d.z <= 0 ? sk->fog_col : pack3(sky_col_s(d));
            if (d.z < 0.03f && d.z > 0) c = mix(sk->fog_col, c, (u32)(clampf(d.z / 0.03f, 0, 1) * 256));
            if (z[x] == 0) r[x] = c;
            if (x + 1 < W && z[x + 1] == 0) r[x + 1] = c;
        }
    }
}

static void cloud_s(const SkySnap *k, u32 *cfb, const float *czb) {
    V3 sun_true_ = k->sun_true, cam_ = k->cam;
    float hy = half_h + focal * (sinf_(-k->cam_pitch) / cosf_(k->cam_pitch));
    float hl = sqrtf_(sun_true_.x * sun_true_.x + sun_true_.y * sun_true_.y) + 1e-6f;
    float sx = sun_true_.x / hl, sy = sun_true_.y / hl;
    u32 dark = pack3(k->c_cdark), lite = pack3(k->c_clit);
    u32 sunny = pack3(lerp3(k->c_clit, k->c_sun, 0.4f));
    Tex *t = t_cloud;
    for (int y = 0; y < H && y < hy; y++) {
        float fy = (y + 0.5f - half_h) / focal;
        V3 d0 = sub(k->cam_f, scl(k->cam_u, fy));
        const float *zr = czb + y * W;
        for (int x = 0; x < W; x += 2) {
            if (zr[x] != 0 && (x + 1 >= W || zr[x + 1] != 0)) continue;
            float fx = (x + 1.0f - half_w) / focal;
            V3 d = add(d0, scl(k->cam_r, fx));
            if (d.z < 0.02f) continue;
            float tt = (90.0f - cam_.z) / d.z;
            float px = (cam_.x + d.x * tt) * 0.0042f, py = (cam_.y + d.y * tt) * 0.0042f;
            int ix = (int)(px * 256 + 1048576.0f) & 255, iy = (int)(py * 256 + 1048576.0f) & 255;
            u32 a = t->lv[0][iy << 8 | ix] & 255;
            if (!a) continue;
            float fade = clampf((d.z - 0.02f) * 9, 0, 1);
            u32 a2 = t->lv[0][((iy - (int)(sy * 6)) & 255) << 8 | ((ix - (int)(sx * 6)) & 255)] & 255;
            int litk = (int)clampf(150 + (int)a2 - (int)a + 50, 0, 255);
            float dl = sqrtf_(dot(d, d));
            float l = (d.x * sun_true_.x + d.y * sun_true_.y + d.z * sun_true_.z) / dl;
            u32 lit = mix(dark, lite, (u32)litk);
            if (l > 0 && k->sun_vis > 0) lit = mix(lit, sunny, (u32)(l * l * l * l * 200 * k->sun_vis));
            u32 k = (u32)(a * fade * 0.85f);
            if (czb[y * W + x] == 0) cfb[y * W + x] = mix(cfb[y * W + x], lit, k);
            if (x + 1 < W && czb[y * W + x + 1] == 0) cfb[y * W + x + 1] = mix(cfb[y * W + x + 1], lit, k);
        }
    }
}

// gfx.c aa_job as the Q2 builds it (AA_EDGE, AA_SHARPEN), src_fb into dst_fb, with each pixel's
// brightness worked out once (three rows of it kept) instead of once for itself and once for
// each of its four neighbours
#define PLUMA(p) (int)(((p) >> 16 & 255) * 2 + ((p) >> 8 & 255) * 5 + ((p) & 255))
static void aa_s(const u32 *src_fb, u32 *dst_fb) {
    int lrow[3][Q2_VIEW_W];
    int *lu = lrow[0], *lc = lrow[1], *ld = lrow[2];
    for (int x = 0; x < W; x++) lc[x] = PLUMA(src_fb[x]), ld[x] = PLUMA(src_fb[W + x]);
    for (int y = 0; y < H; y++) {
        const u32 *src = src_fb + y * W;
        u32 *dst = dst_fb + y * W;
        if (y == 0 || y == H - 1) { for (int x = 0; x < W; x++) dst[x] = src[x]; }
        else {
            dst[0] = src[0]; dst[W - 1] = src[W - 1];
            for (int x = 1; x < W - 1; x++) {
                u32 c = src[x], n = src[x - W], s = src[x + W], e = src[x + 1], w = src[x - 1];
                int l0 = lc[x], ln = lu[x], ls = ld[x], le = lc[x + 1], lw = lc[x - 1];
                int mx = maxi(l0, maxi(maxi(ln, ls), maxi(le, lw))), mn = mini(l0, mini(mini(ln, ls), mini(le, lw)));
                if (mx - mn < AA_EDGE) {
                    int o[3];
                    for (int k = 0; k < 3; k++) {
                        int sh = 16 - 8 * k, cc = c >> sh & 255;
                        int m4 = ((n >> sh & 255) + (s >> sh & 255) + (e >> sh & 255) + (w >> sh & 255)) >> 2;
                        int v = cc + ((cc - m4) * AA_SHARPEN >> 4);
                        o[k] = v < 0 ? 0 : v > 255 ? 255 : v;
                    }
                    dst[x] = (u32)(o[0] << 16 | o[1] << 8 | o[2]);
                    continue;
                }
                u32 rb = ((c & 0xff00ff) * 12 + (n & 0xff00ff) + (s & 0xff00ff) + (e & 0xff00ff) + (w & 0xff00ff)) >> 4 & 0xff00ff;
                u32 g = ((c & 0xff00) * 12 + (n & 0xff00) + (s & 0xff00) + (e & 0xff00) + (w & 0xff00)) >> 4 & 0xff00;
                dst[x] = rb | g;
            }
        }
        // the rows move up one: the next row's brightness in the freed one
        int *t = lu; lu = lc; lc = ld; ld = t;
        if (y + 2 < H) for (int x = 0; x < W; x++) ld[x] = PLUMA(src_fb[(y + 2) * W + x]);
    }
}

// the passes after the sky: on the drawing core (post_frame), or on the main core when it has been
// waiting for the drawing core (show_frame, q2_frame_done decides), each on its own frame's buffers
static void finish_frame(int s) {
#ifndef NOCLOUDS
    cloud_s(&snap[s], fset[s].fb, fset[s].zb);
#endif
    aa_s(fset[s].fb, fset[s].out);
    // cleared for its next frame, all at once with libc's memset (0.0f is all zero bits)
    memset(fset[s].zb, 0, (usize)W * H * 4);
    memset(fset[s].sb, 0, (usize)W * H);
}

static void post_frame(int s) {
    sk = &snap[s];
    pfb = fset[s].fb; pzb = fset[s].zb;
    sky_s();
    if (!fset[s].main_finish) finish_frame(s);
}

static unsigned post_after[2]; // q2_async_submitted() once each frame's passes were handed over
#define WAITED_US 1000         // the main core waited this long last frame: it finishes this one

static void q2_frame_done(void) {
    static unsigned long long waited0;
    unsigned long long waited = q2_async_waited_us();
#ifdef FINISH_ON_MAIN // test/run.sh: the main core's way, every frame
    fset[draw_set].main_finish = 1;
    (void)waited0;
#else
#ifdef NEVER_ON_MAIN
    fset[draw_set].main_finish = 0;
    (void)waited0;
#else
    fset[draw_set].main_finish = waited - waited0 > WAITED_US;
#endif
#endif
    waited0 = waited;
    SkySnap *n = &snap[draw_set];
    n->cam = cam; n->cam_f = cam_f; n->cam_u = cam_u; n->cam_r = cam_r; n->sun_true = sun_true;
    n->cam_pitch = cam_pitch; n->night_k = night_k; n->sun_vis = sun_vis; n->fog_col = fog_col;
    n->c_zen = c_zen; n->c_near = c_near; n->c_far = c_far; n->c_sun = c_sun;
    n->c_cdark = c_cdark; n->c_clit = c_clit;
    q2_async(post_frame, draw_set);
    post_after[draw_set] = q2_async_submitted();
}

// frame s's picture, once its passes are done: the HUD on it (the main core's, as the game's
// state is), then the screen
static void show_frame(int s) {
    q2_async_wait_left(q2_async_submitted() - post_after[s]);
    if (fset[s].main_finish) finish_frame(s);
    fb = fset[s].out;
    draw_hud();
    q2_present(fb);
}
