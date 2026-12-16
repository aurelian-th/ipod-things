/* SPDX-License-Identifier: GPL-3.0-only */

/* Enhancements to Apple's native Settings > General > About screen:
 *
 * 1. Page-turn slide direction: in RetailOS 2.0.5, the About card templates
 *    (Capacity, Count, ID) set FullScreen (kind 8) enter=17 and leave=18,
 *    which ignore the `popping` argument and hardcode right-to-left slides.
 *    Style 28 in UI_AnimateInstanceIn (0x08177920) and UI_AnimateInstanceOut
 *    (0x0817811c) honors `popping` on separate layers (layer 1 in, layer 2 out):
 *      - popping=1 (navigator.PushLayout):   in from +320, out to -320 (forward)
 *      - popping=0 (navigator.SwitchLayout): in from -320, out to +320 (backward)
 *    Patching enter/leave[LayoutKind_FullScreen] to 28 on the About card TMLTs
 *    and binding next/select to PushLayout and prev to SwitchLayout gives true
 *    forward and backward page-turn animations.
 *
 * 2. Extensions count: appends "Extensions" (enabled/installed) in the empty
 *    bottom-right slot (y=189) of SettingsMenu_AboutCount_Template. */

#include "ui/about.h"
#include "loader/loader.h"
#include "osos-2.0.5.h"
#include "ui/format.h"
#include "ui/resources.h"
#include <stddef.h>

static uint32_t about_id;
static uint32_t stats_time_us;
static uint8_t stats_valid;
static char count_buf[16];

struct about_page_sevt {
    uint32_t layout_id;
    const char *next_layout;
    const char *prev_layout;
};

static const struct about_page_sevt about_pages[] = {
    {RES_About_Screen_Capacity_Layout, "SettingsMenu_About_Screen_Count_Layout",
     "SettingsMenu_About_Screen_Basic_Layout"},
    {RES_About_Screen_Count_Layout, "SettingsMenu_About_Screen_Basic_Layout",
     "SettingsMenu_About_Screen_Capacity_Layout"},
    {RES_About_Screen_Basic_Layout, "SettingsMenu_About_Screen_Capacity_Layout",
     "SettingsMenu_About_Screen_Count_Layout"},
    {RES_About_Accessory_Capacity_Layout, "SettingsMenu_AboutWithAccessory_Screen_Count_Layout",
     "SettingsMenu_AboutWithAccessory_Screen_Accessory_Layout"},
    {RES_About_Accessory_Count_Layout, "SettingsMenu_AboutWithAccessory_Screen_Basic_Layout",
     "SettingsMenu_AboutWithAccessory_Screen_Capacity_Layout"},
    {RES_About_Accessory_Basic_Layout, "SettingsMenu_AboutWithAccessory_Screen_Accessory_Layout",
     "SettingsMenu_AboutWithAccessory_Screen_Count_Layout"},
    {RES_About_Accessory_Accessory_Layout, "SettingsMenu_AboutWithAccessory_Screen_Capacity_Layout",
     "SettingsMenu_AboutWithAccessory_Screen_Basic_Layout"},
};

static void write_page_sevt(struct core_writer *w, const struct about_page_sevt *p)
{
    core_write_word(w, 3);
    core_write_event(w, "button.next.up", "", "navigator.PushLayout", &p->next_layout, 1);
    core_write_event(w, "button.prev.up", "", "navigator.SwitchLayout", &p->prev_layout, 1);
    core_write_event(w, "button.select.up", "", "navigator.PushLayout", &p->next_layout, 1);
}

static void fix_about_templates(void *bank)
{
    static const uint32_t templates[] = {
        RES_About_Capacity_Template,
        RES_About_Count_Template,
        RES_About_ID_Template,
    };
    for (uint32_t i = 0; i < sizeof templates / sizeof templates[0]; i++) {
        uint32_t bytes = 0;
        const void *orig = ResourceBank_GetResource(bank, Resource_TMLT, templates[i], &bytes);
        if (!orig || bytes == 0 || bytes > 512)
            continue;
        uint8_t copy[512];
        const uint8_t *src = orig;
        for (uint32_t k = 0; k < bytes; k++)
            copy[k] = src[k];
        struct core_block block;
        if (!core_block_at(copy, 0, &block) ||
            block.bytes < TemplateResource_styles + (LayoutKind_FullScreen + 1) * TemplateStyle_bytes)
            continue;
        uint8_t *rec = (uint8_t *)block.data + TemplateResource_styles +
                       LayoutKind_FullScreen * TemplateStyle_bytes;
        rec[TemplateStyle_enter] = 28;
        rec[TemplateStyle_enter + 1] = 0;
        rec[TemplateStyle_leave] = 28;
        rec[TemplateStyle_leave + 1] = 0;
        core_resource_set(Resource_TMLT, templates[i], copy, bytes);
    }
}

