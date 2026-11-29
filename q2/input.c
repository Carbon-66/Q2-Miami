// q2a-miami: Q2 Pod's input as the game's keys and mouse. Part of game/main.c's translation unit,
// after the game's files, so it sets their state directly (hold[], enter_tap, mouse_dx, ...).
//
//   wheel        steers while it turns (a short spin is a short steer); on foot it turns you,
//                a turn of the wheel a turn round
//   touchscreen  a thumb down anywhere goes (gas; on foot, walk), and lifting it stops (a car
//                brakes to a halt). Sliding it down while it's on the screen brakes and reverses
//                (on foot, backs off), back up goes again, and sideways swings the camera.
//   Centre       fire (on foot); handbrake (driving)
//   Play/Pause   get in or out of a car or boat
//   Previous     the map
//   Next         next weapon (on foot); taxi fares on or off (in a taxi)
//   Return       a press puts the camera back behind you; hold it to leave (Q2 Pod's)
//
// Two earlier layouts, each by a file in the app's folder:
//   controls-drag   the touchscreen goes only once dragged: up is gas, down brake and reverse; a
//                   car coasts when it's let go, and a quick tap gets in or out
//   controls-stick  as controls-drag, but sideways steers (or turns) and the wheel swings the camera
//
// On the map: drag moves it, the wheel zooms, a tap sets a waypoint there, Centre sets one at the
// cross, Play/Pause clears it, Return or Previous closes the map.

#define STICK_DEAD 10        // view px a drag must go before it acts
#define STICK_MAX 56         // view px the origin trails behind, so a reversal acts at once
#define TAP_US 250000        // a touch shorter than this that never moved is a tap
#define RETURN_TAP_US 600000 // a Return released sooner is a press (Q2 Pod's hold is 700 ms)
#define WHEEL_LOOK_X2 15     // mouse units a raw wheel unit, doubled: 200 a turn is 2 pi of yaw
#define WHEEL_ZOOM 28        // raw wheel units a map zoom step (Q2 Pod's default wheel tick)
#define STEER_US 8000        // steering a raw wheel unit buys: a turn a second (200) steers
                             // without a gap, Q2 Pod sending the travel every 8 ms or so
#define STEER_MAX_US 300000  // and at most this far ahead, so it stops soon after the wheel
#define TURN_UNIT (TAU / 200) // on foot: a raw unit's turn, a wheel turn a turn round
#define DRAG_LOOK 3          // mouse units a view px of sideways drag: the screen's width is
                             // about 270 degrees of camera

static struct {
    int touching, moved, ox, oy, lx, ly; // the stick's origin, the last point
    unsigned long long touch_at;
    int fwd, side;                       // the stick: fwd -1 up (gas), side 1 right
    int centre;                          // Centre held
    int ret_down;
    unsigned long long ret_at;
    int zoom, look2;                     // wheel travel not yet a zoom step or a mouse unit
    int release;                         // a map touch's release, held over to the next frame
    int scheme;                          // SCHEME_TAP, or controls-drag or controls-stick
    int steer_dir;                       // the wheel's steering: -1 left, 1 right
    unsigned long long steer_until;      // until when
} qi;

enum { SCHEME_TAP, SCHEME_DRAG, SCHEME_STICK };
#define AUTO_BRAKE 0.01f // let go, a car moving faster than this (units a step) brakes

static int to_rx(int x) { return x * W / Q2_VIEW_W; }
static int to_ry(int y) { return y * H / Q2_VIEW_H; }

static void next_weapon(void) {
    for (int k = 1; k <= 3; k++) {
        int w = (weapon + k) % 3;
        if (w == 0 || ammo[w] > 0) { key_wpn = w + 1; return; }
    }
}

