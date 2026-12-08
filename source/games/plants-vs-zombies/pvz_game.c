/* SPDX-License-Identifier: GPL-3.0-only */
#include "pvz.h"
#include "pvz_levels.h"

/* ---------- Static plant & zombie databases ---------- */

static const struct pvz_plant_def plant_defs[PL_COUNT] = {
    /* 0  */ { "PEASHOOTER",     "SHOOTS PEAS AT ZOMBIES",         100,  300,  225,  45, SPR_SEED_PEASHOOTER,     SPR_PL_PEASHOOTER_0,     SPR_PL_PEASHOOTER_1,     0, 0 },
    /* 1  */ { "SUNFLOWER",      "PRODUCES EXTRA SUN",              50,  300,  225, 300, SPR_SEED_SUNFLOWER,      SPR_PL_SUNFLOWER_0,      SPR_PL_SUNFLOWER_1,      0, 0 },
    /* 2  */ { "CHERRY BOMB",    "BLOWS UP 3X3 AREA",              150,  300, 1200,  28, SPR_SEED_CHERRY_BOMB,    SPR_PL_CHERRY_BOMB_0,    SPR_PL_CHERRY_BOMB_1,    0, 0 },
    /* 3  */ { "WALL-NUT",       "HARD SHELL BLOCKS ZOMBIES",       50, 4000,  900,   0, SPR_SEED_WALLNUT,        SPR_PL_WALLNUT_0,        SPR_PL_WALLNUT_0,        0, 0 },
    /* 4  */ { "POTATO MINE",    "ARMS THEN EXPLODES ON CONTACT",   25,  300,  900, 390, SPR_SEED_POTATO_MINE,    SPR_PL_POTATO_ARMED_0,   SPR_PL_POTATO_ARMED_1,   0, 0 },
    /* 5  */ { "SNOW PEA",       "FROZEN PEAS SLOW ZOMBIES",       175,  300,  225,  45, SPR_SEED_SNOW_PEA,       SPR_PL_SNOW_PEA_0,       SPR_PL_SNOW_PEA_1,       0, 0 },
    /* 6  */ { "CHOMPER",        "DEVOURS A ZOMBIE WHOLE",         150,  300,  225, 780, SPR_SEED_CHOMPER,        SPR_PL_CHOMPER_0,        SPR_PL_CHOMPER_0,        0, 0 },
    /* 7  */ { "REPEATER",       "FIRES TWO PEAS AT A TIME",       200,  300,  225,  45, SPR_SEED_REPEATER,       SPR_PL_REPEATER_0,       SPR_PL_REPEATER_1,       0, 0 },
    /* 8  */ { "PUFF-SHROOM",    "FREE SHORT RANGE SHOOTER",         0,  300,  225,  45, SPR_SEED_PUFF_SHROOM,    SPR_PL_PUFF_SHROOM_0,    SPR_PL_PUFF_SHROOM_1,    0, 0 },
    /* 9  */ { "SUN-SHROOM",     "SMALL SUN THEN GROWS BIG",        25,  300,  225, 360, SPR_SEED_SUN_SHROOM,     SPR_PL_SUN_SHROOM_S0,    SPR_PL_SUN_SHROOM_S1,    0, 0 },
    /* 10 */ { "FUME-SHROOM",    "FUMES PIERCE SCREEN DOORS",       75,  300,  225,  45, SPR_SEED_FUME_SHROOM,    SPR_PL_FUME_SHROOM_0,    SPR_PL_FUME_SHROOM_1,    0, 0 },
    /* 11 */ { "GRAVE BUSTER",   "REMOVES GRAVESTONES",             75,  300,  225, 110, SPR_SEED_GRAVE_BUSTER,   SPR_PL_GRAVE_BUSTER_0,   SPR_PL_GRAVE_BUSTER_1,   0, 0 },
    /* 12 */ { "HYPNO-SHROOM",   "TURNS ZOMBIE TO YOUR SIDE",       75,  300,  900,   0, SPR_SEED_HYPNO_SHROOM,   SPR_PL_HYPNO_SHROOM_0,   SPR_PL_HYPNO_SHROOM_1,   0, 0 },
    /* 13 */ { "SCAREDY-SHROOM", "LONG RANGE HIDES WHEN CLOSE",     25,  300,  225,  45, SPR_SEED_SCAREDY_SHROOM, SPR_PL_SCAREDY_0,        SPR_PL_SCAREDY_1,        0, 0 },
    /* 14 */ { "ICE-SHROOM",     "FREEZES ALL ZOMBIES ON LAWN",     75,  300, 1200,  22, SPR_SEED_ICE_SHROOM,     SPR_PL_ICE_SHROOM_0,     SPR_PL_ICE_SHROOM_1,     0, 0 },
    /* 15 */ { "DOOM-SHROOM",    "MASSIVE 5X5 BLAST",              125,  300, 1200,  24, SPR_SEED_DOOM_SHROOM,    SPR_PL_DOOM_SHROOM_0,    SPR_PL_DOOM_SHROOM_1,    0, 0 },
    /* 16 */ { "LILY PAD",       "PLANT ON WATER LANES",            25,  300,  225,   0, SPR_SEED_LILY_PAD,       SPR_PL_LILY_PAD_0,       SPR_PL_LILY_PAD_1,       1, 1 },
    /* 17 */ { "SQUASH",         "SMASHES NEARBY ZOMBIES",          50,  300,  900,  15, SPR_SEED_SQUASH,         SPR_PL_SQUASH_0,         SPR_PL_SQUASH_JUMP,      0, 0 },
    /* 18 */ { "THREEPEATER",    "SHOOTS PEAS IN THREE LANES",     325,  300,  225,  45, SPR_SEED_THREEPEATER,    SPR_PL_THREEPEATER_0,    SPR_PL_THREEPEATER_1,    0, 0 },
    /* 19 */ { "TANGLE KELP",    "PULLS WATER ZOMBIE UNDER",        25,  300,  900,   0, SPR_SEED_TANGLE_KELP,    SPR_PL_TANGLE_KELP_0,    SPR_PL_TANGLE_KELP_1,    1, 0 },
    /* 20 */ { "JALAPENO",       "BURNS AN ENTIRE LANE",           125,  300, 1200,  24, SPR_SEED_JALAPENO,       SPR_PL_JALAPENO_0,       SPR_PL_JALAPENO_1,       0, 0 },
    /* 21 */ { "SPIKEWEED",      "POPS TIRES AND HURTS FEET",      100,  300,  225,  24, SPR_SEED_SPIKEWEED,      SPR_PL_SPIKEWEED_0,      SPR_PL_SPIKEWEED_1,      0, 0 },
    /* 22 */ { "TORCHWOOD",      "IGNITES PEAS FOR 2X DAMAGE",     175,  300,  225,   0, SPR_SEED_TORCHWOOD,      SPR_PL_TORCHWOOD_0,      SPR_PL_TORCHWOOD_1,      0, 0 },
    /* 23 */ { "TALL-NUT",       "HEAVY WALL STOPS VAULTERS",      125, 8000,  900,   0, SPR_SEED_TALLNUT,        SPR_PL_TALLNUT_0,        SPR_PL_TALLNUT_0,        0, 0 },
    /* 24 */ { "SEA-SHROOM",     "FREE SHORT RANGE WATER PLANT",     0,  300,  900,  45, SPR_SEED_SEA_SHROOM,     SPR_PL_SEA_SHROOM_0,     SPR_PL_SEA_SHROOM_1,     1, 0 },
    /* 25 */ { "CACTUS",         "SHOOTS SPIKES POPS BALLOONS",    125,  300,  225,  45, SPR_SEED_CACTUS,         SPR_PL_CACTUS_0,         SPR_PL_CACTUS_1,         0, 0 },
    /* 26 */ { "STARFRUIT",      "SHOOTS STARS IN 5 DIRECTIONS",   125,  300,  225,  45, SPR_SEED_STARFRUIT,      SPR_PL_STARFRUIT_0,      SPR_PL_STARFRUIT_1,      0, 0 },
    /* 27 */ { "CABBAGE-PULT",   "HURLS CABBAGES OVER ROOF",       100,  300,  225,  84, SPR_SEED_CABBAGE_PULT,   SPR_PL_CABBAGE_PULT_0,   SPR_PL_CABBAGE_PULT_1,   0, 0 },
    /* 28 */ { "FLOWER POT",     "LETS YOU PLANT ON THE ROOF",      25,  300,  225,   0, SPR_SEED_FLOWER_POT,     SPR_PL_FLOWER_POT_0,     SPR_PL_FLOWER_POT_0,     0, 1 },
    /* 29 */ { "KERNEL-PULT",    "CORN AND STUNNING BUTTER",       100,  300,  225,  84, SPR_SEED_KERNEL_PULT,    SPR_PL_KERNEL_PULT_0,    SPR_PL_KERNEL_PULT_1,    0, 0 },
    /* 30 */ { "MELON-PULT",     "HEAVY SPLASH DAMAGE MELONS",     300,  300,  225,  84, SPR_SEED_MELON_PULT,     SPR_PL_MELON_PULT_0,     SPR_PL_MELON_PULT_1,     0, 0 },
};

/* Zombie flags: bit0=shield, bit1=metal, bit2=aquatic */
static const struct pvz_zombie_def zombie_defs[ZT_COUNT] = {
    /* 0  */ { "ZOMBIE",         "GARDEN VARIETY ZOMBIE",           270,    0,  4,  1, SPR_Z_REGULAR_W0,    SPR_Z_REGULAR_W1,    SPR_Z_REGULAR_EAT,    0 },
    /* 1  */ { "FLAG ZOMBIE",    "LEADS A HUGE WAVE OF ZOMBIES",    270,    0,  6,  1, SPR_Z_FLAG_W0,       SPR_Z_FLAG_W1,       SPR_Z_FLAG_EAT,       0 },
    /* 2  */ { "CONEHEAD",       "TRAFFIC CONE DOUBLES TOUGHNESS",  270,  370,  4,  2, SPR_Z_CONE_W0,       SPR_Z_CONE_W1,       SPR_Z_CONE_EAT,       0 },
    /* 3  */ { "BUCKETHEAD",     "METAL BUCKET HEAVY ARMOR",        270, 1100,  4,  4, SPR_Z_BUCKET_W0,     SPR_Z_BUCKET_W1,     SPR_Z_BUCKET_EAT,     2 },
    /* 4  */ { "SCREEN DOOR",    "SHIELD BLOCKS PEAS NOT FUMES",    270, 1100,  4,  4, SPR_Z_DOOR_W0,       SPR_Z_DOOR_W1,       SPR_Z_DOOR_EAT,       3 },
    /* 5  */ { "DUCKY TUBE",     "FLOATS DOWN POOL LANES",          270,    0,  4,  1, SPR_Z_DUCKY_W0,      SPR_Z_DUCKY_W1,      SPR_Z_DUCKY_EAT,      4 },
    /* 6  */ { "POLE VAULTER",   "VAULTS OVER FIRST PLANT",         500,    0,  8,  2, SPR_Z_POLE_W0,       SPR_Z_POLE_W1,       SPR_Z_POLE_EAT,       0 },
    /* 7  */ { "NEWSPAPER",      "RAGES WHEN PAPER IS DESTROYED",   270,  150,  4,  2, SPR_Z_NEWSPAPER_W0,  SPR_Z_NEWSPAPER_W1,  SPR_Z_NEWSPAPER_EAT,  1 },
    /* 8  */ { "FOOTBALL",       "FAST WITH HEAVY HELMET ARMOR",    270, 1400,  8,  7, SPR_Z_FOOTBALL_W0,   SPR_Z_FOOTBALL_W1,   SPR_Z_FOOTBALL_EAT,   2 },
    /* 9  */ { "DANCING ZOMBIE", "SUMMONS FOUR BACKUP DANCERS",     500,    0,  5,  5, SPR_Z_DANCING_W0,    SPR_Z_DANCING_W1,    SPR_Z_DANCING_EAT,    0 },
    /* 10 */ { "BACKUP DANCER",  "SUMMONED BY DANCING ZOMBIE",      270,    0,  5,  1, SPR_Z_BACKUP_W0,     SPR_Z_BACKUP_W1,     SPR_Z_BACKUP_EAT,     0 },
    /* 11 */ { "SNORKEL ZOMBIE", "SWIMS UNDERWATER DODGING PEAS",   270,    0,  5,  3, SPR_Z_SNORKEL_W0,    SPR_Z_SNORKEL_W1,    SPR_Z_SNORKEL_EAT,    4 },
    /* 12 */ { "JACK IN BOX",    "EXPLODES DESTROYING PLANTS",      500,    0,  7,  3, SPR_Z_JACK_W0,       SPR_Z_JACK_W1,       SPR_Z_JACK_EAT,       2 },
    /* 13 */ { "BALLOON ZOMBIE", "FLIES OVER SHOTS POP WITH CACTUS",270,    0,  6,  2, SPR_Z_BALLOON_W0,    SPR_Z_BALLOON_W1,    SPR_Z_BALLOON_EAT,    0 },
    /* 14 */ { "DIGGER ZOMBIE",  "TUNNELS BEHIND YOUR DEFENSES",    270,  100,  6,  4, SPR_Z_DIGGER_W0,     SPR_Z_DIGGER_W1,     SPR_Z_DIGGER_EAT,     2 },
    /* 15 */ { "POGO ZOMBIE",    "HOPS OVER SHORT PLANTS",          500,    0,  7,  4, SPR_Z_POGO_W0,       SPR_Z_POGO_W1,       SPR_Z_POGO_EAT,       2 },
    /* 16 */ { "LADDER ZOMBIE",  "PLACES LADDER ON WALL-NUTS",      500,  500,  6,  4, SPR_Z_LADDER_W0,     SPR_Z_LADDER_W1,     SPR_Z_LADDER_EAT,     3 },
    /* 17 */ { "CATAPULT",       "HURLS BASKETBALLS AT PLANTS",     850,    0,  4,  5, SPR_Z_CATAPULT_W0,   SPR_Z_CATAPULT_W1,   SPR_Z_CATAPULT_EAT,   2 },
    /* 18 */ { "GARGANTUAR",     "GIANT SMASHES PLANTS THROWS IMP",3000,    0,  3, 10, SPR_Z_GARGANTUAR_W0, SPR_Z_GARGANTUAR_W1, SPR_Z_GARGANTUAR_EAT, 0 },
    /* 19 */ { "IMP",            "TINY FAST ZOMBIE THROWN AHEAD",   270,    0,  9,  1, SPR_Z_IMP_W0,        SPR_Z_IMP_W1,        SPR_Z_IMP_EAT,        0 },
    /* 20 */ { "DR ZOMBOSS",     "GIANT ZOMBOT ROOF BOSS",        10000,    0,  0, 10, SPR_Z_ZOMBOSS_W0,    SPR_Z_ZOMBOSS_W1,    SPR_Z_ZOMBOSS_EAT,    2 },
};

/* ---------- Runtime state ---------- */

static struct eapp_sound *sfx[SFX_COUNT];
static struct eapp_sound *bgm_snd;
static struct pvz_save save;

static int screen = SCR_MAIN_MENU;
static uint32_t tick_count;
static int wheel_accum;

/* Menu / Almanac / Level Select / Seed Chooser / Sounds UI cursors */
static int menu_sel;
static int pause_sel;
static int over_sel;
static int sounds_sel;        /* 0: BGM, 1: BGM VOL, 2: SFX, 3: SFX VOL, 4: BACK */
static int sounds_editing;    /* 1 when wheel adjusts slider on row 1 or 3 */
static int sounds_dirty;      /* 1 when any sound setting changed */
static int sounds_return_scr; /* SCR_MAIN_MENU or SCR_PAUSE */
static int bgm_restart_t;     /* debounce timer to restart BGM at new volume */
static int ls_world;
static int ls_stage;
static int alm_tab;    /* 0 = plants, 1 = zombies */
static int alm_idx;
static int sc_cursor;  /* seed chooser cursor 0..unlocked-1 */

/* Active level state */
static int cur_level_idx;
static const struct pvz_level_def *lvl;
static int num_rows;

static struct pvz_tile grid[PVZ_MAX_ROWS][PVZ_COLS];
static struct pvz_zombie zombies[PVZ_MAX_ZOMBIES];
static struct pvz_proj projs[PVZ_MAX_PROJS];
static struct pvz_sun suns[PVZ_MAX_SUNS];
static struct pvz_mower mowers[PVZ_MAX_ROWS];
static struct pvz_fx fxs[PVZ_MAX_FX];

/* Seed bank & lawn cursor */
static int8_t slots[PVZ_MAX_SLOTS];
static uint16_t slot_cd[PVZ_MAX_SLOTS];
static int slot_count;

enum { UI_LAWN = 0, UI_SEEDBAR = 1 };
static int ui_mode;
static int bar_sel;        /* 0..slot_count (slot_count = Shovel) */
static int armed_slot;     /* -1 = none, 0..slot_count-1 = seed, -2 = Shovel */
static int cur_row, cur_col;

