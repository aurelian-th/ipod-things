/* SPDX-License-Identifier: GPL-3.0-only */

/* Categorized Settings menu: replaces the flat stock Settings list with six
 * categories (General, Display & Appearance, Audio & Playback, Performance,
 * Utilities & Extensions, Developer Options). The four categories holding stock
 * Apple rows or extension RV_MENU_SETTINGS rows clone TSilverSettingsMenuListCntlr
 * lazily on first push and borrow Apple's original SDRAM row blocks so dynamic
 * visibility (Volume Limit, Radio Regions) and stock handlers continue to work
 * natively. Performance and Developer Options are pure core dynamic lists. */

#include "ui/settings_menu.h"
#include "osos-2.0.5.h"
#include "ui/bitmaps.h"
#include "ui/clones.h"
#include "ui/lists.h"
#include "ui/menus.h"
#include "ui/panes.h"
#include "ui/resources.h"
#include "ui/screens.h"
#include <stddef.h>

#define ROW_BYTES 0x98
#define CAT_IDS 16

enum {
    CAT_GENERAL,
    CAT_DISPLAY,
    CAT_AUDIO,
    CAT_UTILITIES,
    CAT_COUNT
};

static const uint32_t general_stock[] = {
    RES_SettingsMenu_About_Item,
    RES_SettingsMenu_DateTime_Item,
    RES_SettingsMenu_Language_Item,
    RES_SettingsMenu_MainMenu_Item,
    RES_SettingsMenu_MusicMenu_Item,
    RES_SettingsMenu_SortBy_Item,
    RES_SettingsMenu_Legal_Item,
    RES_SettingsMenu_ResetSettings_Item,
};

static const uint32_t display_stock[] = {
    RES_SettingsMenu_Brightness_Item,
    RES_SettingsMenu_Backlight_Item,
};

static const uint32_t audio_stock[] = {
    RES_SettingsMenu_Shuffle_Item,
    RES_SettingsMenu_Repeat_Item,
    RES_SettingsMenu_SoundCheck_Item,
    RES_SettingsMenu_EQ_Item,
    RES_SettingsMenu_VolumeLimit_Item,
    RES_SettingsMenu_Audiobooks_Item,
    RES_SettingsMenu_Clicker_Item,
    RES_SettingsMenu_RadioRegions_Item,
};

static const struct rv_bitmap icon_general = {"general"};
static const struct rv_bitmap icon_display = {"display"};
static const struct rv_bitmap icon_audio = {"audio"};
static const struct rv_bitmap icon_optimize = {"optimize"};
static const struct rv_bitmap icon_extensions = {"extensions"};
static const struct rv_bitmap icon_developer = {"developer"};

struct category {
    const char *title;
    const char *caption;
    const struct rv_bitmap *icon;
    const uint32_t *stock;
    uint32_t stock_count;
    uint32_t id; /* +0 screen, +1 layout, +2 title, +3 items, +4 sentinel, +5..11 clones, +12..15 pane */
    uint8_t built;
};

static struct category categories[CAT_COUNT] = {
    [CAT_GENERAL] = {"General", "About, Date, Language", &icon_general, general_stock,
                     sizeof general_stock / sizeof general_stock[0], 0, 0},
    [CAT_DISPLAY] = {"Display & Theme", "Brightness, Backlight, Themes", &icon_display,
                     display_stock, sizeof display_stock / sizeof display_stock[0], 0, 0},
    [CAT_AUDIO] = {"Audio & Playback", "Shuffle, EQ, Volume, Audio", &icon_audio, audio_stock,
                   sizeof audio_stock / sizeof audio_stock[0], 0, 0},
    [CAT_UTILITIES] = {"Utilities", "Extensions, Sync, Tools", &icon_extensions, NULL,
                       0, 0, 0},
};

static void *bank;
static uint8_t active;
static uint32_t title_prop;
static const char *active_title;
static void *active_controller;

static const void *stock_res(uint32_t type, uint32_t id, uint32_t *bytes)
{
    return ResourceBank_GetResource(bank, type, id, bytes);
}