static void fix_about_sevt(void)
{
    uint8_t buf[384];
    for (uint32_t i = 0; i < sizeof about_pages / sizeof about_pages[0]; i++) {
        struct core_writer measure = {NULL, 0};
        write_page_sevt(&measure, &about_pages[i]);
        if (measure.at > sizeof buf)
            continue;
        struct core_writer w = {buf, 0};
        write_page_sevt(&w, &about_pages[i]);
        core_resource_set(Resource_SEVT, about_pages[i].layout_id, buf, w.at);
    }
}

static void extend_count_template(void *bank)
{
    uint32_t bytes = 0;
    const void *views = ResourceBank_GetResource(bank, Resource_View, RES_About_Count_Template, &bytes);
    if (!views || bytes < 4)
        return;
    uint32_t count = core_blocks_count(views);
    struct core_block label_proto = {NULL, 0, 0};
    struct core_block value_proto = {NULL, 0, 0};
    for (uint32_t i = 0; i < count; i++) {
        struct core_block b;
        if (!core_block_at(views, i, &b) || b.bytes < TextViewDescriptor_source + 4)
            continue;
        int32_t top = (int32_t)core_word_at(b.data, ViewDescriptor_top_offset);
        int32_t left = (int32_t)core_word_at(b.data, ViewDescriptor_left_offset);
        int32_t right = (int32_t)core_word_at(b.data, ViewDescriptor_right_offset);
        if (top == 171 && left == 174)
            label_proto = b;
        else if (top == 171 && right == -14)
            value_proto = b;
    }
    if (!label_proto.data || !value_proto.data)
        return;

    uint32_t lbl_words[8] = {
        ViewDescriptor_top_offset, 189,
        ViewDescriptor_right_offset, 82,
        ViewDescriptor_id, about_id + 0,
        TextViewDescriptor_source, about_id + 0,
    };
    uint32_t val_words[8] = {
        ViewDescriptor_top_offset, 189,
        ViewDescriptor_left_offset, 54,
        ViewDescriptor_id, about_id + 1,
        TextViewDescriptor_source, about_id + 1,
    };

    for (int pass = 0; pass < 2; pass++) {
        static uint8_t *out;
        static uint32_t out_bytes;
        struct core_writer w = {pass ? out : NULL, 0};
        core_write_word(&w, count + 2);
        for (uint32_t i = 0; i < count; i++) {
            struct core_block b;
            core_block_at(views, i, &b);
            uint32_t begin = core_write_block_begin(&w, b.kind);
            core_write_bytes(&w, b.data, b.bytes);
            core_write_block_end(&w, begin);
        }
        uint32_t b1 = core_write_block_begin(&w, label_proto.kind);
        core_write_copy(&w, label_proto.data, label_proto.bytes, lbl_words, 4);
        core_write_block_end(&w, b1);

        uint32_t b2 = core_write_block_begin(&w, value_proto.kind);
        core_write_copy(&w, value_proto.data, value_proto.bytes, val_words, 4);
        core_write_block_end(&w, b2);

        if (pass == 0) {
            out_bytes = w.at;
            out = Heap_AllocateZeroed(out_bytes);
            if (!out)
                return;
        } else {
            core_resource_set(Resource_View, RES_About_Count_Template, out, w.at);
            Heap_Free(out);
        }
    }
}

void core_about_init(void *bank)
{
    fix_about_sevt();
    fix_about_templates(bank);
    about_id = core_resource_take(0, 2);
    if (!about_id)
        return;
    for (uint32_t i = 0; i < 2; i++)
        core_set_source(about_id + i, about_id + i, SourceDestination_Title);
    extend_count_template(bank);
}

static void refresh_stats(void)
{
    uint32_t now = Clock_GetMicroseconds();
    if (stats_valid && (uint32_t)(now - stats_time_us) < 1000000u)
        return;
    uint32_t enabled = 0, installed = 0, storage = 0;
    core_loader_disk_stats(&enabled, &installed, &storage);
    char *p = core_put_number(count_buf, count_buf + sizeof count_buf, enabled);
    p = core_put_text(p, count_buf + sizeof count_buf, "/");
    core_put_number(p, count_buf + sizeof count_buf, installed);
    stats_time_us = now;
    stats_valid = 1;
}

int core_about_property(uint32_t type, uint32_t id, uint32_t out)
{
    if (!about_id || id < about_id || id >= about_id + 2)
        return 0;
    if (type != Property_String)
        return 0;
    switch (id - about_id) {
    case 0:
        *(const char **)out = "Extensions";
        return 1;
    case 1:
        refresh_stats();
        *(const char **)out = count_buf;
        return 1;
    default:
        return 0;
    }
}
