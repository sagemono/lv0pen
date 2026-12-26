#include "cellos_std.h"
#include "loader_param.h"
#include "logical_console.h"

int console_ports_init(u64 bus);
int physical_console_create();
int dbgcard_links_init();

class southbridge {
public:
    char *m_base;
    int m_id;
    bool m_trace;

    southbridge(int id, char *base);
    virtual ~southbridge();
};
extern southbridge *g_southbridges[];

class slot_table {
public:
    char pad0[0x58];

    slot_table(u64 owner);
    void init();
};

void init_consoles()
{
    loader_param_table *t = loader_params();
    if (platform_mode_zero(t)) {
        console_ports_init(0);
    } else {
        u64 base = ioif1_address(t);
        new (std::nothrow) southbridge(0, (char *)base);
        if (g_southbridges[0] != 0)
            console_ports_init(0);
    }
    logical_console_init();
    physical_console_create();
    dbgcard_links_init();
    slot_table *s = new (std::nothrow) slot_table(0);
    if (s != 0)
        s->init();
}
