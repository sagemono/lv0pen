#ifndef LV1_IOSYS_STORAGE_H
#define LV1_IOSYS_STORAGE_H

#include "iosys_device.h"
#include "ref.h"
#include "cellos_std.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u64;
typedef long s64;

template <class T> class storage_list;
template <class T> class storage_list_node {
public:
    storage_list_node() : m_next(0), m_prev(0), m_object((T *)this), m_owner(0) { }
    virtual ~storage_list_node() { }
    virtual u64 key() = 0;
    virtual u64 id() = 0;

    storage_list_node *m_next;
    storage_list_node *m_prev;
    T *m_object;
    storage_list<T> *m_owner;

    inline void unlink();
#ifdef STORAGE_LIST_NEXT_OBJECT
    T *next_object() { return m_next != 0 ? m_next->m_object : 0; }
#endif
};
template <class T> class storage_list {
public:
    storage_list_node<T> *m_head;
    storage_list_node<T> *m_tail;
    u64 m_count;

    void init()
    {
        m_head = 0;
        m_tail = 0;
        m_count = 0;
    }
    T *first() { return m_head != 0 ? m_head->m_object : 0; }
    static T *next(T *o)
    {
        storage_list_node<T> *n = o;
        return n->m_next != 0 ? n->m_next->m_object : 0;
    }
    void push_back(storage_list_node<T> *n)
    {
        if (m_tail != 0)
            m_tail->m_next = n;
        n->m_prev = m_tail;
        n->m_next = 0;
        m_tail = n;
        n->m_owner = this;
        m_count++;
        if (m_head == 0)
            m_head = n;
    }
    storage_list_node<T> *pop_front()
    {
        storage_list_node<T> *n = m_head;
        if (n != 0) {
            m_head = n->m_next;
            if (m_head != 0)
                m_head->m_prev = 0;
            n->m_next = 0;
            n->m_prev = 0;
            n->m_owner = 0;
            m_count--;
            if (m_tail == n)
                m_tail = 0;
        }
        return n;
    }
    storage_list_node<T> *pop_back()
    {
        storage_list_node<T> *n = m_tail;
        if (n != 0) {
            m_tail = n->m_prev;
            if (m_tail != 0)
                m_tail->m_next = 0;
            n->m_next = 0;
            n->m_prev = 0;
            n->m_owner = 0;
            m_count--;
            if (m_head == n)
                m_head = 0;
        }
        return n;
    }
    void remove(storage_list_node<T> *n)
    {
        if (n->m_prev == 0)
            pop_front();
        else if (n->m_next == 0)
            pop_back();
        else {
            n->m_prev->m_next = n->m_next;
            n->m_next->m_prev = n->m_prev;
#ifdef STORAGE_LIST_NEXT_OBJECT
            m_count--;
            n->m_next = 0;
            n->m_prev = 0;
            n->m_owner = 0;
#else
            n->m_owner = 0;
            n->m_next = 0;
            m_count--;
            n->m_prev = 0;
#endif
        }
    }
#ifdef STORAGE_LIST_NEXT_OBJECT
    void clear()
    {
        T *o = first();
        while (o != 0) {
            T *n = o->next_object();
            o->unlink();
            o = n;
        }
    }
    void destroy()
    {
        T *o = first();
        while (o != 0) {
            T *n = o->next_object();
            o->unlink();
            o->~T();
            o = n;
        }
    }
#else
    void clear()
    {
        T *o = first();
        while (o != 0) {
            T *n = next(o);
            o->unlink();
            o = n;
        }
    }
    void destroy()
    {
        T *o = first();
        while (o != 0) {
            T *n = next(o);
            o->unlink();
            o->~T();
            o = n;
        }
    }
#endif
};
template <class T> inline void storage_list_node<T>::unlink()
{
    storage_list<T> *l = m_owner;
    if (l != 0) {
        l->remove(this);
        return;
    }
    if (m_prev != 0)
        m_prev->m_next = m_next;
    if (m_next != 0)
        m_next->m_prev = m_prev;
#ifdef STORAGE_LIST_NEXT_OBJECT
    m_next = 0;
    m_prev = 0;
    m_owner = 0;
#else
    m_owner = 0;
    m_next = 0;
    m_prev = 0;
#endif
}

