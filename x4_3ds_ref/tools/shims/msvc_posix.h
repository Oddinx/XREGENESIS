/* MSVC portability shim for the offline host tools.
 *
 * The DSi flow builds the host tools with a POSIX gcc. On Windows the only
 * supported host compiler is MSVC, so the small POSIX spellings that the
 * tools rely on are mapped onto their MSVC equivalents here.
 *
 * This header is force-included with `cl /FI`; it never reaches the Linux
 * DSi scripts and never touches native/src.
 */
#ifndef X4_MSVC_POSIX_H
#define X4_MSVC_POSIX_H

#ifdef _MSC_VER

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

/* The UCRT declares off_t as a 32-bit long and only when it is allowed to
 * use non standard names. Claim the guard first so that a later
 * <sys/types.h> cannot redefine it with a different type. */
#ifndef _OFF_T_DEFINED
#define _OFF_T_DEFINED
typedef int64_t off_t;
#endif

/* MSVC has no fseeko/ftello; the _i64 variants are the 64-bit replacements. */
#define fseeko _fseeki64
#define ftello _ftelli64

/* GNU attribute syntax that the host tools use for alignment only. */
#ifndef __attribute__
#define __attribute__(x)
#endif

/* GCC builtin that MSVC does not provide. */
#include <intrin.h>
static __inline int __x4_ctz64(unsigned long long value)
{
    unsigned long index = 0;
    _BitScanForward64(&index, value);
    return (int)index;
}
#ifndef __builtin_ctz
#define __builtin_ctz(x) __x4_ctz64((unsigned long long)(x))
#endif

#endif /* _MSC_VER */

#endif /* X4_MSVC_POSIX_H */
