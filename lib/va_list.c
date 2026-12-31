/* va_list.c - va_list for x86_64 */

#if defined __x86_64__

/* Avoid include files, they may not be available when cross compiling */
extern void abort(void);

/* This should be in sync with our include/stdarg.h */
enum __va_arg_type {
    __va_gen_reg, __va_float_reg, __va_stack,
    __va_int_sse, __va_sse_int, __va_vector_reg
};

/* GCC compatible definition of va_list. */
/*predefined by PECC (pecc_predefs.h):
typedef struct {
    unsigned int gp_offset;
    unsigned int fp_offset;
    union {
        unsigned int overflow_offset;
        char *overflow_arg_area;
    };
    char *reg_save_area;
} __builtin_va_list[1];
*/

extern void *memcpy(void *dest, const void *src, unsigned long n);

void *__va_arg(__builtin_va_list ap,
               int arg_type,
               int size, int align)
{
    /* pecc: an argument on the stack has its alignment there above
       the low byte (gcc's: a vector of 32 bytes at 32, which pecc's
       __alignof__ makes 16) */
    if (arg_type >> 8) {
        align = arg_type >> 8;
        arg_type &= 255;
    }
    size = (size + 7) & ~7;
    align = (align + 7) & ~7;
    switch ((enum __va_arg_type)arg_type) {
    case __va_gen_reg:
        if (ap->gp_offset + size <= 48) {
            ap->gp_offset += size;
            return ap->reg_save_area + ap->gp_offset - size;
        }
        goto use_overflow_area;

    case __va_float_reg:
        if (size == 8 && ap->fp_offset < 128 + 48) {
            ap->fp_offset += 16;
            return ap->reg_save_area + ap->fp_offset - 16;
        }
        /* pecc: a struct of two is in two registers or, with one
           left, whole on the stack: the one left is the next double's */
        if (size == 16 && ap->fp_offset + 16 < 128 + 48) {
            ap->fp_offset += 32;
            memcpy(ap->reg_save_area + ap->fp_offset - 24,
                   ap->reg_save_area + ap->fp_offset - 16, 8);
            return ap->reg_save_area + ap->fp_offset - 32;
        }
        goto use_overflow_area;

    case __va_vector_reg:
        /* a vector of 16 bytes: one xmm register */
        if (ap->fp_offset < 128 + 48) {
            ap->fp_offset += 16;
            return ap->reg_save_area + ap->fp_offset - 16;
        }
        goto use_overflow_area;

    case __va_stack:
    use_overflow_area:
        ap->overflow_arg_area = (char*)((long long)(ap->overflow_arg_area + align - 1) & -align);
        ap->overflow_arg_area += size;
        return ap->overflow_arg_area - size;

    default: /* should never happen */
        abort();
        return 0;
    }
}

/* pecc: a struct of size bytes whose first eightbyte is INTEGER and
   second SSE (__va_int_sse) or the other way round (__va_sse_int): in a
   general and an xmm register, put together in tmp (the caller's, of the
   struct's size), or both in the overflow area */
void *__va_arg_mixed(__builtin_va_list ap, int arg_type, int size, void *tmp)
{
    if (ap->gp_offset + 8 <= 48 && ap->fp_offset + 16 <= 128 + 48) {
        int lo_sse = arg_type == __va_sse_int;
        char *gp = ap->reg_save_area + ap->gp_offset;
        char *fp = ap->reg_save_area + ap->fp_offset;
        memcpy(tmp, lo_sse ? fp : gp, 8);
        memcpy((char *)tmp + 8, lo_sse ? gp : fp, size - 8);
        ap->gp_offset += 8;
        ap->fp_offset += 16;
        return tmp;
    }
    ap->overflow_arg_area += 16;
    return ap->overflow_arg_area - 16;
}
#endif
