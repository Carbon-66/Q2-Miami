// q2a-miami: the game's start and main loop on the Q2, in place of efi_main. Part of game/main.c's
// translation unit. The same as efi_main but: memory from libc, no arena; time from the monotonic
// clock instead of rdtsc; the frame goes through q2_present (scaled and turned onto the panel)
// instead of the UEFI framebuffer; and the loop sleeps instead of spinning while it waits.

void q2_loaded(unsigned long long since_us);

#define STEP_US 16667 // the game's step, 1/60 s (efi_main's per_step)

int miami_main(int w, int h) {
    unsigned long long t_load = q2_us();
    W = w;
    H = h;
    half_w = W * 0.5f;
    half_h = H * 0.5f;
    focal = half_w / 0.9f;
    // the corners' room, in view px: 20 from the right and down for the clock's column, 12 in
    // and 10 up for the radar
    hud_r = 20 * W / Q2_VIEW_W; hud_t = 20 * H / Q2_VIEW_H;
    hud_l = 12 * W / Q2_VIEW_W; hud_b = 10 * H / Q2_VIEW_H;
    // the clock and the money: 10 view px down, where the corner's 80 px curve is 38 px in, so
    // 44 px in from the sides leaves their outlines clear
    hud_top_x = 44 * W / Q2_VIEW_W; hud_top_y = 10 * H / Q2_VIEW_H;
    nwork = q2_workers();
    qi.scheme = q2_option("controls-stick") ? SCHEME_STICK : q2_option("controls-drag") ? SCHEME_DRAG : SCHEME_TAP;
    for (int i = 0; i < 2; i++) { // the two frames in flight (q2/post.c)
        fset[i].fb = pool((usize)W * H * 4);
        fset[i].out = pool((usize)W * H * 4);
        fset[i].zb = (float *)pool((usize)W * H * 4);
        fset[i].sb = (u8 *)pool((usize)W * H);
        if (!fset[i].fb || !fset[i].out || !fset[i].zb || !fset[i].sb) return 1;
    }
    fb = fset[0].fb; zb = fset[0].zb; sbuf = fset[0].sb;
    // each phase's 256 textures shrunk as it ends, to keep the peak down (q2/memory.c); the
    // people's after they've been read whole (load_people bakes their far colours from them)
    make_textures();
    q2_logmem("make_textures");
    shrink_textures();
    make_facades();
    q2_logmem("make_facades");
    shrink_textures();
    make_paving();
    q2_logmem("make_paving");
    shrink_textures();
    make_model_tex();
    q2_logmem("make_model_tex");
    load_people();
    q2_logmem("load_people");
    make_light_tex();
    q2_logmem("make_light_tex");
    shrink_textures();
    init_game(); // the signs' textures, shrunk below
    q2_logmem("init_game");
    shrink_textures();
    field_check();
    cmap_to_runs(); // before the queue, so the full map and the queue are never both held
    trim_buffers();
    for (int i = 0; i < NBATCH; i++)
        if (!(bq[i] = (QT *)pool((usize)QCAP * sizeof(QT)))) return 1;
    qt = bq[0];
    q2_loaded(t_load);

    // test/run.sh: one frame as loaded, the clock held, written out to compare builds
    {
        float tod0 = tod;
        tod = 12.5f;
        draw_set = 0;
        draw_world();
        show_frame(0);
        int done = q2_framecheck(fb, W, H);
        tod = tod0;
#ifdef EARLY_CULL
        if (done) q2_lognum("culled before the queue", culled);
#endif
        if (done) return 0;
    }
    unsigned long long last = q2_us(), draw_us = 0, step_us = 0;
    int steps = 0;
    int have_prev = 0; // a frame whose passes are on the drawing core, not yet shown
    while (!q2_quit_asked()) {
        read_keys();
        if (key_map) {
            key_map = 0;
            raster_drain(); // the frame in flight is dropped: the map is drawn in place
            have_prev = 0;
            map_toggle();
        }
        if (map_open) {
            fb = fset[0].out;
            map_frame();
            q2_present(fb);
            q2_sleep_us(30000); // the game waits while the map is open
            last = q2_us();
            continue;
        }
        unsigned long long now = q2_us();
        int n = (int)((now - last) / STEP_US);
#ifndef UNCAPPED // benchmarks: frames as fast as they go
        if (!n) { q2_sleep_us((unsigned)(STEP_US - (now - last))); continue; }
#endif
        last += (unsigned long long)n * STEP_US;
        if (n > 4) { n = 4; last = now; } // behind: drop the time rather than catch up later
        steps += n;
        unsigned long long ts = q2_us();
        while (n--) step();
        step_us += q2_us() - ts;
        unsigned long long t0 = q2_us();
        // this frame's triangles into one set; its passes go to the drawing core (q2/post.c), and
        // the frame before, done by now or soon, gets its HUD and goes to the screen
        draw_set = !draw_set;
        draw_world();
        if (have_prev) show_frame(!draw_set);
        have_prev = 1;
        draw_us += q2_us() - t0;
        frames++;
        q2_stats(frames, steps, draw_us, step_us);
    }
    raster_drain();
    // where things ended, for the log (and test/run.sh)
    q2_lognum("end: x", (long)me_x);
    q2_lognum("end: y", (long)me_y);
    q2_lognum("end: heading", (long)(wrapf(me_a) * 57.3f));
    q2_lognum("end: in a vehicle", mine >= 0);
    q2_lognum("end: speed x1000", mine >= 0 ? (long)(fwd_speed(&cars[mine]) * 1000) : 0);
    q2_lognum("end: weapon", weapon);
    q2_lognum("end: waypoint", wp_on);
    q2_lognum("end: frames", frames);
    return 0;
}