/* Finds a layout's stock status bar title SORC id, 0 if none. */
static uint32_t layout_title_sorc(uint32_t layout_id)
{
    uint32_t bytes;
    const void *slyt = stock_res(Resource_SLyt, layout_id, &bytes);
    struct core_block list, instance, view, option;
    uint32_t vcvs_id = 0;
    for (uint32_t l = 0; slyt && !vcvs_id && core_block_at(slyt, l, &list); l++) {
        const void *ssin = stock_res(Resource_SSin, core_word_at(list.data, 0), &bytes);
        for (uint32_t i = 0; ssin && core_block_at(ssin, i, &instance); i++)
            if (core_word_at(instance.data, SsinInstance_template) == RES_StatusBarWhite_Template) {
                vcvs_id = core_word_at(instance.data, SsinInstance_view_bindings);
                break;
            }
    }
    const void *vcvs = vcvs_id ? stock_res(Resource_VCvs, vcvs_id, &bytes) : NULL;
    if (!vcvs || !core_block_at(vcvs, 0, &view) || view.kind != RES_StatusBarWhite_Text)
        return 0;
    for (uint32_t o = 0; core_block_at(view.data, o, &option); o++)
        if (option.kind == Resource_SORC)
            return core_word_at(option.data, 0);
    return 0;
}

static int category_has_anchor(int cat, uint32_t after)
{
    if (cat < 0 || cat >= CAT_UTILITIES)
        return 0;
    if (after == RES_SettingsMenu_Legal_Item)
        return 0; /* Legal-anchored extension rows belong in Utilities & Extensions */
    const struct category *c = &categories[cat];
    for (uint32_t i = 0; i < c->stock_count; i++)
        if (c->stock[i] == after)
            return 1;
    return 0;
}

static int is_utilities_anchor(uint32_t after)
{
    if (after == CORE_SETTINGS_ROOT_ANCHOR)
        return 0;
    for (int c = 0; c < CAT_UTILITIES; c++)
        if (category_has_anchor(c, after))
            return 0;
    return 1;
}

int core_settings_menu_active(void)
{
    return active;
}

int core_settings_menu_owns_screen(uint32_t screen_id)
{
    if (!active || !screen_id)
        return 0;
    for (int c = 0; c < CAT_COUNT; c++)
        if (categories[c].id == screen_id)
            return 1;
    return 0;
}

int core_settings_menu_serves_row(uint32_t screen_id, uint32_t after)
{
    if (!active)
        return screen_id == RES_SettingsMenu_Main_Screen;
    if (screen_id == RES_SettingsMenu_Main_Screen)
        return after == CORE_SETTINGS_ROOT_ANCHOR;
    for (int c = 0; c < CAT_COUNT; c++) {
        if (categories[c].id != screen_id)
            continue;
        return c == CAT_UTILITIES ? is_utilities_anchor(after) : category_has_anchor(c, after);
    }
    return 0;
}

