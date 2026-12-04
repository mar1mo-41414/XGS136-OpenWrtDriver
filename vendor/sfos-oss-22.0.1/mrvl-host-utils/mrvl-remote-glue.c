#include <stdio.h>
#include <stdlib.h>

#include "mrvl-remote-int.h"

#if 0
uint32_t cavm_remote_get_model(void)
{
	return remote_status.model;
}
#endif

void __cavm_csr_fatal(const char *name, int num_args, unsigned long arg1, unsigned long arg2, unsigned long arg3, unsigned long arg4, unsigned long arg5, unsigned long arg6)
{
	fprintf(stderr, "Error retrieving register '%s' address\n", name);
	exit(1);
}


