#ifndef __MRVL_REMOTE_INT_H__
#define __MRVL_REMOTE_INT_H__

#include "mrvl-remote.h"

#include <time.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>

void cavm_remote_debug(int level, const char *format, ...) __attribute__ ((format(printf, 2, 3)));;
void cavm_remote_debug_call(int is_return, const char *format, ...) __attribute__ ((format(printf, 2, 3)));
void cavm_remote_output(int level, const char *format, ...);
void cavm_remote_output_arg(int level, int show_banner, const char *format, va_list ap);
void cavm_remote_perror(int level, const char *format, ...);
#define CAVM_REMOTE_DEBUG_CALLED(format, ...) \
    cavm_remote_debug_call(0, "Called %s(" format ")\n", __FUNCTION__, ##__VA_ARGS__);
#define CAVM_REMOTE_DEBUG_RETURNED(format, ...) \
    cavm_remote_debug_call(1, "Return %s(" format ")\n", __FUNCTION__, ##__VA_ARGS__);

typedef struct
{
} cavm_remote_registers_t;

typedef struct
{
    int is_le; /* The remote byte order mode, cached */
    /* If the remote memory is accessed in LE way if the core is in LE mode.
     * It is not used if the remote core is in BE mode */
    int memory_le;

    int debug; /* The current debug level as set by CAVM_REMOTE_DEBUG */

    uint32_t model; /* OcteonTX model */
} cavm_remote_status_t;

typedef struct
{
    /* The following function pointers must be populated by the underlying
        remote transport */
    int (*open)(const char *remote_spec);
    void (*close)(void);
    void (*read_mem)(void *buffer, uint64_t physical_address, int length);
    void (*write_mem)(uint64_t physical_address, const void *buffer, int length);
    uint32_t (*get_model)(void);
    void (*start_cores)(uint64_t start_mask);
    void (*stop_cores)(uint64_t stop_mask);
    uint64_t (*get_running_cores)(void);
#if 0
    uint32_t (*get_num_cores)(void);
    int (*get_core_state)(int core, cavm_remote_registers_t *registers);
    int (*set_core_state)(int core, const cavm_remote_registers_t *registers);
    int (*get_sample)(uint64_t coremask, cavm_remote_sample_t sample[64]);
#endif

    int (*set_secure_access)(int secure);

    /* The following functions are optional. If they are not set, a default
        implementation is used. In general the default implementation should
        be used */
    void (*lock)(void);
    void (*unlock)(void);
    int (*reset)(int stop_core);
    int (*is_ready)(void);
    uint64_t (*get_bootcmd_base)(void);
#if 0
    uint64_t (*read_register)(int core, int reg);
    void (*write_register)(int core, int reg, uint64_t value);
#endif
    uint64_t (*read_csr)(uint64_t physical_address);
    void (*write_csr)(uint64_t physical_address, uint64_t value);
    uint32_t (*read_csr32)(uint64_t physical_address);
    void (*write_csr32)(uint64_t physical_address, uint32_t value);
} cavm_remote_funcs_t;

extern cavm_remote_status_t remote_status;

typedef enum
{
    TIME_OPEN,
    TIME_CLOSE,
    TIME_READ_CSR,
    TIME_WRITE_CSR,
    TIME_READ_CSR32,
    TIME_WRITE_CSR32,
    TIME_READ_MEM,
    TIME_WRITE_MEM,
    TIME_GET_MODEL,
    TIME_START_CORES,
    TIME_STOP_CORES,
    TIME_GET_RUNNING_CORES,
    TIME_GET_CORE_STATE,
    TIME_SET_CORE_STATE,
    TIME_LOCK,
    TIME_UNLOCK,
    TIME_RESET,
    TIME_READ_REGISTER,
    TIME_WRITE_REGISTER,
    TIME_GET_SAMPLE,
    TIME_MAX
} time_index_t;

static inline uint64_t timing_get_clock(void)
{
    struct timespec tv;
    int ret = clock_gettime(CLOCK_MONOTONIC_COARSE, &tv);
    if (ret == -1) {
	cavm_remote_perror(0, "Error calling clock_gettime");
	return 0;
    }
    return (uint64_t)tv.tv_sec * 1000000000ull + tv.tv_nsec;
}

void timing_update(time_index_t index, uint64_t start_time);
void timing_dump(void);

void cavm_remote_default_lock_init(const char *remote_spec);
void cavm_remote_default_lock(void);
void cavm_remote_default_unlock(void);

typedef struct
{
    void *base;
    uint64_t length;
} cavm_remote_map_cookie_t;

void *cavm_remote_map(uint64_t physical_address, uint64_t length, cavm_remote_map_cookie_t *cookie);
void *cavm_remote_map_file(const char *filename, uint64_t physical_address, uint64_t length, cavm_remote_map_cookie_t *cookie);
void cavm_remote_unmap(cavm_remote_map_cookie_t *cookie);

static inline int cavm_remote_default_set_secure_access(int secure)
{
    if (!secure)
	return 0;

    cavm_remote_debug(-1, "Secure access is not supported, continuing anyway\n");

    return -1;
}

#endif