int core_settings_menu_property(uint32_t type, uint32_t id, uint32_t out)
{
    if (!active)
        return 0;
    if (title_prop && id == title_prop && type == Property_String) {
        *(const char **)out = active_title ? active_title : "Settings";
        return 1;
    }
    for (int c = 0; c < CAT_COUNT; c++) {
        uint32_t base = categories[c].id;
        if (!base || id < base || id >= base + CAT_IDS)
            continue;
        if (id == base + 2 && type == Property_String) {
            *(const char **)out = categories[c].title;
            return 1;
        }
        if (id == base + 12 && type == Property_String) {
            *(const char **)out = categories[c].caption;
            return 1;
        }
        if (id == base + 13 && type == Property_Bitmap) {
            const void *bmp = core_bitmap_icon(NULL, categories[c].icon);
            if (!bmp)
                return 0;
            *(const void **)out = bmp;
            return 1;
        }
        if (id == base + 14 && type == Property_Bitmap) {
            *(const void **)out =
                ResourceService_GetBitmap(UI_GetResourceService(), RES_SettingsPreview_Background_Image);
            return 1;
        }
        if (id == base + 15 && type == Property_String) {
            *(const char **)out = categories[c].title;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* Volume Limit and its combination screens pop to a named ancestor.
 * Keep the multi-screen pop and the separate EU targets intact. */
static void bind_volume_return(uint32_t audio, uint8_t *scratch, uint32_t capacity)
{
    static const char root[] = "SettingsMenus_Main_Screen";
    static const char target[] = "RvAudio_Playback_Category";
    static const char *const layouts[] = {
        "Settings_VolumeLimitControl_Layout",
        "VolumeLimitLock_Screen_Locked",
        "VolumeLimitLock_Screen_Unlocked",
        "VolumeLimitLock_Screen_Incorrect_Layout",
    };
    _Static_assert(sizeof root == sizeof target, "event argument size");
    uint32_t name[CppString_bytes / 4];
    CppString_Init(name, target);
    *ResourceNames_FindOrInsertSlot(ResourceNameMap, name) = audio;
    CppString_Destroy(name);

    for (unsigned i = 0; i < sizeof layouts / sizeof layouts[0]; i++) {
        CppString_Init(name, layouts[i]);
        uint32_t layout = ResourceName_GetId(name);
        CppString_Destroy(name);
        if (!layout)
            continue;
        uint32_t bytes;
        const uint8_t *events = stock_res(Resource_SEVT, layout, &bytes);
        if (!events || bytes > capacity)
            continue;
        struct core_writer copy = {scratch, 0};
        core_write_bytes(&copy, events, bytes);
        int changed = 0;
        for (uint32_t pos = 4; pos + sizeof root - 1 <= bytes; pos++) {
            if (scratch[pos] != root[0] || core_word_at(scratch, pos - 4) != sizeof root - 1)
                continue;
            unsigned n = 0;
            while (n < sizeof root - 1 && scratch[pos + n] == root[n])
                n++;
            if (n == sizeof root - 1) {
                for (unsigned j = 0; j < n; j++)
                    scratch[pos + j] = target[j];
                changed = 1;
            }
        }
        if (changed)
            core_resource_set(Resource_SEVT, layout, scratch, bytes);
    }
}

/* Lazily builds a stock-backed Settings category screen on its first push. */
static int build_category(struct category *cat)
{
    if (cat->built)
        return 1;
    if (!cat->id)
        return 0;
    uint32_t screen = cat->id;
    uint32_t layout = screen + 1;
    uint32_t title = screen + 2;
    uint32_t items = screen + 3;
    uint32_t sentinel = screen + 4;
    uint32_t pane_vlyt = screen + 5;
    uint32_t next = screen + 6;
    uint32_t pane_src = screen + 12; /* +12 caption, +13 icon, +14 box, +15 label */

    uint32_t sevt_bytes, slst_main_bytes, slst_split_bytes, cevt_bytes, scst_bytes;
    const void *stock_sevt = stock_res(Resource_SEVT, RES_SettingsMenus_Legal_Layout, &sevt_bytes);
    const void *slst_main = stock_res(Resource_SLst, RES_SettingsMenu_Main_Screen, &slst_main_bytes);
    const void *slst_split = stock_res(Resource_SLst, RES_Settings_MainMenu_Screen, &slst_split_bytes);
    const void *cevt = stock_res(Resource_CEVT, RES_SettingsMenu_Main_Screen, &cevt_bytes);
    const void *scst = stock_res(Resource_SCST, RES_SettingsMenu_Main_Screen, &scst_bytes);
    const uint8_t *proto = core_lists_prototype(0);
    if (!stock_sevt || sevt_bytes < 4 || !slst_main || slst_main_bytes < 4 || !slst_split ||
        !cevt || !scst || !proto)
        return 0;

    uint32_t scratch_bytes = CORE_CLONE_SCRATCH_BYTES;
    if (sevt_bytes + 256 > scratch_bytes)
        scratch_bytes = sevt_bytes + 256;
    if (slst_main_bytes + 64 > scratch_bytes)
        scratch_bytes = slst_main_bytes + 64;
    uint8_t *scratch = Heap_AllocateZeroed(scratch_bytes);
    if (!scratch)
        return 0;

    /* 1. Single-row sentinel ITEM table intercepted in append_rows. */
    struct core_writer w = {scratch, 0};
    core_write_word(&w, 1);
    uint32_t begin = core_write_block_begin(&w, 0);
    uint32_t words[2] = {MenuRow_id, sentinel};
    core_write_copy(&w, proto, ROW_BYTES, words, 1);
    core_write_block_end(&w, begin);
    core_resource_set(Resource_ITEM, items, scratch, w.at);

    /* 2. Sources for the status bar title and initial preview pane. */
    core_set_source(title, title, SourceDestination_Title);
    for (uint32_t i = 0; i < 4; i++)
        core_set_source(pane_src + i, pane_src + i, SourceDestination_Title);

    /* 3. Initial split layout cloned from Settings > Main Menu with our pane and VSlt. */
    w.at = 0;
    uint32_t stock_pane =
        core_panes_write(&w, pane_src + 3, pane_src, pane_src + 1, pane_src + 2);
    if (!stock_pane) {
        Heap_Free(scratch);
        return 0;
    }
    core_panes_store(pane_vlyt, scratch, w.at, stock_pane);
    uint32_t vslt[5] = {1, 8, ViewBinding_ItemTable, RES_SettingsList_View, items};
    core_resource_set(Resource_VSlt, screen, vslt, sizeof vslt);
    struct layout_clone c = {RES_Settings_MainMenu_Layout, layout, RES_StatusBarWhite_Text, title,
                             0, stock_pane, pane_vlyt, NULL, 0};
    int built = core_clone_layout(&c, &next, scratch, scratch_bytes) && next <= pane_src;
    if (!built) {
        Heap_Free(scratch);
        return 0;
    }

    /* 4. SEVT: Menu pop + the seven stock Settings controller.Goto* bindings. */
    w.at = 0;
    uint32_t stock_ev_count = core_word_at(stock_sevt, 0);
    core_write_word(&w, 2 + stock_ev_count);
    core_write_event(&w, "button.menu.up", "", "navigator.PopTopScreen", NULL, 0);
    core_write_event(&w, "button.menu.pressandhold", "", "navigator.PopToMainScreen", NULL, 0);
    core_write_bytes(&w, (const uint8_t *)stock_sevt + 4, sevt_bytes - 4);
    core_resource_set(Resource_SEVT, layout, scratch, w.at);

    /* 5. SLst: our initial layout first, then all stock Settings preview layouts. */
    struct core_block first_split;
    if (!core_block_at(slst_split, 0, &first_split) ||
        first_split.bytes < ScreenLayoutEntry_bytes) {
        Heap_Free(scratch);
        return 0;
    }
    w.at = 0;
    core_write_word(&w, 1 + core_blocks_count(slst_main));
    begin = core_write_block_begin(&w, first_split.kind);
    uint32_t lword[2] = {ScreenLayoutEntry_layout, layout};
    core_write_copy(&w, first_split.data, first_split.bytes, lword, 1);
    core_write_block_end(&w, begin);
    core_write_bytes(&w, (const uint8_t *)slst_main + 4, slst_main_bytes - 4);
    core_resource_set(Resource_SLst, screen, scratch, w.at);

    /* 6. SCST and CEVT copied verbatim from stock Settings. */
    core_resource_set(Resource_SCST, screen, scst, scst_bytes);
    core_resource_set(Resource_CEVT, screen, cevt, cevt_bytes);

    if (cat == &categories[CAT_AUDIO])
        bind_volume_return(screen, scratch, scratch_bytes);
    Heap_Free(scratch);
    cat->built = 1;
    return 1;
}

static void open_category(int index, void *controller)
{
    if (!controller || index < 0 || index >= CAT_COUNT)
        return;
    struct category *cat = &categories[index];
    if (!build_category(cat))
        return;
    void *created = UI_CreateScreenController(UI_GetControllerRegistry(), cat->id, cat->id + 1,
                                              Transition_Standard);
    if (!created)
        return;
    active_controller = created;
    active_title = cat->title;
    if (title_prop)
        core_screens_notify(title_prop);
    void (*push)(void *, void *) =
        RV_FIELD(RV_FIELD(controller, 0, void **), ScreenController_push_method, void *);
    push(controller, created);
}

void core_settings_menu_left(void *controller)
{
    if (!controller || controller != active_controller)
        return;
    active_controller = NULL;
    active_title = "Settings";
    if (title_prop)
        core_screens_notify(title_prop);
}

static void open_general(const struct rv_context *ctx) { open_category(CAT_GENERAL, ctx->controller); }
static void open_display(const struct rv_context *ctx) { open_category(CAT_DISPLAY, ctx->controller); }
static void open_audio(const struct rv_context *ctx) { open_category(CAT_AUDIO, ctx->controller); }
static void open_utilities(const struct rv_context *ctx)
{
    open_category(CAT_UTILITIES, ctx->controller);
}

static const struct rv_menu_entry root_entries[] = {
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "General", .kind = RV_ROW_KIND_ACTION, .action = open_general},
     .caption = "About, Date, Language", .bitmap = &icon_general},
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "Display & Theme", .kind = RV_ROW_KIND_ACTION, .action = open_display},
     .caption = "Brightness, Backlight, Themes", .bitmap = &icon_display},
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "Audio & Playback", .kind = RV_ROW_KIND_ACTION, .action = open_audio},
     .caption = "Shuffle, EQ, Volume, Audio", .bitmap = &icon_audio},
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "Performance", .kind = RV_ROW_KIND_PUSH, .screen = "core.performance"},
     .caption = "Storage Mode, Power Profile", .bitmap = &icon_optimize},
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "Utilities", .kind = RV_ROW_KIND_ACTION, .action = open_utilities},
     .caption = "Extensions, Sync, Tools", .bitmap = &icon_extensions},
    {.menu = RV_MENU_SETTINGS, .after = CORE_SETTINGS_ROOT_ANCHOR,
     .row = {.label = "Developer Options", .kind = RV_ROW_KIND_PUSH, .screen = "core.developer"},
     .caption = "Profiler, FPS & Memory Bars", .bitmap = &icon_developer},
};

