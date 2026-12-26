#ifndef LV1_ENCDEC_DEVICE_H
#define LV1_ENCDEC_DEVICE_H

#include "iosys_encdec.h"
#include "iosys_storage.h"

class encdec_device : public storage_device {
public:
    encdec_device(storage_manager *m, u64 dev);
    virtual ~encdec_device() { }
    virtual iosys_device *get_bus_device()
    {
        return (iosys_device *)m_encdec->m_bus;
    }
    virtual u64 get_type()
    {
        return 255;
    }
    virtual bool has_regions()
    {
        return false;
    }
    virtual long v43();
    virtual int v44()
    {
        return 0;
    }
    virtual long start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 *tag);
    virtual int v51()
    {
        return 0;
    }

    u32 key_index();
    u32 test_mode();
    static void request_complete(encdec_device *d, u64 tag, u32 status);
    int create_region_104(u64 addr, u32 size);
    int create_region_88(u64 addr, u32 size);
    int queue_storage(encdec_request *r);

    encdec_context m_ctx;
    u64 m_1990;
    u64 m_ioif;
    encdec *m_encdec;
    encdec_driver *m_driver;
};

#endif
