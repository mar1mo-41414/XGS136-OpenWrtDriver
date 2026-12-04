/*
 * Copyright 2019 Sophos
 */

#ifndef __XGS_PLATFORM_INTERNAL_H__
#define __XGS_PLATFORM_INTERNAL_H__

#ifndef BIT
#define BIT(x)		(1 << (x))
#endif

#define XGS_ERRNO(err) (errno = (err), -1)

uint64_t xgs_tickcount_us(void);

#endif