static int match_exact(uint32_t after, void *ctx)
{
    return after == *(const uint32_t *)ctx;
}

static int match_utilities(uint32_t after, void *ctx)
{
    (void)ctx;
    return is_utilities_anchor(after);
}

static const void *stock_settings_row(uint32_t item_id)
{
    uint32_t bytes, row_bytes;
    const void *items = stock_res(Resource_ITEM, RES_SettingsMenu_Items, &bytes);
    const void *row = items ? core_block_with_word(items, MenuRow_id, item_id, &row_bytes) : NULL;
    return row && row_bytes == ROW_BYTES ? row : NULL;
}

int core_settings_menu_append(uint32_t list, uint32_t id, uint32_t bytes, uint32_t metadata,
                              const struct core_next *next,
                              void (*emit_matching)(uint32_t list, uint32_t bytes,
                                                    uint32_t metadata, const struct core_next *next,
                                                    int (*match)(uint32_t after, void *ctx),
                                                    void *ctx))
{
    if (!active)
        return 0;

    /* Root Settings table: replace the 18 flat stock rows with our 6 categories. */
    if (id >= RES_SettingsMenu_About_Item && id <= RES_SettingsMenu_ResetSettings_Item) {
        if (id == RES_SettingsMenu_About_Item) {
            uint32_t root_anchor = CORE_SETTINGS_ROOT_ANCHOR;
            emit_matching(list, bytes, metadata, next, match_exact, &root_anchor);
        }
        return 1;
    }

    /* Category sentinel row: expand into that category's stock + extension rows. */
    for (int c = 0; c < CAT_COUNT; c++) {
        if (!categories[c].id || id != categories[c].id + 4)
            continue;
        if (c == CAT_UTILITIES) {
            emit_matching(list, bytes, metadata, next, match_utilities, NULL);
            return 1;
        }
        const struct category *cat = &categories[c];
        for (uint32_t i = 0; i < cat->stock_count; i++) {
            uint32_t sid = cat->stock[i];
            const void *row = stock_settings_row(sid);
            if (row)
                core_next_call(next, list, (uint32_t)row, bytes, metadata);
            if (sid != RES_SettingsMenu_Legal_Item)
                emit_matching(list, bytes, metadata, next, match_exact, &sid);
        }
        return 1;
    }
    return 0;
}

void core_settings_menu_init(void *resource_bank)
{
    bank = resource_bank;
    active = 1;
    active_title = "Settings";
    active_controller = NULL;
    title_prop = core_resource_take(0, 1);
    uint32_t slst_bytes;
    const void *slst = title_prop ? stock_res(Resource_SLst, RES_SettingsMenu_Main_Screen, &slst_bytes) : NULL;
    struct core_block entry;
    for (uint32_t i = 0; slst && core_block_at(slst, i, &entry); i++) {
        uint32_t sorc = layout_title_sorc(core_word_at(entry.data, ScreenLayoutEntry_layout));
        if (sorc)
            core_set_source(sorc, title_prop, SourceDestination_Title);
    }
    for (int c = 0; c < CAT_COUNT; c++) {
        categories[c].id = core_resource_take(0, CAT_IDS);
        categories[c].built = 0;
    }
}

void core_settings_menu_register(void)
{
    core_menus_register(NULL, root_entries, sizeof root_entries / sizeof root_entries[0]);
}