static int sun_points;
static int sky_sun_timer;
static int cur_wave;
static int wave_timer;
static int wave_banner_t;
static char wave_banner_msg[48];
static int ice_flash_t;
static int zomboss_idx;    /* index into zombies[] or -1 */
static int level_done_timer;
static int reward_unlocked;

/* ---------- Small formatting & RNG helpers ---------- */

static uint32_t rng_range(uint32_t max)
{
    return max ? (eapp_random() % max) : 0;
}

static char *fmt_uint(char *dst, uint32_t v)
{
    char tmp[12];
    int n = 0;
    if (v == 0) {
        *dst++ = '0';
        *dst = '\0';
        return dst;
    }
    while (v > 0 && n < 11) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0)
        *dst++ = tmp[--n];
    *dst = '\0';
    return dst;
}

static void fmt_str_cat(char *dst, size_t cap, const char *s)
{
    size_t len = 0;
    while (len < cap && dst[len])
        len++;
    while (len + 1 < cap && *s)
        dst[len++] = *s++;
    if (cap)
        dst[len] = '\0';
}

static void fmt_level_code(char *dst, int idx)
{
    int w = idx / 10 + 1;
    int s = idx % 10 + 1;
    char *p = fmt_uint(dst, (uint32_t)w);
    *p++ = '-';
    fmt_uint(p, (uint32_t)s);
}

static void apply_audio_settings(int restart_bgm_now)
{
    uint32_t svol = save.sfx_on ? ((uint32_t)save.sfx_vol * EAPP_SOUND_VOLUME_MAX) / 10u : 0u;
    for (int i = 0; i < SFX_COUNT; i++) {
        if (sfx[i])
            eapp_sound_set_volume(sfx[i], svol);
    }

    if (!bgm_snd)
        return;

    uint32_t bvol = (save.bgm_on && save.bgm_vol > 0)
                        ? ((uint32_t)save.bgm_vol * EAPP_SOUND_VOLUME_MAX) / 10u
                        : 0u;
    eapp_sound_set_volume(bgm_snd, bvol);

    if (!save.bgm_on || save.bgm_vol == 0) {
        eapp_sound_stop(bgm_snd);
        bgm_restart_t = 0;
    } else if (restart_bgm_now || !eapp_sound_playing(bgm_snd)) {
        eapp_sound_set_play_count(bgm_snd, 0);
        eapp_sound_play(bgm_snd);
        bgm_restart_t = 0;
    } else {
        /* Debounce restart so slider adjustments settle cleanly at new volume */
        bgm_restart_t = 9;
    }
}

static void play_sfx(int id)
{
    if (!save.sfx_on || save.sfx_vol == 0 || id < 0 || id >= SFX_COUNT || !sfx[id])
        return;
    eapp_sound_play(sfx[id]);
}

/* ---------- Persistent save ---------- */

static void save_load(void)
{
    struct pvz_save tmp;
    int got = eapp_data_read("save.bin", &tmp, sizeof(tmp));
    if (got == (int)sizeof(tmp) &&
        (tmp.magic == PVZ_SAVE_MAGIC || tmp.magic == PVZ_SAVE_MAGIC_V1) &&
        tmp.max_level < 50 && tmp.cur_level < 50 &&
        tmp.unlocked_plants >= 1 && tmp.unlocked_plants <= PL_COUNT) {
        save = tmp;
        if (tmp.magic == PVZ_SAVE_MAGIC_V1) {
            save.magic = PVZ_SAVE_MAGIC;
            save.bgm_on = 1;
            save.sfx_vol = 10;
            save.bgm_vol = 6;
        }
        if (save.sfx_vol > 10) save.sfx_vol = 10;
        if (save.bgm_vol > 10) save.bgm_vol = 10;
        return;
    }
    memset(&save, 0, sizeof(save));
    save.magic = PVZ_SAVE_MAGIC;
    save.max_level = 0;
    save.cur_level = 0;
    save.unlocked_plants = 1; /* Start with Peashooter */
    save.adventure_won = 0;
    save.sfx_on = 1;
    save.bgm_on = 1;
    save.sfx_vol = 10;
    save.bgm_vol = 6;
}

static void save_store(void)
{
    save.magic = PVZ_SAVE_MAGIC;
    eapp_data_write("save.bin", &save, sizeof(save));
}

/* ---------- Board geometry helpers ---------- */

static int is_pool_world(int w)
{
    return w == WORLD_POOL || w == WORLD_FOG;
}

static int is_water_row(int w, int r)
{
    return is_pool_world(w) && (r == 2 || r == 3);
}

static int tile_w(void)
{
    return is_pool_world(lvl->world) ? 29 : 30;
}

static int tile_x(int col)
{
    if (is_pool_world(lvl->world))
        return 31 + col * 29;
    if (lvl->world == WORLD_ROOF)
        return 22 + col * 30;
    return 24 + col * 30;
}

static int tile_cx(int col)
{
    return tile_x(col) + tile_w() / 2;
}

static int roof_slope_dy_x(int x)
{
    if (lvl->world != WORLD_ROOF)
        return 0;
    int ridge = 22 + 5 * 30; /* x = 172 */
    if (x >= ridge)
        return 0;
    int dx = ridge - x;
    return (dx * 6) / 30;
}

static int tile_y(int row, int col)
{
    if (is_pool_world(lvl->world)) {
        static const int py[6] = { 36, 68, 104, 136, 170, 200 };
        return py[row];
    }
    if (lvl->world == WORLD_ROOF) {
        int dy = (col < 5) ? (5 - col) * 6 : 0;
        return 26 + row * 36 + dy;
    }
    return 35 + row * 38;
}

static int tile_h(void)
{
    if (is_pool_world(lvl->world))
        return 32;
    if (lvl->world == WORLD_ROOF)
        return 36;
    return 38;
}

static int lane_feet_y(int row, int x)
{
    if (is_pool_world(lvl->world)) {
        static const int py[6] = { 65, 97, 132, 164, 199, 229 };
        return py[row];
    }
    if (lvl->world == WORLD_ROOF)
        return 26 + row * 36 + 32 + roof_slope_dy_x(x);
    return 35 + row * 38 + 34;
}

static int x_to_col(int x)
{
    int x0 = tile_x(0);
    int w = tile_w();
    if (x < x0)
        return -1;
    int c = (x - x0) / w;
    return (c >= 0 && c < PVZ_COLS) ? c : -1;
}

static int row_playable(int r)
{
    return r >= 0 && r < num_rows && ((lvl->active_mask >> r) & 1u);
}

static int first_playable_row(void)
{
    for (int r = 0; r < num_rows; r++)
        if (row_playable(r))
            return r;
    return 0;
}

/* ---------- Entity spawners ---------- */

static void spawn_fx(uint8_t type, uint8_t row, int x, int y, uint8_t dur)
{
    for (int i = 0; i < PVZ_MAX_FX; i++) {
        if (fxs[i].type == FX_NONE) {
            fxs[i].type = type;
            fxs[i].row = row;
            fxs[i].x = (int16_t)x;
            fxs[i].y = (int16_t)y;
            fxs[i].timer = dur;
            fxs[i].max_timer = dur;
            return;
        }
    }
}

static void spawn_sun(int x, int y, int target_y, uint8_t val)
{
    for (int i = 0; i < PVZ_MAX_SUNS; i++) {
        if (!suns[i].active) {
            suns[i].active = 1;
            suns[i].collected = 0;
            suns[i].value = val;
            suns[i].life_t = 360; /* 12s before fade */
            suns[i].x_fp = x << 8;
            suns[i].y_fp = y << 8;
            suns[i].prev_x_fp = suns[i].x_fp;
            suns[i].prev_y_fp = suns[i].y_fp;
            suns[i].target_y = (int16_t)target_y;
            return;
        }
    }
}

static void spawn_proj(uint8_t type, uint8_t row, int x, int y, int vx_fp, int vy_fp,
                       int ay_fp, int target_x, uint8_t dmg)
{
    for (int i = 0; i < PVZ_MAX_PROJS; i++) {
        if (!projs[i].active) {
            projs[i].active = 1;
            projs[i].type = type;
            projs[i].row = row;
            projs[i].dmg = dmg;
            projs[i].x_fp = x << 8;
            projs[i].y_fp = y << 8;
            projs[i].prev_x_fp = projs[i].x_fp;
            projs[i].prev_y_fp = projs[i].y_fp;
            projs[i].vx_fp = (int16_t)vx_fp;
            projs[i].vy_fp = (int16_t)vy_fp;
            projs[i].ay_fp = (int16_t)ay_fp;
            projs[i].target_x = (int16_t)target_x;
            projs[i].pierce_hit = 0;
            return;
        }
    }
}

static int spawn_zombie(uint8_t type, int row, int x)
{
    if (type >= ZT_COUNT)
        return -1;
    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
        if (!zombies[i].active) {
            const struct pvz_zombie_def *zd = &zombie_defs[type];
            struct pvz_zombie *z = &zombies[i];
            memset(z, 0, sizeof(*z));
            z->active = 1;
            z->type = type;
            z->row = (uint8_t)row;
            z->x_fp = x << 8;
            z->prev_x_fp = z->x_fp;
            z->hp = (int16_t)zd->hp;
            z->armor = (int16_t)zd->armor;
            z->max_hp = (int16_t)(zd->hp + zd->armor);
            z->anim_t = (uint8_t)rng_range(30);
            if (type == ZT_BALLOON)
                z->flags |= 0x10; /* airborne */
            if (type == ZT_SNORKEL)
                z->flags |= 0x10; /* submerged */
            if (type == ZT_DIGGER)
                z->flags |= 0x20; /* underground tunneling left */
            if (type == ZT_JACK)
                z->aux_t = (uint16_t)(160 + rng_range(260));
            if (type == ZT_DANCING)
                z->aux_t = 90;
            if (type == ZT_CATAPULT)
                z->aux_t = 75;
            if (type == ZT_ZOMBOSS) {
                z->aux_t = 120;
                zomboss_idx = i;
            }
            return i;
        }
    }
    return -1;
}

/* ---------- Recommended Seed Loadout & Level Start ---------- */

static void build_recommended_loadout(int level_idx)
{
    const struct pvz_level_def *ld = &pvz_levels[level_idx];
    int unlocked = save.unlocked_plants;
    if (unlocked > PL_COUNT)
        unlocked = PL_COUNT;
    slot_count = 0;

    /* Helper lambda via local macro */
    #define TRY_ADD(p) do { \
        if ((p) < unlocked && slot_count < PVZ_MAX_SLOTS) { \
            int dup = 0; \
            for (int _k = 0; _k < slot_count; _k++) if (slots[_k] == (p)) dup = 1; \
            if (!dup) slots[slot_count++] = (int8_t)(p); \
        } \
    } while (0)

    /* If player owns <= 7 plants, equip all of them directly */
    if (unlocked <= PVZ_MAX_SLOTS) {
        for (int p = 0; p < unlocked; p++)
            slots[slot_count++] = (int8_t)p;
        return;
    }

    /* Sun producer */
    if (ld->world == WORLD_NIGHT || ld->world == WORLD_FOG)
        TRY_ADD(PL_SUN_SHROOM);
    TRY_ADD(PL_SUNFLOWER);

    /* World essentials */
    if (is_pool_world(ld->world))
        TRY_ADD(PL_LILY_PAD);
    if (ld->world == WORLD_ROOF)
        TRY_ADD(PL_FLOWER_POT);
    if (ld->graves > 0)
        TRY_ADD(PL_GRAVE_BUSTER);
    if (ld->zombie_mask & (1u << ZT_BALLOON))
        TRY_ADD(PL_CACTUS);

    /* Core offense */
    if (ld->world == WORLD_ROOF) {
        TRY_ADD(PL_MELON_PULT);
        TRY_ADD(PL_KERNEL_PULT);
        TRY_ADD(PL_CABBAGE_PULT);
    } else if (ld->world == WORLD_NIGHT || ld->world == WORLD_FOG) {
        TRY_ADD(PL_PUFF_SHROOM);
        TRY_ADD(PL_FUME_SHROOM);
        TRY_ADD(PL_SCAREDY_SHROOM);
    } else {
        TRY_ADD(PL_REPEATER);
        TRY_ADD(PL_SNOW_PEA);
        TRY_ADD(PL_PEASHOOTER);
    }

    /* Defense & instant kill */
    if (ld->zombie_mask & ((1u << ZT_POLE) | (1u << ZT_POGO)))
        TRY_ADD(PL_TALLNUT);
    TRY_ADD(PL_WALLNUT);
    TRY_ADD(PL_JALAPENO);
    TRY_ADD(PL_CHERRY_BOMB);
    TRY_ADD(PL_ICE_SHROOM);
    TRY_ADD(PL_SQUASH);
    TRY_ADD(PL_POTATO_MINE);
    TRY_ADD(PL_PEASHOOTER);

    #undef TRY_ADD
}

static void start_level_play(void)
{
    lvl = &pvz_levels[cur_level_idx];
    num_rows = is_pool_world(lvl->world) ? 6 : 5;

    /* Load world background */
    int bg = BG_DAY;
    if (lvl->world == WORLD_NIGHT)
        bg = BG_NIGHT;
    else if (lvl->world == WORLD_POOL)
        bg = BG_POOL;
    else if (lvl->world == WORLD_FOG)
        bg = BG_FOG;
    else if (lvl->world == WORLD_ROOF)
        bg = BG_ROOF;
    pvz_gfx_load_bg(bg);

    /* Clear board */
    for (int r = 0; r < PVZ_MAX_ROWS; r++) {
        for (int c = 0; c < PVZ_COLS; c++) {
            memset(&grid[r][c], 0, sizeof(grid[r][c]));
            grid[r][c].base_type = -1;
            grid[r][c].plant_type = -1;
        }
        mowers[r].state = row_playable(r) ? 1 : 0;
        mowers[r].x = 12;
        mowers[r].prev_x = 12;
    }
    memset(zombies, 0, sizeof(zombies));
    memset(projs, 0, sizeof(projs));
    memset(suns, 0, sizeof(suns));
    memset(fxs, 0, sizeof(fxs));
    memset(slot_cd, 0, sizeof(slot_cd));

    /* Pre-place Flower Pots on Roof columns 0..3 (authentic PvZ!) */
    if (lvl->world == WORLD_ROOF) {
        for (int r = 0; r < num_rows; r++) {
            for (int c = 0; c < 4; c++) {
                grid[r][c].base_type = PL_FLOWER_POT;
                grid[r][c].base_hp = (int16_t)plant_defs[PL_FLOWER_POT].hp;
            }
        }
    }

    /* Place gravestones on Night & Fog (right half of lawn, cols 4..8) */
    int graves_left = lvl->graves;
    int tries = 0;
    while (graves_left > 0 && tries < 100) {
        tries++;
        int r = (int)rng_range((uint32_t)num_rows);
        int c = 4 + (int)rng_range(5);
        if (!row_playable(r) || is_water_row(lvl->world, r))
            continue;
        if (grid[r][c].has_grave)
            continue;
        grid[r][c].has_grave = 1;
        graves_left--;
    }

    /* Starting economy & wave pacing */
    sun_points = (cur_level_idx == 0) ? 150 : (cur_level_idx <= 2) ? 75 : 50;
    if (cur_level_idx == 49)
        sun_points = 300; /* Extra starting sun for Zomboss showdown */
    sky_sun_timer = 45;   /* First sky sun arrives at 1.5s */
    cur_wave = 0;
    wave_timer = 540;     /* 18s initial prep time (matches bo.class 540 ticks) */
    wave_banner_t = 75;
    zomboss_idx = -1;
    level_done_timer = 0;
    reward_unlocked = -1;
    ice_flash_t = 0;

    char lcode[8];
    fmt_level_code(lcode, cur_level_idx);
    wave_banner_msg[0] = '\0';
    fmt_str_cat(wave_banner_msg, sizeof(wave_banner_msg), "LEVEL ");
    fmt_str_cat(wave_banner_msg, sizeof(wave_banner_msg), lcode);
    fmt_str_cat(wave_banner_msg, sizeof(wave_banner_msg), " - ");
    fmt_str_cat(wave_banner_msg, sizeof(wave_banner_msg), pvz_world_names[lvl->world]);

    cur_row = first_playable_row();
    cur_col = 1;
    ui_mode = UI_SEEDBAR;
    bar_sel = 0;
    armed_slot = -1;

    /* Spawn Dr. Zomboss immediately on 5-10! */
    if (lvl->zombie_mask & (1u << ZT_ZOMBOSS)) {
        spawn_zombie(ZT_ZOMBOSS, 2, 286);
    }

    screen = SCR_PLAYING;
}

static void begin_level(int level_idx)
{
    cur_level_idx = level_idx;
    build_recommended_loadout(level_idx);
    if (save.unlocked_plants > PVZ_MAX_SLOTS) {
        sc_cursor = 0;
        pvz_gfx_load_bg(BG_MENU);
        screen = SCR_SEED_CHOOSER;
    } else {
        start_level_play();
    }
}

/* ---------- Damage & Combat Helpers ---------- */