class memory_segment;
class storage_device;
class storage_manager;
struct storage_region_acl {
    u64 laid;
    u64 rights;
    bool valid;
};
class storage_region_slot : public storage_list_node<storage_region_slot> {
public:
    storage_region_slot()
        : m_28(0), m_30(0), m_device(0), m_start(0), m_size(0), m_valid(false), m_crypto(false),
          m_persist(true) { }
    storage_region_slot(storage_device *d, u64 start, u64 size, bool crypto, bool persist);
    u64 key() { return m_start; }
    u64 id() { return m_start; }
    bool overlaps(storage_region_slot *o);
    u64 get_acl(u64 index, u64 *laid, u64 *rights);
    long add_acl(u64 laid, u64 rights);
    long remove_acl(u64 laid);
    long find_acl(u64 laid, u64 *rights);
    bool is_plain();

    u64 m_28;
    u64 m_30;
    storage_device *m_device;
    u64 m_start;
    u64 m_size;
    bool m_valid;
    u8 m_crypto;
    bool m_persist;
    storage_region_acl m_acl[8];
};
class storage_regions {
public:
    storage_regions(storage_device *d);
    ~storage_regions();
    long get_acl(u64 lpar, u64 region, u64 index, u64 *laid, u64 *rights);
    long set_acl(u64 lpar, u64 region, u64 laid, u64 rights, u64 *out);
    long check(u64 lpar, u64 region, u64 flags, u64 want);
    long read_table(u64 buffer);
    int update();
    int parse_table();
    long create(u64 lpar, u64 start, u64 count, u64 unknown, u64 laid,
               u64 *region, u64 *tag);
    long remove(u64 lpar, u64 region, u64 *tag);
    long write_table(u64 lpar, u64 version, u64 *tag, bool sync);
    bool has_flash_region();
    static void insert_sorted(storage_list<storage_region_slot> *l, storage_region_slot *r);

    u64 m_tag;
    storage_device *m_device;
    u64 m_table_start;
    storage_region_slot m_slots[8];
    storage_list<storage_region_slot> m_free;
    storage_list<storage_region_slot> m_list;
    u64 m_read_block;
    u64 m_table_format;
    u64 m_count;
    int m_state;
    u64 *m_buffer;
    union {
        u64 m_930;
        u64 m_version;
    };
    u64 m_io_flags;
    bool m_skip_acl;
    bool m_flash_pending;
    u64 m_948;
};

struct storage_outlet_ref : weak_ref {
    ~storage_outlet_ref()
    {
        if (owner != 0)
            owner->detach(this);
    }
};
struct storage_owner {
    u64 m_lpar;
    s64 m_arg;
    bool m_valid;
    storage_outlet_ref m_outlet;
    class lf_node *m_callback;
    u64 m_pending;
};

struct storage_request {
    u64 m_lpar;
    memory_segment *m_segment;
    u64 m_size;
    u64 m_tag;
    u64 m_region;
    bool m_valid;
    u8 m_kind;
};

