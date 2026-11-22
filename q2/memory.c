// q2a-miami: the Q2's 128 MB is shared with Q2 Pod, and the UEFI build used about 135 MB. Part of
// game/main.c's translation unit. Loading ends here with:
//
//   - textures: most are 256 x 256 with mip chains. Rendering at 250 x 213 never samples a
//     texture's top level up close enough to need 256 texels, so each keeps its chain from 128
//     down and the 256 level is freed (Tex keeps each level's size, so the sampler starts a level
//     lower). The clouds stay whole: main.c's cloud_job reads them at a fixed 256 stride.
//     load_people reads its textures whole, so they shrink after it (q2/loop.c).
//   - the cell map: runs along each row instead of a byte a cell (world.c cell_run)
//   - the fixed-size buffers cut to what the map filled
//   - the terrain fields aren't kept at all (world.c field_cells, field_from).

static void shrink_textures(void) {
    for (int i = 0; i < n_all_tex; i++)
        if (all_tex[i] != t_cloud) tex_drop_top(all_tex[i]);
}

static void cmap_to_runs(void) {
    u32 n = 0;
    for (int y = 0; y < CH; y++) {
        n++;
        for (int x = 1; x < CW; x++) n += cmap[y * CW + x] != cmap[y * CW + x - 1];
    }
    crow = (u32 *)pool((usize)(CH + 1) * 4);
    crx = (u16 *)pool((usize)n * 2);
    crv = (u8 *)pool((usize)n);
    if (!crow || !crx || !crv) return; // the map stays as it is
    u32 k = 0;
    for (int y = 0; y < CH; y++) {
        const u8 *r = cmap + (usize)y * CW;
        crow[y] = k;
        crx[k] = 0; crv[k] = r[0]; k++;
        for (int x = 1; x < CW; x++)
            if (r[x] != r[x - 1]) { crx[k] = (u16)x; crv[k] = r[x]; k++; }
    }
    crow[CH] = k;
#ifdef FIELDCHECK
    long bad = 0;
    for (int y = 0; y < CH; y++)
        for (int x = 0; x < CW; x++) bad += cell_run(x, y) != cmap[y * CW + x];
    q2_lognum("FIELDCHECK cells differing in runs", bad);
#endif
    q2_free(cmap, (usize)CW * CH);
    cmap = 0;
}

static void trim_buffers(void) {
    u32 nr = row_first[GH - 1] + row_n[GH - 1];
    runs = (Run *)q2_trim(runs, RUNS_CAP * sizeof(Run), nr * sizeof(Run));
    walls = (Wall *)q2_trim(walls, WALLS_CAP * sizeof(Wall), (usize)n_walls * sizeof(Wall));
    palms = (Palm *)q2_trim(palms, MAXTREES * sizeof(Palm), (usize)n_palms * sizeof(Palm));
    poles = (Pole *)q2_trim(poles, 20000 * sizeof(Pole), (usize)n_poles * sizeof(Pole));
    signs = (Sign *)q2_trim(signs, 16000 * sizeof(Sign), (usize)n_signs * sizeof(Sign));
}

#ifdef FIELDCHECK
// test/run.sh: the per-tile fields (world.c field_cells, field_from) and the tile flags against the
// UEFI build's whole fields, made here as world.c makes them, for every tile and layer
static void field_check(void) {
    int FW = GW + 1, FH = GH + 1, bad = 0, bad_flags = 0;
    u16 *hp = (u16 *)pool((usize)FW * GH * 2);
    u8 *f = (u8 *)pool((usize)FW * FH);
    u8 *flags = (u8 *)pool((usize)TW * TH);
    static const int wt[4] = {1, 3, 3, 1};
    for (int layer = 0; layer < 4; layer++) {
        for (int y = 0; y < GH; y++)
            for (int x = 0; x < FW; x++) {
                int s = 0;
                for (int i = 0; i < 4; i++) {
                    int cx = x - 2 + i;
                    if (cx < 0 || cx >= GW) continue;
                    int c = cmap[(y * CM) * CW + cx * CM], g = c & 3;
                    int in = layer == 0 ? g != 0 : layer == 1 ? g == G_PARK : layer == 2 ? g == G_SAND : (c & C_LOT) != 0;
                    s += in * wt[i];
                }
                hp[y * FW + x] = (u16)s;
            }
        for (int y = 0; y < FH; y++)
            for (int x = 0; x < FW; x++) {
                int s = 0;
                for (int j = 0; j < 4; j++) {
                    int cy = y - 2 + j;
                    if (cy < 0 || cy >= GH) continue;
                    s += hp[cy * FW + x] * wt[j];
                }
                f[y * FW + x] = (u8)mini(255, s * 4);
            }
        for (int ty = 0; ty < TH; ty++)
            for (int tx = 0; tx < TW; tx++) {
                u8 cells[FT_N * FT_N], tf[FT_M * FT_M];
                field_cells(tx, ty, cells);
                field_from(layer, cells, tf);
                int lo = 255, hi = 0;
                for (int y = ty * TG; y <= ty * TG + TG && y <= GH; y++)
                    for (int x = tx * TG; x <= tx * TG + TG && x <= GW; x++) {
                        int v = f[y * FW + x];
                        lo = mini(lo, v); hi = maxi(hi, v);
                        bad += tf[(y - ty * TG) * FT_M + x - tx * TG] != v;
                    }
                flags[ty * TW + tx] |= (u8)((hi < 128 ? 0 : lo >= 128 ? 1 : 2) << (layer * 2));
            }
    }
    for (int i = 0; i < TW * TH; i++) bad_flags += flags[i] != gtile[i];
    q2_lognum("FIELDCHECK values differing", bad);
    q2_lognum("FIELDCHECK tile flags differing", bad_flags);
    q2_lognum("FIELDCHECK tiles", (long)TW * TH);
}
#else
static void field_check(void) {}
#endif
