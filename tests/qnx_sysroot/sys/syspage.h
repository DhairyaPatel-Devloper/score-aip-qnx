#ifndef _QNXSTUB_SYS_SYSPAGE_H
#define _QNXSTUB_SYS_SYSPAGE_H
#include <stdint.h>
/* Only the members score-aip reads; the real structure has many more. */
struct syspage_entry {
    uint16_t size;
    uint16_t total_size;
    uint16_t type;
    uint16_t num_cpu;
};
extern struct syspage_entry *_syspage_ptr;
#endif
