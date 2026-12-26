#include "ux_fs.h"
#include "ux_process.h"
#include "ux_region_manager.h"
#include "loader_param.h"

extern char g_boot_archive[];
extern char g_boot_archive_end[];

extern const char *g_host_image_path;

class PagePool {
public:
    u64 allocateContiguousPages(u32 npages, u64 align, core_status *st);
};
extern PagePool *g_page_pool;

class image_source : public ux_list_node {
public:
    image_source() __attribute__((used)) { }
    virtual ~image_source() __attribute__((used)) { }
    virtual bool available() = 0;
    virtual u64 size() = 0;
    virtual void *load(u64 size) = 0;
};

class rom_image : public image_source {
public:
    virtual ~rom_image() __attribute__((used)) { }
    virtual bool available();
    virtual u64 size();
    virtual void *load(u64 size);
};

class host_image : public image_source {
public:
    virtual ~host_image() __attribute__((used)) { }
    virtual bool available();
    virtual u64 size();
    virtual void *load(u64 size);
};

int boot_archive_present()
{
    return g_boot_archive < g_boot_archive_end;
}

bool rom_image::available()
{
    return 0;
}

u64 rom_image::size()
{
    return 0;
}

void *rom_image::load(u64)
{
    return 0;
}

__attribute__((used)) inline void *image_pages(u64 size)
{
    u64 page = g_page_size;
    u64 n = (page + size - 1) / page;
    core_status st(0, 0);
    u64 p = g_page_pool->allocateContiguousPages(n, 1, &st);
    void *r = 0;
    if (p != ~0UL)
        r = (void *)p;
    return r;
}

u64 host_image::size()
{
    const char *path = g_host_image_path;
    return host_file_size((u64)path, ux_strlen(path));
}

bool host_image::available()
{
    host_file_type((u64)g_host_image_path, ux_strlen(g_host_image_path));
    return host_file_type((u64)g_host_image_path, ux_strlen(g_host_image_path)) == 1;
}

void *find_boot_image(u64 *size)
{
    if (g_boot_archive < g_boot_archive_end) {
        *size = g_boot_archive_end - g_boot_archive;
        return g_boot_archive;
    }

    ux_list_node *head = new (std::nothrow) ux_list_node;
    head->m_prev = head;
    head->m_next = head;
    head->link_before(new (std::nothrow) rom_image);
    image_source *host = new (std::nothrow) host_image;
    u64 in_rom = 0;
    loader_param_get(loader_params(), "sys.load.image.in_rom", &in_rom);
    if (in_rom != 0) {
        head->link_before(host);
    } else {
        ux_list_node *first = head->m_next;
        host->m_prev = head;
        host->m_next = first;
        head->m_next = host;
        first->m_prev = host;
    }

    void *image = 0;
    ux_list_node *next;
    for (ux_list_node *n = head->m_next; n != head; n = next) {
        image_source *s = static_cast<image_source *>(n);
        if (image == 0 && s->available()) {
            u64 sz = s->size();
            if (sz != 0) {
                *size = sz;
                image = s->load(sz);
            }
        }
        next = n->m_next;
        n->unlink();
        delete s;
    }
    delete head;
    return image;
}

void *host_image::load(u64 size)
{
    void *p = image_pages(size);
    if (p != 0) {
        const char *path = g_host_image_path;
        host_read((u64)path, ux_strlen(path), 0, size, (u64)p);
    }
    return p;
}