static void damage_zombie(struct pvz_zombie *z, int dmg, int bypass_shield, int chill, int freeze)
{
    if (!z->active)
        return;
    const struct pvz_zombie_def *zd = &zombie_defs[z->type];
    z->flash_t = 4;

    if (chill)
        z->chill_t = 240; /* 8s slow */
    if (freeze) {
        z->freeze_t = 105; /* 3.5s stun/freeze */
        if (z->chill_t < 300)
            z->chill_t = 300;
    }

    int rem = dmg;
    if (z->armor > 0 && !(bypass_shield && (zd->flags & 1u))) {
        if (zd->flags & 2u)
            play_sfx(SFX_CLINK);
        else
            play_sfx(SFX_SPLAT);
        if (z->armor >= rem) {
            z->armor = (int16_t)(z->armor - rem);
            rem = 0;
        } else {
            rem -= z->armor;
            z->armor = 0;
        }
        /* Newspaper loses paper -> ENRAGED! */
        if (z->type == ZT_NEWSPAPER && z->armor == 0 && !(z->flags & 0x04)) {
            z->flags |= 0x04;
        }
    } else {
        play_sfx(SFX_SPLAT);
    }

    if (rem > 0) {
        z->hp = (int16_t)(z->hp - rem);
        /* Gargantuar throws Imp at half HP */
        if (z->type == ZT_GARGANTUAR && z->hp > 0 && z->hp <= 1500 && !(z->flags & 0x02)) {
            z->flags |= 0x02;
            int tx = (z->x_fp >> 8) - 85;
            if (tx < tile_x(2))
                tx = tile_x(2);
            spawn_zombie(ZT_IMP, z->row, tx);
        }
        if (z->hp <= 0) {
            z->active = 0;
            if (z->type == ZT_ZOMBOSS) {
                zomboss_idx = -1;
                spawn_fx(FX_DOOM, z->row, z->x_fp >> 8, lane_feet_y(z->row, z->x_fp >> 8) - 24, 30);
                play_sfx(SFX_BOOM);
            }
        }
    }
}

static void explode_area(int row, int col, int radius_rows, int radius_cols, int dmg, uint8_t fx_type)
{
    int cx = tile_cx(col);
    int cy = tile_y(row, col) + tile_h() / 2;
    spawn_fx(fx_type, (uint8_t)row, cx, cy, 24);
    play_sfx(SFX_BOOM);

    int min_x = tile_x(col) - radius_cols * tile_w();
    int max_x = tile_x(col) + (radius_cols + 1) * tile_w();

    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
        struct pvz_zombie *z = &zombies[i];
        if (!z->active || (z->flags & 0x08))
            continue;
        int dr = (int)z->row - row;
        if (dr < 0) dr = -dr;
        if (dr > radius_rows)
            continue;
        int zx = z->x_fp >> 8;
        if (zx >= min_x && zx <= max_x) {
            if (z->type == ZT_ZOMBOSS) {
                damage_zombie(z, 900, 1, 0, 0);
            } else if (z->hp + z->armor <= dmg) {
                z->active = 0;
                spawn_fx(FX_ASH, z->row, zx, lane_feet_y(z->row, zx), 24);
            } else {
                damage_zombie(z, dmg, 1, 0, 0);
            }
        }
    }
}

static int can_plant_at(int ptype, int r, int c)
{
    if (!row_playable(r) || c < 0 || c >= PVZ_COLS)
        return 0;
    struct pvz_tile *t = &grid[r][c];
    const struct pvz_plant_def *pd = &plant_defs[ptype];

    /* Grave Buster only on graves */
    if (ptype == PL_GRAVE_BUSTER)
        return t->has_grave && t->plant_type == -1;
    if (t->has_grave)
        return 0;

    int water = is_water_row(lvl->world, r);

    /* Water tiles */
    if (water) {
        if (ptype == PL_LILY_PAD)
            return t->base_type == -1 && t->plant_type == -1;
        if (pd->aquatic) /* Tangle Kelp, Sea-shroom */
            return t->base_type == -1 && t->plant_type == -1;
        /* Land plants require Lily Pad */
        return t->base_type == PL_LILY_PAD && t->plant_type == -1 && ptype != PL_FLOWER_POT;
    }

    /* Non-water tiles reject aquatic plants */
    if (pd->aquatic)
        return 0;

    /* Roof tiles */
    if (lvl->world == WORLD_ROOF) {
        if (ptype == PL_FLOWER_POT)
            return t->base_type == -1 && t->plant_type == -1;
        if (ptype == PL_SPIKEWEED)
            return 0; /* Spikeweed cannot go on roof pots */
        return t->base_type == PL_FLOWER_POT && t->plant_type == -1;
    }

    /* Normal grass tiles */
    if (ptype == PL_FLOWER_POT)
        return t->base_type == -1 && t->plant_type == -1;
    return t->plant_type == -1;
}

static int try_plant(int slot_idx, int r, int c)
{
    if (slot_idx < 0 || slot_idx >= slot_count)
        return 0;
    int ptype = slots[slot_idx];
    const struct pvz_plant_def *pd = &plant_defs[ptype];
    if (slot_cd[slot_idx] > 0 || sun_points < pd->cost)
        return 0;
    if (!can_plant_at(ptype, r, c))
        return 0;

    struct pvz_tile *t = &grid[r][c];
    sun_points -= pd->cost;
    slot_cd[slot_idx] = pd->recharge_ticks;

    if (pd->is_base) {
        t->base_type = (int8_t)ptype;
        t->base_hp = (int16_t)pd->hp;
    } else {
        t->plant_type = (int8_t)ptype;
        t->hp = (int16_t)pd->hp;
        t->timer = (ptype == PL_SUNFLOWER || ptype == PL_SUN_SHROOM) ? 120 :
                   (ptype == PL_POTATO_MINE) ? (int16_t)pd->fire_ticks :
                   (ptype == PL_CHERRY_BOMB || ptype == PL_JALAPENO ||
                    ptype == PL_ICE_SHROOM || ptype == PL_DOOM_SHROOM ||
                    ptype == PL_GRAVE_BUSTER) ? (int16_t)pd->fire_ticks : 12;
        t->aux = 0;
        t->anim_t = 0;
        t->shoot_flash = 0;
        t->has_ladder = 0;
    }
    play_sfx(SFX_PLANT);
    return 1;
}

static void collect_all_suns(void)
{
    int any = 0;
    for (int i = 0; i < PVZ_MAX_SUNS; i++) {
        if (suns[i].active && !suns[i].collected) {
            suns[i].collected = 1;
            any = 1;
        }
    }
    if (any)
        play_sfx(SFX_SUN);
}

static int collect_sun_near_cursor(void)
{
    int cx = tile_cx(cur_col);
    int cy = tile_y(cur_row, cur_col) + tile_h() / 2;
    int got = 0;
    for (int i = 0; i < PVZ_MAX_SUNS; i++) {
        if (!suns[i].active || suns[i].collected)
            continue;
        int dx = (suns[i].x_fp >> 8) - cx;
        int dy = (suns[i].y_fp >> 8) - cy;
        if (dx * dx + dy * dy <= 34 * 34) {
            suns[i].collected = 1;
            got = 1;
        }
    }
    if (got)
        play_sfx(SFX_SUN);
    return got;
}

/* ---------- Wave Spawner ---------- */

static int pick_row_for_zombie(uint8_t ztype)
{
    int cands[PVZ_MAX_ROWS];
    int n = 0;
    int aquatic = (zombie_defs[ztype].flags & 4u) != 0;
    for (int r = 0; r < num_rows; r++) {
        if (!row_playable(r))
            continue;
        int w = is_water_row(lvl->world, r);
        if (aquatic && !w)
            continue;
        if (!aquatic && w && ztype != ZT_BALLOON)
            continue;
        cands[n++] = r;
    }
    if (n == 0)
        return first_playable_row();
    return cands[rng_range((uint32_t)n)];
}

static uint8_t pick_zombie_for_budget(int budget, int wave_num)
{
    uint8_t pool[ZT_COUNT];
    int n = 0;
    pool[n++] = ZT_REGULAR;
    if (is_pool_world(lvl->world))
        pool[n++] = ZT_DUCKY;

    if (wave_num >= 2) {
        for (int z = 2; z < ZT_COUNT; z++) {
            if (z == ZT_BACKUP || z == ZT_IMP || z == ZT_ZOMBOSS)
                continue;
            if ((lvl->zombie_mask & (1u << z)) && zombie_defs[z].cost <= budget) {
                /* Ease special zombies into early waves */
                if (cur_level_idx < 5 && wave_num < 3 && zombie_defs[z].cost >= 2)
                    continue;
                if (zombie_defs[z].cost >= 5 && wave_num < 4)
                    continue;
                pool[n++] = (uint8_t)z;
            }
        }
    }
    return pool[rng_range((uint32_t)n)];
}

static void trigger_next_wave(void)
{
    cur_wave++;
    int is_final = (cur_wave == lvl->waves);
    int flag_step = (lvl->flags > 0) ? (lvl->waves / lvl->flags) : lvl->waves;
    int is_huge = (cur_level_idx > 0) && (flag_step > 0) && ((cur_wave % flag_step) == 0);

    /* Authentic bo.class wave point scaling: 1 on wave 1, then 1 + (wave-1)/3 */
    int budget = (cur_wave == 1) ? 1 : (1 + (cur_wave - 1) / 3);
    if (cur_level_idx == 0 && is_final)
        budget = 2; /* 1-1 final wave: 1 Flag + 1 Regular */
    if (is_huge)
        budget = (budget * 5 + 1) / 2;

    if (is_huge || (cur_level_idx == 0 && is_final)) {
        wave_banner_t = 90;
        wave_banner_msg[0] = '\0';
        fmt_str_cat(wave_banner_msg, sizeof(wave_banner_msg),
                    is_final ? "FINAL WAVE" : "A HUGE WAVE IS APPROACHING");
        play_sfx(SFX_WAVE);
        /* Lead with Flag Zombie (deducted from budget) */
        int fr = pick_row_for_zombie(ZT_FLAG);
        spawn_zombie(ZT_FLAG, fr, 318);
        if (budget > 0)
            budget--;
    }

    int spawned = 0;
    while (budget > 0 && spawned < 16) {
        uint8_t zt = pick_zombie_for_budget(budget, cur_wave);
        int cost = zombie_defs[zt].cost;
        if (cost < 1) cost = 1;
        budget -= cost;
        int r = pick_row_for_zombie(zt);
        int sx = 316 + (int)rng_range(is_huge ? 42u : 18u);
        spawn_zombie(zt, r, sx);
        spawned++;
    }

    /* Ambush zombies rising from graves on final wave */
    if (is_final && lvl->graves > 0) {
        for (int r = 0; r < num_rows; r++) {
            for (int c = 0; c < PVZ_COLS; c++) {
                if (grid[r][c].has_grave) {
                    spawn_zombie((rng_range(3) == 0) ? ZT_CONE : ZT_REGULAR, r, tile_cx(c));
                }
            }
        }
    }

    /* Next wave timer (19..23s, or 22s after a huge wave) */
    wave_timer = is_huge ? 660 : 570 + (int)rng_range(120);
}

/* ---------- Gameplay Simulation Tick (30 FPS) ---------- */

static int has_zombie_in_lane(int row, int min_x, int max_x, int hit_air, int hit_sub)
{
    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
        struct pvz_zombie *z = &zombies[i];
        if (!z->active || (z->flags & 0x08) || z->row != row)
            continue;
        if ((z->flags & 0x20)) /* underground digger */
            continue;
        if ((z->type == ZT_BALLOON) && (z->flags & 0x10) && !hit_air)
            continue;
        if ((z->type == ZT_SNORKEL) && (z->flags & 0x10) && !hit_sub)
            continue;
        int zx = z->x_fp >> 8;
        if (zx >= min_x && zx <= max_x)
            return i;
    }
    return -1;
}

