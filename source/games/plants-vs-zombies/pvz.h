/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef PVZ_H
#define PVZ_H

#include "eapp_draw.h"
#include "eapp_libc.h"
#include "pvz_sprites.h"

#define PVZ_SCR_W 320
#define PVZ_SCR_H 240
#define PVZ_FPS   30

#define PVZ_COLS      9
#define PVZ_MAX_ROWS  6
#define PVZ_MAX_SLOTS 7

#define PVZ_MAX_ZOMBIES 48
#define PVZ_MAX_PROJS   64
#define PVZ_MAX_SUNS    24
#define PVZ_MAX_FX      24

/* RGB565 helper (little-endian framebuffer) */
static inline uint16_t pvz_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r >> 3) << 11) |
                      ((uint16_t)(g >> 2) << 5) |
                      (uint16_t)(b >> 3));
}

/* Sprite draw flags */
enum {
    SPR_NONE  = 0,
    SPR_FLIPX = 1 << 0,
    SPR_FLASH = 1 << 1, /* white damage flash */
    SPR_CHILL = 1 << 2, /* blue snow/ice tint */
    SPR_DIM   = 1 << 3, /* darkened seed card */
    SPR_HYPNO = 1 << 4, /* magenta hypnotized tint */
};

/* Background indices (assets/bg0.bin..bg6.bin) */
enum {
    BG_MENU = 0,
    BG_DAY,
    BG_NIGHT,
    BG_POOL,
    BG_FOG,
    BG_ROOF,
    BG_DAY_TUT,
    BG_COUNT,
};

/* World types */
enum {
    WORLD_DAY = 0,
    WORLD_NIGHT,
    WORLD_POOL,
    WORLD_FOG,
    WORLD_ROOF,
    WORLD_COUNT,
};

/* Sound effect slots (assets/s00.wav..s13.wav) */
enum {
    SFX_SHOOT = 0,
    SFX_SPLAT,
    SFX_CLINK,
    SFX_SUN,
    SFX_PLANT,
    SFX_SHOVEL,
    SFX_BOOM,
    SFX_FREEZE,
    SFX_CHOMP,
    SFX_MOWER,
    SFX_WAVE,
    SFX_WIN,
    SFX_LOSE,
    SFX_CLICK,
    SFX_COUNT,
};

/* 31 Plant types (matches SEED_* sprite order and Adventure unlock order) */
enum pvz_plant_type {
    PL_PEASHOOTER = 0,
    PL_SUNFLOWER,
    PL_CHERRY_BOMB,
    PL_WALLNUT,
    PL_POTATO_MINE,
    PL_SNOW_PEA,
    PL_CHOMPER,
    PL_REPEATER,
    PL_PUFF_SHROOM,
    PL_SUN_SHROOM,
    PL_FUME_SHROOM,
    PL_GRAVE_BUSTER,
    PL_HYPNO_SHROOM,
    PL_SCAREDY_SHROOM,
    PL_ICE_SHROOM,
    PL_DOOM_SHROOM,
    PL_LILY_PAD,
    PL_SQUASH,
    PL_THREEPEATER,
    PL_TANGLE_KELP,
    PL_JALAPENO,
    PL_SPIKEWEED,
    PL_TORCHWOOD,
    PL_TALLNUT,
    PL_SEA_SHROOM,
    PL_CACTUS,
    PL_STARFRUIT,
    PL_CABBAGE_PULT,
    PL_FLOWER_POT,
    PL_KERNEL_PULT,
    PL_MELON_PULT,
    PL_COUNT,
};

/* 21 Zombie types */
enum pvz_zombie_type {
    ZT_REGULAR = 0,
    ZT_FLAG,
    ZT_CONE,
    ZT_BUCKET,
    ZT_DOOR,
    ZT_DUCKY,
    ZT_POLE,
    ZT_NEWSPAPER,
    ZT_FOOTBALL,
    ZT_DANCING,
    ZT_BACKUP,
    ZT_SNORKEL,
    ZT_JACK,
    ZT_BALLOON,
    ZT_DIGGER,
    ZT_POGO,
    ZT_LADDER,
    ZT_CATAPULT,
    ZT_GARGANTUAR,
    ZT_IMP,
    ZT_ZOMBOSS,
    ZT_COUNT,
};