static void q2_key(int down, int code, unsigned long long now) {
    if (code == Q2K_CENTRE) {
        qi.centre = down;
        if (!down) return;
        if (map_open) { // a waypoint at the cross
            wp_x = map_cx + (cur_x - W * 0.5f) * map_s; wp_y = map_cy - (cur_y - H * 0.5f) * map_s;
            wp_on = 1; gps_on = 0;
        } else if (mine < 0) fire_tap = 2; // a press shorter than a step still fires once
        return;
    }
    if (code == Q2K_RETURN) {
        if (down) { qi.ret_down = 1; qi.ret_at = now; return; }
        if (!qi.ret_down) return;
        qi.ret_down = 0;
        if (now - qi.ret_at >= RETURN_TAP_US) return;
        if (map_open) key_map = 1;
        else { look_yaw = 0; look_pitch = 0; }
        return;
    }
    if (!down) return;
    if (code == Q2K_PLAY) {
        if (map_open) { wp_on = 0; if (job == J_NONE) gps_on = 0; }
        else enter_tap = 1;
    } else if (code == Q2K_PREV) key_map = 1;
    else if (code == Q2K_NEXT && !map_open) {
        if (mine >= 0 && cars[mine].kind == K_TAXI && !cars[mine].wreck) key_job = 1;
        else if (mine < 0) next_weapon();
    }
}

static void q2_stick(int dx, int dy) {
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    qi.fwd = ay > STICK_DEAD ? (dy < 0 ? -1 : 1) : 0;
    qi.side = ax > STICK_DEAD ? (dx > 0 ? 1 : -1) : 0;
}

static void q2_touch(int what, int x, int y, unsigned long long now) {
    if (map_open) {
        if (what == 'd') {
            cur_x = clampf((float)to_rx(x), 0, W - 1); cur_y = clampf((float)to_ry(y), 0, H - 1);
            mouse_left = 1; qi.release = 0;
        } else if (what == 'm' && mouse_left) {
            mouse_dx += to_rx(x) - to_rx(qi.lx);
            mouse_dy -= to_ry(y) - to_ry(qi.ly); // the map's mouse is y up
        } else if (what == 'u') qi.release = 1; // after a frame has seen the press and the drag
        qi.lx = x; qi.ly = y;
        return;
    }
    if (what == 'd') {
        qi.touching = 1; qi.moved = 0; qi.ox = x; qi.oy = y; qi.touch_at = now;
        qi.lx = x; qi.ly = y;
        if (qi.scheme == SCHEME_TAP) qi.fwd = -1; // down is go
        return;
    }
    if (!qi.touching) return;
    if (what == 'm') {
        int dx = x - qi.ox, dy = y - qi.oy;
        if (qi.scheme != SCHEME_STICK && qi.moved) mouse_dx += (x - qi.lx) * DRAG_LOOK; // sideways: the camera
        qi.lx = x; qi.ly = y;
        if (dx * dx + dy * dy > STICK_DEAD * STICK_DEAD) qi.moved = 1;
        if (dx > STICK_MAX) qi.ox = x - STICK_MAX, dx = STICK_MAX;
        if (dx < -STICK_MAX) qi.ox = x + STICK_MAX, dx = -STICK_MAX;
        if (dy > STICK_MAX) qi.oy = y - STICK_MAX, dy = STICK_MAX;
        if (dy < -STICK_MAX) qi.oy = y + STICK_MAX, dy = -STICK_MAX;
        q2_stick(dx, dy);
        if (qi.scheme == SCHEME_TAP) qi.fwd = qi.fwd > 0 ? 1 : -1; // slid down: brake; else go
        if (qi.scheme != SCHEME_STICK) qi.side = 0; // the wheel steers
        return;
    }
    qi.touching = 0;
    qi.fwd = qi.side = 0;
    if (qi.scheme != SCHEME_TAP && !qi.moved && now - qi.touch_at < TAP_US) enter_tap = 1;
}

static void q2_wheel(int travel) {
    if (map_open) {
        if ((travel > 0) != (qi.zoom > 0)) qi.zoom = 0; // a reversal steps at once
        qi.zoom += travel;
        // clockwise (falling) zooms in, as a knob turned up
        while (qi.zoom >= WHEEL_ZOOM) qi.zoom -= WHEEL_ZOOM, mwheel++;
        while (qi.zoom <= -WHEEL_ZOOM) qi.zoom += WHEEL_ZOOM, mwheel--;
        return;
    }
    if (qi.scheme == SCHEME_STICK) {
        // anticlockwise swings the view left, as Doom's wheel turns left
        qi.look2 += travel * WHEEL_LOOK_X2;
        mouse_dx -= qi.look2 / 2;
        qi.look2 %= 2;
        return;
    }
    // anticlockwise turns left, as the wheel itself goes round
    if (mine < 0) { foot_a = wrapf(foot_a + travel * TURN_UNIT); return; }
    unsigned long long now = q2_us();
    int dir = travel > 0 ? -1 : 1;
    if (dir != qi.steer_dir || qi.steer_until < now) qi.steer_dir = dir, qi.steer_until = now; // a reversal acts at once
    qi.steer_until += (unsigned long long)(travel < 0 ? -travel : travel) * STEER_US;
    if (qi.steer_until > now + STEER_MAX_US) qi.steer_until = now + STEER_MAX_US;
}