static void update_plants(void)
{
    for (int r = 0; r < num_rows; r++) {
        for (int c = 0; c < PVZ_COLS; c++) {
            struct pvz_tile *t = &grid[r][c];
            if (t->plant_type < 0)
                continue;
            int pt = t->plant_type;
            const struct pvz_plant_def *pd = &plant_defs[pt];
            int px = tile_cx(c);
            int py = tile_y(r, c) + tile_h() / 2;

            t->anim_t++;
            if (t->shoot_flash > 0)
                t->shoot_flash--;

            switch (pt) {
            case PL_SUNFLOWER:
                if (--t->timer <= 0) {
                    spawn_sun(px + (int)rng_range(12) - 6, py - 10, py + 4, 25);
                    t->timer = (int16_t)pd->fire_ticks;
                }
                break;

            case PL_SUN_SHROOM:
                t->aux++; /* grows into big mushroom after 40s (1200 ticks) */
                if (--t->timer <= 0) {
                    uint8_t val = (t->aux >= 1200) ? 25 : 15;
                    spawn_sun(px + (int)rng_range(10) - 5, py - 8, py + 4, val);
                    t->timer = (int16_t)pd->fire_ticks;
                }
                break;

            case PL_PEASHOOTER:
            case PL_SNOW_PEA:
            case PL_REPEATER:
            case PL_PUFF_SHROOM:
            case PL_SEA_SHROOM:
            case PL_SCAREDY_SHROOM:
            case PL_CACTUS: {
                int max_x = (pt == PL_PUFF_SHROOM || pt == PL_SEA_SHROOM) ? (px + 108) : 322;
                int hit_air = (pt == PL_CACTUS);
                if (pt == PL_SCAREDY_SHROOM) {
                    /* Hide if any zombie within 48 px in adjacent rows */
                    int scared = 0;
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        struct pvz_zombie *z = &zombies[i];
                        if (!z->active || (z->flags & 0x08)) continue;
                        int dr = (int)z->row - r;
                        if (dr < -1 || dr > 1) continue;
                        int dx = (z->x_fp >> 8) - px;
                        if (dx > -30 && dx < 52) { scared = 1; break; }
                    }
                    t->aux = (int16_t)scared;
                    if (scared) break;
                }
                /* Repeater second burst shot */
                if (pt == PL_REPEATER && t->aux > 0) {
                    if (--t->aux == 0) {
                        spawn_proj(PROJ_PEA, (uint8_t)r, px + 8, py - 4, 3 << 8, 0, 0, 0, 20);
                        t->shoot_flash = 6;
                        play_sfx(SFX_SHOOT);
                    }
                }
                if (t->timer > 0) {
                    t->timer--;
                } else if (has_zombie_in_lane(r, px - 6, max_x, hit_air, 0) >= 0) {
                    uint8_t proj_t = (pt == PL_SNOW_PEA) ? PROJ_FROZEN :
                                     (pt == PL_PUFF_SHROOM || pt == PL_SEA_SHROOM || pt == PL_SCAREDY_SHROOM) ? PROJ_SPORE :
                                     PROJ_PEA;
                    spawn_proj(proj_t, (uint8_t)r, px + 8, py - 4, 3 << 8, 0, 0, 0, 20);
                    t->shoot_flash = 7;
                    t->timer = (int16_t)pd->fire_ticks;
                    if (pt == PL_REPEATER)
                        t->aux = 6; /* second pea 0.2s later */
                    play_sfx(SFX_SHOOT);
                }
                break;
            }

            case PL_THREEPEATER:
                if (t->timer > 0) {
                    t->timer--;
                } else {
                    int any = 0;
                    for (int dr = -1; dr <= 1; dr++) {
                        if (row_playable(r + dr) && has_zombie_in_lane(r + dr, px - 4, 322, 0, 0) >= 0)
                            any = 1;
                    }
                    if (any) {
                        for (int dr = -1; dr <= 1; dr++) {
                            if (row_playable(r + dr)) {
                                int ty = tile_y(r + dr, c) + tile_h() / 2 - 4;
                                spawn_proj(PROJ_PEA, (uint8_t)(r + dr), px + 8, ty, 3 << 8, 0, 0, 0, 20);
                            }
                        }
                        t->shoot_flash = 7;
                        t->timer = (int16_t)pd->fire_ticks;
                        play_sfx(SFX_SHOOT);
                    }
                }
                break;

            case PL_FUME_SHROOM:
                if (t->timer > 0) {
                    t->timer--;
                } else if (has_zombie_in_lane(r, px - 4, px + 125, 0, 0) >= 0) {
                    spawn_fx(FX_FUME, (uint8_t)r, px + 46, py - 2, 10);
                    play_sfx(SFX_SHOOT);
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        struct pvz_zombie *z = &zombies[i];
                        if (!z->active || (z->flags & 0x08) || z->row != r) continue;
                        if (z->flags & 0x30) continue;
                        int zx = z->x_fp >> 8;
                        if (zx >= px - 4 && zx <= px + 128)
                            damage_zombie(z, 20, 1, 0, 0);
                    }
                    t->timer = (int16_t)pd->fire_ticks;
                }
                break;

            case PL_STARFRUIT:
                if (t->timer > 0) {
                    t->timer--;
                } else {
                    /* Shoot if any zombie anywhere on screen */
                    int any = 0;
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        if (zombies[i].active && !(zombies[i].flags & 0x08)) {
                            any = 1;
                            break;
                        }
                    }
                    if (any) {
                        static const int svx[5] = { -700, 0, 0, 560, 560 };
                        static const int svy[5] = { 0, -700, 700, -450, 450 };
                        for (int k = 0; k < 5; k++)
                            spawn_proj(PROJ_STAR, (uint8_t)r, px, py - 2, svx[k], svy[k], 0, 0, 20);
                        t->timer = (int16_t)pd->fire_ticks;
                        play_sfx(SFX_SHOOT);
                    }
                }
                break;

            case PL_CABBAGE_PULT:
            case PL_KERNEL_PULT:
            case PL_MELON_PULT:
                if (t->timer > 0) {
                    t->timer--;
                } else {
                    int zi = has_zombie_in_lane(r, px, 322, 0, 1);
                    if (zi >= 0) {
                        int tx = zombies[zi].x_fp >> 8;
                        int dist = tx - px;
                        if (dist < 24) dist = 24;
                        int flight = 24;
                        int vx = (dist << 8) / flight;
                        int ay = 40; /* Q8 gravity */
                        int vy = -(ay * flight) / 2;
                        uint8_t proj_t = PROJ_CABBAGE;
                        uint8_t dmg = 40;
                        if (pt == PL_KERNEL_PULT) {
                            if (rng_range(4) == 0) { proj_t = PROJ_BUTTER; dmg = 40; }
                            else { proj_t = PROJ_KERNEL; dmg = 20; }
                        } else if (pt == PL_MELON_PULT) {
                            proj_t = PROJ_MELON; dmg = 80;
                        }
                        spawn_proj(proj_t, (uint8_t)r, px + 4, py - 10, vx, vy, ay, tx, dmg);
                        t->timer = (int16_t)pd->fire_ticks;
                        play_sfx(SFX_SHOOT);
                    }
                }
                break;

            case PL_CHERRY_BOMB:
                if (--t->timer <= 0) {
                    t->plant_type = -1;
                    explode_area(r, c, 1, 1, 1800, FX_POWIE);
                }
                break;

            case PL_DOOM_SHROOM:
                if (--t->timer <= 0) {
                    t->plant_type = -1;
                    explode_area(r, c, 2, 2, 1800, FX_DOOM);
                }
                break;

            case PL_JALAPENO:
                if (--t->timer <= 0) {
                    t->plant_type = -1;
                    play_sfx(SFX_BOOM);
                    for (int fc = 0; fc < PVZ_COLS; fc++)
                        spawn_fx(FX_FLAME, (uint8_t)r, tile_cx(fc), tile_y(r, fc) + tile_h() / 2, 20);
                    /* Burn entire lane + melt Zomboss iceballs */
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        struct pvz_zombie *z = &zombies[i];
                        if (!z->active || (z->flags & 0x08)) continue;
                        if (z->row == r || z->type == ZT_ZOMBOSS) {
                            if (z->type == ZT_ZOMBOSS)
                                damage_zombie(z, 900, 1, 0, 0);
                            else {
                                z->active = 0;
                                spawn_fx(FX_ASH, z->row, z->x_fp >> 8, lane_feet_y(z->row, z->x_fp >> 8), 22);
                            }
                        }
                    }
                    for (int i = 0; i < PVZ_MAX_PROJS; i++) {
                        if (projs[i].active && projs[i].type == PROJ_ZICEBALL && projs[i].row == r)
                            projs[i].active = 0;
                    }
                }
                break;

            case PL_ICE_SHROOM:
                if (--t->timer <= 0) {
                    t->plant_type = -1;
                    ice_flash_t = 16;
                    play_sfx(SFX_FREEZE);
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        struct pvz_zombie *z = &zombies[i];
                        if (!z->active || (z->flags & 0x08)) continue;
                        damage_zombie(z, 20, 1, 1, 1);
                    }
                    /* Extinguish Zomboss fireballs */
                    for (int i = 0; i < PVZ_MAX_PROJS; i++) {
                        if (projs[i].active && projs[i].type == PROJ_ZFIREBALL)
                            projs[i].active = 0;
                    }
                }
                break;

            case PL_POTATO_MINE:
                if (t->aux == 0) {
                    if (--t->timer <= 0)
                        t->aux = 1; /* Armed! */
                } else {
                    int zi = has_zombie_in_lane(r, px - 14, px + 14, 0, 0);
                    if (zi >= 0) {
                        t->plant_type = -1;
                        explode_area(r, c, 0, 1, 1800, FX_SPUDOW);
                    }
                }
                break;

            case PL_SQUASH: {
                int zi = has_zombie_in_lane(r, px - 22, px + 26, 0, 1);
                if (zi >= 0) {
                    t->aux = 1;
                    if (--t->timer <= 0) {
                        int tx = zombies[zi].x_fp >> 8;
                        int tc = x_to_col(tx);
                        if (tc < 0) tc = c;
                        t->plant_type = -1;
                        explode_area(r, tc, 0, 0, 1800, FX_POWIE);
                    }
                }
                break;
            }

            case PL_TANGLE_KELP: {
                int zi = has_zombie_in_lane(r, px - 16, px + 18, 0, 1);
                if (zi >= 0 && zombies[zi].type != ZT_ZOMBOSS) {
                    zombies[zi].active = 0;
                    t->plant_type = -1;
                    play_sfx(SFX_CHOMP);
                }
                break;
            }

            case PL_CHOMPER:
                if (t->aux > 0) {
                    if (--t->aux == 0)
                        t->timer = 0;
                } else {
                    int zi = has_zombie_in_lane(r, px - 8, px + 34, 0, 0);
                    if (zi >= 0) {
                        struct pvz_zombie *z = &zombies[zi];
                        if (z->type == ZT_GARGANTUAR || z->type == ZT_ZOMBOSS) {
                            if (t->timer <= 0) {
                                damage_zombie(z, 60, 1, 0, 0);
                                t->timer = 45;
                                t->shoot_flash = 8;
                                play_sfx(SFX_CHOMP);
                            } else {
                                t->timer--;
                            }
                        } else {
                            z->active = 0;
                            t->aux = (int16_t)pd->fire_ticks;
                            t->shoot_flash = 10;
                            play_sfx(SFX_CHOMP);
                        }
                    }
                }
                break;

            case PL_SPIKEWEED:
                if (t->timer > 0) {
                    t->timer--;
                } else {
                    int hit = 0;
                    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
                        struct pvz_zombie *z = &zombies[i];
                        if (!z->active || (z->flags & 0x08) || z->row != r) continue;
                        if (z->flags & 0x30) continue;
                        int zx = z->x_fp >> 8;
                        if (zx >= px - 15 && zx <= px + 15) {
                            if (z->type == ZT_CATAPULT) {
                                z->active = 0; /* Pops Catapult tires! */
                                t->plant_type = -1;
                                play_sfx(SFX_BOOM);
                                break;
                            }
                            damage_zombie(z, 20, 1, 0, 0);
                            hit = 1;
                        }
                    }
                    if (hit)
                        t->timer = (int16_t)pd->fire_ticks;
                }
                break;

            case PL_GRAVE_BUSTER:
                if (--t->timer <= 0) {
                    t->has_grave = 0;
                    t->plant_type = -1;
                    play_sfx(SFX_SHOVEL);
                }
                break;

            default:
                break;
            }
        }
    }
}

static void update_projectiles(void)
{
    for (int i = 0; i < PVZ_MAX_PROJS; i++) {
        struct pvz_proj *p = &projs[i];
        if (!p->active)
            continue;
        p->x_fp += p->vx_fp;
        p->y_fp += p->vy_fp;
        p->vy_fp = (int16_t)(p->vy_fp + p->ay_fp);

        int px = p->x_fp >> 8;
        int py = p->y_fp >> 8;
        if (px < -16 || px > PVZ_SCR_W + 16 || py < -30 || py > PVZ_SCR_H + 20) {
            p->active = 0;
            continue;
        }

        /* Enemy projectiles: Catapult basketball, Zomboss Fireball / Iceball */
        if (p->type == PROJ_BASKETBALL) {
            if (px <= p->target_x && p->vy_fp >= 0) {
                int c = x_to_col(p->target_x);
                if (c >= 0) {
                    struct pvz_tile *t = &grid[p->row][c];
                    if (t->plant_type >= 0) {
                        t->hp = (int16_t)(t->hp - p->dmg);
                        play_sfx(SFX_SPLAT);
                        if (t->hp <= 0) t->plant_type = -1;
                    } else if (t->base_type >= 0) {
                        t->base_hp = (int16_t)(t->base_hp - p->dmg);
                        if (t->base_hp <= 0) t->base_type = -1;
                    }
                }
                p->active = 0;
            }
            continue;
        }
        if (p->type == PROJ_ZFIREBALL || p->type == PROJ_ZICEBALL) {
            int c = x_to_col(px);
            if (c >= 0) {
                struct pvz_tile *t = &grid[p->row][c];
                if (t->plant_type >= 0) {
                    t->plant_type = -1;
                    play_sfx(SFX_BOOM);
                }
            }
            continue;
        }

        /* Torchwood ignites passing peas! */
        if (p->type == PROJ_PEA || p->type == PROJ_FROZEN) {
            int c = x_to_col(px);
            if (c >= 0 && grid[p->row][c].plant_type == PL_TORCHWOOD && p->pierce_hit != (uint8_t)(c + 1)) {
                p->pierce_hit = (uint8_t)(c + 1);
                if (p->type == PROJ_FROZEN) {
                    p->type = PROJ_PEA;
                } else {
                    p->type = PROJ_FIRE;
                    p->dmg = 40;
                }
            }
        }

        /* Lobbed shots land at target_x (or hit Zomboss) */
        int is_lob = (p->type == PROJ_CABBAGE || p->type == PROJ_KERNEL ||
                      p->type == PROJ_BUTTER || p->type == PROJ_MELON);
        if (is_lob) {
            if (px >= p->target_x - 8 && p->vy_fp >= 0) {
                /* Hit closest zombie in lane near target_x */
                int best = -1, best_d = 32;
                for (int zi = 0; zi < PVZ_MAX_ZOMBIES; zi++) {
                    struct pvz_zombie *z = &zombies[zi];
                    if (!z->active || (z->flags & 0x08)) continue;
                    if (z->row != p->row && z->type != ZT_ZOMBOSS) continue;
                    int d = (z->x_fp >> 8) - px;
                    if (d < 0) d = -d;
                    if (d < best_d) { best_d = d; best = zi; }
                }
                if (best >= 0) {
                    damage_zombie(&zombies[best], p->dmg, 1, 0, p->type == PROJ_BUTTER);
                    if (p->type == PROJ_MELON) {
                        /* 3x3 splash damage */
                        for (int zi = 0; zi < PVZ_MAX_ZOMBIES; zi++) {
                            struct pvz_zombie *z = &zombies[zi];
                            if (!z->active || zi == best || (z->flags & 0x08)) continue;
                            int dr = (int)z->row - (int)p->row;
                            if (dr < -1 || dr > 1) continue;
                            int dx = (z->x_fp >> 8) - px;
                            if (dx >= -36 && dx <= 36)
                                damage_zombie(z, 26, 1, 0, 0);
                        }
                    }
                }
                p->active = 0;
            }
            continue;
        }

        /* Straight / Star projectile collision */
        for (int zi = 0; zi < PVZ_MAX_ZOMBIES; zi++) {
            struct pvz_zombie *z = &zombies[zi];
            if (!z->active || (z->flags & 0x08)) continue;
            if (z->flags & 0x20) continue; /* underground digger */
            if (z->type == ZT_SNORKEL && (z->flags & 0x10)) continue; /* submerged */
            if (z->type == ZT_BALLOON && (z->flags & 0x10)) {
                /* Only Cactus/Star pops Balloon; for simplicity Star & Cactus-fired peas pop balloons */
                if (p->type != PROJ_STAR && p->type != PROJ_PEA) continue;
                /* Check if fired by Cactus or Star — allow Cactus lane check */
                int has_cactus = 0;
                for (int cc = 0; cc < PVZ_COLS; cc++)
                    if (grid[z->row][cc].plant_type == PL_CACTUS) has_cactus = 1;
                if (p->type != PROJ_STAR && !has_cactus) continue;
            }

            int zx = z->x_fp >> 8;
            int zy = lane_feet_y(z->row, zx) - 16;
            int hit_y = (p->type == PROJ_STAR) ? (py >= zy - 16 && py <= zy + 16) : (z->row == p->row || z->type == ZT_ZOMBOSS);
            int rad_x = (z->type == ZT_ZOMBOSS) ? 28 : 13;
            if (hit_y && px >= zx - rad_x && px <= zx + rad_x) {
                if (z->type == ZT_BALLOON && (z->flags & 0x10)) {
                    z->flags &= (uint8_t)~0x10; /* Pop balloon! Falls to ground */
                }
                if (p->type == PROJ_FIRE) {
                    z->chill_t = 0;
                    z->freeze_t = 0;
                    damage_zombie(z, p->dmg, 0, 0, 0);
                    /* Small fire pea splash */
                    for (int k = 0; k < PVZ_MAX_ZOMBIES; k++) {
                        if (k == zi || !zombies[k].active || (zombies[k].flags & 0x08)) continue;
                        if (zombies[k].row == z->row) {
                            int dx = (zombies[k].x_fp >> 8) - zx;
                            if (dx >= -24 && dx <= 24)
                                damage_zombie(&zombies[k], 20, 0, 0, 0);
                        }
                    }
                } else {
                    damage_zombie(z, p->dmg, 0, p->type == PROJ_FROZEN, 0);
                }
                p->active = 0;
                break;
            }
        }
    }
}

