#ifndef LV1_EURUS_REQUEST_H
#define LV1_EURUS_REQUEST_H

static inline u16 le16(u16 x)
{
    return le32((u32)x << 16);
}
struct eurus_unaligned16 {
    u16 value;
} __attribute__((packed));
static inline u64 be16(const u8 *p)
{
    return ((const eurus_unaligned16 *)p)->value;
}

static inline int claim(volatile u32 *busy)
{
    int old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "b"(busy), "r"(0), "r"(1) : "cr0", "memory");
    return old == 0 ? 0 : -9;
}

class mode_request : public eurus_request {
public:
    static u32 s_busy;
    mode_request(u64 mode, u64 arg);
    ~mode_request() { s_busy = 0; }
    static int claim_one();
    int start();
    int answer(eurus_cmd_frame *f);
};

class port_request : public eurus_request {
public:
    static u32 s_busy;
    port_request(u32 port, u64 mode);
    ~port_request() { s_busy = 0; }
    static int claim_one();
    int start();
    int answer(eurus_cmd_frame *f);
};

class init_request : public eurus_request {
public:
    init_request() { }
    ~init_request() { }
    int start();
    int answer(eurus_cmd_frame *f);
};

class raw_request : public eurus_request {
public:
    static u32 s_busy;
    raw_request() { }
    ~raw_request() { s_busy = 0; }
    static int claim_one();
    int start();
    int answer(eurus_cmd_frame *f);
};

class assoc_request : public eurus_request {
public:
    static u32 s_busy;
    assoc_request(u64 rate, bool long_preamble);
    ~assoc_request() { s_busy = 0; }
    int start();
    int answer(eurus_cmd_frame *f);
};

class scan_request : public eurus_request {
public:
    static u32 s_busy;
    scan_request() { }
    ~scan_request() { s_busy = 0; }
    int start();
    int answer(eurus_cmd_frame *f);
};

class cmd_request : public eurus_request {
public:
    static u32 s_busy;
    cmd_request() { }
    ~cmd_request() { s_busy = 0; }
    static int claim_one();
    int start();
    int answer(eurus_cmd_frame *f);
};

static inline u16 answer_command(const u8 *p)
{
    return le16(be16(p + 46));
}

#endif