class storage_device : public iosys_device {
public:
    virtual ~storage_device();
    virtual int reopen(u64 lpar, u64 flags);
    virtual int close(u64 lpar);
    virtual int is_owner(u64 lpar);
    virtual int map_mmio(u64, u64);
    virtual int map_mmio_region(u64, u64, u64, u64 *);
    virtual int unmap_mmio_region(u64, u64);
    virtual int unmap_mmio(u64);
    virtual int allocate_io(u64 a, u64 *b, u64 c, u64);
    virtual int map_io(u64 a, u64 b, u64 c, u64 d, u64 *e);
    virtual int unmap_io(u64 a, u64 b, u64 c, u64 d, bool e);
    virtual int release_io(u64 a);
    virtual int translate(u64 a, u64 *b);
    virtual int put_ioptes(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f);
    virtual int reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d);
    virtual int map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64 g);
    virtual int unmap_dma(iosys_mapped_region *a);
    virtual int unmap_dma_at(u64 a, u64 b, iosys_mapped_region *r);
    virtual int release_dma(iosys_reserved_region *a);
    virtual iosys_reserved_region *find_dma(u64 a);
    virtual iosys_mapped_region *find_mapped(u64 a);
    virtual void v27();
    virtual iosys_device *get_bus_device() = 0;
    virtual int cancel_request(u64 a);
    virtual int confirm_close(u64 lpar);
    virtual u64 get_meddling();
    virtual long read(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                     u64 lpar_addr, u64 *tag);
    virtual long write(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                      u64 lpar_addr, u64 *tag);
    virtual u64 send_device_command(u64 lpar, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                    u64 data_addr, u64 data_size, u64 *tag,
                                    u64 flags);
    virtual long get_async_status(u64 lpar, u64 *tag, u64 *status, u64 how);
    virtual long check_async_status(u64 lpar, u64 tag, u64 *status, u64 how);
    virtual u64 get_type() = 0;
    virtual u64 get_hosttype();
    virtual u64 get_port();
    virtual long v40(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 *g);
    virtual long v41(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 *g);
    virtual bool has_regions();
    virtual long v43() = 0;
    virtual int v44() = 0;
    virtual int abort_request(u64 tag);
    virtual int confirm_request(u64 tag);
    virtual long start_rw(u64 who, u64 start, u32 count, u64 addr, u32 flags, u64 *tag);
    virtual long start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 *tag);
    virtual void raise_outlet(struct io_irq_outlet *o, u8 kind);
    virtual storage_device *v50();

    class storage_manager *m_manager;
    spin_lock m_regions_lock;
    storage_regions *m_regions;
    storage_regions m_region_table;
#ifdef STORAGE_DEVICE_UNIT
    struct raw_spin_lock {
        volatile u32 m_word;
        spin_lock *operator&() { return (spin_lock *)this; }
    };
    raw_spin_lock m_owners_lock;
    storage_owner m_owners[2];
    raw_spin_lock m_requests_lock;
#else
    spin_lock m_owners_lock;
    storage_owner m_owners[2];
    spin_lock m_requests_lock;
#endif
    u64 m_busy;
    storage_request m_requests[16];
    int m_state;
    u64 m_blk_size;
    u64 m_n_blocks;
    u64 m_irq_handle;
    u64 m_irq;
    bool m_announced;
    u64 m_acl_lpar;
    u64 m_acl_region;
    u64 m_dc0;
    storage_device *m_redirect;
    u64 m_repository_index;
    bool m_plain_table;

    long alloc_request(u64 *slot, u64 lpar, u64 addr, u64 size, u64 flags);
    long translate_ea(u64 addr, u64 lpar, u64 *real, u64 *size, u64 *offset);
    int connect_irq(u64 irq);
    long activate();
    void on_interrupt(struct io_irq_outlet *o);
    void set_blk_size(u64 n);
    void set_n_blocks(u64 n);
    storage_device(storage_manager *m, u64 a);
    void set_redirect(storage_device *d);
    long translate_current(u64 addr, u64 size, u64 *real);
    void raise_owners(u32 mask);
    int connect_outlet(u64 id);
    int disconnect_outlet(u64 id);
    void create_vflash();
    void on_complete(s64 tag, u64 status);
    int confirm_close_common(u64 lpar);
    long start();
    long get_region_acl(u64 lpar, u64 region, u64 index, u64 *laid, u64 *rights);
    long set_region_acl(u64 lpar, u64 region, u64 laid, u64 rights, u64 *out);
    long delete_region(u64 lpar, u64 region, u64 *tag);
    int create_region(u64 lpar, u64 start, u64 count, u64 unknown, u64 laid,
                      u64 *region, u64 *tag);
};

struct storage_pair {
    u64 key;
    u64 value;
};
struct storage_pair_map {
    storage_pair m_entries[64];
    u64 m_count;
    storage_pair *m_pairs;