static void update_zombies(void)
{
    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
        struct pvz_zombie *z = &zombies[i];
        if (!z->active)
            continue;
        const struct pvz_zombie_def *zd = &zombie_defs[z->type];

        if (z->flash_t > 0) z->flash_t--;
        if (z->chill_t > 0) z->chill_t--;
        if (z->freeze_t > 0) {
            z->freeze_t--;
            continue;
        }
        z->anim_t++;

        /* Dr. Zomboss boss AI (5-10) */
        if (z->type == ZT_ZOMBOSS) {
            if (z->aux_t > 0) {
                z->aux_t--;
            } else {
                int act = (int)rng_range(3);
                int r = (int)rng_range((uint32_t)num_rows);
                z->row = (uint8_t)r;
                if (act == 0) {
                    /* Fireball or Iceball rolling across lane */
                    uint8_t bt = (rng_range(2) == 0) ? PROJ_ZFIREBALL : PROJ_ZICEBALL;
                    spawn_proj(bt, (uint8_t)r, 278, lane_feet_y(r, 278) - 16, -(2 << 8), 0, 0, 0, 99);
                    play_sfx(SFX_BOOM);
                } else {
                    /* Summon reinforcement zombie */
                    static const uint8_t boss_z[5] = { ZT_CONE, ZT_BUCKET, ZT_LADDER, ZT_POGO, ZT_FOOTBALL };
                    spawn_zombie(boss_z[rng_range(5)], r, 286);
                }
                z->aux_t = 140;
            }
            continue;
        }

        /* Hypnotized zombie walks RIGHT and fights enemy zombies */
        if (z->flags & 0x08) {
            int fighting = 0;
            int zx = z->x_fp >> 8;
            for (int k = 0; k < PVZ_MAX_ZOMBIES; k++) {
                struct pvz_zombie *e = &zombies[k];
                if (!e->active || (e->flags & 0x08) || e->row != z->row) continue;
                int ex = e->x_fp >> 8;
                if (ex >= zx - 6 && ex <= zx + 18) {
                    fighting = 1;
                    if ((z->anim_t % 15) == 0) {
                        damage_zombie(e, 35, 0, 0, 0);
                        z->hp = (int16_t)(z->hp - 25);
                        if (z->hp <= 0) z->active = 0;
                    }
                    break;
                }
            }
            if (!fighting && z->active) {
                z->x_fp += ((int32_t)zd->speed << 4);
                if ((z->x_fp >> 8) > PVZ_SCR_W + 16)
                    z->active = 0;
            }
            continue;
        }

        /* Special zombie behaviors */
        int zx = z->x_fp >> 8;

        /* Digger tunnels rapidly to left edge then pops out walking right! */
        if (z->type == ZT_DIGGER && (z->flags & 0x20)) {
            z->x_fp -= (12 << 4);
            if ((z->x_fp >> 8) <= tile_x(0) + 4) {
                z->flags &= (uint8_t)~0x20;
                z->flags |= 0x04; /* surfaced, walking right */
            }
            continue;
        }

        /* Dancing zombie summons Backup Dancers */
        if (z->type == ZT_DANCING && zx < 275) {
            if (z->aux_t > 0) {
                z->aux_t--;
            } else {
                z->aux_t = 240;
                int offs[4][2] = { {0, -28}, {0, 28}, {-1, 0}, {1, 0} };
                for (int k = 0; k < 4; k++) {
                    int nr = (int)z->row + offs[k][0];
                    if (row_playable(nr) && !is_water_row(lvl->world, nr))
                        spawn_zombie(ZT_BACKUP, nr, zx + offs[k][1]);
                }
            }
        }

        /* Jack-in-the-Box explosion countdown */
        if (z->type == ZT_JACK && zx < 275) {
            if (z->aux_t > 0) {
                z->aux_t--;
            } else {
                int jc = x_to_col(zx);
                if (jc < 0) jc = 4;
                spawn_fx(FX_POWIE, z->row, zx, lane_feet_y(z->row, zx) - 16, 22);
                play_sfx(SFX_BOOM);
                for (int dr = -1; dr <= 1; dr++) {
                    int nr = (int)z->row + dr;
                    if (nr < 0 || nr >= num_rows) continue;
                    for (int dc = -1; dc <= 1; dc++) {
                        int nc = jc + dc;
                        if (nc >= 0 && nc < PVZ_COLS)
                            grid[nr][nc].plant_type = -1;
                    }
                }
                z->active = 0;
                continue;
            }
        }

        /* Catapult stops at right edge and hurls basketballs */
        if (z->type == ZT_CATAPULT && zx <= 278) {
            int target_c = -1;
            for (int c = 0; c < PVZ_COLS; c++) {
                if (grid[z->row][c].plant_type >= 0) { target_c = c; break; }
            }
            if (target_c >= 0) {
                if (z->aux_t > 0) {
                    z->aux_t--;
                } else {
                    int tx = tile_cx(target_c);
                    int flight = 28;
                    int vx = ((tx - zx) << 8) / flight;
                    int ay = 36;
                    int vy = -(ay * flight) / 2;
                    spawn_proj(PROJ_BASKETBALL, z->row, zx - 6, lane_feet_y(z->row, zx) - 24,
                               vx, vy, ay, tx, 75);
                    z->aux_t = 85;
                }
                continue;
            }
        }

        /* Movement direction (+1 if surfaced Digger, else -1) */
        int dir = (z->type == ZT_DIGGER && (z->flags & 0x04)) ? 1 : -1;
        int col = x_to_col(zx);

        /* Check tile plant collision (Balloon flies over!) */
        z->flags &= (uint8_t)~0x01; /* clear eating bit */
        if (col >= 0 && !(z->type == ZT_BALLOON && (z->flags & 0x10))) {
            struct pvz_tile *t = &grid[z->row][col];
            int has_target = (t->plant_type >= 0 && t->plant_type != PL_SPIKEWEED) ||
                             (t->plant_type < 0 && t->base_type >= 0);

            if (has_target && !t->has_ladder) {
                /* Pole Vaulter jumps over first non-Tall-nut plant */
                if (z->type == ZT_POLE && !(z->flags & 0x02)) {
                    z->flags |= 0x02;
                    if (t->plant_type != PL_TALLNUT) {
                        z->x_fp -= (tile_w() + 4) << 8;
                        continue;
                    }
                }
                /* Pogo hops over non-Tall-nut plants */
                if (z->type == ZT_POGO && !(z->flags & 0x02)) {
                    if (t->plant_type == PL_TALLNUT) {
                        z->flags |= 0x02; /* loses pogo! */
                    } else {
                        z->x_fp -= (tile_w() + 4) << 8;
                        continue;
                    }
                }
                /* Ladder places ladder on Wall-nut / Tall-nut */
                if (z->type == ZT_LADDER && z->armor > 0 &&
                    (t->plant_type == PL_WALLNUT || t->plant_type == PL_TALLNUT)) {
                    t->has_ladder = 1;
                    z->armor = 0;
                    z->x_fp -= (tile_w() + 2) << 8;
                    continue;
                }

                /* Snorkel surfaces to eat */
                if (z->type == ZT_SNORKEL)
                    z->flags &= (uint8_t)~0x10;

                /* Eat plant! */
                z->flags |= 0x01;
                int bite_iv = z->chill_t ? 24 : 12;
                if ((z->anim_t % bite_iv) == 0) {
                    int bite_dmg = (z->type == ZT_GARGANTUAR) ? 5000 : 35;
                    play_sfx(SFX_CHOMP);
                    if (t->plant_type >= 0) {
                        if (t->plant_type == PL_HYPNO_SHROOM && z->type != ZT_GARGANTUAR) {
                            t->plant_type = -1;
                            z->flags |= 0x08; /* Hypnotized! */
                            continue;
                        }
                        t->hp = (int16_t)(t->hp - bite_dmg);
                        if (t->hp <= 0) {
                            t->plant_type = -1;
                            t->has_ladder = 0;
                        }
                    } else if (t->base_type >= 0) {
                        t->base_hp = (int16_t)(t->base_hp - bite_dmg);
                        if (t->base_hp <= 0)
                            t->base_type = -1;
                    }
                }
                continue;
            }
        }

        /* Re-submerge Snorkel when swimming past plants */
        if (z->type == ZT_SNORKEL && is_water_row(lvl->world, z->row))
            z->flags |= 0x10;

        /* Walk forward */
        int spd = zd->speed;
        if (z->type == ZT_POLE && (z->flags & 0x02))
            spd = 4; /* slower after vaulting */
        if (z->type == ZT_NEWSPAPER && (z->flags & 0x04))
            spd = 9; /* enraged sprint! */
        if (z->chill_t > 0)
            spd = (spd + 1) / 2;

        z->x_fp += dir * (spd * 12);

        /* Surfaced Digger walks off right side */
        if (dir > 0 && (z->x_fp >> 8) > PVZ_SCR_W + 16) {
            z->active = 0;
            continue;
        }

        /* Reached house / Lawn Mower trigger! */
        if (dir < 0 && (z->x_fp >> 8) <= tile_x(0) - 6) {
            if (mowers[z->row].state == 1) {
                mowers[z->row].state = 2;
                play_sfx(SFX_MOWER);
            } else if ((z->x_fp >> 8) <= 2) {
                /* Zombies ate your brains! */
                play_sfx(SFX_LOSE);
                over_sel = 0;
                screen = SCR_GAME_OVER;
                return;
            }
        }
    }
}

static void update_mowers_suns_fx(void)
{
    /* Rolling Lawn Mowers */
    for (int r = 0; r < num_rows; r++) {
        if (mowers[r].state != 2)
            continue;
        mowers[r].x = (int16_t)(mowers[r].x + 5);
        for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
            struct pvz_zombie *z = &zombies[i];
            if (!z->active || (z->flags & 0x08) || z->row != r || z->type == ZT_ZOMBOSS)
                continue;
            int zx = z->x_fp >> 8;
            if (zx >= mowers[r].x - 12 && zx <= mowers[r].x + 18)
                z->active = 0;
        }
        if (mowers[r].x > PVZ_SCR_W + 24)
            mowers[r].state = 0;
    }

    /* Sun orbs */
    for (int i = 0; i < PVZ_MAX_SUNS; i++) {
        struct pvz_sun *s = &suns[i];
        if (!s->active)
            continue;
        if (s->collected) {
            int tx = 20 << 8;
            int ty = 14 << 8;
            s->x_fp += (tx - s->x_fp) / 4;
            s->y_fp += (ty - s->y_fp) / 4;
            if ((s->x_fp >> 8) <= 26 && (s->y_fp >> 8) <= 22) {
                sun_points += s->value;
                if (sun_points > 9990)
                    sun_points = 9990;
                s->active = 0;
            }
        } else {
            if ((s->y_fp >> 8) < s->target_y)
                s->y_fp += 180; /* gentle fall */
            if (--s->life_t == 0)
                s->active = 0;
        }
    }

    /* Effects */
    for (int i = 0; i < PVZ_MAX_FX; i++) {
        if (fxs[i].type != FX_NONE) {
            if (--fxs[i].timer == 0)
                fxs[i].type = FX_NONE;
        }
    }
}

static void update_playing(void)
{
    if (ice_flash_t > 0) ice_flash_t--;
    if (wave_banner_t > 0) wave_banner_t--;

    /* Recharge seed cooldowns */
    for (int i = 0; i < slot_count; i++) {
        if (slot_cd[i] > 0)
            slot_cd[i]--;
    }

    /* Sky sun on Day, Pool, and Roof */
    if (lvl->world == WORLD_DAY || lvl->world == WORLD_POOL || lvl->world == WORLD_ROOF) {
        if (--sky_sun_timer <= 0) {
            int sx = 45 + (int)rng_range(230);
            int sy = 70 + (int)rng_range(135);
            spawn_sun(sx, 28, sy, 25);
            sky_sun_timer = 210; /* 7s */
        }
    }

    update_plants();
    update_projectiles();
    update_zombies();
    if (screen != SCR_PLAYING)
        return;
    update_mowers_suns_fx();

    /* Count remaining hostile zombies */
    int alive = 0;
    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
        if (zombies[i].active && !(zombies[i].flags & 0x08))
            alive++;
    }

    /* Wave advancement & victory check */
    if (cur_wave < lvl->waves) {
        wave_timer--;
        /* Speed up next wave if board is completely clear after wave 1 */
        if (cur_wave > 0 && alive == 0 && wave_timer > 90)
            wave_timer = 90;
        if (wave_timer <= 0)
            trigger_next_wave();
    } else if (alive == 0 && zomboss_idx < 0) {
        if (++level_done_timer >= 45) {
            /* Level complete! */
            reward_unlocked = -1;
            if (lvl->reward_plant >= 0 && save.unlocked_plants <= (uint8_t)lvl->reward_plant) {
                save.unlocked_plants = (uint8_t)(lvl->reward_plant + 1);
                reward_unlocked = lvl->reward_plant;
            }
            if (cur_level_idx + 1 < 50) {
                if (save.max_level < (uint8_t)(cur_level_idx + 1))
                    save.max_level = (uint8_t)(cur_level_idx + 1);
                save.cur_level = (uint8_t)(cur_level_idx + 1);
            } else {
                save.adventure_won = 1;
                save.unlocked_plants = PL_COUNT;
            }
            save_store();
            play_sfx(SFX_WIN);
            screen = SCR_LEVEL_WIN;
        }
    }
}

/* ---------- Input Handling (Click Wheel + 5 Buttons) ---------- */

static void clamp_step(int *val, int dir, int lo, int hi, int with_sfx)
{
    int nv = *val + dir;
    if (nv < lo) nv = lo;
    if (nv > hi) nv = hi;
    if (nv != *val) {
        *val = nv;
        if (with_sfx)
            play_sfx(SFX_CLICK);
    }
}

static void move_lawn_cursor_linear(int delta)
{
    int idx = cur_row * PVZ_COLS + cur_col;
    int total = num_rows * PVZ_COLS;
    int step = (delta >= 0) ? 1 : -1;
    int steps = (delta >= 0) ? delta : -delta;
    for (int s = 0; s < steps; s++) {
        int next = idx + step;
        while (next >= 0 && next < total) {
            int r = next / PVZ_COLS;
            int c = next % PVZ_COLS;
            if (row_playable(r)) {
                idx = next;
                cur_row = r;
                cur_col = c;
                break;
            }
            next += step;
        }
    }
}

static void move_lawn_row(int dr)
{
    int r = cur_row + dr;
    while (r >= 0 && r < num_rows) {
        if (row_playable(r)) {
            cur_row = r;
            return;
        }
        r += dr;
    }
}

static void on_scroll_step(int dir)
{
    switch (screen) {
    case SCR_MAIN_MENU:
        clamp_step(&menu_sel, dir, 0, 4, 1);
        break;

    case SCR_LEVEL_SELECT: {
        int flat = ls_world * 10 + ls_stage;
        clamp_step(&flat, dir, 0, 49, 1);
        ls_world = flat / 10;
        ls_stage = flat % 10;
        break;
    }

    case SCR_ALMANAC: {
        int lim = (alm_tab == 0) ? PL_COUNT : ZT_COUNT;
        clamp_step(&alm_idx, dir, 0, lim - 1, 1);
        break;
    }

    case SCR_SEED_CHOOSER: {
        int lim = save.unlocked_plants;
        if (lim < 1) lim = 1;
        clamp_step(&sc_cursor, dir, 0, lim - 1, 1);
        break;
    }

    case SCR_PLAYING:
        if (ui_mode == UI_SEEDBAR) {
            clamp_step(&bar_sel, dir, 0, slot_count, 1);
        } else {
            move_lawn_cursor_linear(dir);
        }
        break;

    case SCR_PAUSE:
        clamp_step(&pause_sel, dir, 0, 3, 1);
        break;

    case SCR_SOUNDS:
        if (sounds_editing && sounds_sel == 1) {
            int v = save.bgm_vol;
            clamp_step(&v, dir, 0, 10, 0);
            if (v != save.bgm_vol) {
                save.bgm_vol = (uint8_t)v;
                sounds_dirty = 1;
                apply_audio_settings(0);
            }
        } else if (sounds_editing && sounds_sel == 3) {
            int v = save.sfx_vol;
            clamp_step(&v, dir, 0, 10, 0);
            if (v != save.sfx_vol) {
                save.sfx_vol = (uint8_t)v;
                sounds_dirty = 1;
                apply_audio_settings(0);
                play_sfx(SFX_CLICK);
            }
        } else {
            clamp_step(&sounds_sel, dir, 0, 4, 1);
        }
        break;

    case SCR_GAME_OVER:
        clamp_step(&over_sel, dir, 0, 1, 1);
        break;

    default:
        break;
    }
}

void pvz_on_wheel(const struct eapp_wheel *wheel)
{
    if (!wheel || wheel->delta == 0)
        return;
    wheel_accum += wheel->delta;
    const int thresh = 3;
    while (wheel_accum >= thresh) {
        wheel_accum -= thresh;
        on_scroll_step(1);
    }
    while (wheel_accum <= -thresh) {
        wheel_accum += thresh;
        on_scroll_step(-1);
    }
}

