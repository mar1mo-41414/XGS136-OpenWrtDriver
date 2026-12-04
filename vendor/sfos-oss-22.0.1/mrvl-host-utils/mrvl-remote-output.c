/***********************license start************************************
 * Copyright (c) 2003-2014 Cavium Inc. (support@cavium.com). All rights
 * reserved.
 *
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *
 *     * Redistributions in binary form must reproduce the above
 *       copyright notice, this list of conditions and the following
 *       disclaimer in the documentation and/or other materials provided
 *       with the distribution.
 *
 *     * Neither the name of Cavium Inc. nor the names of
 *       its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written
 *       permission.
 *
 * TO THE MAXIMUM EXTENT PERMITTED BY LAW, THE SOFTWARE IS PROVIDED "AS IS"
 * AND WITH ALL FAULTS AND CAVIUM NETWORKS MAKES NO PROMISES, REPRESENTATIONS
 * OR WARRANTIES, EITHER EXPRESS, IMPLIED, STATUTORY, OR OTHERWISE, WITH
 * RESPECT TO THE SOFTWARE, INCLUDING ITS CONDITION, ITS CONFORMITY TO ANY
 * REPRESENTATION OR DESCRIPTION, OR THE EXISTENCE OF ANY LATENT OR PATENT
 * DEFECTS, AND CAVIUM SPECIFICALLY DISCLAIMS ALL IMPLIED (IF ANY) WARRANTIES
 * OF TITLE, MERCHANTABILITY, NONINFRINGEMENT, FITNESS FOR A PARTICULAR
 * PURPOSE, LACK OF VIRUSES, ACCURACY OR COMPLETENESS, QUIET ENJOYMENT, QUIET
 * POSSESSION OR CORRESPONDENCE TO DESCRIPTION.  THE ENTIRE RISK ARISING OUT
 * OF USE OR PERFORMANCE OF THE SOFTWARE LIES WITH YOU.
 *
 *
 * For any questions regarding licensing please contact marketing@cavium.com
 *
 **********************license end**************************************/

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#include "mrvl-remote-int.h"

static unsigned int debug_indent;

static const int DEBUG_LEVEL_COLORS[] = {
    /*Errors   Normal       Info         Detail        Calls       Detail2        Detail3 */
    31/*red*/, 0/*normal*/, 32/*green*/, 33/*yellow*/, 36/*cyan*/, 35/*magenta*/, 4/*Underline*/};

/**
 * All the various remote library print functions behave differently
 * based on the debug level and some special debug flags. This routine
 * is the common implementation of the low level output. Variable
 * argument lists are used so this can be called with unknown
 * argument list gotten from printf style functions.
 *
 * @param level  Debug level to print output at
 * @param show_banner
 *               Non zero if a normal banner should be printed before the supplied
 *               output.
 * @param format Printf style format string
 * @param ap     va_list if printf arguments
 */
void cavm_remote_output_arg(int level, int show_banner,
                                     const char *format, va_list ap)
{
    if (level <= (0xff & remote_status.debug))
    {
        /* Setting bit 8 in the debug level disables color */
        int use_color = !(remote_status.debug & 0x100);
        if (use_color)
        {
            int color = 1; /* Index 1 is the normal terminal color */
            if (level < 0)
                color = 0; /* Index 0 is the error color */
            else if (level+1 < (int)(sizeof(DEBUG_LEVEL_COLORS)/sizeof(DEBUG_LEVEL_COLORS[0])))
                color = level+1;
            printf("\033[%dm", DEBUG_LEVEL_COLORS[color]);
        }
        if (show_banner)
        {
            char buf[32];
            time_t t;
            struct tm lt;
            t = time(NULL);
            localtime_r(&t, &lt);
            strftime(buf, sizeof(buf), "%m-%d %H:%M:%S", &lt);
            printf("%s:%*s", buf, debug_indent*2+1, "");
        }
        vprintf(format, ap);
        if (use_color)
            printf("\033[0m");
        fflush(stdout);
    }
}

/**
 * Utility function to display debug messages. Only messages at
 * or below the current debug level are displayed.
 *
 * @param level  Level for this message
 * @param format prinf format
 */
void cavm_remote_debug(int level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    cavm_remote_output_arg(level, 1, format, args);
    va_end(args);
}


/**
 * This function is called by the function entry/exit macros in
 * mrvl-remote.h. This function should not be called except by
 * these macros.
 *
 * @param is_return Non zero if this call is the return of a function
 * @param format    printf format to use a args or return value
 */
void cavm_remote_debug_call(int is_return, const char *format, ...)
{
    const int level = 3;
    if (level <= (0xff & remote_status.debug))
    {
        va_list args;
        if (is_return)
            debug_indent--;
        va_start(args, format);
        cavm_remote_output_arg(level, 1, format, args);
        va_end(args);
        if (!is_return)
            debug_indent++;
    }
}

/**
 * Utility function to display output messages without line
 * prefixes. Only messages at or below the current debug level are
 * displayed.
 *
 * @param level  Level for this message
 * @param format prinf format
 */
void cavm_remote_output(int level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    cavm_remote_output_arg(level, 0, format, args);
    va_end(args);
}


/**
 * Utility function to display library error messages similar to
 * perror(). As an extension, this functions takes full printf
 * style arguments instead of the simple string used by perror().
 * Only messages at or below the current debug level are
 * displayed.
 *
 * @param level  Level for this message
 * @param format prinf format
 */
void cavm_remote_perror(int level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    cavm_remote_output_arg(level, 1, format, args);
    cavm_remote_output(level, ": %s\n", strerror(errno));
    va_end(args);
}