    storage_pair_map() : m_count(64), m_pairs(m_entries)
    {
        memset_stub(m_entries, 0, sizeof m_entries);
    }
    storage_pair *first_used()
    {
        for (u64 i = 0; i < m_count; i++)
            if (m_pairs[i].key != 0)
                return &m_pairs[i];
        return 0;
    }
    u64 find(u64 key)
    {
        for (u64 i = 0; i < m_count; i++)
            if (m_pairs[i].key == key)
                return m_pairs[i].value;
        return 0;
    }
    void erase(u64 key)
    {
        if (m_pairs == 0)
            return;
        for (u64 i = 0; i < m_count; i++)
            if (m_pairs[i].key == key) {
                m_pairs[i].key = 0;
                return;
            }
    }
    int insert(u64 key, u64 value)
    {
        if (m_pairs == 0)
            return -11;
        for (u64 i = 0; i < m_count; i++)
            if (m_pairs[i].key == 0) {
                m_pairs[i].key = key;
                m_pairs[i].value = value;
                return 0;
            }
        return -2;
    }
};

class storage_mirror_device : public storage_device {
public:
    storage_mirror_device(storage_manager *m, u64 a, iosys_device *second);
    virtual ~storage_mirror_device();
    virtual int allocate_io(u64 a, u64 *b, u64 c, u64);
    virtual int map_io(u64 a, u64 b, u64 c, u64 d, u64 *e);
    virtual int unmap_io(u64 a, u64 b, u64 c, u64 d, bool e);
    virtual int release_io(u64 a);
    virtual int put_ioptes(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f);
    virtual int reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d);
    virtual int map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64 g);
    virtual int map_dma_at(iosys_reserved_region *a, u64 b, u64 c, u64 d, iosys_mapped_region **e, u64 f, u64 g);
    virtual int unmap_dma(iosys_mapped_region *a);
    virtual int unmap_dma_at(u64 a, u64 b, iosys_mapped_region *r);
    virtual int release_dma(iosys_reserved_region *a);
    virtual void v27();
    virtual int cancel_request(u64 a);
    virtual int confirm_close(u64 lpar);

    iosys_device *m_second;
    storage_pair_map m_segments;
    storage_pair_map m_requests_b;

    int resubmit_requests(u64 a);
    int resubmit_segments(u64 a);
};

class storage_vflash : public storage_device {
public:
    storage_vflash(storage_manager *m, u64 id, storage_device *target)
        : storage_device(m, id), m_target(target) { }
    virtual ~storage_vflash();
    virtual int reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d);
    virtual int map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64 g);
    virtual int map_dma_at(iosys_reserved_region *a, u64 b, u64 c, u64 d, iosys_mapped_region **e, u64 f, u64 g);
    virtual int unmap_dma(iosys_mapped_region *a);
    virtual int unmap_dma_at(u64 a, u64 b, iosys_mapped_region *r);
    virtual int release_dma(iosys_reserved_region *a);
    virtual iosys_device *get_bus_device();
    virtual int confirm_close(u64 lpar);
    virtual u64 send_device_command(u64 lpar, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                     u64 data_addr, u64 data_size, u64 *tag,
                                     u64 flags);
    virtual long get_async_status(u64 lpar, u64 *tag, u64 *status, u64 how);
    virtual long check_async_status(u64 lpar, u64 tag, u64 *status, u64 how);
    virtual u64 get_type();
    virtual u64 get_hosttype();
    virtual u64 get_port();
    virtual long v40(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 *g);
    virtual long v41(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 *g);
    virtual long v43();
    virtual int v44();
    virtual void raise_outlet(struct io_irq_outlet *o, u8 kind);
    storage_device *get_target();

    storage_device *m_target;
    u64 m_region;
    storage_pair_map m_segments;
    storage_pair_map m_dma;
};

struct storage_host_event {
    u64 m_bus;
    u64 m_dev;
    u64 m_type;
    u64 m_port;
};
class storage_event : public storage_list_node<storage_event> {
public:
    storage_event() : m_key(~0UL), m_bus(~0UL), m_dev(~0UL), m_type(~0UL), m_port(~0UL) { }
    u64 key() { return m_key; }
    u64 id() { return m_key; }

    u64 m_key;
    u64 m_bus;
    u64 m_dev;
    u64 m_type;
    u64 m_port;
};
class storage_session : public storage_list_node<storage_session> {
public:
    storage_session();
    ~storage_session();
    u64 key() { return m_lpar; }
    u64 id() { return m_lpar; }