void pvz_on_button(uint8_t button, uint8_t type)
{
    if (type != EAPP_INPUT_PRESS)
        return;

    switch (screen) {
    case SCR_MAIN_MENU:
        if (button == EAPP_BUTTON_NEXT) {
            on_scroll_step(1);
        } else if (button == EAPP_BUTTON_PREVIOUS) {
            on_scroll_step(-1);
        } else if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            play_sfx(SFX_CLICK);
            if (menu_sel == 0) {
                begin_level(save.cur_level);
            } else if (menu_sel == 1) {
                ls_world = save.cur_level / 10;
                ls_stage = save.cur_level % 10;
                screen = SCR_LEVEL_SELECT;
            } else if (menu_sel == 2) {
                alm_tab = 0;
                alm_idx = 0;
                screen = SCR_ALMANAC;
            } else if (menu_sel == 3) {
                sounds_return_scr = SCR_MAIN_MENU;
                sounds_sel = 0;
                sounds_editing = 0;
                sounds_dirty = 0;
                screen = SCR_SOUNDS;
            } else if (menu_sel == 4) {
                eapp_request_exit();
            }
        } else if (button == EAPP_BUTTON_MENU) {
            eapp_request_exit();
        }
        break;

    case SCR_LEVEL_SELECT:
        if (button == EAPP_BUTTON_NEXT) {
            clamp_step(&ls_world, 1, 0, WORLD_COUNT - 1, 1);
        } else if (button == EAPP_BUTTON_PREVIOUS) {
            clamp_step(&ls_world, -1, 0, WORLD_COUNT - 1, 1);
        } else if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            int idx = ls_world * 10 + ls_stage;
            if (idx <= save.max_level) {
                play_sfx(SFX_CLICK);
                begin_level(idx);
            }
        } else if (button == EAPP_BUTTON_MENU) {
            play_sfx(SFX_CLICK);
            pvz_gfx_load_bg(BG_MENU);
            screen = SCR_MAIN_MENU;
        }
        break;

    case SCR_ALMANAC:
        if (button == EAPP_BUTTON_NEXT || button == EAPP_BUTTON_PREVIOUS || button == EAPP_BUTTON_PLAY) {
            alm_tab ^= 1;
            alm_idx = 0;
            play_sfx(SFX_CLICK);
        } else if (button == EAPP_BUTTON_MENU || button == EAPP_BUTTON_CENTER) {
            play_sfx(SFX_CLICK);
            screen = SCR_MAIN_MENU;
        }
        break;

    case SCR_SEED_CHOOSER:
        if (button == EAPP_BUTTON_NEXT) {
            on_scroll_step(1);
        } else if (button == EAPP_BUTTON_PREVIOUS) {
            on_scroll_step(-1);
        } else if (button == EAPP_BUTTON_CENTER) {
            /* Toggle plant in/out of slots[] */
            int found = -1;
            for (int i = 0; i < slot_count; i++) {
                if (slots[i] == sc_cursor) { found = i; break; }
            }
            if (found >= 0) {
                for (int i = found; i + 1 < slot_count; i++)
                    slots[i] = slots[i + 1];
                slot_count--;
                play_sfx(SFX_CLICK);
            } else if (slot_count < PVZ_MAX_SLOTS) {
                slots[slot_count++] = (int8_t)sc_cursor;
                play_sfx(SFX_CLICK);
            }
        } else if (button == EAPP_BUTTON_PLAY) {
            if (slot_count > 0) {
                play_sfx(SFX_CLICK);
                start_level_play();
            }
        } else if (button == EAPP_BUTTON_MENU) {
            play_sfx(SFX_CLICK);
            pvz_gfx_load_bg(BG_MENU);
            screen = SCR_MAIN_MENU;
        }
        break;

    case SCR_PLAYING:
        if (button == EAPP_BUTTON_PLAY) {
            collect_all_suns();
        } else if (ui_mode == UI_SEEDBAR) {
            if (button == EAPP_BUTTON_NEXT) {
                on_scroll_step(1);
            } else if (button == EAPP_BUTTON_PREVIOUS) {
                on_scroll_step(-1);
            } else if (button == EAPP_BUTTON_CENTER) {
                if (bar_sel == slot_count) {
                    armed_slot = -2; /* Shovel */
                    ui_mode = UI_LAWN;
                    play_sfx(SFX_CLICK);
                } else {
                    int pt = slots[bar_sel];
                    if (slot_cd[bar_sel] == 0 && sun_points >= plant_defs[pt].cost) {
                        armed_slot = bar_sel;
                        ui_mode = UI_LAWN;
                        play_sfx(SFX_CLICK);
                    }
                }
            } else if (button == EAPP_BUTTON_MENU) {
                ui_mode = UI_LAWN;
                armed_slot = -1;
                play_sfx(SFX_CLICK);
            }
        } else { /* UI_LAWN */
            if (button == EAPP_BUTTON_NEXT) {
                move_lawn_row(1);
            } else if (button == EAPP_BUTTON_PREVIOUS) {
                move_lawn_row(-1);
            } else if (button == EAPP_BUTTON_CENTER) {
                if (armed_slot >= 0) {
                    if (try_plant(armed_slot, cur_row, cur_col)) {
                        armed_slot = -1;
                    }
                } else if (armed_slot == -2) {
                    struct pvz_tile *t = &grid[cur_row][cur_col];
                    if (t->plant_type >= 0) {
                        t->plant_type = -1;
                        t->has_ladder = 0;
                        play_sfx(SFX_SHOVEL);
                    } else if (t->base_type >= 0) {
                        t->base_type = -1;
                        play_sfx(SFX_SHOVEL);
                    }
                    armed_slot = -1;
                } else {
                    if (!collect_sun_near_cursor()) {
                        ui_mode = UI_SEEDBAR;
                        play_sfx(SFX_CLICK);
                    }
                }
            } else if (button == EAPP_BUTTON_MENU) {
                if (armed_slot != -1) {
                    armed_slot = -1;
                    play_sfx(SFX_CLICK);
                } else {
                    pause_sel = 0;
                    play_sfx(SFX_CLICK);
                    screen = SCR_PAUSE;
                }
            }
        }
        break;

    case SCR_PAUSE:
        if (button == EAPP_BUTTON_NEXT) {
            on_scroll_step(1);
        } else if (button == EAPP_BUTTON_PREVIOUS) {
            on_scroll_step(-1);
        } else if (button == EAPP_BUTTON_MENU) {
            play_sfx(SFX_CLICK);
            screen = SCR_PLAYING;
        } else if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            play_sfx(SFX_CLICK);
            if (pause_sel == 0) {
                screen = SCR_PLAYING;
            } else if (pause_sel == 1) {
                start_level_play();
            } else if (pause_sel == 2) {
                sounds_return_scr = SCR_PAUSE;
                sounds_sel = 0;
                sounds_editing = 0;
                sounds_dirty = 0;
                screen = SCR_SOUNDS;
            } else if (pause_sel == 3) {
                pvz_gfx_load_bg(BG_MENU);
                screen = SCR_MAIN_MENU;
            }
        }
        break;

    case SCR_SOUNDS:
        if (button == EAPP_BUTTON_MENU) {
            if (sounds_editing) {
                sounds_editing = 0;
                play_sfx(SFX_CLICK);
            } else {
                if (sounds_dirty)
                    save_store();
                play_sfx(SFX_CLICK);
                screen = sounds_return_scr;
            }
        } else if (button == EAPP_BUTTON_NEXT || button == EAPP_BUTTON_PREVIOUS) {
            int delta = (button == EAPP_BUTTON_NEXT) ? 1 : -1;
            if (sounds_sel == 0) {
                save.bgm_on = (uint8_t)!save.bgm_on;
                sounds_dirty = 1;
                apply_audio_settings(1);
                play_sfx(SFX_CLICK);
            } else if (sounds_sel == 1) {
                int v = save.bgm_vol;
                clamp_step(&v, delta, 0, 10, 0);
                if (v != save.bgm_vol) {
                    save.bgm_vol = (uint8_t)v;
                    sounds_dirty = 1;
                    apply_audio_settings(0);
                }
            } else if (sounds_sel == 2) {
                save.sfx_on = (uint8_t)!save.sfx_on;
                sounds_dirty = 1;
                apply_audio_settings(0);
                play_sfx(SFX_CLICK);
            } else if (sounds_sel == 3) {
                int v = save.sfx_vol;
                clamp_step(&v, delta, 0, 10, 0);
                if (v != save.sfx_vol) {
                    save.sfx_vol = (uint8_t)v;
                    sounds_dirty = 1;
                    apply_audio_settings(0);
                    play_sfx(SFX_CLICK);
                }
            }
        } else if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            if (sounds_sel == 0) {
                save.bgm_on = (uint8_t)!save.bgm_on;
                sounds_dirty = 1;
                apply_audio_settings(1);
                play_sfx(SFX_CLICK);
            } else if (sounds_sel == 1 || sounds_sel == 3) {
                sounds_editing = !sounds_editing;
                play_sfx(SFX_CLICK);
            } else if (sounds_sel == 2) {
                save.sfx_on = (uint8_t)!save.sfx_on;
                sounds_dirty = 1;
                apply_audio_settings(0);
                play_sfx(SFX_CLICK);
            } else if (sounds_sel == 4) {
                sounds_editing = 0;
                if (sounds_dirty)
                    save_store();
                play_sfx(SFX_CLICK);
                screen = sounds_return_scr;
            }
        }
        break;

    case SCR_LEVEL_WIN:
        if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            play_sfx(SFX_CLICK);
            if (cur_level_idx + 1 < 50)
                begin_level(cur_level_idx + 1);
            else {
                pvz_gfx_load_bg(BG_MENU);
                screen = SCR_MAIN_MENU;
            }
        } else if (button == EAPP_BUTTON_MENU) {
            play_sfx(SFX_CLICK);
            pvz_gfx_load_bg(BG_MENU);
            screen = SCR_MAIN_MENU;
        }
        break;

    case SCR_GAME_OVER:
        if (button == EAPP_BUTTON_NEXT) {
            on_scroll_step(1);
        } else if (button == EAPP_BUTTON_PREVIOUS) {
            on_scroll_step(-1);
        } else if (button == EAPP_BUTTON_CENTER || button == EAPP_BUTTON_PLAY) {
            play_sfx(SFX_CLICK);
            if (over_sel == 0) {
                start_level_play();
            } else {
                pvz_gfx_load_bg(BG_MENU);
                screen = SCR_MAIN_MENU;
            }
        } else if (button == EAPP_BUTTON_MENU) {
            play_sfx(SFX_CLICK);
            pvz_gfx_load_bg(BG_MENU);
            screen = SCR_MAIN_MENU;
        }
        break;

    default:
        break;
    }
}

/* ---------- Rendering ---------- */

static int get_plant_sprite(const struct pvz_tile *t)
{
    int pt = t->plant_type;
    int f = (t->anim_t / 12) & 1;
    switch (pt) {
    case PL_PEASHOOTER:
        return t->shoot_flash ? SPR_PL_PEASHOOTER_SHOOT : (f ? SPR_PL_PEASHOOTER_1 : SPR_PL_PEASHOOTER_0);
    case PL_SNOW_PEA:
        return t->shoot_flash ? SPR_PL_SNOW_PEA_SHOOT : (f ? SPR_PL_SNOW_PEA_1 : SPR_PL_SNOW_PEA_0);
    case PL_REPEATER:
        return t->shoot_flash ? SPR_PL_REPEATER_SHOOT : (f ? SPR_PL_REPEATER_1 : SPR_PL_REPEATER_0);
    case PL_WALLNUT:
        if (t->hp < 1333) return SPR_PL_WALLNUT_2;
        if (t->hp < 2666) return SPR_PL_WALLNUT_1;
        return SPR_PL_WALLNUT_0;
    case PL_TALLNUT:
        if (t->hp < 2666) return SPR_PL_TALLNUT_2;
        if (t->hp < 5333) return SPR_PL_TALLNUT_1;
        return SPR_PL_TALLNUT_0;
    case PL_POTATO_MINE:
        if (t->aux == 0) return SPR_PL_POTATO_UNARMED;
        return ((t->anim_t / 10) & 1) ? SPR_PL_POTATO_ARMED_0 : SPR_PL_POTATO_ARMED_1;
    case PL_CHOMPER:
        if (t->shoot_flash) return SPR_PL_CHOMPER_BITE;
        if (t->aux > 0) return f ? SPR_PL_CHOMPER_CHEW_1 : SPR_PL_CHOMPER_CHEW_0;
        return SPR_PL_CHOMPER_0;
    case PL_SUN_SHROOM:
        if (t->aux >= 1200) return f ? SPR_PL_SUN_SHROOM_B1 : SPR_PL_SUN_SHROOM_B0;
        return f ? SPR_PL_SUN_SHROOM_S1 : SPR_PL_SUN_SHROOM_S0;
    case PL_SCAREDY_SHROOM:
        if (t->aux) return SPR_PL_SCAREDY_HIDE;
        return f ? SPR_PL_SCAREDY_1 : SPR_PL_SCAREDY_0;
    case PL_SQUASH:
        return t->aux ? SPR_PL_SQUASH_JUMP : SPR_PL_SQUASH_0;
    default:
        return f ? plant_defs[pt].spr1 : plant_defs[pt].spr0;
    }
}

static void render_hud(const struct eapp_framebuffer *fb)
{
    /* Wooden top Seed Bank tray */
    eapp_fill_rect(fb, 0, 0, PVZ_SCR_W, 31, pvz_rgb(104, 62, 32));
    eapp_fill_rect(fb, 0, 30, PVZ_SCR_W, 2, pvz_rgb(56, 30, 14));

    /* Sun counter box (x=2..41) */
    eapp_fill_rect(fb, 2, 2, 38, 27, pvz_rgb(232, 212, 148));
    eapp_draw_rect(fb, 2, 2, 38, 27, pvz_rgb(80, 48, 20));
    pvz_gfx_sprite(fb, SPR_UI_SUN, 21, 11, SPR_NONE);
    char sun_str[10];
    fmt_uint(sun_str, (uint32_t)sun_points);
    eapp_draw_text_in(fb, 3, 21, 36, sun_str, pvz_rgb(35, 22, 8), 1, EAPP_ALIGN_CENTER);

    /* Up to 7 Seed Packet slots (x = 43 + i*35, 34x26 each) */
    for (int i = 0; i < slot_count; i++) {
        int sx = 43 + i * 35;
        int sy = 2;
        int pt = slots[i];
        int ready = (slot_cd[i] == 0) && (sun_points >= plant_defs[pt].cost);
        uint8_t fl = ready ? SPR_NONE : SPR_DIM;
        pvz_gfx_sprite_tl(fb, plant_defs[pt].seed_spr, sx, sy, fl);

        /* Cooldown curtain */
        if (slot_cd[i] > 0 && plant_defs[pt].recharge_ticks > 0) {
            int ch = (int)(((uint32_t)slot_cd[i] * 26u) / plant_defs[pt].recharge_ticks);
            if (ch > 26) ch = 26;
            if (ch > 0)
                pvz_gfx_fill_alpha(fb, sx, sy, 34, ch, 0x0000, 150);
        }

        /* Highlight border when selected in Seed Bar or armed */
        if ((ui_mode == UI_SEEDBAR && bar_sel == i) || armed_slot == i) {
            uint16_t col = (armed_slot == i) ? pvz_rgb(80, 255, 100) : pvz_rgb(255, 235, 40);
            eapp_draw_rect(fb, sx - 1, sy - 1, 36, 28, col);
            eapp_draw_rect(fb, sx, sy, 34, 26, col);
        }
    }

    /* Shovel slot (x = 290..317) */
    int shx = 290;
    eapp_fill_rect(fb, shx, 2, 28, 26, pvz_rgb(138, 92, 54));
    eapp_draw_rect(fb, shx, 2, 28, 26, pvz_rgb(64, 36, 16));
    pvz_gfx_sprite(fb, SPR_UI_SHOVEL, shx + 14, 15, SPR_NONE);
    if ((ui_mode == UI_SEEDBAR && bar_sel == slot_count) || armed_slot == -2) {
        uint16_t col = (armed_slot == -2) ? pvz_rgb(255, 80, 80) : pvz_rgb(255, 235, 40);
        eapp_draw_rect(fb, shx - 1, 1, 30, 28, col);
        eapp_draw_rect(fb, shx, 2, 28, 26, col);
    }

    /* Bottom bar: level badge (left) + wave progress (right) */
    char lbl[24];
    lbl[0] = '\0';
    fmt_level_code(lbl, cur_level_idx);
    pvz_gfx_fill_alpha(fb, 2, 227, 36, 11, 0x0000, 140);
    pvz_gfx_text(fb, 6, 229, lbl, pvz_rgb(255, 240, 160), 1);

    /* Wave progress bar */
    int px = 218, py = 228, pw = 96, ph = 9;
    eapp_fill_rect(fb, px, py, pw, ph, pvz_rgb(40, 32, 28));
    eapp_draw_rect(fb, px, py, pw, ph, pvz_rgb(160, 150, 130));
    int prog = (lvl->waves > 0) ? ((cur_wave * (pw - 2)) / lvl->waves) : 0;
    if (prog > pw - 2) prog = pw - 2;
    if (prog > 0)
        eapp_fill_rect(fb, px + pw - 1 - prog, py + 1, prog, ph - 2, pvz_rgb(110, 220, 70));
    /* Flag markers */
    for (int f = 1; f <= lvl->flags; f++) {
        int fx = px + pw - 2 - ((f * (pw - 4)) / lvl->flags);
        pvz_gfx_sprite(fb, SPR_UI_FLAG, fx, py + 1, SPR_NONE);
    }
    pvz_gfx_sprite(fb, SPR_UI_ZHEAD, px + pw - 2 - prog, py + 4, SPR_NONE);

    /* Boss HP bar on 5-10 */
    if (zomboss_idx >= 0 && zombies[zomboss_idx].active) {
        struct pvz_zombie *zb = &zombies[zomboss_idx];
        int bx = 80, by = 34, bw = 160, bh = 8;
        eapp_fill_rect(fb, bx, by, bw, bh, pvz_rgb(50, 12, 12));
        int fill = (zb->hp > 0) ? ((zb->hp * (bw - 2)) / zb->max_hp) : 0;
        if (fill > 0)
            eapp_fill_rect(fb, bx + 1, by + 1, fill, bh - 2, pvz_rgb(235, 50, 40));
        eapp_draw_rect(fb, bx, by, bw, bh, 0xFFFF);
        pvz_gfx_text_center(fb, bx, by + 10, (unsigned)bw, "DR ZOMBOSS", pvz_rgb(255, 220, 80), 1);
    }
}

static uint32_t prev_update_ms;
static uint32_t tick_accum_3x;
static int32_t render_alpha = 256; /* Q8 [0..256] interpolation factor between 30 Hz ticks */

static int lerp_fp(int32_t prev_fp, int32_t cur_fp)
{
    return (prev_fp + (((cur_fp - prev_fp) * render_alpha) >> 8)) >> 8;
}

static void snapshot_prev_positions(void)
{
    for (int r = 0; r < num_rows; r++)
        mowers[r].prev_x = mowers[r].x;
    for (int i = 0; i < PVZ_MAX_ZOMBIES; i++)
        if (zombies[i].active)
            zombies[i].prev_x_fp = zombies[i].x_fp;
    for (int i = 0; i < PVZ_MAX_PROJS; i++)
        if (projs[i].active) {
            projs[i].prev_x_fp = projs[i].x_fp;
            projs[i].prev_y_fp = projs[i].y_fp;
        }
    for (int i = 0; i < PVZ_MAX_SUNS; i++)
        if (suns[i].active) {
            suns[i].prev_x_fp = suns[i].x_fp;
            suns[i].prev_y_fp = suns[i].y_fp;
        }
}