// A controller through Devices (q2_pad), laid out as open-world driving games are:
//   left stick, D-pad   walk and turn (on foot), steer (driving), pan (the map)
//   right stick         the camera; its click puts it back behind you
//   RT                  fire (on foot), gas (driving), zoom in (the map)
//   LT                  brake and reverse (driving), zoom out (the map)
//   A                   fire (on foot), handbrake (driving), a waypoint at the cross (the map)
//   Y                   get in or out (clear the waypoint, on the map)
//   X                   taxi fares on or off (in a taxi)
//   LB / RB             previous / next weapon
//   View, Menu          the map (and, with B, close it)
//   Xbox                Devices' own: Return, held to leave
#define PAD_DEAD 9000       // stick deflection that counts, of 32767
#define PAD_TRIGGER 160     // trigger travel that counts, of 1023
#define PAD_YAW 750.0f      // mouse units a second, the right stick fully over (about 180 degrees)
#define PAD_PITCH 450.0f
#define PAD_ZOOM_US 180000  // a held trigger's zoom steps on the map
#define PAD_RECENT_US 3000000 // the controller used this lately: let go, a car coasts

enum { PB_A = 0x1, PB_B = 0x2, PB_X = 0x4, PB_Y = 0x8, PB_LB = 0x10, PB_RB = 0x20, PB_VIEW = 0x40,
       PB_MENU = 0x80, PB_RS = 0x400, PB_UP = 0x800, PB_DOWN = 0x1000, PB_LEFT = 0x2000, PB_RIGHT = 0x4000 };

static struct {
    unsigned prev;                  // the last report's buttons
    unsigned long long at, used_at, zoom_at;
    int fwd, side, handbrake, fire; // what it asks for this frame
} pd;

static void prev_weapon(void) {
    for (int k = 1; k <= 3; k++) {
        int w = (weapon + 3 - k) % 3;
        if (w == 0 || ammo[w] > 0) { key_wpn = w + 1; return; }
    }
}

static float pad_axis(int v) { // -1 to 1 past the dead zone, 0 inside it
    if (v > -PAD_DEAD && v < PAD_DEAD) return 0;
    float f = (v > 0 ? v - PAD_DEAD : v + PAD_DEAD) / (32767.0f - PAD_DEAD);
    return clampf(f, -1, 1);
}