    u64 m_lpar;
    u64 m_flags;
    u64 m_changes_read;
    u64 m_added_read;
    u64 *m_buffer;
    u64 m_tag;
    storage_event m_events[16];
    storage_list<storage_event> m_free;
    storage_list<storage_event> m_pending;
};

class storage_host : public storage_device {
public:
    storage_host(storage_manager *m, u64 a);
    virtual ~storage_host();
    virtual int reopen(u64 lpar, u64 flags);
    virtual int close(u64 lpar);
    virtual iosys_device *get_bus_device();
    virtual long read(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                      u64 lpar_addr, u64 *tag);
    virtual long write(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                       u64 lpar_addr, u64 *tag);
    virtual u64 get_type();
    virtual long v43();
    virtual int v44();

#ifdef STORAGE_DEVICE_UNIT
    struct session_list : storage_list<storage_session> {
        session_list() { init(); }
        ~session_list() { destroy(); }
    } m_sessions;
#else
    storage_list<storage_session> m_sessions;
#endif
    spin_lock m_host_lock;
    u64 m_e00;
    storage_host_event m_changes[6];
    u64 m_change_count;
    u64 m_added_count;

    int notify_added_locked(u64 bus, u64 dev, u64 type, u64 port);
    int notify(u64 bus, u64 dev, u64 type, u64 port);
    int notify_added(u64 bus, u64 dev, u64 type, u64 port);
    storage_session *find_session(u64 lpar)
    {
        for (storage_session *s = m_sessions.first(); s != 0; s = storage_list<storage_session>::next(s))
            if (s->m_lpar == lpar)
                return s;
        return 0;
    }
};

class storage_manager {
public:
    storage_host m_host;
    s64 m_vflash_id;
    u64 m_device_count;
    storage_device *m_devices[7];
    spin_lock m_devices_lock;
    bool m_repository_ready;
    u64 m_repository_once;
    u64 m_listener_count;
    storage_device *m_listeners[7];
    spin_lock m_listeners_lock;
    class pata_port *m_encdec[2];
    u64 m_flash_ext_a;
    u64 m_flash_ext_b;

    storage_manager();
    ~storage_manager();
    int create_repository_nodes();
    int repository_ready();
    long notify_all(u64 event);
    int close(u64 lpar);
    int update_repository(u64 dev);
#ifdef IOSYS_MAIN_UNIT
    void stop_listeners(u32 reason);
#else
    void stop_listeners();
#endif
    void init_encdec();
    int add_listener(storage_device *d);
    void broadcast(u64 arg);
    int add_device(storage_device *d, u64 dev);

    storage_device *get_device(u64 dev)
    {
        if (dev <= 6)
            return m_devices[dev];
        if (dev == ~0UL)
            return &m_host;
        return 0;
    }
};
extern storage_manager *g_storage_manager;

u64 storage_write(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags,
                  u64 lpar_addr, u64 *tag);
u64 storage_read(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags,
                 u64 lpar_addr, u64 *tag);
u64 storage_get_region_acl(u64 lpar, u64 dev, u64 region, u64 index, u64 *laid,
                           u64 *rights);
u64 storage_set_region_acl(u64 lpar, u64 dev, u64 region, u64 laid, u64 rights,
                           u64 *out);
u64 storage_delete_region(u64 lpar, u64 dev, u64 region, u64 *tag);
u64 storage_create_region(u64 lpar, u64 dev, u64 start, u64 count, u64 unknown, u64 laid,
                          u64 *region, u64 *tag);
u64 storage_send_device_command(u64 lpar, u64 dev, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                u64 data_addr, u64 data_size, u64 *tag);
u64 storage_check_async_status(u64 lpar, u64 dev, u64 tag, u64 *status);
u64 storage_get_async_status(u64 lpar, u64 dev, u64 *tag, u64 *status);

#if defined(STORAGE_INIT_UNIT) || defined(STORAGE_MANAGER_UNIT)
long create_pata_port(u64 port, u32 *state, u64 *out);
#else
int create_pata_port(u64 port, u32 *state, u64 *out);
#endif
s64 *initialize_starship();
void close_all_buses(u64 lpar);

#endif
