/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef PVZ_LEVELS_H
#define PVZ_LEVELS_H

#include "pvz.h"

/* 50 Adventure Mode levels (Worlds 1..5, Levels 1..10).
 * Wave counts and zombie spawn pools match EA Mobile PvZ (bo.class). */
struct pvz_level_def {
    uint8_t world;        /* WORLD_DAY..WORLD_ROOF */
    uint8_t waves;        /* total waves (4..30) */
    uint8_t flags;        /* huge flag waves (1..3) */
    uint8_t active_mask;  /* bitmask of playable rows (0..5) */
    uint8_t graves;       /* starting grave count (Night/Fog) */
    int8_t reward_plant;  /* plant unlocked on completion, or -1 */
    uint32_t zombie_mask; /* allowed ZT_* bitmask (excluding ZT_REGULAR/FLAG/BACKUP/IMP) */
};

#define ZM(z) (1u << (z))

static const struct pvz_level_def pvz_levels[50] = {
    /* World 1: Day (1-1..1-10) */
    { WORLD_DAY,   4, 1, 0x04, 0, PL_SUNFLOWER,      0 }, /* 1-1: 1 lane */
    { WORLD_DAY,   6, 1, 0x0E, 0, PL_CHERRY_BOMB,    0 }, /* 1-2: 3 lanes */
    { WORLD_DAY,   8, 1, 0x0E, 0, PL_WALLNUT,        ZM(ZT_CONE) }, /* 1-3: 3 lanes */
    { WORLD_DAY,  10, 1, 0x1F, 0, PL_POTATO_MINE,    ZM(ZT_CONE) }, /* 1-4: 5 lanes */
    { WORLD_DAY,   8, 1, 0x1F, 0, PL_SNOW_PEA,       ZM(ZT_CONE) }, /* 1-5 */
    { WORLD_DAY,  10, 1, 0x1F, 0, PL_CHOMPER,        ZM(ZT_CONE) | ZM(ZT_POLE) }, /* 1-6 */
    { WORLD_DAY,  20, 2, 0x1F, 0, PL_REPEATER,       ZM(ZT_CONE) | ZM(ZT_POLE) }, /* 1-7 */
    { WORLD_DAY,  10, 1, 0x1F, 0, PL_PUFF_SHROOM,    ZM(ZT_CONE) | ZM(ZT_BUCKET) }, /* 1-8 */
    { WORLD_DAY,  20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_POLE) | ZM(ZT_BUCKET) }, /* 1-9 */
    { WORLD_DAY,  20, 2, 0x1F, 0, PL_SUN_SHROOM,     ZM(ZT_CONE) | ZM(ZT_POLE) | ZM(ZT_BUCKET) }, /* 1-10 */

    /* World 2: Night (2-1..2-10) */
    { WORLD_NIGHT, 10, 1, 0x1F, 3, PL_FUME_SHROOM,    ZM(ZT_NEWSPAPER) }, /* 2-1 */
    { WORLD_NIGHT, 20, 2, 0x1F, 4, PL_GRAVE_BUSTER,   ZM(ZT_CONE) | ZM(ZT_NEWSPAPER) }, /* 2-2 */
    { WORLD_NIGHT, 10, 1, 0x1F, 5, PL_HYPNO_SHROOM,   ZM(ZT_CONE) | ZM(ZT_DOOR) }, /* 2-3 */
    { WORLD_NIGHT, 20, 2, 0x1F, 5, PL_SCAREDY_SHROOM, ZM(ZT_CONE) | ZM(ZT_POLE) | ZM(ZT_DOOR) }, /* 2-4 */
    { WORLD_NIGHT, 10, 1, 0x1F, 6, PL_ICE_SHROOM,     ZM(ZT_CONE) | ZM(ZT_POLE) | ZM(ZT_NEWSPAPER) }, /* 2-5 */
    { WORLD_NIGHT, 10, 1, 0x1F, 5, PL_DOOM_SHROOM,    ZM(ZT_CONE) | ZM(ZT_FOOTBALL) }, /* 2-6 */
    { WORLD_NIGHT, 20, 2, 0x1F, 6, PL_LILY_PAD,       ZM(ZT_CONE) | ZM(ZT_DOOR) | ZM(ZT_FOOTBALL) }, /* 2-7 */
    { WORLD_NIGHT, 10, 1, 0x1F, 6, -1,                ZM(ZT_CONE) | ZM(ZT_DANCING) }, /* 2-8 */
    { WORLD_NIGHT, 20, 2, 0x1F, 7, -1,                ZM(ZT_CONE) | ZM(ZT_DOOR) | ZM(ZT_DANCING) }, /* 2-9 */
    { WORLD_NIGHT, 20, 2, 0x1F, 7, PL_SQUASH,         ZM(ZT_CONE) | ZM(ZT_DOOR) | ZM(ZT_FOOTBALL) | ZM(ZT_DANCING) }, /* 2-10 */

    /* World 3: Pool (3-1..3-10, 6 lanes, rows 2 & 3 water) */
    { WORLD_POOL, 10, 1, 0x3F, 0, PL_THREEPEATER,    ZM(ZT_CONE) | ZM(ZT_DUCKY) }, /* 3-1 */
    { WORLD_POOL, 20, 2, 0x3F, 0, PL_TANGLE_KELP,    ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_NEWSPAPER) | ZM(ZT_FOOTBALL) }, /* 3-2 */
    { WORLD_POOL, 20, 2, 0x3F, 0, PL_JALAPENO,       ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_SNORKEL) }, /* 3-3 */
    { WORLD_POOL, 30, 3, 0x3F, 0, PL_SPIKEWEED,      ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_POLE) | ZM(ZT_BUCKET) | ZM(ZT_SNORKEL) }, /* 3-4 */
    { WORLD_POOL, 20, 2, 0x3F, 0, PL_TORCHWOOD,      ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_SNORKEL) | ZM(ZT_FOOTBALL) }, /* 3-5 */
    { WORLD_POOL, 20, 2, 0x3F, 0, PL_TALLNUT,        ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_POLE) }, /* 3-6 */
    { WORLD_POOL, 30, 3, 0x3F, 0, PL_SEA_SHROOM,     ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_SNORKEL) }, /* 3-7 */
    { WORLD_POOL, 20, 2, 0x3F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_FOOTBALL) }, /* 3-8 */
    { WORLD_POOL, 30, 3, 0x3F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_POLE) | ZM(ZT_BUCKET) | ZM(ZT_SNORKEL) }, /* 3-9 */
    { WORLD_POOL, 30, 3, 0x3F, 0, PL_CACTUS,         ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_SNORKEL) | ZM(ZT_FOOTBALL) }, /* 3-10 */

    /* World 4: Fog (4-1..4-10, 6 lanes, rows 2 & 3 water + fog) */
    { WORLD_FOG,  10, 1, 0x3F, 3, PL_STARFRUIT,      ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_DOOR) | ZM(ZT_JACK) }, /* 4-1 */
    { WORLD_FOG,  20, 2, 0x3F, 3, PL_CABBAGE_PULT,   ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_FOOTBALL) | ZM(ZT_JACK) }, /* 4-2 */
    { WORLD_FOG,  10, 1, 0x3F, 3, PL_FLOWER_POT,     ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BALLOON) }, /* 4-3 */
    { WORLD_FOG,  20, 2, 0x3F, 4, PL_KERNEL_PULT,    ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BALLOON) | ZM(ZT_SNORKEL) }, /* 4-4 */
    { WORLD_FOG,  20, 2, 0x3F, 4, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_FOOTBALL) | ZM(ZT_JACK) }, /* 4-5 */
    { WORLD_FOG,  10, 1, 0x3F, 4, PL_MELON_PULT,     ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_DIGGER) }, /* 4-6 */
    { WORLD_FOG,  20, 2, 0x3F, 4, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_JACK) | ZM(ZT_DIGGER) }, /* 4-7 */
    { WORLD_FOG,  10, 1, 0x3F, 4, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_POGO) }, /* 4-8 */
    { WORLD_FOG,  20, 2, 0x3F, 5, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_BALLOON) | ZM(ZT_POGO) }, /* 4-9 */
    { WORLD_FOG,  20, 2, 0x3F, 5, -1,                ZM(ZT_CONE) | ZM(ZT_DUCKY) | ZM(ZT_BUCKET) | ZM(ZT_JACK) | ZM(ZT_BALLOON) | ZM(ZT_POGO) }, /* 4-10 */

    /* World 5: Roof (5-1..5-10, 5 sloped lanes, 5-10 = Dr. Zomboss!) */
    { WORLD_ROOF, 10, 1, 0x1F, 0, -1,                ZM(ZT_CONE) }, /* 5-1 */
    { WORLD_ROOF, 20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_POLE) | ZM(ZT_BUCKET) }, /* 5-2 */
    { WORLD_ROOF, 20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_LADDER) }, /* 5-3 */
    { WORLD_ROOF, 30, 3, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_FOOTBALL) | ZM(ZT_LADDER) | ZM(ZT_POGO) }, /* 5-4 */
    { WORLD_ROOF, 20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_BUCKET) | ZM(ZT_LADDER) }, /* 5-5 */
    { WORLD_ROOF, 20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_CATAPULT) }, /* 5-6 */
    { WORLD_ROOF, 30, 3, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_LADDER) | ZM(ZT_CATAPULT) }, /* 5-7 */
    { WORLD_ROOF, 20, 2, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_CATAPULT) | ZM(ZT_GARGANTUAR) }, /* 5-8 */
    { WORLD_ROOF, 30, 3, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_BUCKET) | ZM(ZT_JACK) | ZM(ZT_LADDER) | ZM(ZT_CATAPULT) | ZM(ZT_GARGANTUAR) }, /* 5-9 */
    { WORLD_ROOF, 30, 3, 0x1F, 0, -1,                ZM(ZT_CONE) | ZM(ZT_DOOR) | ZM(ZT_BUCKET) | ZM(ZT_POLE) | ZM(ZT_LADDER) | ZM(ZT_POGO) | ZM(ZT_GARGANTUAR) | ZM(ZT_ZOMBOSS) }, /* 5-10 BOSS */
};

#undef ZM

static const char *const pvz_world_names[WORLD_COUNT] = {
    "DAY", "NIGHT", "POOL", "FOG", "ROOF"
};

#endif
