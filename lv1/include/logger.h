#ifndef LV1_LOGGER_H
#define LV1_LOGGER_H

#include "spin_lock.h"

struct log_record {
    u64 seq;
    const char *name;
    u64 value;
    u64 args[2];
};

class logger {
public:
    spin_lock m_lock;
    log_record *m_begin;
    log_record *m_end;
    log_record *m_write;
    log_record *m_read;

    logger(u64 *status, u64 count);
    void dump();
};

extern logger *g_logger;

void dump_log();
void logger_init();

void abend_too_many_hdec_handlers() __attribute__((noreturn));
void abend_memory_shortage() __attribute__((noreturn));
void configuration_error(const char *msg) __attribute__((noreturn));

#endif