static void read_pad(unsigned long long now) {
    unsigned bt;
    int ax[6];
    pd.fwd = pd.side = pd.handbrake = pd.fire = 0;
    if (!q2_pad(&bt, ax)) return;
    unsigned down = bt & ~pd.prev;
    pd.prev = bt;
    float dt = pd.at ? (float)(unsigned)(now - pd.at) / 1e6f : 0; // 32 bits: no 64-bit float helper on the Q2
    if (dt > 0.1f) dt = 0.1f;
    pd.at = now;
    if (bt || ax[0] <= -PAD_DEAD || ax[0] >= PAD_DEAD || ax[1] <= -PAD_DEAD || ax[1] >= PAD_DEAD ||
        ax[2] <= -PAD_DEAD || ax[2] >= PAD_DEAD || ax[3] <= -PAD_DEAD || ax[3] >= PAD_DEAD ||
        ax[4] > PAD_TRIGGER || ax[5] > PAD_TRIGGER)
        pd.used_at = now;
    int up = (bt & PB_UP) || ax[1] <= -PAD_DEAD, dn = (bt & PB_DOWN) || ax[1] >= PAD_DEAD;
    int lf = (bt & PB_LEFT) || ax[0] <= -PAD_DEAD, rt = (bt & PB_RIGHT) || ax[0] >= PAD_DEAD;
    int lt = ax[4] > PAD_TRIGGER, rtr = ax[5] > PAD_TRIGGER;
    pd.fwd = up ? -1 : dn ? 1 : 0;
    pd.side = rt ? 1 : lf ? -1 : 0;
    if (map_open) {
        // the stick moves the map under a cross at the middle of the screen
        if (pd.fwd || pd.side) { cur_x = W * 0.5f; cur_y = H * 0.5f; }
        if (down & (PB_B | PB_VIEW | PB_MENU)) key_map = 1;
        if (down & PB_A) {
            wp_x = map_cx + (cur_x - W * 0.5f) * map_s; wp_y = map_cy - (cur_y - H * 0.5f) * map_s;
            wp_on = 1; gps_on = 0;
        }
        if (down & PB_Y) { wp_on = 0; if (job == J_NONE) gps_on = 0; }
        if ((lt || rtr) && now >= pd.zoom_at) { // held, it keeps zooming
            mwheel += rtr ? -1 : 1;
            pd.zoom_at = now + PAD_ZOOM_US;
        } else if (!lt && !rtr) pd.zoom_at = 0;
        return;
    }
    if (down & (PB_VIEW | PB_MENU)) { key_map = 1; return; }
    if (down & PB_Y) enter_tap = 1;
    if (down & PB_RS) { look_yaw = 0; look_pitch = 0; }
    // the camera: right is right, up looks up
    mouse_dx += (int)(pad_axis(ax[2]) * PAD_YAW * dt);
    mouse_dy -= (int)(pad_axis(ax[3]) * PAD_PITCH * dt);
    if (mine >= 0) {
        pd.fwd = rtr ? -1 : lt ? 1 : 0; // the stick steers; the triggers go and stop
        pd.handbrake = (bt & PB_A) != 0;
        if ((down & PB_X) && cars[mine].kind == K_TAXI && !cars[mine].wreck) key_job = 1;
    } else {
        pd.fire = rtr || (bt & PB_A);
        if (down & PB_LB) prev_weapon();
        if (down & PB_RB) next_weapon();
    }
}

static void read_keys(void) {
    unsigned long long now = q2_us();
    int was_map = map_open;
    if (qi.release) { mouse_left = 0; qi.release = 0; }
    int kind, a, b, c;
    while (q2_event(&kind, &a, &b, &c)) {
        if (kind == 'k') q2_key(a, b, now);
        else if (kind == 't') q2_touch(a, b, c, now);
        else if (kind == 'w') q2_wheel(a);
        if (key_map || qi.release) break; // the rest after the map opens or closes, or the release
    }
    if (!key_map) read_pad(now);
    if (map_open != was_map || key_map) { // a stick or a press doesn't carry across the map
        qi.touching = 0; qi.fwd = qi.side = 0; mouse_left = 0; qi.release = 0;
    }
    int drive = mine >= 0, play = !map_open && !key_map;
    if (map_open && !key_map) { // the controller pans the map (map_input's arrow keys)
        hold[0] = pd.fwd < 0 ? 8 : 0; hold[1] = pd.fwd > 0 ? 8 : 0;
        hold[2] = pd.side > 0 ? 8 : 0; hold[3] = pd.side < 0 ? 8 : 0;
        hold[4] = 0;
        fire_held = 0;
        return;
    }
    int fwd = qi.fwd ? qi.fwd : pd.fwd;
    hold[0] = play && fwd < 0 ? 8 : 0;
    hold[1] = play && fwd > 0 ? 8 : 0;
    int side = qi.scheme == SCHEME_STICK ? qi.side : drive && now < qi.steer_until ? qi.steer_dir : 0;
    if (!side) side = pd.side;
    hold[2] = play && side > 0 ? 8 : 0;
    hold[3] = play && side < 0 ? 8 : 0;
    hold[4] = play && drive && (qi.centre || pd.handbrake) ? 8 : 0; // the handbrake
    int pad_recent = pd.used_at && now - pd.used_at < PAD_RECENT_US;
    if (qi.scheme == SCHEME_TAP && play && drive && !qi.touching && !pad_recent) {
        // let go: brake to a halt, whichever way it's moving (gas brakes a reversing car)
        float v = fwd_speed(&cars[mine]);
        if (v > AUTO_BRAKE) hold[1] = 8;
        else if (v < -AUTO_BRAKE) hold[0] = 8;
    }
    fire_held = play && !drive && (qi.centre || pd.fire);
}
