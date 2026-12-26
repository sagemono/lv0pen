#include "rsx_driver.h"

#define RSX_FILE "device/graph_ctx_rsx.cc"

struct ctx_default {
    u32 offset;
    u32 value;
};
extern const u32 graph_ctx_rsx_init_table[162];
extern const ctx_default graph_ctx_rsx_defaults0[231];
extern const ctx_default graph_ctx_rsx_defaults1[368];
extern const ctx_default graph_ctx_rsx_defaults2[176];
struct ctx_run {
    u32 count;
    u32 offset;
};
extern const ctx_run graph_ctx_rsx_unit_runs[];

void graph_ctx_rsx::init_table(const u32 **table, u32 *count)
{
    *table = graph_ctx_rsx_init_table;
    *count = 162;
}

u32 graph_ctx_rsx::size()
{
    return 0x2CCE0;
}

void graph_ctx_rsx::offsets(u32 *on, u32 *self, u32 *pad, u32 *valid, u32 *id)
{
    *on = 48;
    *self = 0;
    *pad = 284;
    *valid = 3160;
    *id = 2492;
}

graph_ctx_rsx::~graph_ctx_rsx()
{
}

void graph_ctx_rsx::load_hw()
{
    int tiled = rsx_get_device()->m_bus->chip();
    u32 v = (tiled != 0 ? 0x3000000 : 0) + 0x80280FFF;
    rsx_wr32(0x400084, 0x401087C0);
    rsx_wr32(0x40008C, 0xE1DA8055);
    rsx_wr32(0x400090, 0x8000);
    rsx_wr32(0x400610, 0x00BE3C5F);
    rsx_wr32(0x4000B0, 0);
    rsx_wr32(0x4000C0, 6);
    rsx_wr32(0x400820, v);
    rsx_wr32(0x400824, 160);
    rsx_wr32(0x400828, 0x07830610);
    rsx_wr32(0x40082C, 362);
    rsx_wr32(0x400B30, 0x080A0080);
    rsx_wr32(0x400B34, 1024);
    rsx_wr32(0x400B38, 0x2FFFF800);
    rsx_wr32(0x400B3C, 0x64000);
    rsx_wr32(0x400310, 0);
    rsx_wr32(0x40031C, 0);
    rsx_wr32(0x403810, 776);
    rsx_wr32(0x403C10, 0);
    rsx_wr32(0x403C14, 0);
    rsx_wr32(0x406800, 816);
    rsx_wr32(0x406804, 0);
    rsx_wr32(0x406808, 1);
    rsx_wr32(0x40680C, 0x1FFFF);
    rsx_wr32(0x406810, 772);
    rsx_wr32(0x406880, 0x7FFFFFFF);
    rsx_wr32(0x406884, 0xFFFFFF00);
    rsx_wr32(0x405010, 0);
    rsx_wr32(0x405014, 0xFF200001);
    rsx_wr32(0x405020, 0);
    rsx_set<10, 10>(0x405010, 0x1CC);
    rsx_set<10, 10>(0x405020, 0xE2);
    rsx_set<0, 10>(0x405020, 0x6D);
    for (u64 r = 0x407530; r < 0x407530 + 8 * 16; r += 16)
        rsx_wr32(r, 0);
    for (u64 r = 0x407534; r < 0x407534 + 8 * 16; r += 16)
        rsx_wr32(r, 0);
    for (u64 r = 0x407570; r < 0x407570 + 4 * 8; r += 8)
        rsx_wr32(r, 0x077AF818);
    for (u64 r = 0x407800; r < 0x407800 + 4 * 8; r += 8)
        rsx_wr32(r, 0);
    for (u64 r = 0x407C04; r < 0x407C04 + 8 * 64; r += 64)
        rsx_wr32(r, 0);
    for (u64 r = 0x407C08; r < 0x407C08 + 8 * 64; r += 64)
        rsx_wr32(r, 1);
    for (u64 r = 0x405C24; r < 0x405C24 + 8 * 128; r += 128)
        rsx_wr32(r, 0xE3000);
    rsx_wr32(0x408000, 0);
    rsx_wr32(0x408004, 0);
}

void graph_ctx_rsx::init_image(u32 off, u32 units, u32 unit_mask)
{
    u32 at = off;
    for (u32 i = 0; i < size() / 4; i++, at += 4)
        ramin_wr32(at, 0);
    for (int i = 0; i < 231; i++)
        ramin_wr32(off + graph_ctx_rsx_defaults0[i].offset, graph_ctx_rsx_defaults0[i].value);
    for (int i = 0; i < 368; i++)
        ramin_wr32(off + graph_ctx_rsx_defaults1[i].offset, graph_ctx_rsx_defaults1[i].value);
    for (int i = 0; i < 176; i++)
        ramin_wr32(off + graph_ctx_rsx_defaults2[i].offset, graph_ctx_rsx_defaults2[i].value);
    for (u32 i = 0; i < 16; i++)
        ramin_wr32(off + 0x3020 + i * 8, 0x3F800000);
    for (u32 u = 0; u < units; u++) {
        if (!(unit_mask & (1 << u)))
            continue;
        const ctx_run *a = &graph_ctx_rsx_unit_runs[u * 8 + 17];
        for (u32 j = 0, o = off + a->offset * 4; j < a->count; j += 6, o += 24)
            ramin_wr32(o, 1);
        const ctx_run *b = &graph_ctx_rsx_unit_runs[u * 8 + 18];
        for (u32 j = 0, o = off + b->offset * 4; j < b->count; j += 4, o += 16)
            ramin_wr32(o, 0x3F800000);
    }
}

u32 graph_ctx_rsx::id()
{
    u32 units = 0;
    u32 enabled = (rsx_rd32(0x1540) >> 8) & 0x1FF;
    for (u32 i = 0; i < 9; i++)
        if (enabled & (1 << i))
            units++;
    switch (units) {
    case 1:
    case 2:
    case 3:
        return 0x0C103F00;
    case 4:
        return 0x20103F00;
    case 5:
    case 6:
    case 7:
    case 8:
        return 0x40103F00;
    default:
        RSX_ASSERT(0, 123);
    }
}