static void render_playing(const struct eapp_framebuffer *fb)
{
    pvz_gfx_blit_bg(fb);

    /* Cover un-sodded tutorial lanes (1-1..1-3) with soil tint so active lanes pop */
    if (cur_level_idx <= 2) {
        for (int r = 0; r < num_rows; r++) {
            if (!row_playable(r)) {
                int sy = (r == 0) ? 32 : tile_y(r, 0);
                int sh = (r == 0) ? (tile_h() + 3) : tile_h();
                pvz_gfx_fill_alpha(fb, 22, sy, 280, sh, pvz_rgb(104, 72, 38), 215);
            }
        }
    }

    /* Lawn cursor highlight */
    if (ui_mode == UI_LAWN) {
        int cx = tile_x(cur_col);
        int cy = tile_y(cur_row, cur_col);
        int cw = tile_w();
        int ch = tile_h();
        uint16_t cur_col_rgb = pvz_rgb(255, 240, 60);
        if (armed_slot >= 0) {
            cur_col_rgb = can_plant_at(slots[armed_slot], cur_row, cur_col)
                              ? pvz_rgb(90, 255, 110)
                              : pvz_rgb(255, 70, 70);
        } else if (armed_slot == -2) {
            cur_col_rgb = pvz_rgb(255, 90, 70);
        }
        pvz_gfx_fill_alpha(fb, cx + 1, cy + 1, cw - 2, ch - 2, cur_col_rgb, 60);
        eapp_draw_rect(fb, cx, cy, cw, ch, cur_col_rgb);
        eapp_draw_rect(fb, cx + 1, cy + 1, cw - 2, ch - 2, cur_col_rgb);
    }

    /* Row-sorted painter's algorithm: Mowers, Graves, Plants, Zombies per row */
    for (int r = 0; r < num_rows; r++) {
        /* Mower / Pool Cleaner / Roof Cleaner */
        if (mowers[r].state > 0) {
            int mspr = is_water_row(lvl->world, r) ? SPR_UI_POOL_CLEANER :
                       (lvl->world == WORLD_ROOF) ? SPR_UI_ROOF_CLEANER : SPR_UI_MOWER;
            int mx = mowers[r].prev_x + (((mowers[r].x - mowers[r].prev_x) * render_alpha) >> 8);
            int my = lane_feet_y(r, mx) - 10;
            pvz_gfx_sprite(fb, mspr, mx, my, SPR_NONE);
        }

        /* Tiles in row */
        for (int c = 0; c < PVZ_COLS; c++) {
            const struct pvz_tile *t = &grid[r][c];
            int cx = tile_cx(c);
            int fy = tile_y(r, c) + tile_h() - 4;

            if (t->has_grave)
                pvz_gfx_sprite(fb, SPR_UI_GRAVE, cx, fy - 12, SPR_NONE);

            if (t->base_type == PL_LILY_PAD)
                pvz_gfx_sprite(fb, SPR_PL_LILY_PAD_0, cx, fy, SPR_NONE);
            else if (t->base_type == PL_FLOWER_POT)
                pvz_gfx_sprite(fb, SPR_PL_FLOWER_POT_0, cx, fy, SPR_NONE);

            if (t->plant_type >= 0) {
                int py = fy - ((t->base_type == PL_FLOWER_POT) ? 5 : (t->base_type == PL_LILY_PAD) ? 3 : 0);
                pvz_gfx_sprite(fb, get_plant_sprite(t), cx, py, SPR_NONE);
                if (t->has_ladder) {
                    eapp_draw_line(fb, cx + 4, py - 24, cx + 10, py, pvz_rgb(200, 200, 210));
                    eapp_draw_line(fb, cx + 8, py - 24, cx + 14, py, pvz_rgb(200, 200, 210));
                }
            }
        }

        /* Ghost preview of armed plant on cursor tile */
        if (ui_mode == UI_LAWN && cur_row == r && armed_slot >= 0) {
            int cx = tile_cx(cur_col);
            int fy = tile_y(r, cur_col) + tile_h() - 4;
            int pt = slots[armed_slot];
            pvz_gfx_sprite(fb, plant_defs[pt].spr0, cx, fy, SPR_DIM);
        }

        /* Zombies in this row */
        for (int i = 0; i < PVZ_MAX_ZOMBIES; i++) {
            const struct pvz_zombie *z = &zombies[i];
            if (!z->active || z->row != r)
                continue;
            const struct pvz_zombie_def *zd = &zombie_defs[z->type];
            int zx = lerp_fp(z->prev_x_fp, z->x_fp);
            int zy = lane_feet_y(r, zx);

            /* Underground digger shows dirt mound */
            if (z->type == ZT_DIGGER && (z->flags & 0x20)) {
                eapp_fill_circle(fb, zx, zy - 4, 6, pvz_rgb(108, 72, 36));
                continue;
            }

            int spr;
            if (z->flags & 0x01) {
                spr = zd->spr_eat;
            } else {
                spr = ((z->anim_t / 10) & 1) ? zd->spr_w1 : zd->spr_w0;
            }
            /* Balloon zombie floating higher */
            if (z->type == ZT_BALLOON && (z->flags & 0x10))
                zy -= 14;
            /* Screen door / Cone / Bucket switches to Regular sprite once armor breaks */
            if (z->armor == 0 && (z->type == ZT_CONE || z->type == ZT_BUCKET || z->type == ZT_DOOR)) {
                spr = (z->flags & 0x01) ? SPR_Z_REGULAR_EAT :
                      (((z->anim_t / 10) & 1) ? SPR_Z_REGULAR_W1 : SPR_Z_REGULAR_W0);
            }

            uint8_t fl = SPR_NONE;
            if ((z->flags & 0x08) || (z->type == ZT_DIGGER && (z->flags & 0x04)))
                fl |= SPR_FLIPX;
            if (z->flags & 0x08)
                fl |= SPR_HYPNO;
            else if (z->flash_t > 0)
                fl |= SPR_FLASH;
            else if (z->chill_t > 0 || z->freeze_t > 0)
                fl |= SPR_CHILL;

            pvz_gfx_sprite(fb, spr, zx, zy, fl);
            if (z->freeze_t > 0)
                pvz_gfx_sprite(fb, SPR_FX_ICE, zx, zy - 4, SPR_NONE);
        }
    }

    /* Projectiles */
    for (int i = 0; i < PVZ_MAX_PROJS; i++) {
        const struct pvz_proj *p = &projs[i];
        if (!p->active)
            continue;
        int px = lerp_fp(p->prev_x_fp, p->x_fp);
        int py = lerp_fp(p->prev_y_fp, p->y_fp);
        int spr = SPR_PROJ_PEA;
        switch (p->type) {
        case PROJ_FROZEN:     spr = SPR_PROJ_FROZEN_PEA; break;
        case PROJ_FIRE:       spr = SPR_PROJ_FIRE_PEA; break;
        case PROJ_SPORE:      spr = SPR_PROJ_SPORE; break;
        case PROJ_CABBAGE:    spr = SPR_PROJ_CABBAGE; break;
        case PROJ_KERNEL:     spr = SPR_PROJ_KERNEL; break;
        case PROJ_BUTTER:     spr = SPR_PROJ_BUTTER; break;
        case PROJ_MELON:      spr = SPR_PROJ_MELON; break;
        case PROJ_STAR:       spr = SPR_PROJ_STAR; break;
        case PROJ_BASKETBALL: spr = SPR_PROJ_CABBAGE; break;
        case PROJ_ZFIREBALL:  spr = SPR_FX_FIREBALL; break;
        case PROJ_ZICEBALL:   spr = SPR_FX_ICEBALL; break;
        default: break;
        }
        pvz_gfx_sprite(fb, spr, px, py, SPR_NONE);
    }

    /* Rolling Fog on World 4 */
    if (lvl->world == WORLD_FOG) {
        int drift = (int)((tick_count / 6u) & 15u);
        int fx0 = 172 + (drift < 8 ? drift : 16 - drift);
        pvz_gfx_fill_alpha(fb, fx0, 32, PVZ_SCR_W - fx0, 198, pvz_rgb(175, 200, 195), 165);
        pvz_gfx_fill_alpha(fb, fx0 + 28, 32, PVZ_SCR_W - (fx0 + 28), 198, pvz_rgb(200, 222, 218), 120);
    }

    /* Effects */
    for (int i = 0; i < PVZ_MAX_FX; i++) {
        const struct pvz_fx *fx = &fxs[i];
        if (fx->type == FX_NONE) continue;
        int spr = SPR_FX_POWIE;
        if (fx->type == FX_SPUDOW) spr = SPR_FX_SPUDOW;
        else if (fx->type == FX_DOOM) spr = SPR_FX_DOOM;
        else if (fx->type == FX_FLAME) spr = SPR_FX_FLAME;
        else if (fx->type == FX_FUME) spr = SPR_FX_FUME;
        else if (fx->type == FX_ICE) spr = SPR_FX_ICE;
        else if (fx->type == FX_ASH) spr = SPR_Z_ASH;
        pvz_gfx_sprite(fb, spr, fx->x, fx->y, SPR_NONE);
    }

    /* Sun orbs (always drawn above fog so player can collect them!) */
    for (int i = 0; i < PVZ_MAX_SUNS; i++) {
        const struct pvz_sun *s = &suns[i];
        if (!s->active) continue;
        /* Blink when about to expire */
        if (!s->collected && s->life_t < 60 && ((s->life_t / 5) & 1))
            continue;
        pvz_gfx_sprite(fb, SPR_UI_SUN, lerp_fp(s->prev_x_fp, s->x_fp),
                       lerp_fp(s->prev_y_fp, s->y_fp), SPR_NONE);
    }

    /* Ice-shroom full-screen frost flash */
    if (ice_flash_t > 0)
        pvz_gfx_fill_alpha(fb, 0, 32, PVZ_SCR_W, PVZ_SCR_H - 32, pvz_rgb(120, 210, 255), (uint8_t)(ice_flash_t * 8));

    render_hud(fb);

    /* Wave announcement banner */
    if (wave_banner_t > 0) {
        pvz_gfx_fill_alpha(fb, 20, 104, 280, 24, 0x0000, 165);
        pvz_gfx_text_center(fb, 20, 112, 280, wave_banner_msg, pvz_rgb(255, 70, 50), 1);
    }
}

static void render_main_menu(const struct eapp_framebuffer *fb)
{
    pvz_gfx_blit_bg(fb);

    /* Left side: PopCap PvZ Logo + Crazy Dave + animated Peashooter */
    pvz_gfx_sprite(fb, SPR_UI_LOGO, 64, 39, SPR_NONE);
    pvz_gfx_sprite(fb, SPR_CHAR_CRAZY_DAVE, 44, 224, SPR_NONE);
    pvz_gfx_sprite(fb, ((tick_count / 14u) & 1u) ? SPR_PL_PEASHOOTER_1 : SPR_PL_PEASHOOTER_0,
                   104, 218, SPR_NONE);
    if (save.adventure_won)
        pvz_gfx_sprite(fb, SPR_UI_TROPHY, 96, 134, SPR_NONE);

    /* Right side: Tombstone menu centered at x=202 (x=129..275) */
    pvz_gfx_text_center(fb, 129, 21, 146, "PORTED BY 0XAU", pvz_rgb(200, 212, 190), 1);

    char adv_label[24];
    adv_label[0] = '\0';
    fmt_str_cat(adv_label, sizeof(adv_label), "ADVENTURE ");
    char lc[8];
    fmt_level_code(lc, save.cur_level);
    fmt_str_cat(adv_label, sizeof(adv_label), lc);

    const char *items[5] = {
        adv_label,
        "LEVEL SELECT",
        "ALMANAC",
        "SOUNDS",
        "EXIT",
    };

    for (int i = 0; i < 5; i++) {
        int bx = 129;
        int by = 38 + i * 33;
        int bw = 146;
        int sel = (i == menu_sel);
        pvz_gfx_sprite_tl(fb, sel ? SPR_UI_BTN_ON : SPR_UI_BTN_OFF, bx, by, SPR_NONE);
        if (sel)
            eapp_draw_round_rect(fb, bx, by, bw, 28, 4, pvz_rgb(155, 240, 75));
        pvz_gfx_text_center(fb, bx, by + 11, (unsigned)bw, items[i],
                            sel ? pvz_rgb(175, 255, 95) : pvz_rgb(228, 232, 224), 1);
    }

    pvz_gfx_fill_alpha(fb, 0, 224, PVZ_SCR_W, 16, 0x0000, 150);
    pvz_gfx_text_center(fb, 0, 228, PVZ_SCR_W, "WHEEL: MOVE   SELECT: OK   PLAY: SUN",
                        pvz_rgb(210, 225, 200), 1);
}

static void draw_grave_modal(const struct eapp_framebuffer *fb, int gx, int gy, int gw, int gh, int radius)
{
    int px = (gx >= 8) ? (gx - 6) : 2;
    int pw = gw + 2 * (gx - px);

    /* Arched stone slab body */
    eapp_fill_round_rect(fb, gx, gy, gw, gh, radius, pvz_rgb(78, 84, 90));
    eapp_draw_round_rect(fb, gx, gy, gw, gh, radius, pvz_rgb(28, 32, 36));
    eapp_draw_round_rect(fb, gx + 3, gy + 3, gw - 6, gh - 6,
                         radius > 3 ? radius - 3 : 2, pvz_rgb(122, 130, 138));

    /* Wider stone plinth base */
    eapp_fill_round_rect(fb, px, gy + gh - 14, pw, 16, 4, pvz_rgb(64, 70, 76));
    eapp_draw_round_rect(fb, px, gy + gh - 14, pw, 16, 4, pvz_rgb(28, 32, 36));
    eapp_draw_line(fb, px + 2, gy + gh - 12, px + pw - 3, gy + gh - 12, pvz_rgb(122, 130, 138));

    /* Subtle stone crack accents */
    eapp_draw_line(fb, gx + 16, gy + 14, gx + 28, gy + 24, pvz_rgb(44, 48, 52));
    eapp_draw_line(fb, gx + gw - 18, gy + 42, gx + gw - 30, gy + 51, pvz_rgb(44, 48, 52));
}

static void draw_stone_box(const struct eapp_framebuffer *fb, int rx, int ry, int rw, int rh,
                           int sel, uint16_t edge_override)
{
    uint16_t fill = sel ? pvz_rgb(92, 118, 84) : pvz_rgb(62, 68, 74);
    uint16_t edge = edge_override ? edge_override :
                    sel ? pvz_rgb(155, 240, 75) : pvz_rgb(38, 42, 46);
    eapp_fill_round_rect(fb, rx, ry, rw, rh, 5, fill);
    eapp_draw_round_rect(fb, rx, ry, rw, rh, 5, edge);
}

static void render_level_select(const struct eapp_framebuffer *fb)
{
    pvz_gfx_blit_bg(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 145);
    draw_grave_modal(fb, 14, 10, 292, 214, 20);

    pvz_gfx_text_center(fb, 14, 20, 292, "ADVENTURE LEVEL SELECT", pvz_rgb(190, 245, 110), 1);

    /* World tabs */
    for (int w = 0; w < WORLD_COUNT; w++) {
        int tx = 24 + w * 55;
        int sel = (w == ls_world);
        draw_stone_box(fb, tx, 36, 51, 18, sel, 0);
        pvz_gfx_text_center(fb, tx, 42, 51, pvz_world_names[w],
                            sel ? pvz_rgb(185, 255, 105) : pvz_rgb(205, 212, 208), 1);
    }

    /* 10 stages in 2x5 grid */
    for (int s = 0; s < 10; s++) {
        int idx = ls_world * 10 + s;
        int col = s % 5;
        int row = s / 5;
        int bx = 25 + col * 55;
        int by = 64 + row * 52;
        int unlocked = (idx <= save.max_level);
        int sel = (s == ls_stage);
        uint16_t bg = sel ? pvz_rgb(92, 118, 84) :
                      (unlocked ? pvz_rgb(62, 68, 74) : pvz_rgb(46, 50, 54));
        uint16_t edge = sel ? pvz_rgb(155, 240, 75) : pvz_rgb(38, 42, 46);
        eapp_fill_round_rect(fb, bx, by, 49, 43, 5, bg);
        eapp_draw_round_rect(fb, bx, by, 49, 43, 5, edge);

        char code[8];
        fmt_level_code(code, idx);
        pvz_gfx_text_center(fb, bx, by + 10, 49, code, unlocked ? 0xFFFF : pvz_rgb(125, 130, 136), 1);
        pvz_gfx_text_center(fb, bx, by + 25, 49,
                            unlocked ? (idx < save.max_level ? "DONE" : "OPEN") : "LOCK",
                            unlocked ? pvz_rgb(165, 245, 120) : pvz_rgb(140, 105, 105), 1);
    }

    pvz_gfx_text_center(fb, 14, 174, 292, "WHEEL: STAGE   NEXT-PREV: WORLD", pvz_rgb(205, 220, 195), 1);
    pvz_gfx_text_center(fb, 14, 190, 292, "SELECT: PLAY   MENU: BACK", pvz_rgb(225, 240, 175), 1);
}

