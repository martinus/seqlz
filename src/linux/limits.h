/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
#ifndef SEQLZ_COMPAT_LINUX_LIMITS_H
#define SEQLZ_COMPAT_LINUX_LIMITS_H

/* #include_next is a GCC extension, which -Wpedantic would warn about */
#pragma GCC system_header

/* the UAPI header, for libc's <limits.h>, which includes it */
#if __has_include_next(<linux/limits.h>)
#include_next <linux/limits.h>
#endif

#include <linux/types.h>

/* as the kernel's linux/limits.h defines it */
#define U16_MAX ((u16)~0U)

#endif
