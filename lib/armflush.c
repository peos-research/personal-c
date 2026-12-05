/* armflush.c - flush the instruction cache

   __clear_cache is used in peccrun.c,  It is a built-in
   intrinsic with gcc.  However pecc in order to compile
   itself needs this function */

/* ------------------------------------------------------------- */
#if defined __aarch64__
void __clear_cache(void *beg, void *end)
{
    __arm64_clear_cache(beg, end);
}

/* ------------------------------------------------------------- */
#endif