static void render_almanac(const struct eapp_framebuffer *fb)
{
    pvz_gfx_blit_bg(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 145);
    draw_grave_modal(fb, 14, 10, 292, 214, 20);

    pvz_gfx_text_center(fb, 14, 20, 292,
                        alm_tab == 0 ? "SUBURBAN ALMANAC - PLANTS" : "SUBURBAN ALMANAC - ZOMBIES",
                        pvz_rgb(190, 245, 110), 1);

    /* Card showcase box */
    eapp_fill_round_rect(fb, 28, 38, 92, 116, 6, pvz_rgb(84, 128, 66));
    eapp_draw_round_rect(fb, 28, 38, 92, 116, 6, pvz_rgb(38, 42, 46));
    eapp_draw_round_rect(fb, 29, 39, 90, 114, 5, pvz_rgb(140, 175, 118));

    char buf[40];
    if (alm_tab == 0) {
        const struct pvz_plant_def *pd = &plant_defs[alm_idx];
        int spr = ((tick_count / 14u) & 1u) ? pd->spr1 : pd->spr0;
        pvz_gfx_sprite(fb, spr, 74, 126, SPR_NONE);
        pvz_gfx_sprite_tl(fb, pd->seed_spr, 57, 44, SPR_NONE);

        pvz_gfx_text(fb, 130, 42, pd->name, pvz_rgb(185, 255, 110), 1);
        buf[0] = '\0';
        fmt_str_cat(buf, sizeof(buf), "SUN COST: ");
        char n[10];
        fmt_uint(n, pd->cost);
        fmt_str_cat(buf, sizeof(buf), n);
        pvz_gfx_text(fb, 130, 62, buf, pvz_rgb(255, 235, 130), 1);

        buf[0] = '\0';
        fmt_str_cat(buf, sizeof(buf), "TOUGHNESS: ");
        fmt_uint(n, pd->hp);
        fmt_str_cat(buf, sizeof(buf), n);
        pvz_gfx_text(fb, 130, 78, buf, pvz_rgb(170, 245, 170), 1);

        pvz_gfx_text(fb, 130, 102, pd->desc, 0xFFFF, 1);

        buf[0] = '\0';
        fmt_uint(n, (uint32_t)(alm_idx + 1));
        fmt_str_cat(buf, sizeof(buf), n);
        fmt_str_cat(buf, sizeof(buf), " OF 31");
        pvz_gfx_text(fb, 130, 134, buf, pvz_rgb(195, 205, 195), 1);
    } else {
        const struct pvz_zombie_def *zd = &zombie_defs[alm_idx];
        int spr = ((tick_count / 14u) & 1u) ? zd->spr_w1 : zd->spr_w0;
        pvz_gfx_sprite(fb, spr, 74, 138, SPR_NONE);

        pvz_gfx_text(fb, 130, 42, zd->name, pvz_rgb(185, 255, 110), 1);
        buf[0] = '\0';
        fmt_str_cat(buf, sizeof(buf), "HEALTH: ");
        char n[12];
        fmt_uint(n, (uint32_t)(zd->hp + zd->armor));
        fmt_str_cat(buf, sizeof(buf), n);
        pvz_gfx_text(fb, 130, 62, buf, pvz_rgb(255, 175, 155), 1);

        buf[0] = '\0';
        fmt_str_cat(buf, sizeof(buf), "SPEED: ");
        fmt_uint(n, zd->speed);
        fmt_str_cat(buf, sizeof(buf), n);
        pvz_gfx_text(fb, 130, 78, buf, pvz_rgb(200, 225, 255), 1);

        pvz_gfx_text(fb, 130, 102, zd->desc, 0xFFFF, 1);

        buf[0] = '\0';
        fmt_uint(n, (uint32_t)(alm_idx + 1));
        fmt_str_cat(buf, sizeof(buf), n);
        fmt_str_cat(buf, sizeof(buf), " OF 21");
        pvz_gfx_text(fb, 130, 134, buf, pvz_rgb(195, 205, 195), 1);
    }

    pvz_gfx_text_center(fb, 14, 174, 292, "WHEEL: BROWSE   NEXT-PREV: SWITCH TAB", pvz_rgb(205, 220, 195), 1);
    pvz_gfx_text_center(fb, 14, 190, 292, "MENU OR SELECT: BACK", pvz_rgb(225, 240, 175), 1);
}

static void render_seed_chooser(const struct eapp_framebuffer *fb)
{
    pvz_gfx_blit_bg(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 145);
    draw_grave_modal(fb, 8, 4, 304, 228, 12);

    /* Top chosen bar (7 slots) */
    eapp_fill_round_rect(fb, 12, 8, 296, 32, 5, pvz_rgb(60, 66, 72));
    eapp_draw_round_rect(fb, 12, 8, 296, 32, 5, pvz_rgb(122, 130, 138));
    for (int i = 0; i < PVZ_MAX_SLOTS; i++) {
        int sx = 16 + i * 36;
        if (i < slot_count)
            pvz_gfx_sprite_tl(fb, plant_defs[slots[i]].seed_spr, sx, 11, SPR_NONE);
        else
            eapp_draw_rect(fb, sx, 11, 34, 26, pvz_rgb(86, 92, 98));
    }
    char cnt[8];
    fmt_uint(cnt, (uint32_t)slot_count);
    fmt_str_cat(cnt, sizeof(cnt), "-7");
    pvz_gfx_text(fb, 274, 20, cnt, pvz_rgb(190, 245, 110), 1);

    /* Grid of unlocked plants (8 per row, up to 4 rows = 32) */
    int unlocked = save.unlocked_plants;
    for (int p = 0; p < unlocked; p++) {
        int col = p % 8;
        int row = p / 8;
        int sx = 13 + col * 37;
        int sy = 44 + row * 30;
        int picked = 0;
        for (int i = 0; i < slot_count; i++)
            if (slots[i] == p) picked = 1;
        pvz_gfx_sprite_tl(fb, plant_defs[p].seed_spr, sx, sy, picked ? SPR_DIM : SPR_NONE);
        if (picked)
            eapp_draw_rect(fb, sx, sy, 34, 26, pvz_rgb(120, 235, 95));
        if (p == sc_cursor) {
            eapp_draw_rect(fb, sx - 1, sy - 1, 36, 28, pvz_rgb(175, 255, 95));
            eapp_draw_rect(fb, sx, sy, 34, 26, pvz_rgb(175, 255, 95));
        }
    }

    /* Highlighted plant name & controls */
    if (sc_cursor < unlocked) {
        pvz_gfx_text_center(fb, 12, 168, 296, plant_defs[sc_cursor].name, pvz_rgb(190, 245, 110), 1);
        pvz_gfx_text_center(fb, 12, 181, 296, plant_defs[sc_cursor].desc, 0xFFFF, 1);
    }
    draw_stone_box(fb, 66, 196, 188, 21, 1, 0);
    pvz_gfx_text_center(fb, 66, 203, 188, "PLAY: START   SELECT: TOGGLE",
                        pvz_rgb(185, 255, 105), 1);
}

static void render_pause(const struct eapp_framebuffer *fb)
{
    render_playing(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 155);
    draw_grave_modal(fb, 54, 24, 212, 184, 24);
    pvz_gfx_text_center(fb, 54, 38, 212, "GAME PAUSED", pvz_rgb(190, 245, 110), 1);

    const char *opts[4] = {
        "RESUME GAME",
        "RESTART LEVEL",
        "SOUNDS",
        "MAIN MENU",
    };
    for (int i = 0; i < 4; i++) {
        int by = 60 + i * 30;
        int sel = (i == pause_sel);
        draw_stone_box(fb, 76, by, 168, 24, sel, 0);
        pvz_gfx_text_center(fb, 76, by + 8, 168, opts[i],
                            sel ? pvz_rgb(185, 255, 105) : pvz_rgb(225, 230, 224), 1);
    }
}

static void render_sounds(const struct eapp_framebuffer *fb)
{
    if (sounds_return_scr == SCR_PAUSE)
        render_playing(fb);
    else
        render_main_menu(fb);

    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 155);

    int gx = 42, gy = 16, gw = 236, gh = 202;
    draw_grave_modal(fb, gx, gy, gw, gh, 24);
    pvz_gfx_text_center(fb, gx, gy + 12, (unsigned)gw, "SOUNDS", pvz_rgb(190, 245, 110), 1);

    const char *labels[5] = { "MUSIC", "MUSIC VOL", "SFX", "SFX VOL", "BACK" };
    for (int i = 0; i < 5; i++) {
        int rx = gx + 18;
        int ry = gy + 30 + i * 29;
        int rw = gw - 36;
        int rh = 24;
        int sel = (i == sounds_sel);
        uint16_t edge = (sel && sounds_editing) ? pvz_rgb(255, 235, 70) : 0;
        draw_stone_box(fb, rx, ry, rw, rh, sel, edge);

        if (i == 4) {
            pvz_gfx_text_center(fb, rx, ry + 8, (unsigned)rw, labels[i],
                                sel ? pvz_rgb(185, 255, 105) : pvz_rgb(225, 230, 224), 1);
            continue;
        }

        pvz_gfx_text(fb, rx + 8, ry + 8, labels[i],
                     sel ? pvz_rgb(185, 255, 105) : pvz_rgb(225, 230, 224), 1);

        if (i == 0 || i == 2) {
            int on = (i == 0) ? save.bgm_on : save.sfx_on;
            int bx = rx + rw - 44;
            int by = ry + 4;
            eapp_fill_round_rect(fb, bx, by, 36, 16, 4,
                                 on ? pvz_rgb(76, 165, 58) : pvz_rgb(120, 56, 52));
            eapp_draw_round_rect(fb, bx, by, 36, 16, 4, pvz_rgb(210, 215, 205));
            pvz_gfx_text_center(fb, bx, by + 4, 36, on ? "ON" : "OFF", 0xFFFF, 1);
        } else {
            int vol = (i == 1) ? save.bgm_vol : save.sfx_vol;
            int sx = rx + 70;
            int sy = ry + 6;
            int sw = 88;
            int sh = 12;
            eapp_fill_rect(fb, sx, sy, sw, sh, pvz_rgb(34, 38, 42));
            eapp_draw_rect(fb, sx, sy, sw, sh, pvz_rgb(138, 146, 152));
            int fw = (vol * (sw - 4)) / 10;
            if (fw > 0) {
                uint16_t scol = (sel && sounds_editing) ? pvz_rgb(255, 235, 70) : pvz_rgb(120, 225, 80);
                eapp_fill_rect(fb, sx + 2, sy + 2, fw, sh - 4, scol);
            }
            char pct[8];
            fmt_uint(pct, (uint32_t)(vol * 10));
            pvz_gfx_text_right(fb, sx + sw + 2, ry + 8, 32, pct, pvz_rgb(235, 240, 220), 1);
        }
    }

    pvz_gfx_text_center(fb, gx, gy + gh - 24, (unsigned)gw,
                        sounds_editing ? "WHEEL: SLIDE   SELECT: DONE"
                                       : "NEXT-PREV: ADJUST   SELECT: OK",
                        pvz_rgb(205, 220, 195), 1);
}

static void render_level_win(const struct eapp_framebuffer *fb)
{
    render_playing(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, 0x0000, 160);
    draw_grave_modal(fb, 36, 20, 248, 192, 24);

    pvz_gfx_text_center(fb, 36, 34, 248,
                        cur_level_idx == 49 ? "ADVENTURE COMPLETE" : "LEVEL COMPLETE",
                        pvz_rgb(190, 245, 110), 1);

    if (cur_level_idx == 49) {
        pvz_gfx_sprite(fb, SPR_UI_TROPHY, 160, 122, SPR_NONE);
        pvz_gfx_text_center(fb, 36, 154, 248, "YOU DEFEATED DR ZOMBOSS", 0xFFFF, 1);
    } else if (reward_unlocked >= 0) {
        const struct pvz_plant_def *pd = &plant_defs[reward_unlocked];
        pvz_gfx_text_center(fb, 36, 52, 248, "NEW PLANT UNLOCKED", pvz_rgb(185, 255, 110), 1);
        eapp_fill_round_rect(fb, 128, 68, 64, 58, 6, pvz_rgb(84, 128, 66));
        eapp_draw_round_rect(fb, 128, 68, 64, 58, 6, pvz_rgb(38, 42, 46));
        pvz_gfx_sprite(fb, pd->spr0, 160, 118, SPR_NONE);
        pvz_gfx_text_center(fb, 36, 134, 248, pd->name, pvz_rgb(255, 240, 120), 1);
        pvz_gfx_text_center(fb, 36, 150, 248, pd->desc, 0xFFFF, 1);
    } else {
        pvz_gfx_sprite(fb, SPR_UI_SUN, 160, 108, SPR_NONE);
        pvz_gfx_text_center(fb, 36, 144, 248, "GREAT DEFENSE", 0xFFFF, 1);
    }

    pvz_gfx_text_center(fb, 36, 180, 248, "SELECT: NEXT LEVEL   MENU: TITLE",
                        pvz_rgb(205, 220, 195), 1);
}

static void render_game_over(const struct eapp_framebuffer *fb)
{
    render_playing(fb);
    pvz_gfx_fill_alpha(fb, 0, 0, PVZ_SCR_W, PVZ_SCR_H, pvz_rgb(24, 4, 4), 170);
    draw_grave_modal(fb, 42, 26, 236, 180, 24);

    pvz_gfx_text_center(fb, 42, 44, 236, "THE ZOMBIES ATE", pvz_rgb(155, 245, 95), 2);
    pvz_gfx_text_center(fb, 42, 66, 236, "YOUR BRAINS", pvz_rgb(155, 245, 95), 2);

    const char *opts[2] = { "TRY AGAIN", "MAIN MENU" };
    for (int i = 0; i < 2; i++) {
        int by = 108 + i * 32;
        int sel = (i == over_sel);
        draw_stone_box(fb, 76, by, 168, 25, sel, 0);
        pvz_gfx_text_center(fb, 76, by + 9, 168, opts[i],
                            sel ? pvz_rgb(185, 255, 105) : pvz_rgb(225, 230, 224), 1);
    }
}

/* ---------- Public Lifecycle ---------- */

int pvz_init(void)
{
    if (pvz_gfx_init() < 0)
        return -1;
    if (pvz_gfx_load_bg(BG_MENU) < 0)
        return -1;

    static const char *const sfx_paths[SFX_COUNT] = {
        "s00.wav", "s01.wav", "s02.wav", "s03.wav",
        "s04.wav", "s05.wav", "s06.wav", "s07.wav",
        "s08.wav", "s09.wav", "s10.wav", "s11.wav",
        "s12.wav", "s13.wav",
    };
    for (int i = 0; i < SFX_COUNT; i++) {
        sfx[i] = eapp_sound_load(sfx_paths[i]);
    }
    bgm_snd = eapp_sound_load("bgm.wav");
    if (!bgm_snd)
        eapp_log("pvz: bgm.wav load FAILED");
    else
        eapp_log("pvz: bgm.wav loaded OK");

    save_load();
    apply_audio_settings(1);
    eapp_log(eapp_sound_playing(bgm_snd) ? "pvz: bgm playing after init=1" : "pvz: bgm playing after init=0");
    screen = SCR_MAIN_MENU;
    menu_sel = 0;
    tick_count = 0;
    wheel_accum = 0;
    return 0;
}

void pvz_shutdown(void)
{
    if (bgm_snd) {
        eapp_sound_stop(bgm_snd);
        eapp_sound_free(bgm_snd);
        bgm_snd = NULL;
    }
    for (int i = 0; i < SFX_COUNT; i++) {
        if (sfx[i]) {
            eapp_sound_free(sfx[i]);
            sfx[i] = NULL;
        }
    }
    pvz_gfx_shutdown();
}

static void step_30hz(void)
{
    tick_count++;
    if (bgm_restart_t > 0) {
        if (--bgm_restart_t == 0 && bgm_snd && save.bgm_on && save.bgm_vol > 0) {
            eapp_sound_set_play_count(bgm_snd, 0);
            eapp_sound_play(bgm_snd);
        }
    }
    if (screen == SCR_PLAYING) {
        snapshot_prev_positions();
        update_playing();
    }
}

void pvz_update(uint32_t now_ms)
{
    if (!prev_update_ms) {
        prev_update_ms = now_ms;
        tick_accum_3x = 0;
        render_alpha = 256;
        step_30hz();
        return;
    }
    uint32_t dt = now_ms - prev_update_ms;
    if (dt > 100u)
        dt = 100u;
    prev_update_ms = now_ms;
    /* 100 / 3 = 33.333 ms per logic step -> exact 30 Hz gameplay at both 30 FPS and 60 FPS. */
    tick_accum_3x += dt * 3u;
    while (tick_accum_3x >= 100u) {
        tick_accum_3x -= 100u;
        step_30hz();
    }
    render_alpha = (int32_t)((tick_accum_3x * 256u) / 100u);
}

void pvz_render(const struct eapp_framebuffer *fb)
{
    switch (screen) {
    case SCR_MAIN_MENU:    render_main_menu(fb); break;
    case SCR_LEVEL_SELECT: render_level_select(fb); break;
    case SCR_ALMANAC:      render_almanac(fb); break;
    case SCR_SEED_CHOOSER: render_seed_chooser(fb); break;
    case SCR_PLAYING:      render_playing(fb); break;
    case SCR_PAUSE:        render_pause(fb); break;
    case SCR_SOUNDS:       render_sounds(fb); break;
    case SCR_LEVEL_WIN:    render_level_win(fb); break;
    case SCR_GAME_OVER:    render_game_over(fb); break;
    default: break;
    }
}
