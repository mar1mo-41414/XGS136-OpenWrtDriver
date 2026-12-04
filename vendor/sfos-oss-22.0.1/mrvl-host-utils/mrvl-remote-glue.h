#ifndef __MRVL_REMOTE_GLUE_H__
#define __MRVL_REMOTE_GLUE_H__

#include <stdint.h>
#include <endian.h>

#define CAVM_CACHE_LINE_SIZE 128ull
#define CAVM_CACHE_LINE_MASK (CAVM_CACHE_LINE_SIZE - 1)

extern void __cavm_csr_fatal(const char *name, int num_args, unsigned long arg1, unsigned long arg2, unsigned long arg3, unsigned long arg4, unsigned long arg5, unsigned long arg6) __attribute__ ((noreturn));
#include "cavm-model.h"
#include "cavm-csrs.h"


#endif