/* Projectile types */
enum {
    PROJ_PEA = 0,
    PROJ_FROZEN,
    PROJ_FIRE,
    PROJ_SPORE,
    PROJ_CABBAGE,
    PROJ_KERNEL,
    PROJ_BUTTER,
    PROJ_MELON,
    PROJ_STAR,
    PROJ_BASKETBALL, /* Catapult zombie lobbed at plants */
    PROJ_ZFIREBALL,  /* Zomboss fireball rolling left */
    PROJ_ZICEBALL,   /* Zomboss iceball rolling left */
};

/* Floating effect types */
enum {
    FX_NONE = 0,
    FX_POWIE,
    FX_SPUDOW,
    FX_DOOM,
    FX_FLAME,
    FX_FUME,
    FX_ICE,
    FX_ASH,
};

/* Screen states */
enum {
    SCR_MAIN_MENU = 0,
    SCR_LEVEL_SELECT,
    SCR_ALMANAC,
    SCR_SEED_CHOOSER,
    SCR_PLAYING,
    SCR_PAUSE,
    SCR_SOUNDS,
    SCR_LEVEL_WIN,
    SCR_GAME_OVER,
};

/* Static plant definition */
struct pvz_plant_def {
    const char *name;
    const char *desc;
    uint16_t cost;
    uint16_t hp;
    uint16_t recharge_ticks; /* at 30 FPS */
    uint16_t fire_ticks;     /* attack or sun production interval */
    uint16_t seed_spr;
    uint16_t spr0;
    uint16_t spr1;
    uint8_t aquatic;         /* 1 = water only (Lily Pad, Tangle Kelp, Sea-shroom) */
    uint8_t is_base;         /* 1 = Lily Pad or Flower Pot (supports plant on top) */
};

/* Static zombie definition */
struct pvz_zombie_def {
    const char *name;
    const char *desc;
    uint16_t hp;
    uint16_t armor;
    uint8_t speed;           /* pixels per 16 frames (Q4) */
    uint8_t cost;            /* wave budget cost */
    uint16_t spr_w0;
    uint16_t spr_w1;
    uint16_t spr_eat;
    uint8_t flags;           /* bit 0: shield(bypassed by lob/fume), bit 1: metal, bit 2: aquatic */
};

/* Tile plant instance (supports base Lily Pad / Flower Pot + top plant) */
struct pvz_tile {
    int8_t base_type;    /* -1, PL_LILY_PAD, or PL_FLOWER_POT */
    int16_t base_hp;
    int8_t plant_type;   /* -1 or 0..PL_COUNT-1 */
    int16_t hp;
    int16_t timer;       /* shoot cooldown, arm timer, chew timer, grow timer */
    int16_t aux;         /* state: armed(Potato), big(Sun-shroom), burst(Repeater), hiding(Scaredy) */
    uint8_t anim_t;
    uint8_t shoot_flash; /* >0 shows shooting pose */
    uint8_t has_grave;   /* 1 = tombstone occupies tile */
    uint8_t has_ladder;  /* 1 = ladder placed on Wall-nut/Tall-nut */
};

/* Active zombie instance */
struct pvz_zombie {
    uint8_t active;
    uint8_t type;
    uint8_t row;
    uint8_t flags;       /* bit0: eating, bit1: vaulted/unarmed, bit2: enraged, bit3: hypno, bit4: airborne/submerged, bit5: underground */
    int32_t x_fp;        /* Q8 fixed-point screen X */
    int32_t prev_x_fp;   /* previous 30 Hz tick X for 60 FPS render interpolation */
    int16_t hp;
    int16_t armor;
    int16_t max_hp;
    uint16_t chill_t;    /* chilled remaining ticks */
    uint16_t freeze_t;   /* frozen/buttered remaining ticks */
    uint16_t aux_t;      /* bite cooldown, jack explode timer, dance summon, boss attack */
    uint8_t flash_t;     /* white damage flash ticks */
    uint8_t anim_t;
};

