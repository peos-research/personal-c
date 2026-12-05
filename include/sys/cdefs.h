/* glibc's sys/cdefs.h, which every glibc header includes, with
   __attribute__ kept: glibc defines it away for a compiler it does not know
   by its macros (__GNUC__, __clang__ and one more name), and PECC
   understands __attribute__. A C library without the file (the OS's) is
   left alone. */
#if __has_include_next(<sys/cdefs.h>)
#include_next <sys/cdefs.h>
#undef __attribute__
#endif
