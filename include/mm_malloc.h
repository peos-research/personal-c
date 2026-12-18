/* mm_malloc.h: _mm_malloc and _mm_free (pecc, "TV. Vectors in
   C"), as gcc's: memory aligned to align bytes (a power of two; one
   below a pointer's size is a pointer's), freed with _mm_free (free). By
   C11's aligned_alloc, the size rounded up to a multiple of the
   alignment as it asks; 0 when it fails, errno EINVAL for an alignment
   not a power of two. */
#ifndef _MM_MALLOC_H_INCLUDED
#define _MM_MALLOC_H_INCLUDED

#include <stdlib.h>
#include <errno.h>

void *aligned_alloc(size_t, size_t); /* (C11: stdlib.h may hide it below) */

static __inline__ void *_mm_malloc(size_t __size, size_t __align)
{
    if (__align & (__align - 1)) {
        errno = EINVAL;
        return 0;
    }
    if (__align < sizeof(void *))
        __align = sizeof(void *);
    if (__size > (size_t)-1 - (__align - 1)) {
        errno = ENOMEM;
        return 0;
    }
    return aligned_alloc(__align, (__size + __align - 1) & ~(__align - 1));
}

static __inline__ void _mm_free(void *__p)
{
    free(__p);
}

#endif
