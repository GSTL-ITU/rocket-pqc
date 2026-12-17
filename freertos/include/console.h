/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>

/* printf to the board's console (picolibc's vsnprintf, at most 160 characters) */
int cprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int cvprintf(const char *fmt, va_list ap);

#endif
