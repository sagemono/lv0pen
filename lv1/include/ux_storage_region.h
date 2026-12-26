#ifndef LV1_UX_STORAGE_REGION_H
#define LV1_UX_STORAGE_REGION_H

#include "ux_fs.h"
#include "ux_region_manager.h"
#include "ux_event_handler.h"

int pmi_storage_close_device(u64 bus_id, u64 dev_id);
int pmi_storage_open_device(u64 bus_id, u64 dev_id, u64);
int pmi_storage_allocate_dma(u64 bus_id, u64 dev_id, u64 size, int order, u64, u64 *dma);
int pmi_storage_map_dma(u64 bus_id, u64 dev_id, u64 mem, u64 dma, u64 size, u64 flags);
int pmi_storage_free_dma(u64 bus_id, u64 dev_id, u64 dma);
int pmi_storage_connect_irq(u64 bus_id, u64 dev_id, u64 port, u64);
int pmi_storage_send_device_command(u64 dev_id, u64 cmd, u64 in, u64 in_len, u64 out,
                                    u64 out_len, u64 *tag);
int pmi_storage_write(u64 dev_id, u64 region, u64 lba, u64 count, u64 flags, u64 buf, u64 *tag);
int pmi_storage_read(u64 dev_id, u64 region, u64 lba, u64 count, u64 flags, u64 buf, u64 *tag);
int pmi_storage_check_request(u64 dev_id, u64 tag, u64 *status);

class storage_event : public ux_list_node {
public:
    storage_event() { }
    virtual ~storage_event();
    void notify(u64 value);

    PThread *m_thread;
    u64 m_dev_id;
    u64 m_tag;
    u64 m_status;
    fs_file *m_file;
    bool m_cancelled;
};

class storage_event_entry : public ux_list_node {
public:
    storage_event_entry() : m_event(0) { }

    storage_event *m_event;
};

class interrupt_service_storage : public ux_event_handler {
public:
    interrupt_service_storage() __attribute__((used));
    virtual ~interrupt_service_storage() { }
    virtual void handle();

    long add(storage_event *e);
    void remove(storage_event *e);

    storage_event_entry m_events;
};
extern interrupt_service_storage *g_interrupt_service_storage;

class storage_device {
public:
    storage_device(u64 bus_type, u64 type, u64 port, u64 unit);
    virtual ~storage_device();
    virtual u64 get_kind();
    virtual int open();
    virtual int close();
    virtual bool probe();

    void end_turn(storage_event *e);
    bool find_device();
    bool get_region(u64 id, u64 *sectors, u64 *access);
    bool find_bus();
    int send_command(u64 cmd, u64 in_off, u64 in_len, u64 out_off, u64 out_len);
    int wait_for_my_turn();
    int wait_for_request_completed(u64 *status, u8 polled);
    int start_write(u64 region, u64 start, u64 end, u64 flags);
    int start_read(u64 region, u64 start, u64 end, u64 flags);

    storage_event *first_waiter()
    {
        for (storage_event *e = static_cast<storage_event *>(m_waiters.m_next); e != &m_waiters;
             e = static_cast<storage_event *>(e->m_next))
            if (!e->m_cancelled)
                return e;
        return 0;
    }
    bool is_open()
    {
        return m_bus_id != (u64)-1 && m_dev_id != (u64)-1 && m_port != (u64)-1 &&
               m_block_size != (u64)-1 && m_blocks != (u64)-1 && m_regions != (u64)-1 &&
               m_78 != (u64)-1 && m_unit != 0 && m_buffer_mem != 0 && m_buffer != 0 &&
               m_buffer_dma != 0;
    }

    u64 m_buffer_mem;
    u64 m_unit;
    u64 m_open_count;
    u8 m_bus;
    u64 m_bus_type;
    u64 m_bus_id;
    u64 m_num_dev;
    u8 m_index;
    u64 m_type;
    u64 m_dev_id;
    u64 m_port;
    u64 m_block_size;
    u64 m_blocks;
    u64 m_regions;
    u64 m_78;
    u64 m_buffer;
    u64 m_buffer_dma;
    storage_event m_waiters;
};

class storage_region {
public:
    storage_region(storage_device *d, u64 region_id) __attribute__((used));
    virtual ~storage_region();

    bool ready()
    {
        storage_device *d = m_device;
        return d->m_bus_id != (u64)-1 && d->m_dev_id != (u64)-1 && d->m_port != (u64)-1 &&
               d->m_block_size != (u64)-1 && d->m_blocks != (u64)-1 &&
               d->m_regions != (u64)-1 && d->m_78 != (u64)-1 && d->m_unit != 0 &&
               d->m_buffer_mem != 0 && d->m_buffer != 0 && d->m_buffer_dma != 0 &&
               m_sectors != (u64)-1;
    }

    int close();
    int open();
    int read(u64 offset, u64 size, u64 buf, u64 flags, u64 *done, Process *p);
    int write(u64 offset, u64 size, u64 buf, u64 flags, u64 *done, Process *p);

    u64 m_open_count;
    storage_device *m_device;
    u64 m_region_id;
    u64 m_sectors;
    u64 m_access;
};

class storage_file;
typedef int (*storage_control_fn)(storage_file *f, u64 cmd, ...);

class storage_file : public fs_file {
public:
    storage_file(const char *name, u64 io_max);
    virtual ~storage_file();
    virtual int open();
    virtual int close(bool *);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
#ifdef FS_FILE_CONTROL_ARGS
    virtual int control(u64 cmd, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6);
#else
    virtual int control(u64 cmd, int arg);
#endif
    virtual void pread(void *buf, u64 offset, u64 size);
#ifdef FS_FILE_CONTROL_ARGS
    virtual bool can_control(u64 cmd) = 0;
#else
    virtual bool can_control(int cmd) = 0;
#endif

    Process *m_process;
    storage_control_fn m_control[10];
};

class region_file : public storage_file {
public:
    region_file(const char *name);
    virtual ~region_file();
    virtual void pread(void *buf, u64 offset, u64 size);
#ifdef FS_FILE_CONTROL_ARGS
    virtual bool can_control(u64 cmd);
#else
    virtual bool can_control(int cmd);
#endif

#ifdef STORAGE_REGION_FILE_UNIT
    storage_region *m_region;
    u64 m_flags;
#else
    union {
        storage_region *m_region;
        storage_device *m_device;
        u64 m_dev_id;
    };
    union {
        u64 m_flags;
        u64 *m_status;
    };
#endif
};

#endif
