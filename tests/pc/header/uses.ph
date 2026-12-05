/* A .ph that includes another: its C header includes that one's C header
 * (api.h), not "api.p" (test.rc "header"). */
#ifndef USES_PH
#define USES_PH
#include "api.ph"
int uses_count(borrow Slice<int> v);
#endif
