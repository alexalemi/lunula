// Lunula V0. See PLAN.md and spec/. Sections: values, memory, equality/hash, collections,
// reader, printer, compiler (analyse -> liveness -> code), VM, natives, prelude, main.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <setjmp.h>
#include <math.h>
#include <time.h>
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include "lunula.h"
#if __has_include("std.h")
#include "std.h"   // lib/std/*.lun, compiled in: (import "std/NAME")
#else
static const struct{const char*name;const char*src;unsigned long n;}stdlibs[]={{0,0,0}};
#endif
typedef uint64_t u64; typedef int64_t i64; typedef uint32_t u32; typedef uint8_t u8; typedef u64 V;
#define UN(x) __builtin_expect(!!(x),0)
#define LIKELY(x) __builtin_expect(!!(x),1)
#define NI __attribute__((noinline))
#if defined(__clang__) && __clang_major__>=19 && !defined(LN_SWITCH)
#define THREADED 1
#else
#define THREADED 0
#endif