/* Active projectile */
struct pvz_proj {
    uint8_t active;
    uint8_t type;
    uint8_t row;
    uint8_t dmg;
    int32_t x_fp;        /* Q8 screen X */
    int32_t y_fp;        /* Q8 screen Y */
    int32_t prev_x_fp;   /* previous 30 Hz tick X for 60 FPS interpolation */
    int32_t prev_y_fp;   /* previous 30 Hz tick Y for 60 FPS interpolation */
    int16_t vx_fp;       /* Q8 velocity X */
    int16_t vy_fp;       /* Q8 velocity Y */
    int16_t ay_fp;       /* Q8 gravity for lobbed projectiles */
    int16_t target_x;    /* target X for lobbed shots */
    uint8_t pierce_hit;  /* bitmask / counter for torchwood pass */
};

/* Collectible sun orb */
struct pvz_sun {
    uint8_t active;
    uint8_t collected;   /* 1 = flying toward top-left sun counter */
    uint8_t value;       /* 15 or 25 */
    uint16_t life_t;     /* despawn timer */
    int32_t x_fp;
    int32_t y_fp;
    int32_t prev_x_fp;
    int32_t prev_y_fp;
    int16_t target_y;    /* landing Y for sky/flower sun */
};

/* Lane lawn mower / pool cleaner / roof cleaner */
struct pvz_mower {
    uint8_t state;       /* 0 = gone, 1 = parked, 2 = active rolling */
    int16_t x;
    int16_t prev_x;
};

/* Visual explosion / fume / ash effect */
struct pvz_fx {
    uint8_t type;
    uint8_t row;
    int16_t x;
    int16_t y;
    uint8_t timer;
    uint8_t max_timer;
};

/* Persistent save structure */
#define PVZ_SAVE_MAGIC_V1 0x50565A31u
#define PVZ_SAVE_MAGIC    0x50565A32u
struct pvz_save {
    uint32_t magic;
    uint8_t max_level;        /* 0..49 highest unlocked level index */
    uint8_t cur_level;        /* 0..49 current adventure level */
    uint8_t unlocked_plants;  /* 1..PL_COUNT count of unlocked plants */
    uint8_t adventure_won;    /* 1 after beating 5-10 */
    uint8_t sfx_on;           /* 1 = enabled */
    uint8_t bgm_on;           /* 1 = enabled */
    uint8_t sfx_vol;          /* 0..10 */
    uint8_t bgm_vol;          /* 0..10 */
};

/* GFX module (pvz_gfx.c) */
int pvz_gfx_init(void);
void pvz_gfx_shutdown(void);
int pvz_gfx_load_bg(int bg_id);
void pvz_gfx_blit_bg(const struct eapp_framebuffer *fb);
void pvz_gfx_sprite(const struct eapp_framebuffer *fb, int spr_id, int x, int y, uint8_t flags);
void pvz_gfx_sprite_tl(const struct eapp_framebuffer *fb, int spr_id, int x, int y, uint8_t flags);
void pvz_gfx_sprite_size(int spr_id, int *w, int *h);
void pvz_gfx_fill_alpha(const struct eapp_framebuffer *fb, int x, int y, int w, int h,
                        uint16_t color, uint8_t alpha);
void pvz_gfx_text(const struct eapp_framebuffer *fb, int x, int y, const char *s,
                  uint16_t color, unsigned scale);
void pvz_gfx_text_center(const struct eapp_framebuffer *fb, int x, int y, unsigned w,
                         const char *s, uint16_t color, unsigned scale);
void pvz_gfx_text_right(const struct eapp_framebuffer *fb, int x, int y, unsigned w,
                        const char *s, uint16_t color, unsigned scale);

/* Game module (pvz_game.c) */
int pvz_init(void);
void pvz_shutdown(void);
void pvz_on_button(uint8_t button, uint8_t type);
void pvz_on_wheel(const struct eapp_wheel *wheel);
void pvz_update(uint32_t now_ms);
void pvz_render(const struct eapp_framebuffer *fb);

#endif
