/* PECC: the C parser and code generator */
#define USING_GLOBALS
#include "pecc.h"

/********************************************************/
/* global variables */

/* loc : local variable index
   ind : output code index
   rsym: return symbol
   anon_sym: anonymous symbol index
*/
ST_DATA int rsym, anon_sym, ind, loc;
ST_DATA int ir_bad, ir_rewritten, ir_alloca, ir_noframe, ir_wrap_pro, ir_wrap_r0, ir_wrap_r1; /* OPTI_IR (x86_64-ir.c) */
ST_DATA Sym **ir_lbls; /* OPTI_IR: labels whose address is taken */
ST_DATA int ir_nlbls, ir_albls;
/* OPTI_IR: the frame regions [lo, hi) the function's objects were given,
   each allocation's (an object lies in one region: the lifter keeps
   objects whose address is taken in memory, and keeps a frame access in
   no region from being made a register) */
ST_DATA struct ir_region *ir_regions;
ST_DATA int ir_nregions, ir_aregions;

ST_FUNC void ir_frame_note(int lo, int hi)
{
    if (nocode_wanted || lo >= hi)
        return;
    if (ir_nregions >= ir_aregions) {
        ir_aregions = ir_aregions ? 2 * ir_aregions : 32;
        ir_regions = pecc_realloc(ir_regions, ir_aregions * sizeof *ir_regions);
    }
    ir_regions[ir_nregions].lo = lo;
    ir_regions[ir_nregions].hi = hi;
    ir_regions[ir_nregions].scalar = 0;
    ir_regions[ir_nregions].scope = ir_scope;
    ir_nregions++;
}

/* OPTI_IR (IR.22): the scopes (pecc.h), the one code is made in now */
ST_DATA int *ir_scope_up;
ST_DATA unsigned char *ir_scope_ok;
ST_DATA int ir_nscopes, ir_ascopes, ir_scope;

#ifdef PECC_TARGET_X86_64
/* a new scope in the one open, made the one open; its number */
static int ir_scope_open(void)
{
    if (ir_nscopes >= ir_ascopes) {
        ir_ascopes = ir_ascopes ? 2 * ir_ascopes : 64;
        ir_scope_up = pecc_realloc(ir_scope_up, ir_ascopes * sizeof *ir_scope_up);
        ir_scope_ok = pecc_realloc(ir_scope_ok, ir_ascopes);
    }
    ir_scope_up[ir_nscopes] = ir_scope;
    ir_scope_ok[ir_nscopes] = 0;
    return ir_scope = ir_nscopes++;
}
#endif

/* OPTI_IR: the region just noted at lo holds an object of type t (NULL:
   a register's slot); scalar when t is no array, struct or vector, so an
   indexed frame access cannot reach it (peccir.c's ir_promote) */
ST_FUNC void ir_frame_scalar(int lo, CType *t)
{
    int bt = t ? t->t & VT_BTYPE : VT_LLONG;
    if (ir_nregions == 0 || ir_regions[ir_nregions - 1].lo != lo)
        return;
    if (t && ((t->t & VT_ARRAY) || bt == VT_STRUCT || bt == VT_VECTOR))
        return;
    ir_regions[ir_nregions - 1].scalar = 1;
}

/* OPTI_IR: the ELF symbols of static objects whose initializers are
   written (a tentative definition's bytes are zeros until its definition
   comes, maybe after a function reading it: x86_64-ir.c's ir_fold_rodata
   reads only these) */
ST_DATA unsigned char *ir_final;
ST_DATA int ir_nfinal;

ST_FUNC void ir_data_final(int sym)
{
    if (sym >= ir_nfinal) {
        int n = ir_nfinal ? ir_nfinal : 256;
        while (n <= sym)
            n *= 2;
        ir_final = pecc_realloc(ir_final, n);
        memset(ir_final + ir_nfinal, 0, n - ir_nfinal);
        ir_nfinal = n;
    }
    ir_final[sym] = 1;
}

/* OPTI_IR: the calls gfunc_call made, by the offset where each call
   instruction ends: the general and SSE argument registers it fills, and
   whether %al counts the SSE ones, and the registers its result comes
   back in (rax 1, rdx 2, xmm0 4, xmm1 8; other calls: every register). The
   section is the one the call was written in: a cold part's calls
   (nr_cold_flush) move with it, else such a note would name the call at
   the same offset of the function's own code */
ST_DATA struct ir_call *ir_calls;
ST_DATA int ir_ncalls, ir_acalls;

ST_FUNC void ir_call_note(int end, int nint, int nsse, int al, int ret, int sym)
{
    if (nocode_wanted)
        return;
    if (ir_ncalls >= ir_acalls) {
        ir_acalls = ir_acalls ? 2 * ir_acalls : 16;
        ir_calls = pecc_realloc(ir_calls, ir_acalls * sizeof *ir_calls);
    }
    ir_calls[ir_ncalls].sec = cur_text_section;
    ir_calls[ir_ncalls].end = end;
    ir_calls[ir_ncalls].nint = nint;
    ir_calls[ir_ncalls].nsse = nsse;
    ir_calls[ir_ncalls].al = al;
    ir_calls[ir_ncalls].ret = ret;
    ir_calls[ir_ncalls].noret = 0;
    ir_calls[ir_ncalls].sym = sym;
    ir_calls[ir_ncalls].scope = ir_scope;
    ir_calls[ir_ncalls].conv = 0;
    ir_calls[ir_ncalls].imask = 0;
    ir_calls[ir_ncalls].ymm = 0;
    ir_ncalls++;
}

/* OPTI_IRHINT: the conditional jump just written, ending at end, goes the
   likely way when taken (taken 1) or when not (0): __builtin_expect named
   its condition (gvtst) */
ST_DATA struct ir_hint *ir_hints;
ST_DATA int ir_nhints, ir_ahints;

ST_FUNC void ir_hint_note(int end, int taken)
{
    if (nocode_wanted)
        return;
    if (ir_nhints >= ir_ahints) {
        ir_ahints = ir_ahints ? 2 * ir_ahints : 16;
        ir_hints = pecc_realloc(ir_hints, ir_ahints * sizeof *ir_hints);
    }
    ir_hints[ir_nhints].sec = cur_text_section;
    ir_hints[ir_nhints].end = end;
    ir_hints[ir_nhints].taken = taken;
    ir_nhints++;
}

/* OPTI_IR: the call just made never returns (noreturn: abort, exit, an
   assert's failure); the IR ends its block there instead of letting it
   run into the code that follows, which comes from somewhere else */
static int ir_ncalls_at;    /* ir_ncalls before the call just made */
ST_FUNC void ir_call_noret(void)
{
    /* (the call made one note, the last: else it made none, and the last
       note is another call's) */
    if (nocode_wanted || ir_ncalls != ir_ncalls_at + 1)
        return;
    ir_calls[ir_ncalls - 1].noret = 1;
}

/* OPTI_IR: the call just noted, ending at end, is of a preserve_none
   function (IR_CONV_PN) or a musttail jump (IR_CONV_TAIL) */
ST_DATA int gfunc_tail;
ST_FUNC void ir_call_conv(int end, int conv, unsigned imask)
{
    if (nocode_wanted || !ir_ncalls || ir_calls[ir_ncalls - 1].end != end
        || ir_calls[ir_ncalls - 1].sec != cur_text_section)
        return;
    ir_calls[ir_ncalls - 1].conv = conv;
    ir_calls[ir_ncalls - 1].imask = imask;
}

/* OPTI_IR: the call just noted, ending at end, passes vectors of 32 bytes
   in ymm registers (mask: bits 0-7 the arguments' xmm registers), its
   result a vector of 32 bytes in ymm0 (bit 8) or of 16 in xmm0 (bit 9),
   vectors of 16 bytes in xmm registers (bits 24-31; x86_64-gen.c) */
ST_FUNC void ir_call_ymm(int end, unsigned mask)
{
    if (nocode_wanted || !ir_ncalls || ir_calls[ir_ncalls - 1].end != end
        || ir_calls[ir_ncalls - 1].sec != cur_text_section)
        return;
    ir_calls[ir_ncalls - 1].ymm = mask;
}

/* OPTI_IR: code [lo, hi) that makes a volatile access: its loads and
   stores the IR keeps as they are (no pass merges, moves or removes them) */
ST_DATA struct ir_region *ir_vols;
ST_DATA int ir_nvols, ir_avols;

ST_FUNC void ir_vol_note(int lo, int hi)
{
    if (nocode_wanted || lo >= hi)
        return;
    if (ir_nvols >= ir_avols) {
        ir_avols = ir_avols ? 2 * ir_avols : 16;
        ir_vols = pecc_realloc(ir_vols, ir_avols * sizeof *ir_vols);
    }
    ir_vols[ir_nvols].lo = lo;
    ir_vols[ir_nvols].hi = hi;
    ir_vols[ir_nvols].sec = cur_text_section;
    ir_nvols++;
}

/* OPTI_IR: a for loop under '#pragma omp simd reduction(+: ...)', its code
   [lo, hi) (pecc.h) */
ST_DATA struct ir_region *ir_simds;
ST_DATA int ir_nsimds, ir_asimds;

ST_FUNC void ir_simd_note(int lo, int hi)
{
    if (nocode_wanted || lo >= hi)
        return;
    if (ir_nsimds >= ir_asimds) {
        ir_asimds = ir_asimds ? 2 * ir_asimds : 4;
        ir_simds = pecc_realloc(ir_simds, ir_asimds * sizeof *ir_simds);
    }
    ir_simds[ir_nsimds].lo = lo;
    ir_simds[ir_nsimds].hi = hi;
    ir_simds[ir_nsimds].sec = cur_text_section;
    ir_simds[ir_nsimds].scalar = 0;
    ir_nsimds++;
}

#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
/* the same table: the loop as written after OPTI_VECTOR's vector loop (its
   last rounds, fewer than the vector's), marked scalar: the IR makes no
   vector loop of it */
static void ir_vtail_note(int lo, int hi)
{
    int n = ir_nsimds;
    ir_simd_note(lo, hi);
    if (ir_nsimds > n)
        ir_simds[n].scalar = 1;
}
#endif

/* OPTI_IR: frame bytes [lo, hi) a volatile access reaches: they stay
   memory */
ST_DATA struct ir_region *ir_keeps;
ST_DATA int ir_nkeeps, ir_akeeps;

ST_FUNC void ir_frame_keep(int lo, int hi)
{
    if (nocode_wanted || lo >= hi)
        return;
    if (ir_nkeeps >= ir_akeeps) {
        ir_akeeps = ir_akeeps ? 2 * ir_akeeps : 8;
        ir_keeps = pecc_realloc(ir_keeps, ir_akeeps * sizeof *ir_keeps);
    }
    ir_keeps[ir_nkeeps].lo = lo;
    ir_keeps[ir_nkeeps].hi = hi;
    ir_nkeeps++;
}

ST_DATA Sym *global_stack;
ST_DATA Sym *local_stack;
ST_DATA Sym *define_stack;
ST_DATA Sym *global_label_stack;
ST_DATA Sym *local_label_stack;

static Sym *sym_free_first;
static void **sym_pools;
static int nb_sym_pools;

static Sym *all_cleanups, *pending_gotos;
static int local_scope;
ST_DATA char debug_modes;

ST_DATA SValue *vtop;
/* the value stack: _vstack[0] lies below the first entry (vtop is vstack - 1
   when it is empty). It grows when full (vstack_grow) and so moves: what
   keeps its place across a push keeps a depth (vtop - vstack), not a
   pointer. With PECC_VSTACK_MOVE (a test build) it moves on every push, so
   a pointer kept across one is a use after free under ASan. */
static SValue *_vstack;
static SValue *vstack_last; /* the last entry there is room for */
#define vstack (_vstack + 1)
#ifdef PECC_VSTACK_MOVE
# define VSTACK_FULL() 1
#else
# define VSTACK_FULL() (vtop >= vstack_last)
#endif
/* the first entry (x86_64-opt.c, the asm operands of peccasm.c) */
ST_FUNC SValue *vstack_first(void) { return vstack; }

ST_DATA int nocode_wanted; /* no code generation wanted */
#ifdef PECC_REGVARS
/* pecc, phase TO: OPTI_NORETURN, OPTI_COLD (expr_cond_noreturn) */
static Section *cold_sec;       /* f's code until the function ends */
static int *cold_fix, cold_nfix; /* pairs: a chain of jumps, its offset */
static int nr_in_else;          /* generating such a third operand */
#endif
#define NODATA_WANTED (nocode_wanted > 0) /* no static data output wanted either */
#define DATA_ONLY_WANTED 0x80000000 /* ON outside of functions and for static initializers */

/* no code output after unconditional jumps such as with if (0) ... */
#define CODE_OFF_BIT 0x20000000
#define CODE_OFF() if (!nocode_wanted)(nocode_wanted |= CODE_OFF_BIT)
#define CODE_ON() (nocode_wanted &= ~CODE_OFF_BIT)

/* no code output when parsing sizeof()/typeof() etc. (using nocode_wanted++/--) */
#define NOEVAL_MASK 0x0000FFFF
#define NOEVAL_WANTED (nocode_wanted & NOEVAL_MASK)

/* no code output when parsing constant expressions */
#define CONST_WANTED_BIT  0x00010000
#define CONST_WANTED_MASK 0x0FFF0000
#define CONST_WANTED  (nocode_wanted & CONST_WANTED_MASK)

/* pecc, phase TO step 2: OPTI_REGVARS' pass 1 over a function body
   (rv_body): no code, and no label or loop head turns it on again */
#define RV_SCAN_WANTED 0x40000000
/* pass 1 ends here, as by an error (rv_body): what follows would change
   the file's symbols, which pass 2 must find as -O0 finds them; the
   function gets no register variables */
#ifdef PECC_REGVARS
#define RV_SCAN_STOP() \
    do { if (rv_state == RV_SCAN) pecc_error("regvars pass 1 stops"); } while (0)
static void rv_marks_free(void);
static void rv_pre_free(void);
static int rv_sym_before(Sym *s);
#else
#define RV_SCAN_STOP() do { } while (0)
#endif
#ifdef PECC_REGVARS
/* pecc, phase TO step 3: OPTI_INLINE, small static functions
   expanded where they are called (inl_call, after loop_rotate); x86_64, as
   OPTI_REGVARS, whose pass 1 it takes part in */
#define PECC_INLINE
static void inl_record(Sym *f);
static int inl_call(void);
static uint64_t inl_cval(int c);
static void inl_func_begin(int pass2);
static void inl_reset(void);
static void inl_free(void);
static struct inl_cand *inl_dry_c;
static unsigned inl_dry_addr, inl_dry_store, inl_dry_call, inl_dry_ncall;
static void inl_dry_note(SValue *sv, unsigned *mask);
#endif

ST_DATA int global_expr;  /* true if compound literals must be allocated globally (used during initializers parsing */
ST_DATA CType func_vt; /* current function return type (used by return instruction) */
ST_DATA int func_var; /* true if current function is variadic (used by return instruction) */
ST_DATA int func_vc; /* stack address for implicit struct return storage */
ST_DATA int func_ind; /* function start address */
static int func_old;
ST_DATA const char *funcname;
ST_DATA int ssp_has; /* pecc: SSP_HAS_* of the current function (-fstack-protector) */
static int ssp_body_loc; /* pecc: loc after gfunc_prolog(): below it the body's locals */
ST_DATA CType int_type, func_old_type, char_type, char_pointer_type;
/* C23 nullptr_t: a pointer to an incomplete struct that has no name, so
   that it is a type of its own */
static CType nullptr_type;
/* in the operand of unary &: a constexpr object is an lvalue (unary()) */
static int constexpr_addr;
/* str_merge()'s buffers */
static CString str_pieces, str_merged;
static CString initstr;

#if PTR_SIZE == 4
#define VT_SIZE_T (VT_INT | VT_UNSIGNED)
#define VT_PTRDIFF_T VT_INT
#elif LONG_SIZE == 4
#define VT_SIZE_T (VT_LLONG | VT_UNSIGNED)
#define VT_PTRDIFF_T VT_LLONG
#else
#define VT_SIZE_T (VT_LONG | VT_LLONG | VT_UNSIGNED)
#define VT_PTRDIFF_T (VT_LONG | VT_LLONG)
#endif

static struct switch_t {
    struct case_t {
        int64_t v1, v2;
        int ind, line;
    } **p; int n; /* list of case ranges */
    int def_sym; /* default symbol */
    int nocode_wanted;
    int *bsym;
    struct scope *scope;
    struct switch_t *prev;
    SValue sv;
} *cur_switch; /* current switch */

#define MAX_TEMP_LOCAL_VARIABLE_NUMBER 8
/*list of temporary local variables on the stack in current function. */
static struct temp_local_variable {
        int location; //offset on stack. Svalue.c.i
        short size;
        short align;
        short kind; /* pecc: what it holds (temp_kind) */
} arr_temp_local_vars[MAX_TEMP_LOCAL_VARIABLE_NUMBER];
static int nb_temp_local_vars;
/* pecc, OPTI_IR: the type of the value get_temp_local_var's slot
   is for (its VT_BTYPE; 0 for a struct or an unknown one). Under the IR a
   slot holds one kind of value, of one size: a slot that held a double
   and an int at different times is no frame piece the IR makes values
   (ir_promote), and an interpreter's loop spills through such slots */
static int temp_kind;
/* pecc, OPTI_INLINE under the IR: the lowest loc an inline
   expansion gave back in this function (0: none; inl_call), below which
   get_temp_local_var puts a temporary it makes */
static int inl_back_low;

static struct scope {
    struct scope *prev;
    struct { int loc, locorig, num; } vla;
    struct { Sym *s; int n; } cl;
    int *bsym, *csym;
    Sym *lstk, *llstk;
} *cur_scope, *loop_scope, *root_scope;

typedef struct {
    Section *sec;
    int local_offset;
    Sym *flex_array_ref;
    int constexpr_; /* C23: the initializer of a constexpr object */
} init_params;

#if 1
#define precedence_parser
static void init_prec(void);
#endif

static void block(int flags);
static void ss_pin(void); /* OPTI_STACKSHARE */
#define STMT_EXPR 1
#define STMT_COMPOUND 2

static void gen_cast(CType *type);
ST_FUNC void gen_cast_s(int t); /* pecc: x86_64-opt.c too */
static inline CType *pointed_type(CType *type);
static void check_restrict_type(CType *type);
static int type_qualifiers(CType *type);
static void parse_btype_qualify(CType *type, int qualifiers);
static int is_compatible_types(CType *type1, CType *type2);
static int parse_btype(CType *type, AttributeDef *ad, int ignore_label);
static void unqualify_type(CType *type);
static int same_members(Sym *a, Sym *b);
static int same_enum(Sym *a, Sym *b);
static int bitint_type(int n, int uns);
static int bitint_mtype(int t);
static void bitint_wrap(int t);
static void bitint_to_machine(void);
static int bitint_usual(int t1, int t2);
static void infer_auto_type(CType *type);
static void skip_parenthesized(void);
static CType *type_decl(CType *type, AttributeDef *ad, int *v, int td);
static void parse_expr_type(CType *type);
static void init_putv(init_params *p, CType *type, unsigned long c);
static void decl_initializer(init_params *p, CType *type, unsigned long c, int flags);
static void decl_initializer_alloc(CType *type, AttributeDef *ad, int r, int has_init, int v, int scope);
static int decl(int l);
static void expr_eq(void);
static void vpush_type_size(CType *type, int *a);
static int is_compatible_unqualified_types(CType *type1, CType *type2);
static inline int64_t expr_const64(void);
static void expr_const1(void);
static void vpush64(int ty, unsigned long long v);
static void vpush(CType *type);
static int gvtst(int inv, int t);
static void gen_inline_functions(PECCState *s);
static void free_inline_functions(PECCState *s);
static void skip_or_save_block(TokenString **str);
static int vec_const_literal(CType *type, AttributeDef *ad);
static void gv_dup(void);
#ifdef PECC_TARGET_X86_64
static uint64_t q_hi(SValue *sv);
#endif
static int get_temp_local_var(int size,int align,int *r2);
static void cast_error(CType *st, CType *dt);
static inline int is_nullptr_type(CType *type);
static void end_switch(void);
static void do_Static_assert(void);
static int constexpr_value(Sym *s, long off, CType *type);
static void constexpr_local(CType *type, AttributeDef *ad, int v, int l);
static void constexpr_fold(void);
static void constexpr_check(CType *type);
static void literal_fold(CType *type);
/* pecc, track pecc/vec: peccvec.c, included at the end */
static void vec_begin_file(void);
static void vec_end_file(void);
static void vec_splat(CType *vt);
static int vec_splat_literal(CType *type, AttributeDef *ad, TokenString *str, int n);
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
/* pecc, OPTI_VECTOR: the loop being vectorized (vl_subscript) */
static struct vloop {
    int ivar, w;
    CType elem, vtype;
} *vec_loop;
#endif
static void vec_attr(CType *type, AttributeDef *ad);
static int vec_convertible(CType *a, CType *b);
static int vec_same(CType *a, CType *b);
static void vec_gen_op(int op);
static void vec_unary(int op);
static void vec_cast(CType *dt);
static void vec_subscript(void);
static void vec_shufflevector(void);
static void vec_convertvector(void);
static void vec_attr_target(AttributeDef *ad);
static void vec_attr_clones(AttributeDef *ad);
static int vec_builtin(int t);
static void vec_cpu_supports(void);
static int vec_clones(Sym *sym, AttributeDef *ad);
static void vec_putz(CType *type, unsigned long c, int size);
static void vec_inc(int post, int c);
static void ub_file_begin(void); /* -fcheck-undefined, -fcheck-overflow */
static void ub_op(int op, int line);

/* ------------------------------------------------------------------------- */
/* Automagical code suppression */

/* Clear 'nocode_wanted' at forward label if it was used */
ST_FUNC void gsym(int t)
{
  if (t) {
    gsym_addr(t, ind);
    CODE_ON();
  }
}

/* Clear 'nocode_wanted' if current pc is a label */
static int gind()
{
  int t = ind;
  CODE_ON();
#ifdef PECC_TARGET_X86_64
  opt_code_mark(t); /* pecc: a label (OPTI_INPLACE, OPTI_ROTATE) */
  opt_check_label(); /* (OPTI_CHECKS) */
#endif
  return t;
}

/* Set 'nocode_wanted' after unconditional (backwards) jump */
static void gjmp_addr_acs(int t)
{
  gjmp_addr(t);
  CODE_OFF();
}

/* Set 'nocode_wanted' after unconditional (forwards) jump */
static int gjmp_acs(int t)
{
  t = gjmp(t);
  CODE_OFF();
  return t;
}

/* These are #undef'd at the end of this file */
#define gjmp_addr gjmp_addr_acs
#define gjmp gjmp_acs
/* ------------------------------------------------------------------------- */

ST_INLN int is_float(int t)
{
    int bt = t & VT_BTYPE;
    return bt == VT_LDOUBLE
        || bt == VT_DOUBLE
        || bt == VT_FLOAT
        || bt == VT_QFLOAT;
}

static inline int is_integer_btype(int bt)
{
    return bt == VT_BYTE
        || bt == VT_BOOL
        || bt == VT_SHORT
        || bt == VT_INT
        || bt == VT_LLONG
#ifdef PECC_TARGET_X86_64
        || bt == VT_QLONG     /* __int128 */
#endif
        ;
}

static int btype_size(int bt)
{
    return bt == VT_BYTE || bt == VT_BOOL ? 1 :
        bt == VT_SHORT ? 2 :
        bt == VT_INT ? 4 :
        bt == VT_LLONG ? 8 :
        bt == VT_PTR ? PTR_SIZE : 0;
}

/* returns function return register from type */
static int R_RET(int t)
{
    if (IS_VECTOR(t)) /* pecc: in a vector register (peccvec.c) */
        return REG_FRET;
    if (!is_float(t))
        return REG_IRET;
#ifdef PECC_TARGET_X86_64
    if ((t & VT_BTYPE) == VT_LDOUBLE)
        return TREG_ST0;
#endif
    return REG_FRET;
}

/* returns 2nd function return register, if any */
static int R2_RET(int t)
{
    t &= VT_BTYPE;
#if PTR_SIZE == 4
    if (t == VT_LLONG)
        return REG_IRE2;
#elif defined PECC_TARGET_X86_64
    if (t == VT_QLONG)
        return REG_IRE2;
    if (t == VT_QFLOAT)
        return REG_FRE2;
#endif
    return VT_CONST;
}

/* returns true for two-word types */
#define USING_TWO_WORDS(t) (R2_RET(t) != VT_CONST)

/* put function return registers to stack value */
static void PUT_R_RET(SValue *sv, int t)
{
    sv->r = R_RET(t), sv->r2 = R2_RET(t);
}

/* returns function return register class for type t */
static int RC_RET(int t)
{
    return reg_classes[R_RET(t)] & ~(RC_FLOAT | RC_INT);
}

/* returns generic register class for type t */
static int RC_TYPE(int t)
{
    if (IS_VECTOR(t)) /* pecc: in a vector register (peccvec.c) */
        return RC_FLOAT;
    if (!is_float(t))
        return RC_INT;
#ifdef PECC_TARGET_X86_64
    if ((t & VT_BTYPE) == VT_LDOUBLE)
        return RC_ST0;
    if ((t & VT_BTYPE) == VT_QFLOAT)
        return RC_FRET;
#endif
    return RC_FLOAT;
}

/* returns 2nd register class corresponding to t and rc */
static int RC2_TYPE(int t, int rc)
{
    if (!USING_TWO_WORDS(t))
        return 0;
#ifdef RC_IRE2
    if (rc == RC_IRET)
        return RC_IRE2;
#endif
#ifdef RC_FRE2
    if (rc == RC_FRET)
        return RC_FRE2;
#endif
    if (rc & RC_FLOAT)
        return RC_FLOAT;
    return RC_INT;
}

/* we use our own 'finite' function to avoid potential problems with
   non standard math libs */
/* XXX: endianness dependent */
ST_FUNC int ieee_finite(double d)
{
    int p[4];
    memcpy(p, &d, sizeof(double));
    return ((unsigned)((p[1] | 0x800fffff) + 1)) >> 31;
}

ST_FUNC void test_lvalue(void)
{
    if (!(vtop->r & VT_LVAL))
        expect("lvalue");
}

ST_FUNC void check_vstack(void)
{
    if (vtop != vstack - 1)
        pecc_error("internal compiler error: vstack leak (%d)",
                  (int)(vtop - vstack + 1));
}

#if 0
/* dump 'b' vstack entries starting with 'a'  */
void pv (const char *lbl, int a, int b)
{
    int i;
    for (i = a; i < a + b; ++i) {
        SValue *p = &vtop[-i];
        printf("%s vtop[-%d] : type.t:%04x  r:%04x  r2:%04x  c.i:%d\n",
            lbl, i, p->type.t, p->r, p->r2, (int)p->c.i);
    }
}

/* dump symbols on stack from s ... last */
static inline void psyms(const char *msg, Sym *s, Sym *last)
{
    printf("%-8s scope         v        c        r   type.t\n", msg);
    while (s && s != last) {
        printf("      %8x  %08x %08x %08x %08x %s\n",
            s->sym_scope, s->v, s->c, s->r, s->type.t, get_tok_str(s->v, 0));
        s = s->prev;
    }
}

static void type_to_str(char *buf, int buf_size, CType *type, const char *varstr);

/* print type */
static void ptype(const char *msg, CType *type, int v)
{
    char buf[500];
    type_to_str(buf, sizeof(buf), type,
        (v & ~SYM_FIELD) ? get_tok_str(v, NULL) : NULL);
    printf("%s : %s;\n", msg, buf);
}
#endif

/* ------------------------------------------------------------------------- */
/* pecc: called where the parser and the macros call themselves: an
   error for a source nested deeper than the stack allows, not a crash. A
   program in the OS has a stack of 1 MiB and a shadow stack of 8192 return
   addresses (abi/image.h). A nested expression takes about 1600 bytes of
   the first and 5 of the second a level; STACK_ROOM keeps clear of the end
   of both (tests/c23/18_errors.c, test_nested_...). host/config.h has
   another for a host with more. */
#ifndef STACK_ROOM
#define STACK_ROOM (800 * 1024)
#endif
ST_FUNC void stack_check(void)
{
    PECCState *s1 = pecc_state;
    char *here = __builtin_frame_address(0);
    if (s1->stack_from && s1->stack_from - here > STACK_ROOM)
        pecc_error("nested too deeply");
}

/* initialize vstack and types.  This must be done also for pecc -E */
ST_FUNC void peccgen_init(PECCState *s1)
{
    if (!_vstack) {
        _vstack = pecc_malloc((1 + VSTACK_INIT) * sizeof(SValue));
        vstack_last = vstack + VSTACK_INIT - 1;
    }
    vtop = vstack - 1;
    memset(vtop, 0, sizeof *vtop);

    /* define some often used types */
    int_type.t = VT_INT;

    char_type.t = VT_BYTE;
    if (s1->char_is_unsigned)
        char_type.t |= VT_UNSIGNED;
    char_pointer_type = char_type;
    mk_pointer(&char_pointer_type);

    func_old_type.t = VT_FUNC;
    func_old_type.ref = sym_push(SYM_FIELD, &int_type, 0, 0);
    func_old_type.ref->f.func_call = FUNC_CDECL;
    func_old_type.ref->f.func_type = FUNC_OLD;
#ifdef precedence_parser
    init_prec();
#endif
    cstr_new(&initstr);
    cstr_new(&str_pieces);
    cstr_new(&str_merged);
}

ST_FUNC int peccgen_compile(PECCState *s1)
{
    funcname = "";
    func_ind = -1;
    anon_sym = SYM_FIRST_ANOM;
    nocode_wanted = DATA_ONLY_WANTED; /* no code outside of functions */
    debug_modes = s1->do_debug ? 1 : 0;
    global_expr = 0;
    nullptr_type.t = VT_VOID, nullptr_type.ref = NULL;
    constexpr_addr = 0;
    vec_begin_file(); /* pecc, track pecc/vec */
    ub_file_begin();
#ifdef PECC_REGVARS
    cold_sec = NULL; /* OPTI_COLD: made for this state when needed */
#endif
    if (C23) {
        CType st;
        st.t = VT_STRUCT;
        st.ref = sym_push(anon_sym++ | SYM_STRUCT, &st, 0, -1);
        st.ref->type.ref = st.ref;
        nullptr_type = st;
        mk_pointer(&nullptr_type);
    }

    pecc_debug_start(s1);
#ifdef INC_DEBUG
    printf("%s: **** new file\n", file->filename);
#endif
    parse_flags = PARSE_FLAG_PREPROCESS | PARSE_FLAG_TOK_NUM | PARSE_FLAG_TOK_STR;
    next();
    decl(VT_CONST);
    gen_inline_functions(s1);
    vec_isa_note(s1); /* pecc: the level the object needs */
    check_vstack();
    /* end of translation unit info */
#if PECC_EH_FRAME
    pecc_eh_frame_end(s1);
#endif
    pecc_debug_end(s1);
    return 0;
}

/* IR.18: ir_called_once's (defined with it below) */
static int *once_refs, once_arefs;
static int *once_last;
static int once_alast, once_done;
static int *cg_from, *cg_to, cg_n, cg_a; /* ir_may_recurse's (with it below) */
static char *cg_cyc;
static int cg_ncyc;

/* pecc: constructor(N) priorities (+ 1) of the functions defined
 * with them (by token), for gen_function (ctor_array). Few: a list. */
static struct ctor_prio { int v; unsigned int ctor, dtor; } *ctor_prios;
static int nb_ctor_prios;

ST_FUNC void peccgen_finish(PECCState *s1)
{
    pecc_free(_vstack);
    _vstack = vtop = vstack_last = NULL;
    pecc_debug_end(s1); /* just in case of errors: free memory */
#ifdef PECC_REGVARS
    rv_free();
    rv_marks_free();
    rv_pre_free();
    pecc_free(cold_fix); /* OPTI_COLD */
    cold_fix = NULL, cold_nfix = 0, cold_sec = NULL;
#endif
#ifdef PECC_INLINE
    inl_free();
#endif
    vec_end_file(); /* pecc, track pecc/vec */
    pecc_free(ctor_prios); /* constructor(N) */
    ctor_prios = NULL, nb_ctor_prios = 0;
#ifdef PECC_TARGET_X86_64
    ir_end_file(); /* OPTI_IR: the functions kept for inlining */
#endif
    pecc_free(ir_regions); /* OPTI_IR */
    pecc_free(ir_lbls), ir_lbls = NULL, ir_albls = 0;
    pecc_free(ir_final);
    ir_final = NULL, ir_nfinal = 0;
    pecc_free(ir_keeps);
    pecc_free(ir_calls);
    pecc_free(ir_vols);
    ir_vols = NULL, ir_nvols = ir_avols = 0;
    pecc_free(ir_objs);
    ir_objs = NULL, ir_nobjs = ir_aobjs = 0;
    pecc_free(ir_lstarts);
    ir_lstarts = NULL, ir_nlstarts = ir_alstarts = 0;
    pecc_free(once_refs), pecc_free(once_last); /* IR.18: ir_called_once's */
    once_refs = once_last = NULL, once_arefs = once_alast = once_done = 0;
    pecc_free(cg_from), pecc_free(cg_to), pecc_free(cg_cyc);
    cg_from = cg_to = NULL, cg_cyc = NULL, cg_n = cg_a = cg_ncyc = 0;
    pecc_free(ir_simds);
    ir_simds = NULL, ir_nsimds = ir_asimds = 0;
    pecc_free(ir_scope_up), pecc_free(ir_scope_ok);
    ir_scope_up = NULL, ir_scope_ok = NULL, ir_nscopes = ir_ascopes = ir_scope = 0;
    ir_calls = NULL, ir_ncalls = ir_acalls = 0;
    ir_regions = ir_keeps = NULL;
    pecc_free(ir_hints);
    ir_hints = NULL, ir_nhints = ir_ahints = 0;
    ir_nregions = ir_aregions = ir_nkeeps = ir_akeeps = 0;
    free_inline_functions(s1);
    sym_pop(&global_stack, NULL, 0);
    sym_pop(&local_stack, NULL, 0);
    /* free preprocessor macros */
    free_defines(NULL);
    /* free sym_pools */
    dynarray_reset(&sym_pools, &nb_sym_pools);
    cstr_free(&initstr);
    cstr_free(&str_pieces);
    cstr_free(&str_merged);
    dynarray_reset(&stk_data, &nb_stk_data);
    while (cur_switch)
        end_switch();
    local_scope = 0;
    loop_scope = NULL;
    all_cleanups = NULL;
    pending_gotos = NULL;
    nb_temp_local_vars = 0;
    global_label_stack = NULL;
    local_label_stack = NULL;
    cur_text_section = NULL;
    sym_free_first = NULL;
}

/* ------------------------------------------------------------------------- */
ST_FUNC ElfSym *elfsym(Sym *s)
{
  if (!s || !s->c)
    return NULL;
  return &((ElfSym *)symtab_section->data)[s->c];
}

/* apply storage attributes to Elf symbol */
ST_FUNC void update_storage(Sym *sym)
{
    ElfSym *esym;
    int sym_bind, old_sym_bind;

    esym = elfsym(sym);
    if (!esym)
        return;

    if (sym->a.visibility)
        esym->st_other = (esym->st_other & ~ELFW(ST_VISIBILITY)(-1))
            | sym->a.visibility;

    if (sym->type.t & (VT_STATIC | VT_INLINE))
        sym_bind = STB_LOCAL;
    else if (sym->a.weak)
        sym_bind = STB_WEAK;
    else
        sym_bind = STB_GLOBAL;
    old_sym_bind = ELFW(ST_BIND)(esym->st_info);
    if (sym_bind != old_sym_bind) {
        esym->st_info = ELFW(ST_INFO)(sym_bind, ELFW(ST_TYPE)(esym->st_info));
    }

#if 0
    printf("storage %s: bind=%c vis=%d exp=%d imp=%d\n",
        get_tok_str(sym->v, NULL),
        sym_bind == STB_WEAK ? 'w' : sym_bind == STB_LOCAL ? 'l' : 'g',
        sym->a.visibility,
        sym->a.dllexport,
        sym->a.dllimport
        );
#endif
}

/* ------------------------------------------------------------------------- */
/* update sym->c so that it points to an external symbol in section
   'section' with value 'value' */

ST_FUNC void put_extern_sym2(Sym *sym, int sh_num,
                            addr_t value, unsigned long size,
                            int can_add_underscore)
{
    int sym_type, sym_bind, info, other, t;
    ElfSym *esym;
    const char *name;
    char buf1[256];

    if (!sym->c) {
        name = get_tok_str(sym->v, NULL);
        t = sym->type.t;
        if ((t & VT_BTYPE) == VT_FUNC) {
            sym_type = STT_FUNC;
        } else if ((t & VT_BTYPE) == VT_VOID) {
            sym_type = STT_NOTYPE;
            if (IS_ASM_FUNC(t))
                sym_type = STT_FUNC;
        } else if (t & VT_TLS) {
            sym_type = STT_TLS;
        } else {
            sym_type = STT_OBJECT;
        }
        if (t & (VT_STATIC | VT_INLINE))
            sym_bind = STB_LOCAL;
        else
            sym_bind = STB_GLOBAL;
        other = 0;

        if (sym->asm_label) {
            name = get_tok_str(sym->asm_label, NULL);
            can_add_underscore = 0;
        }

        if (pecc_state->leading_underscore && can_add_underscore) {
            buf1[0] = '_';
            pstrcpy(buf1 + 1, sizeof(buf1) - 1, name);
            name = buf1;
        }

        info = ELFW(ST_INFO)(sym_bind, sym_type);
        sym->c = put_elf_sym(symtab_section, value, size, info, other, sh_num, name);

        if (debug_modes)
            pecc_debug_extern_sym(pecc_state, sym, sh_num, sym_bind, sym_type);

    } else {
        esym = elfsym(sym);
        esym->st_value = value;
        esym->st_size = size;
        esym->st_shndx = sh_num;
    }
    update_storage(sym);
}

ST_FUNC void put_extern_sym(Sym *sym, Section *s, addr_t value, unsigned long size)
{
    if (nocode_wanted && (NODATA_WANTED || (s && s == cur_text_section)))
        return;
    put_extern_sym2(sym, s ? s->sh_num : SHN_UNDEF, value, size, 1);
}

/* add a new relocation entry to symbol 'sym' in section 's' */
ST_FUNC void greloca(Section *s, Sym *sym, unsigned long offset, int type,
                     addr_t addend)
{
    int c = 0;

    if (nocode_wanted && s == cur_text_section)
        return;

    if (sym) {
        if (0 == sym->c) {
            put_extern_sym(sym, NULL, 0, 0);
            if (sym->sym_scope
                && (sym->type.t & (VT_STATIC|VT_EXTERN)) == (VT_STATIC|VT_EXTERN)) {
                /* when a local function declaraion redeclares a global static one
                   then peccelf would not resolve them to the same symbol. */
                Sym *s = sym;
                while (s->prev_tok)
                    s = s->prev_tok;
                s->c = sym->c;
            }
        }
        c = sym->c;
    }

    /* now we can add ELF relocation info */
    put_elf_reloca(symtab_section, s, offset, type, c, addend);
}

#if PTR_SIZE == 4
ST_FUNC void greloc(Section *s, Sym *sym, unsigned long offset, int type)
{
    greloca(s, sym, offset, type, 0);
}
#endif

/* ------------------------------------------------------------------------- */
/* symbol allocator */
static Sym *__sym_malloc(void)
{
    Sym *sym_pool, *sym, *last_sym;
    int i;

    sym_pool = pecc_malloc(SYM_POOL_NB * sizeof(Sym));
    dynarray_add(&sym_pools, &nb_sym_pools, sym_pool);

    last_sym = sym_free_first;
    sym = sym_pool;
    for (i = 0; i < SYM_POOL_NB; i++) {
        sym->next = last_sym;
        last_sym = sym;
        sym++;
    }
    sym_free_first = last_sym;
    return last_sym;
}

static inline Sym *sym_malloc(void)
{
    Sym *sym;
#ifndef SYM_DEBUG
    sym = sym_free_first;
    if (!sym)
        sym = __sym_malloc();
    sym_free_first = sym->next;
    return sym;
#else
    sym = pecc_malloc(sizeof(Sym));
    return sym;
#endif
}

ST_INLN void sym_free(Sym *sym)
{
#ifndef SYM_DEBUG
    sym->next = sym_free_first;
    sym_free_first = sym;
#else
    pecc_free(sym);
#endif
}

/* push, without hashing */
ST_FUNC Sym *sym_push2(Sym **ps, int v, int t, int c)
{
    Sym *s;

    s = sym_malloc();
    memset(s, 0, sizeof *s);
    s->v = v;
    s->type.t = t;
    s->c = c;
    /* add in stack */
    s->prev = *ps;
    *ps = s;
    return s;
}

/* find a symbol and return its associated structure. 's' is the top
   of the symbol stack */
ST_FUNC Sym *sym_find2(Sym *s, int v)
{
    while (s) {
        if (s->v == v)
            return s;
        s = s->prev;
    }
    return NULL;
}

/* structure lookup */
ST_INLN Sym *struct_find(int v)
{
    v -= TOK_IDENT;
    if ((unsigned)v >= (unsigned)(tok_ident - TOK_IDENT))
        return NULL;
    return table_ident[v]->sym_struct;
}

/* find an identifier */
ST_INLN Sym *sym_find(int v)
{
    v -= TOK_IDENT;
    if ((unsigned)v >= (unsigned)(tok_ident - TOK_IDENT))
        return NULL;
    return table_ident[v]->sym_identifier;
}

/* make sym in-/visible to the parser */
static inline void sym_link(Sym *s, int yes)
{
    TokenSym *ts = table_ident[(s->v & ~SYM_STRUCT) - TOK_IDENT];
    Sym **ps;
    if (s->v & SYM_STRUCT)
        ps = &ts->sym_struct;
    else
        ps = &ts->sym_identifier;
    if (yes) {
        s->prev_tok = *ps, *ps = s;
        s->sym_scope = local_scope;
    } else {
        *ps = s->prev_tok;
    }
}

static inline int sym_scope_ex(Sym *s)
{
    /* enums have 'sym_scope' overwritten by 'enum_val' */
    return IS_ENUM_VAL (s->type.t)
        ? s->type.ref->sym_scope
        : s->sym_scope;
}

/* push a given symbol on the symbol stack */
ST_FUNC Sym *sym_push(int v, CType *type, int r, int c)
{
    Sym *s, **ps;
    if (local_stack)
        ps = &local_stack;
    else
        ps = &global_stack;
    s = sym_push2(ps, v, type->t, c);
    s->type.ref = type->ref;
    s->r = r;
    /* don't record fields or anonymous symbols */
    if ((v & ~SYM_STRUCT) < SYM_FIRST_ANOM) {
        /* record symbol in token array */
        sym_link(s, 1);
        if (s->prev_tok && sym_scope_ex(s->prev_tok) == local_scope)
            pecc_error("redeclaration of '%s'", get_tok_str(s->v, NULL));
    }
    return s;
}

/* push a global identifier */
ST_FUNC Sym *global_identifier_push(int v, int t, int c)
{
    Sym *s, **ps;
    s = sym_push2(&global_stack, v, t, c);
    s->r = VT_CONST | VT_SYM;
    /* don't record anonymous symbol */
    if (v < SYM_FIRST_ANOM) {
        ps = &table_ident[v - TOK_IDENT]->sym_identifier;
        /* modify the top most local identifier, so that sym_identifier will
           point to 's' when popped; happens when called from inline asm */
        while (*ps != NULL && (*ps)->sym_scope)
            ps = &(*ps)->prev_tok;
        s->prev_tok = *ps;
        *ps = s;
    }
    return s;
}

/* pop symbols until top reaches 'b'.  If KEEP is non-zero don't really
   pop them yet from the list, but do remove them from the token array.  */
ST_FUNC void sym_pop(Sym **ptop, Sym *b, int keep)
{
    Sym *s, *ss;
    int v;

    s = *ptop;
    while (s != b) {
        ss = s->prev;
        v = s->v;
        /* remove symbol in token array */
        if ((v & ~SYM_STRUCT) < SYM_FIRST_ANOM)
            sym_link(s, 0);
        if (!keep)
            sym_free(s);
        s = ss;
    }
    if (!keep)
        *ptop = b;
}

/* label lookup */
ST_FUNC Sym *label_find(int v)
{
    v -= TOK_IDENT;
    if ((unsigned)v >= (unsigned)(tok_ident - TOK_IDENT))
        return NULL;
    return table_ident[v]->sym_label;
}

ST_FUNC Sym *label_push(Sym **ptop, int v, int flags)
{
    Sym *s, **ps;
    s = sym_push2(ptop, v, VT_STATIC, 0);
    s->r = flags;
    ps = &table_ident[v - TOK_IDENT]->sym_label;
    if (ptop == &global_label_stack) {
        /* modify the top most local identifier, so that
           sym_identifier will point to 's' when popped */
        while (*ps != NULL)
            ps = &(*ps)->prev_tok;
    }
    s->prev_tok = *ps;
    *ps = s;
    return s;
}

/* pop labels until element last is reached. Look if any labels are
   undefined. Define symbols if '&&label' was used. */
ST_FUNC void label_pop(Sym **ptop, Sym *slast, int keep)
{
    Sym *s, *s1;
    for (s = *ptop; s != slast; s = s1) {
        s1 = s->prev;
        if (s->r == LABEL_DECLARED) {
            pecc_warning_c(warn_all)("label '%s' declared but not used", get_tok_str(s->v, NULL));
        } else if (s->r == LABEL_FORWARD) {
                pecc_error("label '%s' used but not defined",
                      get_tok_str(s->v, NULL));
        } else {
            if (s->c && !(nocode_wanted & RV_SCAN_WANTED)) {
                /* define corresponding symbol. A size of
                   1 is put. (Not by put_extern_sym(): the scope of a
                   __label__ may end where no code is wanted, after a
                   return, and code and data refer to the label.) */
                put_extern_sym2(s, cur_text_section->sh_num, s->jind, 1, 1);
            }
        }
        /* remove label */
        if (s->r != LABEL_GONE)
            table_ident[s->v - TOK_IDENT]->sym_label = s->prev_tok;
        if (!keep)
            sym_free(s);
        else
            s->r = LABEL_GONE;
    }
    if (!keep)
        *ptop = slast;
}

/* ------------------------------------------------------------------------- */
static void vcheck_cmp(void)
{
    /* cannot let cpu flags if other instruction are generated. Also
       avoid leaving VT_JMP anywhere except on the top of the stack
       because it would complicate the code generator.

       Don't do this when nocode_wanted.  vtop might come from
       !nocode_wanted regions (see 88_codeopt.c) and transforming
       it to a register without actually generating code is wrong
       as their value might still be used for real.  All values
       we push under nocode_wanted will eventually be popped
       again, so that the VT_CMP/VT_JMP value will be in vtop
       when code is unsuppressed again. */

    /* However if it's just automatic suppression via CODE_OFF/ON()
       then it seems that we better let things work undisturbed.
       How can it work at all under nocode_wanted?  Well, gv() will
       actually clear it at the gsym() in load()/VT_JMP in the
       generator backends */

    if (vtop->r == VT_CMP && 0 == (nocode_wanted & ~CODE_OFF_BIT))
        gv(RC_INT);
}

/* room for one more entry: twice the size when it is full (in a test
   build, a move to a new place of the same size) */
static void vstack_grow(void)
{
    int n = vtop - vstack + 1, size = vstack_last - vstack + 1;
    SValue *p;

    if (vtop >= vstack_last)
        size *= 2;
    p = pecc_malloc((1 + size) * sizeof(SValue));
    memcpy(p, _vstack, (1 + n) * sizeof(SValue));
    pecc_free(_vstack);
    _vstack = p;
    vtop = vstack + n - 1;
    vstack_last = vstack + size - 1;
}

static void vsetc(CType *type, int r, CValue *vc)
{
    CType t;
    CValue c;

    if (VSTACK_FULL() || vtop->r == VT_CMP) {
        t = *type, c = *vc; /* (either may be on the stack, which moves) */
        type = &t, vc = &c;
    }
    vcheck_cmp();
    if (VSTACK_FULL())
        vstack_grow();
    vtop++;
    vtop->type = *type;
    vtop->r = r;
    vtop->r2 = VT_CONST;
    vtop->c = *vc;
    vtop->sym = NULL;
    vtop->obj_size = 0;
    vtop->lstart = 0;
    vtop->expect = 0;
}

/* OPTI_IR: sv, an entry of the value stack, loaded by the instruction at
   [lo, hi): when it is a struct's member whose address is as unary() left
   it, the object the load lies in (an SValue built elsewhere, or whose
   address changed, has none) */
ST_DATA struct ir_obj *ir_objs;
ST_DATA unsigned char ir_pc_borrow[16];
ST_DATA int ir_nobjs, ir_aobjs;

ST_FUNC void ir_obj_load(SValue *sv, int lo, int hi)
{
    if (nocode_wanted || lo >= hi || sv < vstack || sv > vtop || sv->obj_size <= 0
        || sv->r != sv->obj_r || sv->r2 != sv->obj_r2 || sv->c.i != sv->obj_c)
        return;
    if (ir_nobjs >= ir_aobjs) {
        ir_aobjs = ir_aobjs ? 2 * ir_aobjs : 16;
        ir_objs = pecc_realloc(ir_objs, ir_aobjs * sizeof *ir_objs);
    }
    ir_objs[ir_nobjs].lo = lo;
    ir_objs[ir_nobjs].hi = hi;
    ir_objs[ir_nobjs].off = sv->obj_off;
    ir_objs[ir_nobjs].size = sv->obj_size;
    ir_objs[ir_nobjs].sec = cur_text_section;
    ir_nobjs++;
}

/* OPTI_IR: the lea at at makes disp(%rbp), a declared local's own address
   (not an address one past the object below it, which may be the same
   bytes: ir_promote keeps that object in memory only for the latter) */
ST_DATA struct ir_lstart *ir_lstarts;
ST_DATA int ir_nlstarts, ir_alstarts;

/* IR.18: a static function called once (gcc's -finline-functions-called-once).
   The front counts each static function's uses in expressions so far, a
   call or its address (ir_once_ref: exact); what comes later in the file is
   read from its text: the last line each identifier appears on, outside
   comments, strings and characters, and whether it appears in a #define
   (once_scan). A function is called once when it was used once so far and
   its name appears on no line from the current one on, nor in any macro.
   Any later appearance counts (a prototype, a local of that name): it only
   keeps a function out. A macro that names it and expands later is the one
   miss: the function is then copied in once and called elsewhere too, which
   costs its size, not a wrong program */
static int *once_refs, once_arefs;
static int *once_last;          /* per identifier: the last line it is on; -1 in a #define */
static int once_alast, once_done;

/* the file's names as its text links them (ir_may_recurse): an edge from
   each top-level item (a function, an object with its initializer, a
   macro) to every identifier in it; per identifier whether it is on a
   cycle of them (cg_cyc, cg_ncyc of them) */
static int *cg_from, *cg_to, cg_n, cg_a;
static char *cg_cyc;
static int cg_ncyc;

static void cg_edge(int from, int to)
{
    if (from < 0 || to < 0 || (cg_n && cg_from[cg_n - 1] == from && cg_to[cg_n - 1] == to))
        return;
    if (cg_n >= cg_a) {
        cg_a = cg_a ? cg_a * 2 : 1024;
        cg_from = pecc_realloc(cg_from, cg_a * sizeof *cg_from);
        cg_to = pecc_realloc(cg_to, cg_a * sizeof *cg_to);
    }
    cg_from[cg_n] = from, cg_to[cg_n] = to, cg_n++;
}

/* the identifiers on a cycle of edges (or with one to themselves):
   Tarjan's strongly connected components, without recursion */
static void cg_cycles(int nv)
{
    int *start = pecc_mallocz((nv + 1) * sizeof *start), *adj = pecc_malloc((cg_n + 1) * sizeof *adj);
    int *idx = pecc_malloc((nv + 1) * sizeof *idx), *low = pecc_malloc((nv + 1) * sizeof *low);
    int *stk = pecc_malloc((nv + 1) * sizeof *stk), *cs = pecc_malloc((nv + 1) * sizeof *cs);
    int *ce = pecc_malloc((nv + 1) * sizeof *ce), *at = pecc_malloc((nv + 1) * sizeof *at);
    char *on = pecc_mallocz(nv + 1);
    int i, v, ns = 0, next = 0;
    cg_cyc = pecc_mallocz(nv + 1), cg_ncyc = nv;
    for (i = 0; i < cg_n; i++)
        if (cg_from[i] < nv && cg_to[i] < nv)
            start[cg_from[i] + 1]++;
    for (v = 0; v < nv; v++)
        start[v + 1] += start[v];
    memcpy(at, start, (nv + 1) * sizeof *at);
    for (i = 0; i < cg_n; i++)
        if (cg_from[i] < nv && cg_to[i] < nv) {
            adj[at[cg_from[i]]++] = cg_to[i];
            if (cg_from[i] == cg_to[i])
                cg_cyc[cg_from[i]] = 1;
        }
    for (v = 0; v < nv; v++)
        idx[v] = -1;
    for (v = 0; v < nv; v++) {
        int nc = 0;
        if (idx[v] >= 0 || start[v] == start[v + 1])
            continue;
        /* (cs: the path, ce: where each one's edges go on) */
        idx[v] = low[v] = next++, stk[ns++] = v, on[v] = 1;
        cs[nc] = v, ce[nc++] = start[v];
        while (nc) {
            int u = cs[nc - 1];
            if (ce[nc - 1] < start[u + 1]) {
                int w = adj[ce[nc - 1]++];
                if (idx[w] < 0) {
                    idx[w] = low[w] = next++, stk[ns++] = w, on[w] = 1;
                    cs[nc] = w, ce[nc++] = start[w];
                } else if (on[w] && idx[w] < low[u])
                    low[u] = idx[w];
                continue;
            }
            nc--;
            if (nc && low[u] < low[cs[nc - 1]])
                low[cs[nc - 1]] = low[u];
            if (low[u] == idx[u]) {
                int w, k = ns;
                do
                    w = stk[--k];
                while (w != u);
                for (i = k; i < ns; i++) {
                    on[stk[i]] = 0;
                    if (ns - k > 1)
                        cg_cyc[stk[i]] = 1;
                }
                ns = k;
            }
        }
    }
    pecc_free(start), pecc_free(adj), pecc_free(idx), pecc_free(low), pecc_free(at);
    pecc_free(stk), pecc_free(cs), pecc_free(ce), pecc_free(on);
}

ST_FUNC void ir_once_ref(int v)
{
    int i = v - TOK_IDENT;
    if (i < 0)
        return;
    if (i >= once_arefs) {
        int n = (i + 1) * 2;
        once_refs = pecc_realloc(once_refs, n * sizeof *once_refs);
        memset(once_refs + once_arefs, 0, (n - once_arefs) * sizeof *once_refs);
        once_arefs = n;
    }
    once_refs[i]++;
}

static int once_note(const char *s, int len, int line, int in_define)
{
    int i = tok_alloc(s, len)->tok - TOK_IDENT;
    if (i < 0)
        return -1;
    if (i >= once_alast) {
        int n = (i + 1) * 2;
        once_last = pecc_realloc(once_last, n * sizeof *once_last);
        memset(once_last + once_alast, 0, (n - once_alast) * sizeof *once_last);
        once_alast = n;
    }
    if (in_define)
        once_last[i] = -1;
    else if (once_last[i] >= 0 && line > once_last[i])
        once_last[i] = line;
    return i;
}

/* a character of an identifier (C's, and $ as the lexer takes it); a
   digit only after the first */
static int once_idc(char c, int later)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$'
        || (unsigned char)c >= 0x80 || (later && c >= '0' && c <= '9');
}

/* a word before parentheses that is not the item's name */
static int cg_attr(const char *s, int len)
{
    static const char *const w[] = { "__attribute__", "__attribute", "__declspec", "_Alignas", "alignas",
                                     "typeof", "__typeof__", "__typeof", "_Static_assert", "static_assert",
                                     "__asm__", "asm", "__asm", "_Pragma", NULL };
    int k;
    for (k = 0; w[k]; k++)
        if ((int)strlen(w[k]) == len && !memcmp(w[k], s, len))
            return 1;
    return 0;
}

/* the main file's identifiers: the last line of each, those in a #define;
   and what links them (cg_edge): at the top level the name before the
   first parentheses, =, [ or { of a declaration is its item, the
   identifiers in its braces or initializer its edges; a macro's name its
   body's */
static void once_scan(const char *path)
{
    FILE *fp = fopen(path, "rb");
    char *b;
    long n, p = 0;
    int line = 1, bol = 1, def = 0, pp = 0, dname = -1, depth = 0, pdepth = 0, item = -1, last = -1, init = 0;
    int skipp = 0; /* (the parentheses after an attribute: not the item's) */
    once_done = 1;
    if (!fp)
        return;
    fseek(fp, 0, SEEK_END);
    n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    b = pecc_malloc(n + 1);
    if (n < 0 || fread(b, 1, n, fp) != (size_t)n) { /* cover: a file that cannot be read */
        fclose(fp);
        pecc_free(b);
        return;
    }
    fclose(fp);
    b[n] = 0;
    while (p < n) {
        char c = b[p];
        if (c == '\n') {
            /* (a #define's line goes on after a backslash) */
            if (!(p > 0 && b[p - 1] == '\\'))
                def = pp = 0, dname = -1;
            line++, bol = 1, p++;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f') {
            p++;
            continue;
        }
        if (bol && c == '#') {
            long q = p + 1;
            while (q < n && (b[q] == ' ' || b[q] == '\t'))
                q++;
            if (!strncmp(b + q, "define", 6))
                def = 1;
            pp = 1;
        }
        bol = 0;
        if (c == '/' && b[p + 1] == '*') {
            for (p += 2; p < n && !(b[p] == '*' && b[p + 1] == '/'); p++)
                if (b[p] == '\n')
                    line++;
            p += 2;
            continue;
        }
        if (c == '/' && b[p + 1] == '/') {
            while (p < n && b[p] != '\n')
                p++;
            continue;
        }
        if (c == '"' || c == '\'') {
            for (p++; p < n && b[p] != c && b[p] != '\n'; p++)
                if (b[p] == '\\')
                    p++;
            p++;
            continue;
        }
        if (once_idc(c, 0)) {
            long q = p;
            int id;
            while (q < n && once_idc(b[q], 1))
                q++;
            id = once_note(b + p, (int)(q - p), line, def);
            if (def) {
                if (dname < 0 && !(q - p == 6 && !memcmp(b + p, "define", 6)))
                    dname = id;
                else if (dname >= 0)
                    cg_edge(dname, id);
            } else if (pp)
                ;
            else if (depth > 0 || init)
                cg_edge(item, id);
            else if (pdepth == 0)
                last = cg_attr(b + p, (int)(q - p)) ? -2 : id;
            p = q;
            continue;
        }
        if (c >= '0' && c <= '9') {
            while (p < n && (once_idc(b[p], 1) || b[p] == '.'))
                p++;
            continue;
        }
        if (!pp) {
            if (c == '{') {
                if (depth == 0 && !init && item < 0)
                    item = last;
                depth++;
            } else if (c == '}') {
                if (depth > 0 && --depth == 0 && !init)
                    item = -1, last = -1;
            } else if (depth == 0 && !init) {
                if (c == '(') {
                    if (pdepth == 0 && last == -2)
                        skipp = 1;
                    else if (pdepth == 0 && item < 0)
                        item = last;
                    pdepth++;
                } else if (c == ')') {
                    if (pdepth > 0 && --pdepth == 0 && skipp)
                        skipp = 0, last = -1;
                } else if ((c == '=' || c == '[') && pdepth == 0) {
                    if (item < 0)
                        item = last;
                    init = c == '=';
                } else if (c == ';')
                    item = -1, last = -1, pdepth = 0;
                else if (c == ',' && pdepth == 0)
                    item = -1, last = -1;
            } else if (depth == 0 && init && (c == ';' || c == ','))
                init = 0, item = -1, last = -1; /* (a next declarator: its own item) */
        }
        p++;
    }
    pecc_free(b);
    cg_cycles(once_alast);
}

/* 1 when the function named v may call itself again, as far as the main
   file's text shows (cg_cycles: its name is on a cycle of names linked by
   appearing in each other's items); -1 when the text cannot tell (not in
   the main file) */
ST_FUNC int ir_may_recurse(int v)
{
    int i = v - TOK_IDENT;
    if (i < 0 || !file || file->prev || file->filename[0] == ':')
        return -1;
    if (!once_done)
        once_scan(file->true_filename ? file->true_filename : file->filename);
    if (i >= cg_ncyc || !cg_cyc)
        return -1;
    return cg_cyc[i];
}

ST_FUNC int ir_called_once(int v)
{
    int i = v - TOK_IDENT;
    if (i < 0 || i >= once_arefs || once_refs[i] != 1 || !file || file->prev
        || file->filename[0] == ':')
        return 0; /* (in the main file only: not a header's, nor an inline's tokens) */
    if (!once_done)
        once_scan(file->true_filename ? file->true_filename : file->filename);
    if (i >= once_alast)
        return 0; /* (not in the text: made by a macro) */
    return once_last[i] >= 0 && once_last[i] < file->line_num;
}

ST_FUNC void ir_lstart_note(int at, int disp)
{
    if (nocode_wanted)
        return;
    if (ir_nlstarts >= ir_alstarts) {
        ir_alstarts = ir_alstarts ? 2 * ir_alstarts : 16;
        ir_lstarts = pecc_realloc(ir_lstarts, ir_alstarts * sizeof *ir_lstarts);
    }
    ir_lstarts[ir_nlstarts].at = at;
    ir_lstarts[ir_nlstarts].disp = disp;
    ir_lstarts[ir_nlstarts].sec = cur_text_section;
    ir_nlstarts++;
}

/* OPTI_IR: the notes about code the front leaves the IR's lifter, each
   by where its code is in its section: the calls (ir_calls: where each
   ends), the loads of objects (ir_objs), the volatile accesses (ir_vols),
   the simd loops (ir_simds) and the locals' own addresses (ir_lstarts).
   Every change to where code is goes through the three functions below,
   which know every table (PECC-RELIABILITY.md CR5: a cold
   part moved its calls' notes by hand, and forgot them). A table of notes
   about code is added here too.

   ir_notes_cut: the code of sec from pos on is taken back and written
   again (x86_64-opt.c): a call, a load or a local's address there is gone
   (its note would name what is written there later); a volatile access
   or a simd loop is a range kept as it is, over what is written again
   (dropping it could let the IR merge or move a volatile access) */
ST_FUNC void ir_notes_cut(Section *sec, int pos)
{
    int i, k;
    for (i = k = 0; i < ir_nhints; i++)
        if (ir_hints[i].sec != sec || ir_hints[i].end <= pos)
            ir_hints[k++] = ir_hints[i];
    ir_nhints = k;
    for (i = k = 0; i < ir_ncalls; i++)
        if (ir_calls[i].sec != sec || ir_calls[i].end <= pos)
            ir_calls[k++] = ir_calls[i];
    ir_ncalls = k;
    for (i = k = 0; i < ir_nobjs; i++)
        if (ir_objs[i].sec != sec || ir_objs[i].hi <= pos)
            ir_objs[k++] = ir_objs[i];
    ir_nobjs = k;
    for (i = k = 0; i < ir_nlstarts; i++)
        if (ir_lstarts[i].sec != sec || ir_lstarts[i].at < pos)
            ir_lstarts[k++] = ir_lstarts[i];
    ir_nlstarts = k;
}

/* the code of from now at base in to (a cold part put after its
   function: nr_cold_flush): every note of from moves with it */
ST_FUNC void ir_notes_move(Section *from, Section *to, int base)
{
    int i;
    for (i = 0; i < ir_nhints; i++)
        if (ir_hints[i].sec == from)
            ir_hints[i].end += base, ir_hints[i].sec = to;
    for (i = 0; i < ir_ncalls; i++)
        if (ir_calls[i].sec == from)
            ir_calls[i].end += base, ir_calls[i].sec = to;
    for (i = 0; i < ir_nobjs; i++)
        if (ir_objs[i].sec == from)
            ir_objs[i].lo += base, ir_objs[i].hi += base, ir_objs[i].sec = to;
    for (i = 0; i < ir_nvols; i++)
        if (ir_vols[i].sec == from)
            ir_vols[i].lo += base, ir_vols[i].hi += base, ir_vols[i].sec = to;
    for (i = 0; i < ir_nsimds; i++)
        if (ir_simds[i].sec == from)
            ir_simds[i].lo += base, ir_simds[i].hi += base, ir_simds[i].sec = to;
    for (i = 0; i < ir_nlstarts; i++)
        if (ir_lstarts[i].sec == from)
            ir_lstarts[i].at += base, ir_lstarts[i].sec = to;
}

/* the code of sec is gone (a cold part never written out): its notes go */
ST_FUNC void ir_notes_drop(Section *sec)
{
    int i, k;
    for (i = k = 0; i < ir_nhints; i++)
        if (ir_hints[i].sec != sec)
            ir_hints[k++] = ir_hints[i];
    ir_nhints = k;
    for (i = k = 0; i < ir_ncalls; i++)
        if (ir_calls[i].sec != sec)
            ir_calls[k++] = ir_calls[i];
    ir_ncalls = k;
    for (i = k = 0; i < ir_nobjs; i++)
        if (ir_objs[i].sec != sec)
            ir_objs[k++] = ir_objs[i];
    ir_nobjs = k;
    for (i = k = 0; i < ir_nvols; i++)
        if (ir_vols[i].sec != sec)
            ir_vols[k++] = ir_vols[i];
    ir_nvols = k;
    for (i = k = 0; i < ir_nsimds; i++)
        if (ir_simds[i].sec != sec)
            ir_simds[k++] = ir_simds[i];
    ir_nsimds = k;
    for (i = k = 0; i < ir_nlstarts; i++)
        if (ir_lstarts[i].sec != sec)
            ir_lstarts[k++] = ir_lstarts[i];
    ir_nlstarts = k;
}

ST_FUNC void vswap(void)
{
    SValue tmp;

    vcheck_cmp();
    tmp = vtop[0];
    vtop[0] = vtop[-1];
    vtop[-1] = tmp;
}

/* pop stack value */
ST_FUNC void vpop(void)
{
    int v;
#ifdef PECC_REGVARS
    opt_inplace_pop(); /* pecc: an unused copy dropped (OPTI_INPLACE) */
#endif
    v = vtop->r & VT_VALMASK;
#if defined(PECC_TARGET_X86_64)
    /* for x86, we need to pop the FP stack */
    if (v == TREG_ST0) {
        o(0xd8dd); /* fstp %st(0) */
    } else
#endif
    if (v == VT_CMP) {
        /* need to put correct jump if && or || without test */
        gsym(vtop->jtrue);
        gsym(vtop->jfalse);
    }
    vtop--;
}

/* a volatile object whose value is discarded is still read (as gcc does):
   (void)*reg; */
static void vread_volatile(void)
{
    if ((vtop->r & VT_LVAL) && (vtop->type.t & VT_VOLATILE)
        && !(vtop->type.t & VT_ARRAY)
        && (vtop->type.t & VT_BTYPE) != VT_STRUCT && !VEC_MEM(&vtop->type))
        gv(RC_TYPE(vtop->type.t));
}

/* push constant of type "type" with useless value */
static void vpush(CType *type)
{
    vset(type, VT_CONST, 0);
}

/* push arbitrary 64bit constant */
static void vpush64(int ty, unsigned long long v)
{
    CValue cval;
    CType ctype;
    ctype.t = ty;
    ctype.ref = NULL;
    cval.i = v;
    vsetc(&ctype, VT_CONST, &cval);
}

/* push integer constant */
ST_FUNC void vpushi(int v)
{
    vpush64(VT_INT, v);
}

/* push a pointer sized constant */
static void vpushs(addr_t v)
{
    vpush64(VT_SIZE_T, v);
}

/* push long long constant */
static inline void vpushll(long long v)
{
    vpush64(VT_LLONG, v);
}

ST_FUNC void vset(CType *type, int r, int v)
{
    CValue cval;
    cval.i = v;
    vsetc(type, r, &cval);
}

static void vseti(int r, int v)
{
    CType type;
    type.t = VT_INT;
    type.ref = NULL;
    vset(&type, r, v);
}

ST_FUNC void vpushv(SValue *v)
{
    SValue t;

    if (VSTACK_FULL()) {
        t = *v; /* (v may be on the stack: vdup) */
        v = &t;
        vstack_grow();
    }
    vtop++;
    *vtop = *v;
    if (v < vstack || v >= vtop)
        vtop->obj_size = 0; /* (an SValue built elsewhere) */
}

static void vdup(void)
{
    vpushv(vtop);
}

/* rotate the stack element at position n-1 to the top */
ST_FUNC void vrotb(int n)
{
    SValue tmp;
    if (--n < 1)
        return;
    vcheck_cmp();
    tmp = vtop[-n];
    memmove(vtop - n, vtop - n + 1, sizeof *vtop * n);
    vtop[0] = tmp;
}

/* rotate the top stack element into position n-1 */
ST_FUNC void vrott(int n)
{
    SValue tmp;
    if (--n < 1)
        return;
    vcheck_cmp();
    tmp = vtop[0];
    memmove(vtop - n + 1, vtop - n, sizeof *vtop * n);
    vtop[-n] = tmp;
}

/* reverse order of the the first n stack elements */
ST_FUNC void vrev(int n)
{
    int i;
    SValue tmp;
    vcheck_cmp();
    for (i = 0, n = -n; i > ++n; --i)
        tmp = vtop[i], vtop[i] = vtop[n], vtop[n] = tmp;
}

/* ------------------------------------------------------------------------- */
/* vtop->r = VT_CMP means CPU-flags have been set from comparison or test. */

/* called from generators to set the result from relational ops  */
ST_FUNC void vset_VT_CMP(int op)
{
    vtop->r = VT_CMP;
    vtop->cmp_op = op;
    vtop->jfalse = 0;
    vtop->jtrue = 0;
}

/* called once before asking generators to load VT_CMP to a register */
static void vset_VT_JMP(void)
{
    int op = vtop->cmp_op;

    if (vtop->jtrue || vtop->jfalse) {
        int origt = vtop->type.t;
        /* we need to jump to 'mov $0,%R' or 'mov $1,%R' */
        int inv = op & (op < 2); /* small optimization */
        vseti(VT_JMP+inv, gvtst(inv, 0));
        vtop->type.t |= origt & (VT_UNSIGNED | VT_DEFSIGN);
    } else {
        /* otherwise convert flags (rsp. 0/1) to register */
        vtop->c.i = op;
        if (op < 2) /* doesn't seem to happen */
            vtop->r = VT_CONST;
    }
}

/* Set CPU Flags, doesn't yet jump */
static void gvtst_set(int inv, int t)
{
    int *p;

    if (vtop->r != VT_CMP) {
        int ex = vtop->expect;
        if (IS_VECTOR(vtop->type.t)) /* pecc, peccvec.c */
            pecc_error("used vector type where scalar is required");
        vpushi(0);
        gen_op(TOK_NE);
        vtop->expect = ex;
        if (vtop->r != VT_CMP) /* must be VT_CONST then */
            vset_VT_CMP(vtop->c.i != 0);
    }

    p = inv ? &vtop->jfalse : &vtop->jtrue;
    *p = gjmp_append(*p, t);
}

/* Generate value test
 *
 * Generate a test for any value (jump, comparison and integers) */
static int gvtst(int inv, int t)
{
    int op, x, u, ex = vtop->expect;

    gvtst_set(inv, t);
    t = vtop->jtrue, u = vtop->jfalse;
    if (inv)
        x = u, u = t, t = x;
    op = vtop->cmp_op;

    /* jump to the wanted target */
    if (op > 1) {
        t = gjmp_cond(op ^ inv, t);
        /* (OPTI_IRHINT) the jump goes when the value is !inv: the likely
           way when that is what __builtin_expect said */
        if (ex && !nocode_wanted)
            ir_hint_note(ind, (ex == 1) == !inv);
    } else if (op != inv)
        t = gjmp(t);
    /* resolve complementary jumps to here */
    gsym(u);

    vtop--;
    return t;
}

/* generate a zero or nozero test */
static void gen_test_zero(int op)
{
    if (vtop->r == VT_CMP) {
        int j;
        if (op == TOK_EQ) {
            j = vtop->jfalse;
            vtop->jfalse = vtop->jtrue;
            vtop->jtrue = j;
            vtop->cmp_op ^= 1;
            if (vtop->expect)
                vtop->expect ^= 3;     /* (OPTI_IRHINT: the test of !e) */
        }
    } else {
        if (IS_VECTOR(vtop->type.t)) /* pecc, peccvec.c */
            pecc_error("used vector type where scalar is required");
        vpushi(0);
        gen_op(op);
    }
}

/* ------------------------------------------------------------------------- */
/* push a symbol value of TYPE */
ST_FUNC void vpushsym(CType *type, Sym *sym)
{
    CValue cval;
    cval.i = 0;
    vsetc(type, VT_CONST | VT_SYM, &cval);
    vtop->sym = sym;
}

/* Return a static symbol pointing to a section */
ST_FUNC Sym *get_sym_ref(CType *type, Section *sec, unsigned long offset, unsigned long size)
{
    int v;
    Sym *sym;

    v = anon_sym++;
    sym = sym_push(v, type, VT_CONST | VT_SYM, 0);
    sym->type.t |= VT_STATIC;
    put_extern_sym(sym, sec, offset, size);
    return sym;
}

/* push a reference to a section offset by adding a dummy symbol */
static void vpush_ref(CType *type, Section *sec, unsigned long offset, unsigned long size)
{
    vpushsym(type, get_sym_ref(type, sec, offset, size));
}

/* define a new external reference to a symbol 'v' of type 'u' */
ST_FUNC Sym *external_global_sym(int v, CType *type)
{
    Sym *s;

    s = sym_find(v);
    if (!s) {
        /* push forward reference */
        s = global_identifier_push(v, type->t | VT_EXTERN, 0);
        s->type.ref = type->ref;
    } else if (IS_ASM_SYM(s)) {
        s->type.t = type->t | (s->type.t & VT_EXTERN);
        s->type.ref = type->ref;
        update_storage(s);
    }
    return s;
}

/* create an external reference with no specific type similar to asm labels.
   This avoids type conflicts if the symbol is used from C too */
ST_FUNC Sym *external_helper_sym(int v)
{
    CType ct = { VT_ASM_FUNC, NULL };
    return external_global_sym(v, &ct);
}

/* push a reference to an helper function (such as memmove) */
ST_FUNC void vpush_helper_func(int v)
{
    vpushsym(&func_old_type, external_helper_sym(v));
}

/* Merge symbol attributes.  */
static void merge_symattr(struct SymAttr *sa, struct SymAttr *sa1)
{
    if (sa1->aligned && !sa->aligned)
      sa->aligned = sa1->aligned;
    sa->packed |= sa1->packed;
    sa->weak |= sa1->weak;
    sa->nodebug |= sa1->nodebug;
    if (sa1->visibility != STV_DEFAULT) {
        int vis = sa->visibility;
        if (vis == STV_DEFAULT
            || vis > sa1->visibility)
          vis = sa1->visibility;
        sa->visibility = vis;
    }
    sa->dllexport |= sa1->dllexport;
    sa->nodecorate |= sa1->nodecorate;
    sa->dllimport |= sa1->dllimport;
    sa->constexpr_ |= sa1->constexpr_;
}

/* Merge function attributes.  */
static void merge_funcattr(struct FuncAttr *fa, struct FuncAttr *fa1)
{
    if (fa1->func_call && !fa->func_call)
      fa->func_call = fa1->func_call;
    if (fa1->func_type && !fa->func_type)
      fa->func_type = fa1->func_type;
    if (fa1->func_noreturn)
      fa->func_noreturn = 1;
    if (fa1->func_rtwice)
      fa->func_rtwice = 1;
    if (fa1->func_nossp) /* pecc: -fstack-protector */
      fa->func_nossp = 1;
    if (fa1->func_ssp)
      fa->func_ssp = 1;
    if (fa1->func_noinl) /* pecc: OPTI_INLINE */
      fa->func_noinl = 1;
    if (fa1->func_used) /* pecc: gen_inline_functions */
      fa->func_used = 1;
    if (fa1->func_ctor)
      fa->func_ctor = 1;
    if (fa1->func_dtor)
      fa->func_dtor = 1;
    fa->func_isa |= fa1->func_isa; /* pecc: target("...") */
}

/* Merge attributes.  */
static void merge_attr(AttributeDef *ad, AttributeDef *ad1)
{
    merge_symattr(&ad->a, &ad1->a);
    merge_funcattr(&ad->f, &ad1->f);

    if (ad1->section)
      ad->section = ad1->section;
    if (ad1->alias_target)
      ad->alias_target = ad1->alias_target;
    if (ad1->asm_label)
      ad->asm_label = ad1->asm_label;
    if (ad1->attr_mode)
      ad->attr_mode = ad1->attr_mode;
    if (ad1->vector_size) /* pecc, peccvec.c */
      ad->vector_size = ad1->vector_size;
    if (ad1->ctor_prio) /* pecc: constructor(N) */
      ad->ctor_prio = ad1->ctor_prio;
    if (ad1->dtor_prio)
      ad->dtor_prio = ad1->dtor_prio;
    if (ad1->clones)
      ad->clones = ad1->clones, memcpy(ad->clone_isa, ad1->clone_isa, sizeof ad->clone_isa);
}

/* Merge some type attributes.  */
static void patch_type(Sym *sym, CType *type)
{
    if (!(type->t & VT_EXTERN) || IS_ENUM_VAL(sym->type.t)) {
        if (!(sym->type.t & VT_EXTERN))
            pecc_error("redefinition of '%s'", get_tok_str(sym->v, NULL));
        sym->type.t &= ~VT_EXTERN;
    }

    if (IS_ASM_SYM(sym)) {
        /* stay static if both are static */
        sym->type.t = type->t & (sym->type.t | ~VT_STATIC);
        sym->type.ref = type->ref;
        if ((type->t & VT_BTYPE) != VT_FUNC && !(type->t & VT_ARRAY))
            sym->r |= VT_LVAL;
    }

    if (!is_compatible_types(&sym->type, type)) {
        pecc_error("incompatible types for redefinition of '%s'",
                  get_tok_str(sym->v, NULL));

    } else if ((sym->type.t & VT_BTYPE) == VT_FUNC) {
        int static_proto = sym->type.t & VT_STATIC;
        int ft1 = sym->type.ref->f.func_type;
        int ft2 = type->ref->f.func_type;

        /* warn if static follows non-static function declaration */
        if ((type->t & VT_STATIC) && !static_proto
            /* XXX this test for inline shouldn't be here.  Until we
               implement gnu-inline mode again it silences a warning for
               mingw caused by our workarounds.  */
            && !((type->t | sym->type.t) & VT_INLINE))
            pecc_warning("static storage ignored for redefinition of '%s'",
                get_tok_str(sym->v, NULL));

        /* set 'inline' if both agree or if one has static */
        if ((type->t | sym->type.t) & VT_INLINE) {
            if (!((type->t ^ sym->type.t) & VT_INLINE)
             || ((type->t | sym->type.t) & VT_STATIC))
                static_proto |= VT_INLINE;
        }

        if (0 == (type->t & VT_EXTERN)) {
            struct FuncAttr f = sym->type.ref->f;
            /* put complete type, use static from prototype */
            sym->type.t = (type->t & ~(VT_STATIC|VT_INLINE)) | static_proto;
            if (ft1 != FUNC_OLD)
                type->ref->f.func_type = ft1;
            sym->type.ref = type->ref;
            merge_funcattr(&sym->type.ref->f, &f);
        } else {
#ifdef PECC_REGVARS
            /* pecc, OPTI_REGVARS: returns_twice said by either
               declaration (the others' attributes stay as upstream has
               them: -O0 unchanged) */
            int rtwice = sym->type.ref->f.func_rtwice | type->ref->f.func_rtwice;
#endif
            /* pecc: -fstack-protector's attributes, the same */
            int nossp = sym->type.ref->f.func_nossp | type->ref->f.func_nossp;
            int ssp = sym->type.ref->f.func_ssp | type->ref->f.func_ssp;
            /* pecc: noinline (OPTI_INLINE), the same */
            int noinl = sym->type.ref->f.func_noinl | type->ref->f.func_noinl;
            sym->type.t &= ~VT_INLINE | static_proto;
            if (ft1 == FUNC_OLD && ft2 != FUNC_OLD)
                sym->type.ref = type->ref;
#ifdef PECC_REGVARS
            if (rtwice)
                sym->type.ref->f.func_rtwice = 1;
#endif
            if (nossp)
                sym->type.ref->f.func_nossp = 1;
            if (ssp)
                sym->type.ref->f.func_ssp = 1;
            if (noinl)
                sym->type.ref->f.func_noinl = 1;
        }

    } else {
        if ((sym->type.t & VT_ARRAY) && type->ref->c >= 0) {
            /* set array size if it was omitted in extern declaration */
            sym->type.ref->c = type->ref->c;
        }
        if ((type->t ^ sym->type.t) & VT_STATIC)
            pecc_warning("storage mismatch for redefinition of '%s'",
                get_tok_str(sym->v, NULL));
    }
}

/* Merge some storage attributes.  */
static void patch_storage(Sym *sym, AttributeDef *ad, CType *type)
{
    if (type)
        patch_type(sym, type);

    merge_symattr(&sym->a, &ad->a);
    if (ad->asm_label)
        sym->asm_label = ad->asm_label;
    update_storage(sym);
}

/* copy sym to other stack */
static Sym *sym_copy(Sym *s0, Sym **ps)
{
    Sym *s;
    s = sym_malloc(), *s = *s0;
    s->prev = *ps, *ps = s;
    if ((s->v & ~SYM_STRUCT) < SYM_FIRST_ANOM)
        sym_link(s, 1);
    return s;
}

/* Symbol 's' was locally declared 'extern' (or as function), and is
   on global_stack.  Now must copy its 'ref' to global_stack too */
static void move_ref_to_global(Sym *s)
{
    Sym *l, **lp;
    int n, bt;

    bt = s->type.t & VT_BTYPE;
    if (!(bt == VT_PTR
       || bt == VT_FUNC
       || bt == VT_STRUCT
       || IS_ENUM(s->type.t)))
        return;

    for (s = s->type.ref, n = 0; s; s = s->next) {
        for (lp = &local_stack; !!(l = *lp); lp = &l->prev) {
            if (l == s) {
                *lp = s->prev;
                s->prev = global_stack, global_stack = s;
                if (n || bt == VT_PTR || bt == VT_FUNC) {
                    move_ref_to_global(s);
                } else {
                    if ((s->v & ~SYM_STRUCT) < SYM_FIRST_ANOM) {
                        /* copy struct/enum tag to local scope */
                        s->v |= SYM_FIELD;
                        l = sym_copy(s, lp);
                        l->v &= ~SYM_FIELD;
                    }
                }
                if (bt != VT_PTR)
                    n = 1;
                break;
            }
        }
        if (n == 0) /* no next (VT_PTR) or ref not on local_stack */
            break;
    }
}

/* define a new external reference to a symbol 'v' */
static Sym *external_sym(int v, CType *type, int r, AttributeDef *ad)
{
    Sym *s;

    RV_SCAN_STOP(); /* (a block-scope declaration with linkage) */
    /* look for global symbol */
    s = sym_find(v);
    while (s && s->sym_scope)
        s = s->prev_tok;

    if (!s) {
        /* push forward reference */
        s = global_identifier_push(v, type->t, 0);
        s->r |= r;
        s->a = ad->a;
        s->asm_label = ad->asm_label;
        s->type.ref = type->ref;
    } else {
        patch_storage(s, ad, type);
    }
    if (local_stack) {
        /* make sure that type->ref is on global stack */
        move_ref_to_global(s);
        /* put into local scope */
        sym_copy(s, &local_stack);
    }
    return s;
}

/* save registers up to (vtop - n) stack entry */
ST_FUNC void save_regs(int n)
{
    SValue *p, *p1;
    for (p = vstack, p1 = vtop - n; p <= p1; p++)
        save_reg(p->r);
}

/* save r to the memory stack, and mark it as being free */
ST_FUNC void save_reg(int r)
{
    save_reg_upstack(r, 0);
}

/* save r to the memory stack, and mark it as being free,
   if seen up to (vtop - n) stack entry */
ST_FUNC void save_reg_upstack(int r, int n)
{
    int l, size, align, bt, r2;
    SValue *p, *p1, sv;

    if ((r &= VT_VALMASK) >= VT_CONST)
        return;
    if (nocode_wanted)
        return;
    l = r2 = 0;
    for (p = vstack, p1 = vtop - n; p <= p1; p++) {
        if ((p->r & VT_VALMASK) == r || p->r2 == r) {
#ifdef PECC_TARGET_X86_64
            if (p->r & VT_ADDRX) {
                /* pecc: its address goes to a slot of its own */
                int l2, la;
                temp_kind = VT_PTR;
                la = get_temp_local_var(PTR_SIZE, PTR_SIZE, &l2);
                addrx_save(p, la);
                p->r = (p->r & ~(VT_VALMASK | VT_ADDRX_MASK)) | VT_LLOCAL;
                p->sym = NULL;
                p->r2 = l2;
                p->c.i = la;
                continue;
            }
#endif
            /* must save value on stack if not already done */
            if (!l) {
                bt = p->type.t & VT_BTYPE;
                if (bt == VT_VOID)
                    continue;
                if ((p->r & VT_LVAL) || bt == VT_FUNC)
                    bt = VT_PTR;
                sv.type.t = bt;
                if (bt == VT_VECTOR)
                    sv.type = p->type; /* pecc: its size (peccvec.c) */
                size = type_size(&sv.type, &align);
                temp_kind = bt;
                l = get_temp_local_var(size, align, &r2);
                sv.r = VT_LOCAL | VT_LVAL;
                sv.c.i = l;
                sv.sym = NULL;
#ifdef PECC_TARGET_X86_64
                if (bt == VT_QLONG)
                    sv.type.t = VT_LLONG; /* (__int128: word by word) */
#endif
                store(p->r & VT_VALMASK, &sv);
#if defined(PECC_TARGET_X86_64)
                /* x86 specific: need to pop fp register ST0 if saved */
                if (r == TREG_ST0) {
                    o(0xd8dd); /* fstp %st(0) */
                }
#endif
                /* special long long case */
                if (p->r2 < VT_CONST && USING_TWO_WORDS(bt)) {
                    sv.c.i += PTR_SIZE;
                    store(p->r2, &sv);
                }
            }
            /* mark that stack entry as being saved on the stack */
            if (p->r & VT_LVAL) {
                /* also clear the bounded flag because the
                   relocation address of the function was stored in
                   p->c.i */
                p->r = (p->r & ~VT_VALMASK) | VT_LLOCAL;
            } else {
                p->r = VT_LVAL | VT_LOCAL;
                p->type.t &= ~VT_ARRAY; /* cannot combine VT_LVAL with VT_ARRAY */
            }
            p->sym = NULL;
            p->r2 = r2;
            p->c.i = l;
        }
    }
}

/* find a free register of class 'rc'. If none, save one register */
ST_FUNC int get_reg(int rc)
{
    int r;
    SValue *p;

    /* find a free register */
    for (r=0;r<NB_REGS;r++) {
        if (reg_classes[r] & rc) {
            if (nocode_wanted)
                return r;
            for (p=vstack;p<=vtop;p++) {
                if ((p->r & VT_VALMASK) == r ||
                    p->r2 == r)
                    goto notfound;
            }
            return r;
        }
    notfound: ;
    }

    /* no register left : free the first one on the stack (VERY
       IMPORTANT to start from the bottom to ensure that we don't
       spill registers used in gen_opi()) */
    for (p=vstack;p<=vtop;p++) {
        /* look at second register (if long long) */
        r = p->r2;
        if (r < VT_CONST && (reg_classes[r] & rc))
            goto save_found;
        r = p->r & VT_VALMASK;
        if (r < VT_CONST && (reg_classes[r] & rc)) {
        save_found:
            save_reg(r);
            return r;
        }
    }
    /* Should never comes here */
    return -1;
}

/* find a free temporary local variable (return the offset on stack) match
   size and align. If none, add new temporary stack variable */
static int get_temp_local_var(int size,int align, int *r2)
{
    int i;
    struct temp_local_variable *temp_var;
    SValue *p;
    int r;
    unsigned used = 0;

    /* mark locations that are still in use */
    for (p = vstack; p <= vtop; p++) {
        r = p->r & VT_VALMASK;
        if (r == VT_LOCAL || r == VT_LLOCAL) {
            r = p->r2 - (VT_CONST + 1);
            if (r >= 0 && r < MAX_TEMP_LOCAL_VARIABLE_NUMBER)
                used |= 1<<r;
        }
    }
    for (i=0;i<nb_temp_local_vars;i++) {
        temp_var=&arr_temp_local_vars[i];
        if (!(used & 1<<i)
         && temp_var->size>=size
         && temp_var->align>=align
         && (!pecc_opt_on(pecc_state, OPTI_IR)
             || (temp_var->kind == temp_kind && temp_var->size == size))) {
ret_tmp:
            *r2 = (VT_CONST + 1) + i;
            return temp_var->location;
        }
    }
    /* (under the IR, below what inline expansions gave back: inl_back_low) */
    if (pecc_opt_on(pecc_state, OPTI_IR) && inl_back_low < loc)
        loc = inl_back_low;
    loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
    if (nb_temp_local_vars<MAX_TEMP_LOCAL_VARIABLE_NUMBER) {
        temp_var=&arr_temp_local_vars[i];
        temp_var->location=loc;
        temp_var->size=size;
        temp_var->align=align;
        temp_var->kind=temp_kind;
        nb_temp_local_vars++;
        goto ret_tmp;
    }
    *r2 = VT_CONST;
    return loc;
}

/* move register 's' (of type 't') to 'r', and flush previous value of r to memory
   if needed */
static void move_reg(int r, int s, CType *t)
{
    SValue sv;

    if (r != s) {
        save_reg(r);
        sv.type = *t; /* (with its ref: a vector's size) */
        sv.r = s;
        sv.c.i = 0;
        load(r, &sv);
    }
}

/* get address of vtop (vtop MUST BE an lvalue) */
ST_FUNC void gaddrof(void)
{
#ifdef PECC_REGVARS
    /* OPTI_REGVARS: pass 1 notes the address taken; in pass 2 a register
       variable has none */
    if (rv_state == RV_SCAN)
        rv_addr(vtop);
    else if (rv_regmask && rv_reg_of(vtop) >= 0)
        rv_no_memory();
#endif
#ifdef PECC_INLINE
    if (inl_dry_c)
        inl_dry_note(vtop, &inl_dry_addr); /* OPTI_INLINE: a parameter's? */
#endif
#ifdef PECC_TARGET_X86_64
    addrx_flatten(vtop); /* pecc: the address into one register */
#endif
    vtop->r &= ~VT_LVAL;
    vtop->obj_size = 0;
    /* tricky: if saved lvalue, then we can go back to lvalue */
    if ((vtop->r & VT_VALMASK) == VT_LLOCAL)
        vtop->r = (vtop->r & ~VT_VALMASK) | VT_LOCAL | VT_LVAL;
}

/* add debug info for locals or function parameters, optionally
   register bounds */
static void pecc_debug_end_scope(Sym *b, int bounds)
{
    pecc_add_debug_info (pecc_state, local_stack, b);
}

/* increment an lvalue pointer */
static void incr_offset(int offset)
{
    int t = vtop->type.t;
    gaddrof(); /* remove VT_LVAL */
    vtop->type.t = VT_PTRDIFF_T; /* set scalar type */
    vpushs(offset);
    gen_op('+');
    vtop->r |= VT_LVAL;
    vtop->type.t = t;
}

static void incr_bf_adr(int o)
{
    vtop->type.t = VT_BYTE | VT_UNSIGNED;
    incr_offset(o);
}

/* single-byte load mode for packed or otherwise unaligned bitfields */
static void load_packed_bf(CType *type, int bit_pos, int bit_size)
{
    int n, o, bits;
    save_reg_upstack(vtop->r, 1);
    vpush64(type->t & VT_BTYPE, 0); // B X
    bits = 0, o = bit_pos >> 3, bit_pos &= 7;
    do {
        vswap(); // X B
        incr_bf_adr(o);
        vdup(); // X B B
        n = 8 - bit_pos;
        if (n > bit_size)
            n = bit_size;
        if (bit_pos)
            vpushi(bit_pos), gen_op(TOK_SHR), bit_pos = 0; // X B Y
        if (n < 8)
            vpushi((1 << n) - 1), gen_op('&');
        gen_cast(type);
        if (bits)
            vpushi(bits), gen_op(TOK_SHL);
        vrotb(3); // B Y X
        gen_op('|'); // B X
        bits += n, bit_size -= n, o = 1;
    } while (bit_size);
    vswap(), vpop();
    if (!(type->t & VT_UNSIGNED)) {
        n = ((type->t & VT_BTYPE) == VT_LLONG ? 64 : 32) - bits;
        vpushi(n), gen_op(TOK_SHL);
        vpushi(n), gen_op(TOK_SAR);
    }
}

/* single-byte store mode for packed or otherwise unaligned bitfields */
static void store_packed_bf(int bit_pos, int bit_size)
{
    int bits, n, o, m, c;
    c = (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    vswap(); // X B
    save_reg_upstack(vtop->r, 1);
    bits = 0, o = bit_pos >> 3, bit_pos &= 7;
    do {
        incr_bf_adr(o); // X B
        vswap(); //B X
        c ? vdup() : gv_dup(); // B V X
        vrott(3); // X B V
        if (bits)
            vpushi(bits), gen_op(TOK_SHR);
        if (bit_pos)
            vpushi(bit_pos), gen_op(TOK_SHL);
        n = 8 - bit_pos;
        if (n > bit_size)
            n = bit_size;
        if (n < 8) {
            m = ((1 << n) - 1) << bit_pos;
            vpushi(m), gen_op('&'); // X B V1
            vpushv(vtop-1); // X B V1 B
            vpushi(m & 0x80 ? ~m & 0x7f : ~m);
            gen_op('&'); // X B V1 B1
            gen_op('|'); // X B V2
        }
        vdup(), vtop[-1] = vtop[-2]; // X B B V2
        vstore(), vpop(); // X B
        bits += n, bit_size -= n, bit_pos = 0, o = 1;
    } while (bit_size);
    vpop(), vpop();
}

static int adjust_bf(SValue *sv, int bit_pos, int bit_size)
{
    int t;
    if (0 == sv->type.ref)
        return 0;
    t = sv->type.ref->auxtype;
    if (t != -1 && t != VT_STRUCT) {
        sv->type.t = (sv->type.t & ~(VT_BTYPE | VT_LONG)) | t;
        sv->r |= VT_LVAL;
    }
    return t;
}

/* store vtop a register belonging to class 'rc'. lvalues are
   converted to values. Cannot be used if cannot be converted to
   register value (such as structures). */
ST_FUNC int gv(int rc)
{
    int r, r2, r_ok, r2_ok, rc2, bt;
    int bit_pos, bit_size, size, align;

    /* NOTE: get_reg can modify vstack[] */
    if (vtop->type.t & VT_BITFIELD) {
        CType type;

        bit_pos = BIT_POS(vtop->type.t);
        bit_size = BIT_SIZE(vtop->type.t);
        /* remove bit field info to avoid loops */
        vtop->type.t &= ~VT_STRUCT_MASK;

        type.ref = NULL;
        type.t = vtop->type.t & VT_UNSIGNED;
        if ((vtop->type.t & VT_BTYPE) == VT_BOOL)
            type.t |= VT_UNSIGNED;

        r = adjust_bf(vtop, bit_pos, bit_size);

        if ((vtop->type.t & VT_BTYPE) == VT_LLONG)
            type.t |= VT_LLONG;
        else
            type.t |= VT_INT;

        if (r == VT_STRUCT) {
            load_packed_bf(&type, bit_pos, bit_size);
        } else {
            int bits = (type.t & VT_BTYPE) == VT_LLONG ? 64 : 32;
            /* cast to int to propagate signedness in following ops */
            gen_cast(&type);
            /* generate shifts */
            vpushi(bits - (bit_pos + bit_size));
            gen_op(TOK_SHL);
            vpushi(bits - bit_size);
            /* NOTE: transformed to SHR if unsigned */
            gen_op(TOK_SAR);
        }
        r = gv(rc);
    } else {
        if (is_float(vtop->type.t) &&
            (vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST) {
            /* CPUs usually cannot use float constants, so we store them
               generically in data segment */
            init_params p = { rodata_section };
            unsigned long offset;
            size = type_size(&vtop->type, &align);
            if (NODATA_WANTED)
                size = 0, align = 1;
            else if (size == align)
                p.sec = merge_section(pecc_state, size, 0); /* OPTI_MERGE */
            offset = section_add(p.sec, size, align);
            vpush_ref(&vtop->type, p.sec, offset, size);
            vswap();
            init_putv(&p, &vtop->type, offset);
            vtop->r |= VT_LVAL;
        }

        bt = vtop->type.t & VT_BTYPE;
        if (bt == VT_VOID || bt == VT_STRUCT || VEC_MEM(&vtop->type)) /* should not happen */
            return vtop->r;

        rc2 = RC2_TYPE(bt, rc);
#ifdef PECC_TARGET_X86_64
        if (rc2)
            addrx_flatten(vtop); /* pecc: two words, an ordinary lvalue */
#endif

        /* need to reload if:
           - constant
           - lvalue (need to dereference pointer)
           - already a register, but not in the right class */
        r = vtop->r & VT_VALMASK;
        r_ok = !(vtop->r & VT_LVAL) && (r < VT_CONST) && (reg_classes[r] & rc);
        r2_ok = !rc2 || ((vtop->r2 < VT_CONST) && (reg_classes[vtop->r2] & rc2));

        if (!r_ok || !r2_ok) {
#ifdef PECC_TARGET_X86_64
            int addrx = vtop->r & VT_ADDRX;
#endif

            if (!r_ok) {
#ifdef PECC_TARGET_X86_64
                /* pecc: into its own base or index register when
                   nothing else uses them */
                if (addrx) {
                    r = addrx_target(vtop, rc);
                    if (r < 0)
                        r = get_reg(rc);
                } else
#endif
                if (1 /* we can 'mov (r),r' in cases */
                    && r < VT_CONST
                    && (reg_classes[r] & rc)
                    && !rc2
                    )
                    save_reg_upstack(r, 1);
                else
                    r = get_reg(rc);
            }

            if (rc2) {
                int load_type = (bt == VT_QFLOAT) ? VT_DOUBLE : VT_PTRDIFF_T;
                int original_type = vtop->type.t;

                /* two register type load :
                   expand to two words temporarily */
                if ((vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST) {
#ifndef PECC_TARGET_X86_64
                    /* load constant */
                    unsigned long long ll = vtop->c.i;
                    vtop->c.i = ll; /* first word */
                    load(r, vtop);
                    vtop->r = r; /* save register value */
                    vpushi(ll >> 32); /* second word */
#else
                    /* __int128: the low word, then the high one (q_hi) */
                    uint64_t h = q_hi(vtop);
                    vtop->type.t = VT_LLONG;
                    load(r, vtop);
                    vtop->r = r;
                    vpushll(h);
#endif
                } else if (vtop->r & VT_LVAL) {
                    /* We do not want to modifier the long long pointer here.
                       So we save any other instances down the stack */
                    save_reg_upstack(vtop->r, 1);
                    /* load from memory */
                    vtop->type.t = load_type;
                    load(r, vtop);
                    vdup();
                    vtop[-1].r = r; /* save register value */
                    /* increment pointer to get second word */
                    incr_offset(PTR_SIZE);
                } else {
                    /* move registers */
                    if (!r_ok)
                        load(r, vtop);
                    if (r2_ok && vtop->r2 < VT_CONST)
                        goto done;
                    vdup();
                    vtop[-1].r = r; /* save register value */
                    vtop->r = vtop[-1].r2;
                }
                /* Allocate second register. Here we rely on the fact that
                   get_reg() tries first to free r2 of an SValue. */
                r2 = get_reg(rc2);
                load(r2, vtop);
                vpop();
                /* write second register */
                vtop->r2 = r2;
            done:
                vtop->type.t = original_type;
            } else {
                if (vtop->r == VT_CMP)
                    vset_VT_JMP();
                /* one register type load */
#ifdef PECC_TARGET_X86_64
                addrx = vtop->r & VT_ADDRX; /* not if get_reg() saved it */
#endif
                load(r, vtop);
#ifdef PECC_TARGET_X86_64
                if (addrx)
                    vtop->r2 = VT_CONST; /* the index register is free */
#endif
            }
        }
        vtop->r = r;
    }
    return r;
}

/* generate vtop[-1] and vtop[0] in resp. classes rc1 and rc2 */
ST_FUNC void gv2(int rc1, int rc2)
{
    /* generate more generic register first. But VT_JMP or VT_CMP
       values must be generated first in all cases to avoid possible
       reload errors */
    if (vtop->r != VT_CMP && rc1 <= rc2) {
        vswap();
        gv(rc1);
        vswap();
        gv(rc2);
        /* test if reload is needed for first register */
        if ((vtop[-1].r & VT_VALMASK) >= VT_CONST) {
            vswap();
            gv(rc1);
            vswap();
        }
    } else {
        gv(rc2);
        vswap();
        gv(rc1);
        vswap();
        /* test if reload is needed for first register */
        if ((vtop[0].r & VT_VALMASK) >= VT_CONST) { /* cover: cannot happen: loading the other takes a register of its own class, or a free one, or the deepest value's */
            gv(rc2);
        }
    }
}

#if PTR_SIZE == 4
/* expand 64bit on stack in two ints */
ST_FUNC void lexpand(void)
{
    int u, v;
    u = vtop->type.t & (VT_DEFSIGN | VT_UNSIGNED);
    v = vtop->r & (VT_VALMASK | VT_LVAL);
    if (v == VT_CONST) {
        vdup();
        vtop[0].c.i >>= 32;
    } else if (v == (VT_LVAL|VT_CONST) || v == (VT_LVAL|VT_LOCAL)) {
        vdup();
        vtop[0].c.i += 4;
    } else {
        gv(RC_INT);
        vdup();
        vtop[0].r = vtop[-1].r2;
        vtop[0].r2 = vtop[-1].r2 = VT_CONST;
    }
    vtop[0].type.t = vtop[-1].type.t = VT_INT | u;
}
#endif

#if PTR_SIZE == 4
/* build a long long from two ints */
static void lbuild(int t)
{
    gv2(RC_INT, RC_INT);
    vtop[-1].r2 = vtop[0].r;
    vtop[-1].type.t = t;
    vpop();
}
#endif

/* convert stack entry to register and duplicate its value in another
   register */
static void gv_dup(void)
{
    int t, rc, r;

    t = vtop->type.t;
#if PTR_SIZE == 4
    if ((t & VT_BTYPE) == VT_LLONG) {
        if (t & VT_BITFIELD) {
            gv(RC_INT);
            t = vtop->type.t;
        }
        lexpand();
        gv_dup();
        vswap();
        vrotb(3);
        gv_dup();
        vrotb(4);
        /* stack: H L L1 H1 */
        lbuild(t);
        vrotb(3);
        vrotb(3);
        vswap();
        lbuild(t);
        vswap();
        return;
    }
#endif
    /* duplicate value */
    rc = RC_TYPE(t);
    gv(rc);
    r = get_reg(rc);
    vdup();
    load(r, vtop);
    vtop->r = r;
}

#if PTR_SIZE == 4
/* generate CPU independent (unsigned) long long operations */
static void gen_opl(int op)
{
    int t, a, b, op1, c, i;
    int func;
    unsigned short reg_iret = REG_IRET;
    unsigned short reg_lret = REG_IRE2;
    SValue tmp;

    switch (op) {
    case '/':
    case TOK_PDIV:
        func = TOK___divdi3;
        goto gen_func;
    case TOK_UDIV:
        func = TOK___udivdi3;
        goto gen_func;
    case '%':
        func = TOK___moddi3;
        goto gen_mod_func;
    case TOK_UMOD:
        func = TOK___umoddi3;
    gen_mod_func:
    gen_func:
        /* call generic long long function */
        vpush_helper_func(func);
        vrott(3);
        gfunc_call(2);
        vpushi(0);
        vtop->r = reg_iret;
        vtop->r2 = reg_lret;
        break;
    case '^':
    case '&':
    case '|':
    case '*':
    case '+':
    case '-':
        //pv("gen_opl A",0,2);
        t = vtop->type.t;
        vswap();
        lexpand();
        vrotb(3);
        lexpand();
        /* stack: L1 H1 L2 H2 */
        tmp = vtop[0];
        vtop[0] = vtop[-3];
        vtop[-3] = tmp;
        tmp = vtop[-2];
        vtop[-2] = vtop[-3];
        vtop[-3] = tmp;
        vswap();
        /* stack: H1 H2 L1 L2 */
        //pv("gen_opl B",0,4);
        if (op == '*') {
            vpushv(vtop - 1);
            vpushv(vtop - 1);
            gen_op(TOK_UMULL);
            lexpand();
            /* stack: H1 H2 L1 L2 ML MH */
            for (i=0;i<4;i++)
                vrotb(6);
            /* stack: ML MH H1 H2 L1 L2 */
            tmp = vtop[0];
            vtop[0] = vtop[-2];
            vtop[-2] = tmp;
            /* stack: ML MH H1 L2 H2 L1 */
            gen_op('*');
            vrotb(3);
            vrotb(3);
            gen_op('*');
            /* stack: ML MH M1 M2 */
            gen_op('+');
            gen_op('+');
        } else if (op == '+' || op == '-') {
            /* XXX: add non carry method too (for MIPS or alpha) */
            if (op == '+')
                op1 = TOK_ADDC1;
            else
                op1 = TOK_SUBC1;
            gen_op(op1);
            /* stack: H1 H2 (L1 op L2) */
            vrotb(3);
            vrotb(3);
            gen_op(op1 + 1); /* TOK_xxxC2 */
        } else {
            gen_op(op);
            /* stack: H1 H2 (L1 op L2) */
            vrotb(3);
            vrotb(3);
            /* stack: (L1 op L2) H1 H2 */
            gen_op(op);
            /* stack: (L1 op L2) (H1 op H2) */
        }
        /* stack: L H */
        lbuild(t);
        break;
    case TOK_SAR:
    case TOK_SHR:
    case TOK_SHL:
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
            t = vtop[-1].type.t;
            vswap();
            lexpand();
            vrotb(3);
            /* stack: L H shift */
            c = (int)vtop->c.i;
            /* constant: simpler */
            /* NOTE: all comments are for SHL. the other cases are
               done by swapping words */
            vpop();
            if (op != TOK_SHL)
                vswap();
            if (c >= 32) {
                /* stack: L H */
                vpop();
                if (c > 32) {
                    vpushi(c - 32);
                    gen_op(op);
                }
                if (op != TOK_SAR) {
                    vpushi(0);
                } else {
                    gv_dup();
                    vpushi(31);
                    gen_op(TOK_SAR);
                }
                vswap();
            } else {
                vswap();
                gv_dup();
                /* stack: H L L */
                vpushi(c);
                gen_op(op);
                vswap();
                vpushi(32 - c);
                if (op == TOK_SHL)
                    gen_op(TOK_SHR);
                else
                    gen_op(TOK_SHL);
                vrotb(3);
                /* stack: L L H */
                vpushi(c);
                if (op == TOK_SHL)
                    gen_op(TOK_SHL);
                else
                    gen_op(TOK_SHR);
                gen_op('|');
            }
            if (op != TOK_SHL)
                vswap();
            lbuild(t);
        } else {
            /* XXX: should provide a faster fallback on x86 ? */
            switch (op) {
            case TOK_SAR:
                func = TOK___ashrdi3;
                goto gen_func;
            case TOK_SHR:
                func = TOK___lshrdi3;
                goto gen_func;
            case TOK_SHL:
                func = TOK___ashldi3;
                goto gen_func;
            }
        }
        break;
    default:
        /* compare operations */
        t = vtop->type.t;
        vswap();
        lexpand();
        vrotb(3);
        lexpand();
        /* stack: L1 H1 L2 H2 */
        tmp = vtop[-1];
        vtop[-1] = vtop[-2];
        vtop[-2] = tmp;
        /* stack: L1 L2 H1 H2 */
        if (!cur_switch || cur_switch->bsym) {
            /* avoid differnt registers being saved in branches.
               This is not needed when comparing switch cases */
            save_regs(4);
        }
        /* compare high */
        op1 = op;
        /* when values are equal, we need to compare low words. since
           the jump is inverted, we invert the test too. */
        if (op1 == TOK_LT)
            op1 = TOK_LE;
        else if (op1 == TOK_GT)
            op1 = TOK_GE;
        else if (op1 == TOK_ULT)
            op1 = TOK_ULE;
        else if (op1 == TOK_UGT)
            op1 = TOK_UGE;
        a = 0;
        b = 0;
        gen_op(op1);
        if (op == TOK_NE) {
            b = gvtst(0, 0);
        } else {
            a = gvtst(1, 0);
            if (op != TOK_EQ) {
                /* generate non equal test */
                vpushi(0);
                vset_VT_CMP(TOK_NE);
                b = gvtst(0, 0);
            }
        }
        /* compare low. Always unsigned */
        op1 = op;
        if (op1 == TOK_LT)
            op1 = TOK_ULT;
        else if (op1 == TOK_LE)
            op1 = TOK_ULE;
        else if (op1 == TOK_GT)
            op1 = TOK_UGT;
        else if (op1 == TOK_GE)
            op1 = TOK_UGE;
        gen_op(op1);
        gvtst_set(1, a);
        gvtst_set(0, b);
        break;
    }
}
#endif

#ifdef PECC_TARGET_X86_64
/* __int128 (VT_QLONG): a pair of 64-bit words, low first; in registers
   r (low) and r2 (high). A constant keeps its high word in the second 8
   bytes of its CValue (q_hi). The operations on the halves, as gen_opl
   does long long on 32-bit targets; division, remainder and shifts by a
   variable as calls (libpecc1.c) */
static uint64_t q_hi(SValue *sv)
{
    uint64_t h;
    memcpy(&h, (char *)&sv->c + 8, 8);
    return h;
}

static void q_sethi(SValue *sv, uint64_t h)
{
    memcpy((char *)&sv->c + 8, &h, 8);
}

/* the __int128 on top, no constant, as its two halves (long long, the low
   one below) */
static void lexpandq(void)
{
    int u = vtop->type.t & VT_UNSIGNED, v = vtop->r & (VT_VALMASK | VT_LVAL);
    if (v == (VT_LVAL | VT_CONST) || v == (VT_LVAL | VT_LOCAL)) {
        vdup();
        vtop[0].c.i += 8;
    } else {
        gv(RC_INT);
        vdup();
        vtop[0].r = vtop[-1].r2;
        vtop[0].r2 = vtop[-1].r2 = VT_CONST;
    }
    vtop[0].type.t = vtop[-1].type.t = VT_LLONG | u;
}

/* the two halves on top (low below) as one of type t */
static void lbuildq(int t)
{
    gv2(RC_INT, RC_INT);
    vtop[-1].r2 = vtop[0].r;
    vtop[-1].type.t = t;
    vpop();
}

/* constants of 128 bits as two words (the compiler's own source has no
   __int128: an older pecc may build it) */
typedef struct { uint64_t lo, hi; } QW;

static QW q_mul(QW a, QW b)
{
    uint64_t a0 = (uint32_t)a.lo, a1 = a.lo >> 32, b0 = (uint32_t)b.lo, b1 = b.lo >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
    QW r;
    r.lo = (mid << 32) | (uint32_t)p00;
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32) + a.lo * b.hi + a.hi * b.lo;
    return r;
}

static QW q_shl(QW a, int c)
{
    QW r;
    c &= 127;
    if (c == 0)
        return a;
    if (c >= 64)
        r.hi = a.lo << (c - 64), r.lo = 0;
    else
        r.hi = a.hi << c | a.lo >> (64 - c), r.lo = a.lo << c;
    return r;
}

static QW q_shr(QW a, int c, int arith)
{
    QW r;
    uint64_t s = arith && (a.hi >> 63) ? ~(uint64_t)0 : 0;
    c &= 127;
    if (c == 0)
        return a;
    if (c >= 64) {
        r.lo = c == 64 ? a.hi : (arith ? (uint64_t)((int64_t)a.hi >> (c - 64)) : a.hi >> (c - 64));
        r.hi = s;
    } else {
        r.lo = a.lo >> c | a.hi << (64 - c);
        r.hi = arith ? (uint64_t)((int64_t)a.hi >> c) : a.hi >> c;
    }
    return r;
}

static int q_ult(QW a, QW b)
{
    return a.hi != b.hi ? a.hi < b.hi : a.lo < b.lo;
}

/* unsigned a / b, a % b (b not 0): by bits */
static QW q_udivmod(QW a, QW b, QW *rem)
{
    QW q = { 0, 0 }, r = { 0, 0 };
    int i;
    for (i = 127; i >= 0; i--) {
        r = q_shl(r, 1);
        r.lo |= (i >= 64 ? a.hi >> (i - 64) : a.lo >> i) & 1;
        if (!q_ult(r, b)) {
            uint64_t lo = r.lo - b.lo;
            r.hi = r.hi - b.hi - (r.lo < b.lo), r.lo = lo;
            if (i >= 64)
                q.hi |= (uint64_t)1 << (i - 64);
            else
                q.lo |= (uint64_t)1 << i;
        }
    }
    *rem = r;
    return q;
}

static QW q_neg(QW a)
{
    QW r;
    r.lo = -a.lo, r.hi = -a.hi - (a.lo != 0);
    return r;
}

/* both operands constants: the operation done now; 0 when it is not one
   to fold (a division by 0 stays for run time) */
static int gen_opq_fold(int op)
{
    QW a, b, r;
    int cmp = -1, c;
    a.lo = vtop[-1].c.i, a.hi = q_hi(vtop - 1);
    b.lo = vtop->c.i, b.hi = (vtop->type.t & VT_BTYPE) == VT_QLONG ? q_hi(vtop) : 0;
    c = (int)vtop->c.i;
    switch (op) {
    case '+': r.lo = a.lo + b.lo, r.hi = a.hi + b.hi + (r.lo < a.lo); break;
    case '-': r.lo = a.lo - b.lo, r.hi = a.hi - b.hi - (a.lo < b.lo); break;
    case '*': r = q_mul(a, b); break;
    case '&': r.lo = a.lo & b.lo, r.hi = a.hi & b.hi; break;
    case '|': r.lo = a.lo | b.lo, r.hi = a.hi | b.hi; break;
    case '^': r.lo = a.lo ^ b.lo, r.hi = a.hi ^ b.hi; break;
    case TOK_SHL: r = q_shl(a, c); break;
    case TOK_SHR: r = q_shr(a, c, 0); break;
    case TOK_SAR: r = q_shr(a, c, 1); break;
    case '/': case '%': case TOK_UDIV: case TOK_UMOD: case TOK_PDIV: {
        QW rm, x = a, y = b;
        int sg = op == '/' || op == '%' || op == TOK_PDIV;
        int na = sg && (a.hi >> 63), nb = sg && (b.hi >> 63);
        if (!(b.lo | b.hi))
            return 0;
        if (na)
            x = q_neg(x);
        if (nb)
            y = q_neg(y);
        r = q_udivmod(x, y, &rm);
        if (op == '%' || op == TOK_UMOD)
            r = na ? q_neg(rm) : rm;
        else if (na != nb)
            r = q_neg(r);
        break;
    }
    case TOK_EQ: cmp = a.lo == b.lo && a.hi == b.hi; break;
    case TOK_NE: cmp = a.lo != b.lo || a.hi != b.hi; break;
    case TOK_ULT: cmp = q_ult(a, b); break;
    case TOK_UGE: cmp = !q_ult(a, b); break;
    case TOK_UGT: cmp = q_ult(b, a); break;
    case TOK_ULE: cmp = !q_ult(b, a); break;
    default: { /* TOK_LT, TOK_GE, TOK_GT, TOK_LE */
        /* signed: the sign bits flipped, then unsigned */
        QW x = a, y = b;
        x.hi ^= (uint64_t)1 << 63, y.hi ^= (uint64_t)1 << 63;
        cmp = op == TOK_LT ? q_ult(x, y) : op == TOK_GE ? !q_ult(x, y)
            : op == TOK_GT ? q_ult(y, x) : !q_ult(y, x);
        break;
    }
    }
    vtop--;
    if (cmp >= 0) {
        vtop->c.i = cmp;
        vtop->type.t = VT_INT;
        q_sethi(vtop, 0);
    } else {
        vtop->c.i = r.lo;
        q_sethi(vtop, r.hi);
    }
    return 1;
}

/* a call of a helper of two operands; its result in rax:rdx */
static void gen_opq_call(int func, int t)
{
    vpush_helper_func(func);
    vrott(3);
    gfunc_call(2);
    vpushi(0);
    vtop->r = REG_IRET;
    vtop->r2 = REG_IRE2;
    vtop->type.t = t;
}

static void gen_opq(int op)
{
    int t, a, b, op1, c, i;
    SValue tmp;

    if ((vtop[-1].r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
        && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST && gen_opq_fold(op))
        return;
    switch (op) {
    case '/':
    case TOK_PDIV:
        gen_opq_call(TOK___divti3, vtop[-1].type.t);
        break;
    case TOK_UDIV:
        gen_opq_call(TOK___udivti3, vtop[-1].type.t);
        break;
    case '%':
        gen_opq_call(TOK___modti3, vtop[-1].type.t);
        break;
    case TOK_UMOD:
        gen_opq_call(TOK___umodti3, vtop[-1].type.t);
        break;
    case '^':
    case '&':
    case '|':
    case '*':
    case '+':
    case '-':
        t = vtop->type.t;
        /* (in registers first: a constant's load would change the carry
           between the halves) */
        vswap();
        gv(RC_INT);
        vswap();
        gv(RC_INT);
        vswap();
        lexpandq();
        vrotb(3);
        lexpandq();
        /* stack: L1 H1 L2 H2 */
        tmp = vtop[0];
        vtop[0] = vtop[-3];
        vtop[-3] = tmp;
        tmp = vtop[-2];
        vtop[-2] = vtop[-3];
        vtop[-3] = tmp;
        vswap();
        /* stack: H1 H2 L1 L2 */
        if (op == '*') {
            vpushv(vtop - 1);
            vpushv(vtop - 1);
            gen_opi(TOK_UMULL);
            lexpandq();
            /* stack: H1 H2 L1 L2 ML MH */
            for (i = 0; i < 4; i++)
                vrotb(6);
            /* stack: ML MH H1 H2 L1 L2 */
            tmp = vtop[0];
            vtop[0] = vtop[-2];
            vtop[-2] = tmp;
            /* stack: ML MH H1 L2 H2 L1 */
            gen_op('*');
            vrotb(3);
            vrotb(3);
            gen_op('*');
            /* stack: ML MH M1 M2 */
            gen_op('+');
            gen_op('+');
        } else if (op == '+' || op == '-') {
            op1 = op == '+' ? TOK_ADDC1 : TOK_SUBC1;
            gen_opi(op1);
            /* stack: H1 H2 (L1 op L2) */
            vrotb(3);
            vrotb(3);
            gen_opi(op1 + 1); /* TOK_xxxC2 */
            vtop->type.t = VT_LLONG | (t & VT_UNSIGNED);
        } else {
            gen_op(op);
            vrotb(3);
            vrotb(3);
            gen_op(op);
        }
        /* stack: L H */
        lbuildq(t);
        break;
    case TOK_SAR:
    case TOK_SHR:
    case TOK_SHL:
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
            t = vtop[-1].type.t;
            c = (int)vtop->c.i & 127;
            vpop();
            if (c == 0)
                break;
            lexpandq();
            /* stack: L H; for SHL as written, the others the halves swapped */
            if (op != TOK_SHL)
                vswap();
            if (c >= 64) {
                vpop();
                if (c > 64) {
                    vpushi(c - 64);
                    gen_op(op);
                }
                if (op != TOK_SAR) {
                    vpushll(0);
                } else {
                    gv_dup();
                    vpushi(63);
                    gen_op(TOK_SAR);
                }
                vswap();
            } else {
                vswap();
                gv_dup();
                /* stack: H L L */
                vpushi(c);
                gen_op(op);
                vswap();
                vpushi(64 - c);
                if (op == TOK_SHL)
                    gen_op(TOK_SHR);
                else
                    gen_op(TOK_SHL);
                vrotb(3);
                /* stack: L L H */
                vpushi(c);
                if (op == TOK_SHL)
                    gen_op(TOK_SHL);
                else
                    gen_op(TOK_SHR);
                gen_op('|');
            }
            if (op != TOK_SHL)
                vswap();
            lbuildq(t);
        } else {
            gen_opq_call(op == TOK_SAR ? TOK___ashrti3 : op == TOK_SHR ? TOK___lshrti3 : TOK___ashlti3,
                         vtop[-1].type.t);
        }
        break;
    default:
        /* comparisons: the high halves (signed or not as the operation),
           then the low ones (unsigned) */
        vswap();
        gv(RC_INT);
        vswap();
        gv(RC_INT);
        vswap();
        lexpandq();
        vrotb(3);
        lexpandq();
        /* stack: L1 H1 L2 H2 */
        tmp = vtop[-1];
        vtop[-1] = vtop[-2];
        vtop[-2] = tmp;
        /* stack: L1 L2 H1 H2 */
        if (!cur_switch || cur_switch->bsym)
            save_regs(4);
        op1 = op;
        if (op1 == TOK_LT)
            op1 = TOK_LE;
        else if (op1 == TOK_GT)
            op1 = TOK_GE;
        else if (op1 == TOK_ULT)
            op1 = TOK_ULE;
        else if (op1 == TOK_UGT)
            op1 = TOK_UGE;
        a = 0;
        b = 0;
        gen_op(op1);
        if (op == TOK_NE) {
            b = gvtst(0, 0);
        } else {
            a = gvtst(1, 0);
            if (op != TOK_EQ) {
                vpushi(0);
                vset_VT_CMP(TOK_NE);
                b = gvtst(0, 0);
            }
        }
        op1 = op;
        if (op1 == TOK_LT)
            op1 = TOK_ULT;
        else if (op1 == TOK_LE)
            op1 = TOK_ULE;
        else if (op1 == TOK_GT)
            op1 = TOK_UGT;
        else if (op1 == TOK_GE)
            op1 = TOK_UGE;
        gen_op(op1);
        gvtst_set(1, a);
        gvtst_set(0, b);
        break;
    }
}
#endif

/* normalize values */
static uint64_t value64(uint64_t l1, int t)
{
    if ((t & VT_BTYPE) == VT_LLONG
        || (PTR_SIZE == 8 && (t & VT_BTYPE) == VT_PTR))
        return l1;
    else if (t & VT_UNSIGNED)
        return (uint32_t)l1;
    else
        return (uint32_t)l1 | -(l1 & 0x80000000);
}

static uint64_t gen_opic_sdiv(uint64_t a, uint64_t b)
{
    uint64_t x = (a >> 63 ? -a : a) / (b >> 63 ? -b : b);
    return (a ^ b) >> 63 ? -x : x;
}

static int gen_opic_lt(uint64_t a, uint64_t b)
{
    return (a ^ (uint64_t)1 << 63) < (b ^ (uint64_t)1 << 63);
}

/* handle integer constant optimizations and various machine
   independent opt */
static void gen_opic(int op)
{
    SValue *v1 = vtop - 1;
    SValue *v2 = vtop;
    int t1 = v1->type.t & VT_BTYPE;
    int t2 = v2->type.t & VT_BTYPE;
    int c1 = (v1->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    int c2 = (v2->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    uint64_t l1 = c1 ? value64(v1->c.i, v1->type.t) : 0;
    uint64_t l2 = c2 ? value64(v2->c.i, v2->type.t) : 0;
    int shm = (t1 == VT_LLONG) ? 63 : 31;
    int r;

    if (c1 && c2) {
        switch (op) {
        case '+': l1 += l2; break;
        case '-': l1 -= l2; break;
        case '&': l1 &= l2; break;
        case '^': l1 ^= l2; break;
        case '|': l1 |= l2; break;
        case '*': l1 *= l2; break;

        case TOK_PDIV:
        case '/':
        case '%':
        case TOK_UDIV:
        case TOK_UMOD:
            /* if division by zero, generate explicit division */
            if (l2 == 0) {
                if (CONST_WANTED && !NOEVAL_WANTED)
                    pecc_error("division by zero in constant");
                goto general_case;
            }
            switch (op) {
            default: l1 = gen_opic_sdiv(l1, l2); break;
            case '%': l1 = l1 - l2 * gen_opic_sdiv(l1, l2); break;
            case TOK_UDIV: l1 = l1 / l2; break;
            case TOK_UMOD: l1 = l1 % l2; break;
            }
            break;
        case TOK_SHL: l1 <<= (l2 & shm); break;
        case TOK_SHR: l1 >>= (l2 & shm); break;
        case TOK_SAR:
            l1 = (l1 >> 63) ? ~(~l1 >> (l2 & shm)) : l1 >> (l2 & shm);
            break;
            /* tests */
        case TOK_ULT: l1 = l1 < l2; break;
        case TOK_UGE: l1 = l1 >= l2; break;
        case TOK_EQ: l1 = l1 == l2; break;
        case TOK_NE: l1 = l1 != l2; break;
        case TOK_ULE: l1 = l1 <= l2; break;
        case TOK_UGT: l1 = l1 > l2; break;
        case TOK_LT: l1 = gen_opic_lt(l1, l2); break;
        case TOK_GE: l1 = !gen_opic_lt(l1, l2); break;
        case TOK_LE: l1 = !gen_opic_lt(l2, l1); break;
        case TOK_GT: l1 = gen_opic_lt(l2, l1); break;
#if PTR_SIZE == 4
        default: /* gen_opl's own */
            goto general_case;
#endif
        }
        v1->c.i = value64(l1, v1->type.t);
        v1->r |= v2->r & VT_NONCONST;
        vtop--;
    } else {
        /* if commutative ops, put c2 as constant */
        if (c1 && (op == '+' || op == '&' || op == '^' ||
                   op == '|' || op == '*' || op == TOK_EQ || op == TOK_NE)) {
            vswap();
            c2 = c1; //c = c1, c1 = c2, c2 = c;
            l2 = l1; //l = l1, l1 = l2, l2 = l;
        }
        if (c1 && ((l1 == 0 &&
                    (op == TOK_SHL || op == TOK_SHR || op == TOK_SAR)) ||
                   (l1 == -1 && op == TOK_SAR))) {
            /* treat (0 << x), (0 >> x) and (-1 >> x) as constant */
            vpop();
        } else if (c2 && ((l2 == 0 && (op == '&' || op == '*')) ||
                          (op == '|' &&
                            (l2 == -1 || (l2 == 0xFFFFFFFF && t2 != VT_LLONG))) ||
                          (l2 == 1 && (op == '%' || op == TOK_UMOD)))) {
            /* treat (x & 0), (x * 0), (x | -1) and (x % 1) as constant */
            if (l2 == 1)
                vtop->c.i = 0;
            vswap();
            vtop--;
        } else if (c2 && (((op == '*' || op == '/' || op == TOK_UDIV ||
                          op == TOK_PDIV) &&
                           l2 == 1) ||
                          ((op == '+' || op == '-' || op == '|' || op == '^' ||
                            op == TOK_SHL || op == TOK_SHR || op == TOK_SAR) &&
                           l2 == 0) ||
                          (op == '&' &&
                            (l2 == -1 || (l2 == 0xFFFFFFFF && t2 != VT_LLONG))))) {
            /* filter out NOP operations like x*1, x-0, x&-1... */
            vtop--;
        } else if (c2 && (op == '*' || op == TOK_PDIV || op == TOK_UDIV || op == TOK_UMOD)) {
            /* try to use shifts instead of muls or divs */
            if (l2 > 0 && (l2 & (l2 - 1)) == 0) {
                int n = -1;
                if (op == TOK_UMOD) {
                    vtop->c.i = l2 - 1;
                    op = '&';
                    goto general_case;
                }
                while (l2) {
                    l2 >>= 1;
                    n++;
                }
                vtop->c.i = n;
                if (op == '*')
                    op = TOK_SHL;
                else if (op == TOK_PDIV)
                    op = TOK_SAR;
                else
                    op = TOK_SHR;
            }
            goto general_case;
        } else if (c2 && (op == '+' || op == '-') &&
                   (r = vtop[-1].r & (VT_VALMASK | VT_LVAL | VT_SYM),
                    r == (VT_CONST | VT_SYM) || r == VT_LOCAL)) {
            /* symbol + constant case */
            if (op == '-')
                l2 = -l2;
            l2 += vtop[-1].c.i;
            /* The backends can't always deal with addends to symbols
               larger than +-1<<31.  Don't construct such.  */
            if ((int)l2 != l2)
                goto general_case;
            vtop--;
            vtop->c.i = l2;
        } else {
        general_case:
                /* call low level op generator */
                if (t1 == VT_LLONG || t2 == VT_LLONG ||
                    (PTR_SIZE == 8 && (t1 == VT_PTR || t2 == VT_PTR)))
                    gen_opl(op);
                else
                    gen_opi(op);
        }
        if (vtop->r == VT_CONST)
            vtop->r |= VT_NONCONST; /* is const, but only by optimization */
    }
}

#if defined PECC_TARGET_X86_64 || defined PECC_TARGET_ARM64
# define gen_negf gen_opf
#else
/* XXX: implement in gen_opf() for other backends too */
void gen_negf(int op)
{
    /* In IEEE negate(x) isn't subtract(0,x).  Without NaNs it's
       subtract(-0, x), but with them it's really a sign flip
       operation.  We implement this with bit manipulation and have
       to do some type reinterpretation for this, which PECC can do
       only via memory.  */
    int align, size, bt;
    size = type_size(&vtop->type, &align);
    bt = vtop->type.t & VT_BTYPE;
#if defined PECC_TARGET_X86_64
    /* sizeof long double is 12 or 16 here, but it's really the 80bit
       extended float format.  */
    if (bt == VT_LDOUBLE)
        size = 10;
#endif
    if (nocode_wanted) /* save_reg() wont work */
        goto gv2;
    save_reg(gv(RC_TYPE(bt)));
    vdup();
    incr_bf_adr(size - 1);
    vdup();
    vpushi(0x80); /* flip sign */
    gen_op('^');
    vstore();
    vpop();
gv2:
    gv(RC_TYPE(bt)); /* -n is not a lvalue */
}
#endif

/* generate a floating point operation with constant propagation */
static void gen_opif(int op)
{
    int c1, c2, i, bt;
    SValue *v1, *v2;
    long double f1, f2;

    v1 = vtop - 1;
    v2 = vtop;
    if (op == TOK_NEG)
        v1 = v2;
    bt = v1->type.t & VT_BTYPE;

    /* currently, we cannot do computations with forward symbols */
    c1 = (v1->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    c2 = (v2->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    if (c1 && c2) {
        if (bt == VT_FLOAT) {
            f1 = v1->c.f;
            f2 = v2->c.f;
        } else if (bt == VT_DOUBLE) {
            f1 = v1->c.d;
            f2 = v2->c.d;
        } else {
            f1 = v1->c.ld;
            f2 = v2->c.ld;
        }
        /* NOTE: we only do constant propagation if finite number (not
           NaN or infinity) (ANSI spec) */
        if (!(ieee_finite(f1) || !ieee_finite(f2)) && !CONST_WANTED)
            goto general_case;
        switch (op) {
        case '+': f1 += f2; break;
        case '-': f1 -= f2; break;
        case '*': f1 *= f2; break;
        case '/':
            if (f2 == 0.0) {
                union { float f; unsigned u; } x1, x2, y;
                /* If not in initializer we need to potentially generate
                   FP exceptions at runtime, otherwise we want to fold.  */
                if (!CONST_WANTED)
                    goto general_case;
                /* the run-time result of 0.0/0.0 on x87, also of other compilers
                   when used to compile the f1 /= f2 below, would be -nan */
                x1.f = f1, x2.f = f2;
                if (f1 == 0.0)
                    y.u = 0x7fc00000; /* nan */
                else
                    y.u = 0x7f800000; /* infinity */
                y.u |= (x1.u ^ x2.u) & 0x80000000; /* set sign */
                f1 = y.f;
                break;
            }
            f1 /= f2;
            break;
        case TOK_NEG:
            f1 = -f1;
            goto unary_result;
        case TOK_EQ:
            i = f1 == f2;
        make_int:
            vtop -= 2;
            vpushi(i);
            return;
        case TOK_NE:
            i = f1 != f2;
            goto make_int;
        case TOK_LT:
            i = f1 < f2;
            goto make_int;
        case TOK_GE:
            i = f1 >= f2;
            goto make_int;
        case TOK_LE:
            i = f1 <= f2;
            goto make_int;
        default: /* TOK_GT */
            i = f1 > f2;
            goto make_int;
        }
        vtop--;
    unary_result:
        /* XXX: overflow test ? */
        if (bt == VT_FLOAT) {
            v1->c.f = f1;
        } else if (bt == VT_DOUBLE) {
            v1->c.d = f1;
        } else {
            v1->c.ld = f1;
        }
    } else {
    general_case:
        if (op == TOK_NEG) {
            gen_negf(op);
        } else {
            gen_opf(op);
        }
    }
}

/* print a type. If 'varstr' is not NULL, then the variable is also
   printed in the type */
/* XXX: union */
/* XXX: add array and function pointers */
static void type_to_str(char *buf, int buf_size,
                 CType *type, const char *varstr)
{
    int bt, v, t;
    Sym *s, *sa;
    char buf1[256];
    const char *tstr;

    t = type->t;
    bt = t & VT_BTYPE;
    buf[0] = '\0';

    if (is_nullptr_type(type)) {
        pstrcat(buf, buf_size, "nullptr_t");
        tstr = "";
        goto add_tstr;
    }
    if (IS_BITINT(t)) {
        if (t & VT_CONSTANT)
            pstrcat(buf, buf_size, "const ");
        if (t & VT_VOLATILE)
            pstrcat(buf, buf_size, "volatile ");
        snprintf(buf1, sizeof buf1, "%s_BitInt(%d)",
                 (t & VT_UNSIGNED) ? "unsigned " : "", BITINT_WIDTH(t));
        tstr = buf1;
        goto add_tstr;
    }
    if (t & VT_EXTERN)
        pstrcat(buf, buf_size, "extern ");
    if (t & VT_STATIC)
        pstrcat(buf, buf_size, "static ");
    if (t & VT_TYPEDEF)
        pstrcat(buf, buf_size, "typedef ");
    if (t & VT_INLINE)
        pstrcat(buf, buf_size, "inline ");
    if (bt != VT_PTR) {
        if (t & VT_RESTRICT)
            pstrcat(buf, buf_size, "restrict ");
        if (t & VT_VOLATILE)
            pstrcat(buf, buf_size, "volatile ");
        if (t & VT_CONSTANT)
            pstrcat(buf, buf_size, "const ");
    }
    if (((t & VT_DEFSIGN) && bt == VT_BYTE)
        || ((t & VT_UNSIGNED)
            && (bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG || bt == VT_QLONG)
            && !IS_ENUM(t)
            ))
        pstrcat(buf, buf_size, (t & VT_UNSIGNED) ? "unsigned " : "signed ");

    buf_size -= strlen(buf);
    buf += strlen(buf);

    switch (bt) {
    case VT_VOID:
        tstr = "void";
        goto add_tstr;
    case VT_BOOL:
        tstr = "_Bool";
        goto add_tstr;
    case VT_BYTE:
        tstr = "char";
        goto add_tstr;
    case VT_SHORT:
        tstr = "short";
        goto add_tstr;
    case VT_INT:
        tstr = "int";
        goto maybe_long;
    case VT_LLONG:
        tstr = "long long";
    maybe_long:
        if (t & VT_LONG)
            tstr = "long";
        if (!IS_ENUM(t))
            goto add_tstr;
        tstr = "enum ";
        goto tstruct;
    case VT_QLONG:
        tstr = "__int128";
        goto add_tstr;
    case VT_FLOAT:
        tstr = "float";
        goto add_tstr;
    case VT_DOUBLE:
        tstr = "double";
        if (!(t & VT_LONG))
            goto add_tstr;
    case VT_LDOUBLE:
        tstr = "long double";
    add_tstr:
        pstrcat(buf, buf_size, tstr);
        break;
    case VT_STRUCT:
        tstr = "struct ";
        if (IS_UNION(t))
            tstr = "union ";
    tstruct:
        pstrcat(buf, buf_size, tstr);
        v = type->ref->v & ~SYM_STRUCT;
        if (v >= SYM_FIRST_ANOM)
            pstrcat(buf, buf_size, "<anonymous>");
        else
            pstrcat(buf, buf_size, get_tok_str(v, NULL));
        break;
    case VT_FUNC:
        s = type->ref;
        buf1[0]=0;
        if (varstr && '*' == *varstr) {
            pstrcat(buf1, sizeof(buf1), "(");
            pstrcat(buf1, sizeof(buf1), varstr);
            pstrcat(buf1, sizeof(buf1), ")");
        }
        pstrcat(buf1, sizeof(buf1), "(");
        sa = s->next;
        while (sa != NULL) {
            char buf2[256];
            type_to_str(buf2, sizeof(buf2), &sa->type, NULL);
            pstrcat(buf1, sizeof(buf1), buf2);
            sa = sa->next;
            if (sa)
                pstrcat(buf1, sizeof(buf1), ", ");
        }
        if (s->f.func_type == FUNC_ELLIPSIS)
            pstrcat(buf1, sizeof(buf1), ", ...");
        pstrcat(buf1, sizeof(buf1), ")");
        type_to_str(buf, buf_size, &s->type, buf1);
        goto no_var;
    case VT_PTR:
        s = type->ref;
        if (t & (VT_ARRAY|VT_VLA)) {
            if (varstr && '*' == *varstr)
                snprintf(buf1, sizeof(buf1), "(%s)[%d]", varstr, s->c);
            else
                snprintf(buf1, sizeof(buf1), "%s[%d]", varstr ? varstr : "", s->c);
            type_to_str(buf, buf_size, &s->type, buf1);
            goto no_var;
        }
        pstrcpy(buf1, sizeof(buf1), "*");
        if (t & VT_RESTRICT)
            pstrcat(buf1, sizeof(buf1), "restrict ");
        if (t & VT_CONSTANT)
            pstrcat(buf1, sizeof(buf1), "const ");
        if (t & VT_VOLATILE)
            pstrcat(buf1, sizeof(buf1), "volatile ");
        if (varstr)
            pstrcat(buf1, sizeof(buf1), varstr);
        type_to_str(buf, buf_size, &s->type, buf1);
        goto no_var;
    }
    if (varstr) {
        pstrcat(buf, buf_size, " ");
        pstrcat(buf, buf_size, varstr);
    }
 no_var: ;
}

static void type_incompatibility_error(CType* st, CType* dt, const char* fmt)
{
    char buf1[256], buf2[256];
    type_to_str(buf1, sizeof(buf1), st, NULL);
    type_to_str(buf2, sizeof(buf2), dt, NULL);
    pecc_error(fmt, buf1, buf2);
}

static void type_incompatibility_warning(CType* st, CType* dt, const char* fmt)
{
    char buf1[256], buf2[256];
    type_to_str(buf1, sizeof(buf1), st, NULL);
    type_to_str(buf2, sizeof(buf2), dt, NULL);
    pecc_warning(fmt, buf1, buf2);
}

static int pointed_size(CType *type)
{
    int align;
    return type_size(pointed_type(type), &align);
}

/* C23 nullptr_t */
static inline int is_nullptr_type(CType *type)
{
    return (type->t & (VT_BTYPE|VT_ARRAY)) == VT_PTR
        && nullptr_type.ref && type->ref->type.ref == nullptr_type.ref->type.ref
        && (type->ref->type.t & VT_BTYPE) == VT_STRUCT;
}

/* a null pointer constant, or any value of type nullptr_t */
static inline int is_null_pointer(SValue *p)
{
    if (is_nullptr_type(&p->type))
        return 1;
    if ((p->r & (VT_VALMASK | VT_LVAL | VT_SYM | VT_NONCONST)) != VT_CONST)
        return 0;
    return ((p->type.t & VT_BTYPE) == VT_INT && (uint32_t)p->c.i == 0) ||
        ((p->type.t & VT_BTYPE) == VT_LLONG && p->c.i == 0) ||
        ((p->type.t & VT_BTYPE) == VT_PTR &&
         (PTR_SIZE == 4 ? (uint32_t)p->c.i == 0 : p->c.i == 0) &&
         ((pointed_type(&p->type)->t & VT_BTYPE) == VT_VOID) &&
         0 == (pointed_type(&p->type)->t & VT_QUAL)
         );
}

/* compare function types. OLD functions match any new functions */
static int is_compatible_func(CType *type1, CType *type2)
{
    Sym *s1, *s2;

    s1 = type1->ref;
    s2 = type2->ref;
    if (s1->f.func_call != s2->f.func_call)
        return 0;
    if (s1->f.func_type != s2->f.func_type
        && s1->f.func_type != FUNC_OLD
        && s2->f.func_type != FUNC_OLD)
        return 0;
    for (;;) {
        if (!is_compatible_unqualified_types(&s1->type, &s2->type))
            return 0;
        if (s1->f.func_type == FUNC_OLD || s2->f.func_type == FUNC_OLD )
            return 1;
        s1 = s1->next;
        s2 = s2->next;
        if (!s1)
            return !s2;
        if (!s2)
            return 0;
    }
}

/* return true if type1 and type2 are the same.  If unqualified is
   true, qualifiers on the types are ignored.
 */
static int compare_types(CType *type1, CType *type2, int unqualified)
{
    int bt1, t1, t2, vla;
    CType ut;

    /* an enum is compatible with its underlying type, qualifiers kept */
    if (IS_ENUM(type1->t)) {
        if (IS_ENUM(type2->t))
            return type1->ref == type2->ref || same_enum(type1->ref, type2->ref);
        ut = type1->ref->type;
        ut.t = (ut.t & ~VT_QUAL) | (type1->t & VT_QUAL);
        type1 = &ut;
    } else if (IS_ENUM(type2->t)) {
        ut = type2->ref->type;
        ut.t = (ut.t & ~VT_QUAL) | (type2->t & VT_QUAL);
        type2 = &ut;
    }

    t1 = type1->t & VT_TYPE;
    t2 = type2->t & VT_TYPE;
    if (unqualified) {
        /* strip qualifiers before comparing */
        t1 &= ~VT_QUAL;
        t2 &= ~VT_QUAL;
    }

    /* _BitInt(N): the same N */
    if (BITINT_CODE(type1->t) != BITINT_CODE(type2->t)
        && (IS_BITINT(type1->t) || IS_BITINT(type2->t)))
        return 0;
    /* Default Vs explicit signedness only matters for char */
    if ((t1 & VT_BTYPE) != VT_BYTE || IS_BITINT(type1->t)) {
        t1 &= ~VT_DEFSIGN;
        t2 &= ~VT_DEFSIGN;
    }
    /* an array whose length is known at run time ([n], [*]) goes with one of
       any other length */
    vla = (t1 | t2) & VT_VLA;
    if (vla && (t1 & (VT_ARRAY | VT_VLA)) && (t2 & (VT_ARRAY | VT_VLA))) {
        t1 = (t1 & ~VT_VLA) | VT_ARRAY;
        t2 = (t2 & ~VT_VLA) | VT_ARRAY;
    }
    /* XXX: bitfields ? */
    if (t1 != t2)
        return 0;

    if ((t1 & VT_ARRAY) && !vla
        && !(type1->ref->c < 0
          || type2->ref->c < 0
          || type1->ref->c == type2->ref->c))
            return 0;

    /* test more complicated cases */
    bt1 = t1 & VT_BTYPE;
    if (bt1 == VT_PTR) {
        type1 = pointed_type(type1);
        type2 = pointed_type(type2);
        if (unqualified && (t1 & VT_ARRAY))
            return compare_types(type1, type2, 1);
        return is_compatible_types(type1, type2);
    } else if (bt1 == VT_STRUCT) {
        Sym *s1 = type1->ref, *s2 = type2->ref;
        static int depth;
        int r;
        if (s1 == s2)
            return 1;
        /* C23: the same tag and members, in another scope */
        if (!C23 || s1->v != s2->v || (s1->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
            || s1->c < 0 || s2->c < 0)
            return 0;
        if (depth) /* inside the members of such a struct: the tag will do */
            return 1;
        depth++;
        r = same_members(s1, s2);
        depth--;
        return r;
    } else if (bt1 == VT_FUNC) {
        return is_compatible_func(type1, type2);
    } else if (bt1 == VT_VECTOR) {
        return vec_same(type1, type2); /* pecc, peccvec.c */
    } else {
        return 1;
    }
}

#define CMP_OP 'C'
#define SHIFT_OP 'S'

/* Check if OP1 and OP2 can be "combined" with operation OP, the combined
   type is stored in DEST if non-null (except for pointer plus/minus) . */
static int combine_types(CType *dest, SValue *op1, SValue *op2, int op)
{
    CType *type1, *type2, type;
    int t1, t2, bt1, bt2;
    int ret = 1;

    /* for shifts, 'combine' only left operand */
    if (op == SHIFT_OP)
        op2 = op1;

    type1 = &op1->type, type2 = &op2->type;
    t1 = type1->t, t2 = type2->t;
    bt1 = t1 & VT_BTYPE, bt2 = t2 & VT_BTYPE;

    type.t = VT_VOID;
    type.ref = NULL;

    if (bt1 == VT_VOID || bt2 == VT_VOID) {
        if (op != '?')
            pecc_error("operation on void value");
        /* NOTE: as an extension, we accept void on only one side */
        type.t = VT_VOID;
    } else if (bt1 == VT_PTR || bt2 == VT_PTR) {
        if (op == '+') {
          if (!is_integer_btype(bt1 == VT_PTR ? bt2 : bt1))
            ret = 0;
        }
        /* C23: nullptr_t with a pointer is the pointer, with nullptr_t
           nullptr_t */
        else if (is_nullptr_type(type1) && (bt2 == VT_PTR || is_null_pointer(op2)))
            type = is_nullptr_type(type2) || bt2 != VT_PTR ? *type1 : *type2;
        else if (is_nullptr_type(type2) && (bt1 == VT_PTR || is_null_pointer(op1)))
            type = bt1 != VT_PTR ? *type2 : *type1;
        /* http://port70.net/~nsz/c/c99/n1256.html#6.5.15p6 */
        /* If one is a null ptr constant the result type is the other.  */
        else if (is_null_pointer (op2)) type = *type1;
        else if (is_null_pointer (op1)) type = *type2;
        else if (bt1 != bt2) {
            /* accept comparison or cond-expr between pointer and integer
               with a warning */
            if ((op == '?' || op == CMP_OP)
                && (is_integer_btype(bt1) || is_integer_btype(bt2)))
              pecc_warning("pointer/integer mismatch in %s",
                          op == '?' ? "conditional expression" : "comparison");
            else if (op != '-' || !is_integer_btype(bt2))
              ret = 0;
            type = *(bt1 == VT_PTR ? type1 : type2);
        } else {
            CType *pt1 = pointed_type(type1);
            CType *pt2 = pointed_type(type2);
            int pbt1 = pt1->t & VT_BTYPE;
            int pbt2 = pt2->t & VT_BTYPE;
            int newquals, copied = 0;
            if (pbt1 != VT_VOID && pbt2 != VT_VOID
                && !compare_types(pt1, pt2, 1/*unqualif*/)) {
                if (op != '?' && op != CMP_OP)
                  ret = 0;
                else
                  type_incompatibility_warning(type1, type2,
                    op == '?'
                     ? "pointer type mismatch in conditional expression ('%s' and '%s')"
                     : "pointer type mismatch in comparison('%s' and '%s')");
            }
            if (op == '?') {
                /* pointers to void get preferred, otherwise the
                   pointed to types minus qualifs should be compatible */
                type = *((pbt1 == VT_VOID) ? type1 : type2);
                /* combine qualifs */
                newquals = type_qualifiers(pt1) | type_qualifiers(pt2);
                if ((~type_qualifiers(pointed_type(&type))) & newquals)
                  {
                    /* copy the pointer target symbol */
                    type.ref = sym_push(SYM_FIELD, &type.ref->type,
                                        0, type.ref->c);
                    copied = 1;
                    parse_btype_qualify(pointed_type(&type), newquals);
                  }
                /* pointers to incomplete arrays get converted to
                   pointers to completed ones if possible */
                if (pt1->t & VT_ARRAY
                    && pt2->t & VT_ARRAY
                    && pointed_type(&type)->ref->c < 0
                    && (pt1->ref->c > 0 || pt2->ref->c > 0))
                  {
                    if (!copied)
                      type.ref = sym_push(SYM_FIELD, &type.ref->type,
                                          0, type.ref->c);
                    pointed_type(&type)->ref =
                        sym_push(SYM_FIELD, &pointed_type(&type)->ref->type,
                                 0, pointed_type(&type)->ref->c);
                    pointed_type(&type)->ref->c =
                        0 < pt1->ref->c ? pt1->ref->c : pt2->ref->c;
                  }
            }
        }
        if (op == CMP_OP)
          type.t = VT_SIZE_T;
    } else if (bt1 == VT_VECTOR || bt2 == VT_VECTOR) {
        /* pecc, peccvec.c: '?' of the same vector types (the others
           go to vec_gen_op()) */
        if (op != '?' || !vec_convertible(type1, type2))
          ret = 0;
        type = *type1;
        type.t &= ~VT_QUAL;
    } else if (bt1 == VT_STRUCT || bt2 == VT_STRUCT) {
        if (op != '?' || !compare_types(type1, type2, 1))
          ret = 0;
        type = *type1;
    } else if (is_float(bt1) || is_float(bt2)) {
        if (bt1 == VT_LDOUBLE || bt2 == VT_LDOUBLE) {
            type.t = VT_LDOUBLE;
        } else if (bt1 == VT_DOUBLE || bt2 == VT_DOUBLE) {
            type.t = VT_DOUBLE;
        } else {
            type.t = VT_FLOAT;
        }
#ifdef PECC_TARGET_X86_64
    } else if (bt1 == VT_QLONG || bt2 == VT_QLONG) {
        /* __int128 above every other integer; unsigned if either is */
        type.t = VT_QLONG;
        if ((t1 & (VT_BTYPE | VT_UNSIGNED)) == (VT_QLONG | VT_UNSIGNED) ||
            (t2 & (VT_BTYPE | VT_UNSIGNED)) == (VT_QLONG | VT_UNSIGNED))
            type.t |= VT_UNSIGNED;
#endif
    } else if (IS_BITINT(t1) || IS_BITINT(t2)) {
        type.t = bitint_usual(t1, t2);
    } else if (bt1 == VT_LLONG || bt2 == VT_LLONG) {
        /* cast to biggest op */
        type.t = VT_LLONG | VT_LONG;
        if (bt1 == VT_LLONG)
          type.t &= t1;
        if (bt2 == VT_LLONG)
          type.t &= t2;
        /* convert to unsigned if it does not fit in a long long */
        if ((t1 & (VT_BTYPE | VT_UNSIGNED)) == (VT_LLONG | VT_UNSIGNED) ||
            (t2 & (VT_BTYPE | VT_UNSIGNED)) == (VT_LLONG | VT_UNSIGNED))
          type.t |= VT_UNSIGNED;
    } else {
        /* integer operations */
        type.t = VT_INT | (VT_LONG & (t1 | t2));
        /* convert to unsigned if it does not fit in an integer */
        if (((t1 & (VT_BTYPE | VT_UNSIGNED)) == (VT_INT | VT_UNSIGNED)
                && (!(t1 & VT_BITFIELD) || BIT_SIZE(t1) == 32))
         || ((t2 & (VT_BTYPE | VT_UNSIGNED)) == (VT_INT | VT_UNSIGNED)
                && (!(t2 & VT_BITFIELD) || BIT_SIZE(t2) == 32)))
          type.t |= VT_UNSIGNED;
    }
    if (dest)
      *dest = type;
    return ret;
}

/* generic gen_op: handles types problems */
ST_FUNC void gen_op(int op)
{
    int t1, t2, bt1, bt2, t;
    CType type1, combtype;
    int op_class = op;

    /* (OPTI_IRHINT) an operation's result is another value: what
       __builtin_expect said of an operand is not said of it (gvtst_set
       keeps it over its own test of the value) */
    vtop->expect = 0;
    if (vtop > vstack)
        vtop[-1].expect = 0;
    if (op == TOK_SHR || op == TOK_SAR || op == TOK_SHL)
        op_class = SHIFT_OP;
    else if (TOK_ISCOND(op)) /* == != > ... */
        op_class = CMP_OP;

    if (IS_VECTOR(vtop[-1].type.t) || IS_VECTOR(vtop->type.t)) {
        vec_gen_op(op); /* pecc: vectors (peccvec.c) */
        return;
    }
redo:
    t1 = vtop[-1].type.t;
    t2 = vtop[0].type.t;
    bt1 = t1 & VT_BTYPE;
    bt2 = t2 & VT_BTYPE;

    if (bt1 == VT_FUNC || bt2 == VT_FUNC) {
        if (bt2 == VT_FUNC) {
            mk_pointer(&vtop->type);
            gaddrof();
        }
        if (bt1 == VT_FUNC) {
            vswap();
            mk_pointer(&vtop->type);
            gaddrof();
            vswap();
        }
        goto redo;
    } else if (!combine_types(&combtype, vtop - 1, vtop, op_class)) {
op_err:
        pecc_error("invalid operand types for binary operation");
    } else if (bt1 == VT_PTR || bt2 == VT_PTR) {
        /* at least one operand is a pointer */
        /* relational op: must be both pointers */
        int align;
        if (op_class == CMP_OP)
            goto std_op;
        /* if both pointers, then it must be the '-' op */
        if (bt1 == VT_PTR && bt2 == VT_PTR) {
            if (op != '-')
                goto op_err;
            vpush_type_size(pointed_type(&vtop[-1].type), &align);
            vtop->type.t &= ~VT_UNSIGNED;
            vrott(3);
            gen_opic(op);
            vtop->type.t = VT_PTRDIFF_T;
            vswap();
            gen_op(TOK_PDIV);
        } else {
            /* exactly one pointer : must be '+' or '-'. */
            if (op != '-' && op != '+')
                goto op_err;
            /* Put pointer as first operand */
            if (bt2 == VT_PTR) {
                vswap();
                t = t1, t1 = t2, t2 = t;
                bt2 = bt1;
            }
#if PTR_SIZE == 4
            if (bt2 == VT_LLONG)
                /* XXX: truncate here because gen_opl can't handle ptr + long long */
                gen_cast_s(VT_INT);
#endif
#ifdef PECC_TARGET_X86_64
            if (bt2 == VT_QLONG)
                gen_cast_s(VT_LLONG); /* (an __int128 index: its low 64 bits) */
#endif
            type1 = vtop[-1].type;
#ifdef PECC_TARGET_X86_64
            /* pecc: lea (base, index, scale) */
            if (op == '+' && gen_index_lea())
                goto ptr_add_done;
#endif
            vpush_type_size(pointed_type(&vtop[-1].type), &align);
            vtop->type.t &= ~VT_UNSIGNED;
            gen_op('*');
            {
                gen_opic(op);
            }
#ifdef PECC_TARGET_X86_64
        ptr_add_done:
#endif
            type1.t &= ~(VT_ARRAY|VT_VLA);
            /* put again type if gen_opic() swaped operands */
            vtop->type = type1;
        }
    } else {
        /* floats can only be used for a few operations */
        if (is_float(combtype.t)
            && op != '+' && op != '-' && op != '*' && op != '/'
            && op_class != CMP_OP) {
            goto op_err;
        }
    std_op:
        t = t2 = combtype.t;
        if (IS_BITINT(t)) {
            /* the operands converted to it (a shift's left one), then
               computed in int or long long, then N bits */
            vswap();
            gen_cast_s(t);
            vswap();
            if (op_class != SHIFT_OP)
                gen_cast_s(t);
            t = t2 = bitint_mtype(combtype.t);
        }
        /* special case for shifts and long long: we keep the shift as
           an integer */
        if (op_class == SHIFT_OP)
            t2 = VT_INT;
        /* XXX: currently, some unsigned operations are explicit, so
           we modify them here */
        if (t & VT_UNSIGNED) {
            if (op == TOK_SAR)
                op = TOK_SHR;
            else if (op == '/')
                op = TOK_UDIV;
            else if (op == '%')
                op = TOK_UMOD;
            else if (op == TOK_LT)
                op = TOK_ULT;
            else if (op == TOK_GT)
                op = TOK_UGT;
            else if (op == TOK_LE)
                op = TOK_ULE;
            else if (op == TOK_GE)
                op = TOK_UGE;
        }
        vswap();
        gen_cast_s(t);
        vswap();
        gen_cast_s(t2);
        if (is_float(t))
            gen_opif(op);
#ifdef PECC_TARGET_X86_64
        else if ((t & VT_BTYPE) == VT_QLONG)
            gen_opq(op);
#endif
        else
            gen_opic(op);
        if (op_class == CMP_OP) {
            /* relational op: the result is an int (intmax_t in #if) */
            vtop->type.t = pp_expr ? VT_LLONG : VT_INT;
        } else {
            vtop->type.t = t;
            if (IS_BITINT(combtype.t))
                bitint_wrap(combtype.t);
        }
    }
    // Make sure that we have converted to an rvalue:
    if (vtop->r & VT_LVAL)
        gv(RC_TYPE(vtop->type.t));
}

#if defined PECC_TARGET_ARM64
#define gen_cvt_itof1 gen_cvt_itof
#else
/* generic itof for unsigned long long case */
static void gen_cvt_itof1(int t)
{
    if ((vtop->type.t & (VT_BTYPE | VT_UNSIGNED)) ==
        (VT_LLONG | VT_UNSIGNED)) {

#ifdef PECC_TARGET_X86_64
        if (gen_cvt_u64(t))
            return;
#endif
        if (t == VT_FLOAT)
            vpush_helper_func(TOK___floatundisf);
#if LDOUBLE_SIZE != 8
        else if (t == VT_LDOUBLE)
            vpush_helper_func(TOK___floatundixf);
#endif
        else
            vpush_helper_func(TOK___floatundidf);
        vrott(2);
        gfunc_call(1);
        vpushi(0);
        PUT_R_RET(vtop, t);
    } else {
        gen_cvt_itof(t);
    }
}
#endif

#if defined PECC_TARGET_ARM64
#define gen_cvt_ftoi1 gen_cvt_ftoi
#else
/* generic ftoi for unsigned long long case */
static void gen_cvt_ftoi1(int t)
{
    int st;
    if (t == (VT_LLONG | VT_UNSIGNED)) {
#ifdef PECC_TARGET_X86_64
        if (gen_cvt_u64(t))
            return;
#endif
        /* not handled natively */
        st = vtop->type.t & VT_BTYPE;
        if (st == VT_FLOAT)
            vpush_helper_func(TOK___fixunssfdi);
#if LDOUBLE_SIZE != 8
        else if (st == VT_LDOUBLE)
            vpush_helper_func(TOK___fixunsxfdi);
#endif
        else
            vpush_helper_func(TOK___fixunsdfdi);
        vrott(2);
        gfunc_call(1);
        vpushi(0);
        PUT_R_RET(vtop, t);
    } else {
        gen_cvt_ftoi(t);
    }
}
#endif

/* special delayed cast for char/short */
static void force_charshort_cast(void)
{
    int sbt = BFGET(vtop->r, VT_MUSTCAST) == 2 ? VT_LLONG : VT_INT;
    int dbt = vtop->type.t;
    vtop->r &= ~VT_MUSTCAST;
    vtop->type.t = sbt;
    gen_cast_s(dbt == VT_BOOL ? VT_BYTE|VT_UNSIGNED : dbt);
    vtop->type.t = dbt;
}

ST_FUNC void gen_cast_s(int t)
{
    CType type;
    type.t = t;
    type.ref = NULL;
    gen_cast(&type);
}

/* cast 'vtop' to 'type'. Casting to bitfields is forbidden. */
static void gen_cast1(CType *type);

/* OPTI_IR: a cast of a volatile lvalue that leaves it an lvalue (char and
   short, the same width: the load is made later, with the new type) keeps
   volatile, by which load() notes the access (ir_vol_note) */
static void gen_cast(CType *type)
{
    int vol = (vtop->r & VT_LVAL) && (vtop->type.t & VT_VOLATILE) && !nocode_wanted;
    gen_cast1(type);
    if (vol && (vtop->r & VT_LVAL))
        vtop->type.t |= VT_VOLATILE;
}

static void gen_cast1(CType *type)
{
    int sbt, dbt, sf, df, c;
    int dbt_bt, sbt_bt, ds, ss, bits, trunc;
    CType tc = *type; /* (type may be on the stack, which moves) */

    type = &tc;

    /* C23 _BitInt: from its N bits, and to them */
    if (IS_BITINT(vtop->type.t))
        bitint_to_machine();
    if (IS_BITINT(type->t)) {
        CType mt;
        mt.t = bitint_mtype(type->t), mt.ref = NULL;
        gen_cast(&mt);
        bitint_wrap(type->t);
        vtop->type = *type;
        return;
    }
    /* C23: (void *)nullptr is a null pointer, no null pointer constant */
    if (is_nullptr_type(&vtop->type) && !is_nullptr_type(type) && (type->t & VT_BTYPE) == VT_PTR
        && (vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST)
        vtop->r |= VT_NONCONST;
    /* special delayed cast for char/short */
    if (vtop->r & VT_MUSTCAST)
        force_charshort_cast();

    if (IS_VECTOR(vtop->type.t) || IS_VECTOR(type->t)) {
        if (vtop->type.t & VT_BITFIELD)
            gv(RC_INT);
        vec_cast(type); /* pecc: vectors (peccvec.c) */
        return;
    }

    /* bitfields first get cast to ints */
    if (vtop->type.t & VT_BITFIELD)
        gv(RC_INT);

    if (IS_ENUM(type->t) && type->ref->c < 0)
        pecc_error("cast to incomplete type");

    dbt = type->t & (VT_BTYPE | VT_UNSIGNED);
    sbt = vtop->type.t & (VT_BTYPE | VT_UNSIGNED);
    if (sbt == VT_FUNC)
        sbt = VT_PTR;

again:
    if (sbt != dbt) {
        sf = is_float(sbt);
        df = is_float(dbt);
        dbt_bt = dbt & VT_BTYPE;
        sbt_bt = sbt & VT_BTYPE;
        if (dbt_bt == VT_VOID) {
            /* do not confuse backends with VT_VOID in registers */
            vread_volatile();
            vpop(), vpushi(0);
            goto done;
        }
        /* (GNU C's cast to a union is not there: a constant of a structure's
           type would be taken for its address) */
        if (sbt_bt == VT_VOID || sbt_bt == VT_STRUCT || dbt_bt == VT_STRUCT || dbt_bt == VT_FUNC) {
error:
            cast_error(&vtop->type, type);
        }
#ifdef PECC_TARGET_X86_64
        if (dbt_bt == VT_QLONG || sbt_bt == VT_QLONG) {
            /* __int128: from or to the low half's long long, the high half
               0 or the sign; with floating types through libpecc1.c */
            int isc = (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
            if (dbt_bt == VT_QLONG && sbt_bt == VT_QLONG)
                goto done;
            if (dbt_bt == VT_QLONG && !sf) {
                gen_cast_s(VT_LLONG | (sbt_bt == VT_PTR || sbt_bt == VT_BOOL ? VT_UNSIGNED : sbt & VT_UNSIGNED));
                if (isc) {
                    q_sethi(vtop, (sbt & VT_UNSIGNED) || sbt_bt == VT_PTR || !(vtop->c.i >> 63) ? 0 : ~(uint64_t)0);
                    goto done;
                }
                if (nocode_wanted & DATA_ONLY_WANTED)
                    goto done;
                if (vtop->type.t & VT_UNSIGNED)
                    vpushll(0);
                else {
                    gv_dup();
                    vpushi(63);
                    gen_op(TOK_SAR);
                }
                lbuildq(dbt);
                goto done;
            }
            if (sbt_bt == VT_QLONG && !df) {
                if (dbt == VT_BOOL) {
                    vpushi(0);
                    gen_op(TOK_NE);
                    goto done;
                }
                if (isc)
                    vtop->type.t = VT_LLONG | (sbt & VT_UNSIGNED);
                else if (!(nocode_wanted & DATA_ONLY_WANTED)) {
                    lexpandq();
                    vpop();
                }
                sbt = VT_LLONG | (sbt & VT_UNSIGNED);
                goto again;
            }
            if (isc) {
                /* (a constant: through long double, as the others) */
                if (sf) {
                    long double v = sbt == VT_FLOAT ? vtop->c.f : sbt == VT_DOUBLE ? vtop->c.d : vtop->c.ld;
                    int neg = v < 0;
                    uint64_t hi, lo;
                    if (neg)
                        v = -v;
                    hi = (uint64_t)(v / 18446744073709551616.0L);   /* (truncated: the floor) */
                    lo = (uint64_t)(v - (long double)hi * 18446744073709551616.0L);
                    if (neg)
                        hi = ~hi + (lo == 0), lo = -lo;
                    vtop->c.i = lo;
                    q_sethi(vtop, hi);
                } else {
                    uint64_t h = q_hi(vtop), l = vtop->c.i;
                    int neg = !(sbt & VT_UNSIGNED) && h >> 63;
                    long double v, two = 1;
                    if (neg)
                        h = ~h + (l == 0), l = -l;
                    if (dbt_bt != VT_LDOUBLE && h) {
                        /* (rounded once, below: the top 64 bits, the last
                           of them set when a lower one is) */
                        int s = 0;
                        while (!(h >> 63))
                            h = h << 1 | l >> 63, l <<= 1, s++;
                        h |= l != 0, l = 0;
                        while (s--)
                            two *= 2;
                    }
                    v = ((long double)h * 18446744073709551616.0L + (long double)l) / two;
                    if (neg)
                        v = -v;
                    if (dbt_bt == VT_FLOAT)
                        vtop->c.f = (float)v;
                    else if (dbt_bt == VT_DOUBLE)
                        vtop->c.d = (double)v;
                    else
                        vtop->c.ld = v;
                }
                goto done;
            }
            if (nocode_wanted & DATA_ONLY_WANTED)
                goto done;
            if (sf) {
                int u = dbt & VT_UNSIGNED;
                vpush_helper_func(sbt_bt == VT_FLOAT ? (u ? TOK___fixunssfti : TOK___fixsfti)
                                  : sbt_bt == VT_LDOUBLE ? (u ? TOK___fixunsxfti : TOK___fixxfti)
                                  : (u ? TOK___fixunsdfti : TOK___fixdfti));
                vrott(2);
                gfunc_call(1);
                vpushi(0);
                vtop->r = REG_IRET, vtop->r2 = REG_IRE2;
            } else {
                int u = sbt & VT_UNSIGNED;
                vpush_helper_func(dbt_bt == VT_FLOAT ? (u ? TOK___floatuntisf : TOK___floattisf)
                                  : dbt_bt == VT_LDOUBLE ? (u ? TOK___floatuntixf : TOK___floattixf)
                                  : (u ? TOK___floatuntidf : TOK___floattidf));
                vrott(2);
                gfunc_call(1);
                vpushi(0);
                PUT_R_RET(vtop, dbt_bt);
                vtop->type.t = dbt_bt;
            }
            goto done;
        }
#endif

        c = (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
        if (c) {
            /* constant case: we can do it now */
            /* XXX: in ISOC, cannot do it if error in convert */
            if (sbt == VT_FLOAT)
                vtop->c.ld = vtop->c.f;
            else if (sbt == VT_DOUBLE)
                vtop->c.ld = vtop->c.d;

            if (df) {
                if (sbt_bt == VT_LLONG) {
                    if ((sbt & VT_UNSIGNED) || !(vtop->c.i >> 63))
                        vtop->c.ld = vtop->c.i;
                    else
                        vtop->c.ld = -(long double)-vtop->c.i;
                } else if (!sf) {
                    if ((sbt & VT_UNSIGNED) || !(vtop->c.i >> 31))
                        vtop->c.ld = (uint32_t)vtop->c.i;
                    else
                        vtop->c.ld = -(long double)-(uint32_t)vtop->c.i;
                }

                if (dbt == VT_FLOAT)
                    vtop->c.f = (float)vtop->c.ld;
                else if (dbt == VT_DOUBLE)
                    vtop->c.d = (double)vtop->c.ld;
            } else if (sf && dbt == VT_BOOL) {
                vtop->c.i = (vtop->c.ld != 0);
            } else {
                if (sf) {
                    if (dbt & VT_UNSIGNED)
                        vtop->c.i = (uint64_t)vtop->c.ld;
                    else
                        vtop->c.i = (int64_t)vtop->c.ld;
                } else if (sbt_bt == VT_LLONG || (PTR_SIZE == 8 && sbt == VT_PTR))
                    ;
                else if (sbt & VT_UNSIGNED)
                    vtop->c.i = (uint32_t)vtop->c.i;
                else
                    vtop->c.i = ((uint32_t)vtop->c.i | -(vtop->c.i & 0x80000000));

                if (dbt_bt == VT_LLONG || (PTR_SIZE == 8 && dbt == VT_PTR))
                    ;
                else if (dbt == VT_BOOL)
                    vtop->c.i = (vtop->c.i != 0);
                else {
                    uint32_t m = dbt_bt == VT_BYTE ? 0xff :
                                 dbt_bt == VT_SHORT ? 0xffff :
                                  0xffffffff;
                    vtop->c.i &= m;
                    if (!(dbt & VT_UNSIGNED))
                        vtop->c.i |= -(vtop->c.i & ((m >> 1) + 1));
                }
            }
            goto done;

        } else if (dbt == VT_BOOL
            && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM))
                == (VT_CONST | VT_SYM)) {
            /* addresses are considered non-zero (see pecctest.c:sinit23) */
            vtop->r = VT_CONST;
            vtop->c.i = 1;
            goto done;
        }

        /* cannot generate code for global or static initializers */
        if (nocode_wanted & DATA_ONLY_WANTED) {
            if (df)
                vtop->r = get_reg(RC_FLOAT); /* don't confuse backends */
            goto done;
        }

        /* non constant case: generate code */
        if (dbt == VT_BOOL) {
            gen_test_zero(TOK_NE);
            goto done;
        }

        if (sf || df) {
            if (sf && df) {
                /* convert from fp to fp */
                gen_cvt_ftof(dbt);
            } else if (df) {
                /* convert int to fp */
                gen_cvt_itof1(dbt);
            } else {
                /* convert fp to int */
                sbt = dbt;
                if (dbt_bt != VT_LLONG && dbt_bt != VT_INT)
                    sbt = VT_INT;
                gen_cvt_ftoi1(sbt);
                goto again; /* may need char/short cast */
            }
            goto done;
        }

        ds = btype_size(dbt_bt);
        ss = btype_size(sbt_bt);
        if (ds == 0 || ss == 0)
            goto error;

        /* same size and no sign conversion needed */
        if (ds == ss && ds >= 4)
            goto done;
        if (dbt_bt == VT_PTR || sbt_bt == VT_PTR) {
            pecc_warning("cast between pointer and integer of different size");
            if (sbt_bt == VT_PTR) {
                /* put integer type to allow logical operations below */
                vtop->type.t = (PTR_SIZE == 8 ? VT_LLONG : VT_INT);
            }
        }

        /* processor allows { int a = 0, b = *(char*)&a; }
           That means that if we cast to less width, we can just
           change the type and read it still later. */
        #define ALLOW_SUBTYPE_ACCESS 1

        if (ALLOW_SUBTYPE_ACCESS && (vtop->r & VT_LVAL)) {
            /* value still in memory */
            if (ds <= ss)
                goto done;
            /* ss <= 4 here */
            if (ds <= 4 && !(dbt == (VT_SHORT | VT_UNSIGNED) && sbt == VT_BYTE)) {
                gv(RC_INT);
                goto done; /* no 64bit envolved */
            }
        }
#ifdef PECC_REGVARS
        /* pecc: an int register variable to a long: gen_cvt_sxtw()
           extends it straight from its register (OPTI_REGVARS) */
        if (!(rv_regmask && ds == 8 && sbt_bt == VT_INT && !(sbt & VT_UNSIGNED)
              && rv_reg_of(vtop) >= 0))
#endif
        gv(RC_INT);

        trunc = 0;
#if PTR_SIZE == 4
        if (ds == 8) {
            /* generate high word */
            if (sbt & VT_UNSIGNED) {
                vpushi(0);
                gv(RC_INT);
            } else {
                gv_dup();
                vpushi(31);
                gen_op(TOK_SAR);
            }
            lbuild(dbt);
        } else if (ss == 8) {
            /* from long long: just take low order word */
            lexpand();
            vpop();
        }
        ss = 4;

#elif PTR_SIZE == 8
        if (ds == 8) {
            /* need to convert from 32bit to 64bit */
            if (sbt & VT_UNSIGNED) {
                goto done;
            } else {
                gen_cvt_sxtw();
                goto done;
            }
            ss = ds, ds = 4, dbt = sbt;
        } else if (ss == 8) {
            trunc = 32; /* zero upper 32 bits */
        } else {
            ss = 4;
        }
#endif

        if (ds >= ss)
            goto done;
#if defined PECC_TARGET_X86_64 || defined PECC_TARGET_ARM64
    if (ss == 4) {
        gen_cvt_csti(dbt);
        goto done;
    }
#endif
        bits = (ss - ds) * 8;
        /* for unsigned, gen_op will convert SAR to SHR */
        vtop->type.t = (ss == 8 ? VT_LLONG : VT_INT) | (dbt & VT_UNSIGNED);
        vpushi(bits);
        gen_op(TOK_SHL);
        vpushi(bits - trunc);
        gen_op(TOK_SAR);
        vpushi(trunc);
        gen_op(TOK_SHR);
    }
done:
    vtop->type = *type;
    vtop->type.t &= ~ ( VT_QUAL | VT_ARRAY | VT_TLS );
}

/* return type size as known at compile time. Put alignment at 'a' */
ST_FUNC int type_size(CType *type, int *a)
{
    Sym *s;
    int bt;

    bt = type->t & VT_BTYPE;
    if (bt == VT_STRUCT) {
        /* struct/union */
        s = type->ref;
        *a = s->r;
        return s->c;
    } else if (bt == VT_PTR) {
        if (type->t & VT_ARRAY) {
            int ts;
            s = type->ref;
            ts = type_size(&s->type, a);
            if (s->c < 0)
                return s->c;
            return ts * s->c;
        } else {
            *a = PTR_SIZE;
            return PTR_SIZE;
        }
    } else if (IS_ENUM(type->t) && type->ref->c < 0) {
        *a = 0;
        return -1; /* incomplete enum */
    } else if (bt == VT_LDOUBLE) {
        *a = LDOUBLE_ALIGN;
        return LDOUBLE_SIZE;
    } else if (bt == VT_DOUBLE || bt == VT_LLONG) {
        *a = 8;
        return 8;
    } else if (bt == VT_INT || bt == VT_FLOAT) {
        *a = 4;
        return 4;
    } else if (bt == VT_SHORT) {
        *a = 2;
        return 2;
    } else if (bt == VT_QLONG || bt == VT_QFLOAT) {
        /* (__int128 and the ABI's halves: 16, as gcc) */
        *a = bt == VT_QLONG ? 16 : 8;
        return 16;
    } else if (bt == VT_VECTOR) {
        /* pecc, peccvec.c: aligned to its size up to 16 bytes, as
           GCC does without -mavx (x86_64) and on arm64 */
        int n = type->ref->c;
        n *= type_size(&type->ref->type, a);
        *a = n > 16 ? 16 : n;
        return n;
    } else {
        /* char, void, function, _Bool */
        *a = 1;
        return 1;
    }
}

/* push type size as known at runtime time on top of value stack. Put
   alignment at 'a' */
static void vpush_type_size(CType *type, int *a)
{
    if (type->t & VT_VLA) {
        type_size(&type->ref->type, a);
        vset(&int_type, VT_LOCAL|VT_LVAL, type->ref->c);
    } else {
        int size = type_size(type, a);
        if (size < 0)
            pecc_error("unknown type size");
        vpushs(size);
    }
}

/* return the pointed type of t */
static inline CType *pointed_type(CType *type)
{
    return &type->ref->type;
}

static void check_restrict_type(CType *type)
{
    while ((type->t & VT_BTYPE) == VT_PTR) {
        if ((type->t & VT_RESTRICT)
            && (pointed_type(type)->t & VT_BTYPE) == VT_FUNC)
            pecc_error("restrict-qualified type must be a pointer to object or incomplete type");
        type = pointed_type(type);
    }
    if (type->t & VT_RESTRICT)
        pecc_error("restrict-qualified type must be a pointer to object or incomplete type");
}

/* Array qualifiers are represented on the element type. */
static int type_qualifiers(CType *type)
{
    while (type->t & VT_ARRAY)
        type = pointed_type(type);
    return type->t & VT_QUAL;
}

/* modify type so that its it is a pointer to type. */
ST_FUNC void mk_pointer(CType *type)
{
    Sym *s;
    s = sym_push(SYM_FIELD, type, 0, -1);
    type->t = VT_PTR | (type->t & VT_STORAGE);
    type->ref = s;
}

/* return true if type1 and type2 are exactly the same (including
   qualifiers).
*/
static int is_compatible_types(CType *type1, CType *type2)
{
    return compare_types(type1,type2,0);
}

/* return true if type1 and type2 are the same (ignoring qualifiers).
*/
static int is_compatible_unqualified_types(CType *type1, CType *type2)
{
    return compare_types(type1,type2,1);
}

static void cast_error(CType *st, CType *dt)
{
    type_incompatibility_error(st, dt, "cannot convert '%s' to '%s'");
}

/* verify type compatibility to store vtop in 'dt' type */
static void verify_assign_cast(CType *dt)
{
    CType *st, *type1, *type2;
    int dbt, sbt, qualwarn, lvl;

    st = &vtop->type; /* source type */
    dbt = dt->t & VT_BTYPE;
    sbt = st->t & VT_BTYPE;
    if (dt->t & VT_CONSTANT)
        pecc_warning("assignment of read-only location");
    switch (dbt) {
    case VT_VOID:
        if (sbt != dbt)
            pecc_error("assignment to void expression");
        break;
    case VT_PTR:
        /* special cases for pointers */
        /* '0' and nullptr can also be a pointer */
        if (is_null_pointer(vtop))
            break;
        if (is_nullptr_type(dt))
            goto error;
        /* accept implicit pointer to integer cast with warning */
        if (is_integer_btype(sbt)) {
            pecc_warning("assignment makes pointer from integer without a cast");
            break;
        }
        type1 = pointed_type(dt);
        if (sbt == VT_PTR)
            type2 = pointed_type(st);
        else if (sbt == VT_FUNC)
            type2 = st; /* a function is implicitly a function pointer */
        else
            goto error;
        if (is_compatible_types(type1, type2))
            break;
        for (qualwarn = lvl = 0;; ++lvl) {
            if ((type2->t & ~type1->t) & VT_QUAL)
                qualwarn = 1;
            dbt = type1->t & (VT_BTYPE|VT_LONG);
            sbt = type2->t & (VT_BTYPE|VT_LONG);
            if (dbt != VT_PTR || sbt != VT_PTR)
                break;
            type1 = pointed_type(type1);
            type2 = pointed_type(type2);
        }
        if (!is_compatible_unqualified_types(type1, type2)) {
            if ((dbt == VT_VOID || sbt == VT_VOID) && lvl == 0) {
                /* void * can match anything */
            } else if (dbt == sbt
                && is_integer_btype(sbt & VT_BTYPE)
                && IS_ENUM(type1->t) + IS_ENUM(type2->t)
                    + !!((type1->t ^ type2->t) & VT_UNSIGNED) < 2) {
                /* Like GCC don't warn by default for merely changes
                   in pointer target signedness.  Do warn for different
                   base types, though, in particular for unsigned enums
                   and signed int targets.  */
            } else {
                pecc_warning("assignment from incompatible pointer type");
                break;
            }
        }
        if (qualwarn)
            pecc_warning_c(warn_discarded_qualifiers)("assignment discards qualifiers from pointer target type");
        break;
    case VT_BYTE:
    case VT_SHORT:
    case VT_INT:
    case VT_LLONG:
        if (is_nullptr_type(st))
            goto error;
        if (sbt == VT_PTR || sbt == VT_FUNC) {
            pecc_warning("assignment makes integer from pointer without a cast");
        } else if (sbt == VT_STRUCT || sbt == VT_VECTOR) {
            goto case_VT_STRUCT;
        }
        /* XXX: more tests */
        break;
    case VT_STRUCT:
    case_VT_STRUCT:
        if (!is_compatible_unqualified_types(dt, st)) {
    error:
            cast_error(st, dt);
        }
        break;
    case VT_VECTOR: /* pecc, peccvec.c: signedness aside */
        if (!vec_convertible(dt, st))
            goto error;
        break;
    case VT_FLOAT:
    case VT_DOUBLE:
    case VT_LDOUBLE:
    case VT_BOOL:
        if (sbt == VT_VECTOR) /* pecc, peccvec.c */
            goto error;
        break;
    }
}

static void gen_assign_cast(CType *dt)
{
    verify_assign_cast(dt);
    gen_cast(dt);
}

/* store vtop in lvalue pushed on stack */
ST_FUNC void vstore(void)
{
    int sbt, dbt, ft, r, size, align, bit_size, bit_pos, delayed_cast;

#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
    if (vec_loop && IS_VECTOR(vtop[-1].type.t) && !IS_VECTOR(vtop->type.t)) {
        /* pecc, OPTI_VECTOR: a[i] = scalar, every element */
        CType vt = vtop[-1].type;
        vec_splat(&vt);
    }
#endif
    ft = vtop[-1].type.t;
    sbt = vtop->type.t & VT_BTYPE;
    dbt = ft & VT_BTYPE;
    verify_assign_cast(&vtop[-1].type);
#ifdef PECC_REGVARS
    if (rv_state == RV_SCAN)
        rv_store_to(vtop - 1); /* a part of a local ((char)x = 0)? */
#endif
#ifdef PECC_INLINE
    if (inl_dry_c)
        inl_dry_note(vtop - 1, &inl_dry_store); /* OPTI_INLINE: a parameter? */
#endif

    if (sbt == VT_STRUCT || VEC_MEM(&vtop->type)) {
        /* if structure, only generate pointer (pecc: also a
           vector kept in memory, peccvec.c) */
        /* structure assignment : generate memcpy */
        size = type_size(&vtop->type, &align);
        /* destination, keep on stack() as result */
        vpushv(vtop - 1);
        vtop->type.t = VT_PTR;
        gaddrof();
        /* source */
        vswap();
        vtop->type.t = VT_PTR;
        gaddrof();

#ifdef PECC_TARGET_NATIVE_STRUCT_COPY
        if (1
            ) {
            gen_struct_copy(size);
        } else
#endif
        {
            /* type size */
            vpushi(size);
            /* Use memmove, rather than memcpy, as dest and src may be same: */
            vpush_helper_func(TOK_memmove);
            vrott(4);
            gfunc_call(3);
        }

    } else if (ft & VT_BITFIELD) {
        /* bitfield store handling */

        /* save lvalue as expression result (example: s.b = s.a = n;) */
        vdup(), vtop[-1] = vtop[-2];

        bit_pos = BIT_POS(ft);
        bit_size = BIT_SIZE(ft);
        /* remove bit field info to avoid loops */
        vtop[-1].type.t = ft & ~VT_STRUCT_MASK;

        if (dbt == VT_BOOL) {
            gen_cast(&vtop[-1].type);
            vtop[-1].type.t = (vtop[-1].type.t & ~VT_BTYPE) | (VT_BYTE | VT_UNSIGNED);
        }
        r = adjust_bf(vtop - 1, bit_pos, bit_size);
        if (dbt != VT_BOOL) {
            gen_cast(&vtop[-1].type);
            dbt = vtop[-1].type.t & VT_BTYPE;
        }
        if (r == VT_STRUCT) {
            store_packed_bf(bit_pos, bit_size);
        } else {
            unsigned long long mask = (1ULL << bit_size) - 1;
            if (dbt != VT_BOOL) {
                /* mask source */
                if (dbt == VT_LLONG)
                    vpushll(mask);
                else
                    vpushi((unsigned)mask);
                gen_op('&');
            }
            /* shift source */
            vpushi(bit_pos);
            gen_op(TOK_SHL);
            vswap();
            /* duplicate destination */
            vdup();
            vrott(3);
            /* load destination, mask and or with source */
            if (dbt == VT_LLONG)
                vpushll(~(mask << bit_pos));
            else
                vpushi(~((unsigned)mask << bit_pos));
            gen_op('&');
            gen_op('|');
            /* store result */
            vstore();
            /* ... and discard */
            vpop();
        }
    } else if (dbt == VT_VOID) {
        --vtop;
    } else {
            /* optimize char/short casts */
            delayed_cast = 0;
            if ((dbt == VT_BYTE || dbt == VT_SHORT)
                && is_integer_btype(sbt)
                ) {
                if ((vtop->r & VT_MUSTCAST)
                    && btype_size(dbt) > btype_size(sbt)
                    )
                    force_charshort_cast();
                delayed_cast = 1;
            } else {
                gen_cast(&vtop[-1].type);
            }

#ifdef PECC_REGVARS
            rv_unbase(vtop - 1); /* pecc: register variable bases (OPTI_REGVARS) */
#endif
            gv(RC_TYPE(dbt)); /* generate value */

            if (delayed_cast) {
                vtop->r |= BFVAL(VT_MUSTCAST, (sbt == VT_LLONG) + 1);
                //pecc_warning("deley cast %x -> %x", sbt, dbt);
                vtop->type.t = ft & VT_TYPE;
            }

            /* if lvalue was saved on stack, must read it */
            if ((vtop[-1].r & VT_VALMASK) == VT_LLOCAL) {
                SValue sv;
                r = get_reg(RC_INT);
                sv.type.t = VT_PTRDIFF_T;
                sv.r = VT_LOCAL | VT_LVAL;
                sv.c.i = vtop[-1].c.i;
                sv.sym = NULL;
                load(r, &sv);
                vtop[-1].r = r | VT_LVAL;
            }

            r = vtop->r & VT_VALMASK;
            /* two word case handling :
               store second register at word + 4 (or +8 for x86-64)  */
            if (USING_TWO_WORDS(dbt)) {
                int load_type = (dbt == VT_QFLOAT) ? VT_DOUBLE : VT_PTRDIFF_T;
                vtop[-1].type.t = load_type;
                store(r, vtop - 1);
                vswap();
                incr_offset(PTR_SIZE);
                vswap();
                /* XXX: it works because r2 is spilled last ! */
                store(vtop->r2, vtop - 1);
            } else {
                /* single word */
#ifdef PECC_REGVARS
                /* pecc: x = x op y as op on x's register (OPTI_INPLACE) */
                if (!opt_inplace_store(r, vtop - 1))
#endif
                store(r, vtop - 1);
            }
        vswap();
        vtop--; /* NOT vpop() because on x86 it would flush the fp stack */
    }
}

/* -fcheck-undefined and -fcheck-overflow (PECC-RELIABILITY.md
   CR8): the operators of the source go through ub_op(), which puts a check
   before gen_op()'s code; what pecc generates for itself (an address, a
   bit-field's shifts) calls gen_op() and is never checked. Where no code is
   generated (a constant expression, sizeof, dead code) nothing is, but in
   OPTI_REGVARS' pass 1, which has to see the call (rv_call).

   The operands are converted as gen_op() converts them, each loaded once,
   and saved in the frame with every other register the value stack holds
   (save_regs, as before the jump of a ?:): the check and then the operation
   read them there, and the failing way, a call that never returns, changes
   nothing that the way past it reads. The values are temporaries of
   save_reg(), which the IR makes values again.

   Not checked: a shift count of type __int128; overflow in __int128 and
   _BitInt, of an address made an integer (it stays a constant), and of a
   64-bit multiplication by a variable on arm64 (no __int128 there). */
#define UB_ON(sw) (pecc_state->sw && !(nocode_wanted & ~RV_SCAN_WANTED))

/* the file's name in .rodata: one for the checks that follow each other */
static struct { Section *sec; unsigned long at; char name[1024]; } ub_file;

static void ub_file_begin(void)
{
    ub_file.sec = NULL;
}

static int ub_const(SValue *sv)
{
    return (sv->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
}

/* the number of bits n of an integer's size: -2^n <= sv < 2^n by its type,
   -2^n < sv < 2^n for a constant */
static int ub_bits(SValue *sv)
{
    int t = sv->type.t, n;

    if (ub_const(sv)) {
        uint64_t v = value64(sv->c.i, t);
        if (v >> 63 && (t & (VT_BTYPE | VT_UNSIGNED)) != (VT_LLONG | VT_UNSIGNED))
            v = -v;
        for (n = 0; v; v >>= 1)
            n++;
        return n;
    }
    if (sv->r == VT_CMP || (t & VT_BTYPE) == VT_BOOL)
        return 1;
    n = (t & VT_BITFIELD) ? BIT_SIZE(t) : 0; /* (64 bits: 0) */
    if (!n)
        n = 8 * btype_size(t & VT_BTYPE);
    return n - !(t & VT_UNSIGNED);
}

/* the check failed: func(file, line, a, k) or func(file, line, a, b, k),
   which does not return; a and b as long long */
static void ub_fail(const char *func, int line, SValue *a, SValue *b, int k)
{
    SValue x = *a, y = *(b ? b : a);

    vpush_helper_func(tok_alloc_const(func));
    if (nocode_wanted) {
        vpushi(0);
        vtop->type = char_pointer_type;
    } else {
        unsigned long n = strlen(file->filename) + 1;
        if (!ub_file.sec || strcmp(ub_file.name, file->filename)) {
            ub_file.sec = merge_section(pecc_state, 1, 1);
            ub_file.at = section_add(ub_file.sec, n, 1);
            memcpy(ub_file.sec->data + ub_file.at, file->filename, n);
            pstrcpy(ub_file.name, sizeof ub_file.name, file->filename);
        }
        vpush_ref(&char_pointer_type, ub_file.sec, ub_file.at, n);
    }
    vpushi(line);
    vpushv(&x);
    gen_cast_s(VT_LLONG);
    if (b) {
        vpushv(&y);
        gen_cast_s(VT_LLONG);
    }
    vpushi(k);
    ir_ncalls_at = ir_ncalls;
    gfunc_call(b ? 5 : 4);
    ir_call_noret();
    CODE_OFF();
}

/* vtop, an integer, converted to type t, loaded (once) if no constant */
static void ub_load(int t)
{
    gen_cast_s(t);
    if (!ub_const(vtop)) {
        gv(RC_INT);
        vtop->type.t &= ~VT_QUAL;
    }
}

/* a shift, its operands at vtop[-1] and vtop: the count is below the width
   of the left operand's promoted type (a _BitInt's own N) */
static void ub_shift(int line)
{
    int t1 = vtop[-1].type.t, t2 = vtop->type.t, bt = t1 & VT_BTYPE, n, w, t;
    SValue c;

    w = IS_BITINT(t1) ? BITINT_WIDTH(t1) : bt == VT_QLONG ? 128 : bt == VT_LLONG ? 64 : 32;
    if ((t2 & VT_BTYPE) == VT_QLONG)
        return;
    if (ub_const(vtop)) {
        if (value64(vtop->c.i, t2) >= (uint64_t)w)
            ub_fail("__pecc_shift_fail", line, vtop, NULL, w);
        return;
    }
    if (vtop->r == VT_CMP || (t2 & VT_BTYPE) == VT_BOOL)
        return; /* 0 or 1 */
    if ((t2 & VT_UNSIGNED) && !IS_BITINT(t2) && (n = ub_bits(vtop)) < 8 && 1 << n <= w)
        return; /* a bit-field of few bits */
    ub_load(IS_BITINT(t2) ? bitint_mtype(t2)
            : ((t2 & VT_BTYPE) == VT_LLONG ? VT_LLONG : VT_INT) | (t2 & VT_UNSIGNED));
    save_regs(0);
    c = *vtop;
    vpushv(&c);
    vtop->type.t |= VT_UNSIGNED; /* (a negative one is huge) */
    vpushi(w);
    gen_op(TOK_LT);
    vtop->expect = 1;
    t = gvtst(0, 0);
    ub_fail("__pecc_shift_fail", line, &c, NULL, w);
    gsym(t);
}

/* whether a op b, constants, is no value from min to max */
static int ub_const_over(int op, int64_t a, int64_t b, int64_t min, int64_t max)
{
    uint64_t x, y, lim;

    if (op == '+')
        return b > 0 ? a > max - b : a < min - b;
    if (op == '-')
        return b < 0 ? a > max + b : a < min + b;
    x = a < 0 ? -(uint64_t)a : a, y = b < 0 ? -(uint64_t)b : b;
    lim = (uint64_t)max + ((a < 0) != (b < 0));
    return x && y > lim / x;
}

/* the values v for which v op c (swapped: c op v) is from *lo to *hi, which
   the caller has set to the type's */
static void ub_range(int op, int swapped, int64_t c, int64_t *lo, int64_t *hi)
{
    int64_t min = *lo, max = *hi;

    if (op == '+') {
        if (c > 0)
            *hi = max - c;
        else
            *lo = min - c;
    } else if (op == '-' && swapped) {
        if (c >= 0)
            *lo = c - max;
        else
            *hi = c - min;
    } else if (op == '-') {
        if (c > 0)
            *lo = min + c;
        else
            *hi = max + c;
    } else if (c == -1) {
        *lo = -max;
    } else if (c > 0) {
        *lo = min / c, *hi = max / c;
    } else if (c < 0) {
        *lo = max / c, *hi = min / c;
    }
}

/* +, - or * (TOK_NEG: vtop negated, 0 at vtop[-1]) of a signed type of
   int's rank or above: the exact result is a value of the type */
static void ub_overflow(int op, int line)
{
    int kind = op == TOK_NEG ? 'n' : op, t, n1, n2, w, c1, c2, over = 0;
    int64_t min, max, lo, hi;
    CType type;
    SValue a, b, v;

    if (op == TOK_NEG)
        op = '-';
    if ((vtop[-1].r & (VT_VALMASK | VT_LVAL | VT_SYM)) == (VT_CONST | VT_SYM)
        || (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == (VT_CONST | VT_SYM)
        || !combine_types(&type, vtop - 1, vtop, op))
        return;
    t = type.t;
    if ((t & VT_UNSIGNED) || IS_BITINT(t) || ((t & VT_BTYPE) != VT_INT && (t & VT_BTYPE) != VT_LLONG))
        return;
    w = (t & VT_BTYPE) == VT_LLONG ? 63 : 31;
    max = (int64_t)(((uint64_t)1 << w) - 1), min = -max - 1;
    c1 = ub_const(vtop - 1), c2 = ub_const(vtop);
    if (!(c1 && c2)) {
        /* operands too small for it (chars, shorts, small constants) */
        n1 = ub_bits(vtop - 1), n2 = ub_bits(vtop);
        if (op != '*' ? n1 < w && n2 < w
            : n1 + n2 < w || (n1 + n2 == w && (c1 || c2 || ((vtop[-1].type.t | vtop->type.t) & VT_UNSIGNED))))
            return;
    }
    vswap();
    ub_load(t);
    vswap();
    ub_load(t);
    save_regs(0);
    a = vtop[-1], b = *vtop;
    if (w == 63)
        kind |= 256;
    if (c1 && c2) {
        if (ub_const_over(op, value64(a.c.i, t), value64(b.c.i, t), min, max))
            ub_fail("__pecc_overflow_fail", line, &a, &b, kind);
        return;
    }
    t &= VT_BTYPE;
    if (c1 || c2) {
        /* one is a constant: a range of the other */
        lo = min, hi = max;
        ub_range(op, c1, value64(c1 ? a.c.i : b.c.i, t), &lo, &hi);
        if (lo == min && hi == max)
            return;
        v = c1 ? b : a;
        vpushv(&v);
        if (lo == min || hi == max) {
            vpush64(t, lo == min ? hi : lo);
            gen_op(lo == min ? TOK_LE : TOK_GE);
        } else {
            /* (unsigned)(v - lo) <= hi - lo */
            vtop->type.t |= VT_UNSIGNED;
            vpush64(t | VT_UNSIGNED, value64(lo, t | VT_UNSIGNED));
            gen_op('-');
            vpush64(t | VT_UNSIGNED, value64((uint64_t)hi - lo, t | VT_UNSIGNED));
            gen_op(TOK_LE);
        }
    } else if (t == VT_INT || op == '*') {
        /* the exact value in a type twice as wide, less min: its high half
           is 0 */
        int wt = VT_LLONG;
        if (t == VT_LLONG) {
#ifdef PECC_TARGET_X86_64
            wt = VT_QLONG;
#else
            return;
#endif
        }
        vpushv(&a);
        gen_cast_s(wt);
        vpushv(&b);
        gen_cast_s(wt);
        gen_op(op);
        vpushll(min);
        gen_op('-');
        vtop->type.t |= VT_UNSIGNED;
        vpushi(w + 1);
        gen_op(TOK_SAR);
        gen_cast_s(VT_LLONG | VT_UNSIGNED);
        over = 1;
    } else {
        /* r = a op b wraps: its sign is not a's, which b's (for -, ~b's) is */
        vpushv(&a);
        vpushv(&b);
        gen_op(op);
        vpushv(&a);
        gen_op('^');
        vpushv(&b);
        if (op == '+') {
            vpushv(&a);
            vpushv(&b);
            gen_op(op);
        } else {
            vpushv(&a);
        }
        gen_op('^');
        gen_op('&');
        vpushi(0);
        gen_op(TOK_LT);
        over = 1;
    }
    vtop->expect = 1 + over;
    t = gvtst(over, 0);
    ub_fail("__pecc_overflow_fail", line, &a, &b, kind);
    gsym(t);
}

/* gen_op(op) for an operator of the source at line (TOK_NEG: unary minus,
   0 pushed below its operand) */
static void ub_op(int op, int line)
{
    if (is_integer_btype(vtop[-1].type.t & VT_BTYPE) && is_integer_btype(vtop->type.t & VT_BTYPE)) {
        if (op == TOK_SHL || op == TOK_SAR) {
            if (UB_ON(check_undefined))
                ub_shift(line);
        } else if ((op == '+' || op == '-' || op == '*' || op == TOK_NEG) && UB_ON(check_overflow)) {
            ub_overflow(op, line);
        }
    }
    gen_op(op == TOK_NEG ? '-' : op);
}

/* post defines POST/PRE add. c is the token ++ or -- */
ST_FUNC void inc(int post, int c)
{
    int bt = vtop->type.t & VT_BTYPE;
    /* (-fcheck-overflow: a char or short is computed in int, a pointer is
       not checked) */
    int checked = pecc_state->check_overflow && (bt == VT_INT || bt == VT_LLONG) && !(vtop->type.t & VT_UNSIGNED);

    test_lvalue();
    if (IS_VECTOR(vtop->type.t)) {
        vec_inc(post, c); /* pecc, peccvec.c */
        return;
    }
#ifdef PECC_REGVARS
    /* pecc: x++ as add on x's register (OPTI_INPLACE) */
    if (post && !checked && opt_inplace_inc(c - TOK_MID))
        return;
#endif
    vdup(); /* save lvalue */
    if (post) {
        gv_dup(); /* duplicate value */
        vrotb(3);
        vrotb(3);
    }
    /* add constant */
    if (checked) {
        vpushi(1);
        ub_op(c > TOK_MID ? '+' : '-', file->line_num);
    } else {
        vpushi(c - TOK_MID);
        gen_op('+');
    }
    vstore(); /* store value */
    if (post)
        vpop(); /* if post op, return saved value */
}

/* the element type of a string literal token */
static int str_tok_type(int t)
{
    switch (t) {
    case TOK_LSTR:
        return VT_INT;
    case TOK_U8STR: return VT_BYTE | VT_UNSIGNED | VT_DEFSIGN; /* C23 char8_t */
    case TOK_U16STR: return VT_SHORT | VT_UNSIGNED; /* char16_t */
    case TOK_U32STR: return VT_INT | VT_UNSIGNED; /* char32_t */
    }
    return char_type.t;
}

/* adjacent string literals become one token (C11 6.4.5p5): the
   unprefixed ones take the others' prefix (their UTF-8 decoded); different
   prefixes are an error. The token after them is read again. */
static void str_merge(void)
{
    CString *pieces = &str_pieces, *merged = &str_merged;
    int kind = TOK_STR, n = 0, t, size, i, len;
    unsigned char *q;
    CString raw;

    cstr_reset(pieces);
    cstr_new(&raw);
    while (TOK_IS_STR(tok)) {
        if (tok != TOK_STR) {
            if (kind != TOK_STR && kind != tok)
                pecc_error("concatenation of string literals with different prefixes");
            kind = tok;
        }
        /* an unprefixed piece: its source, if next() kept it (t = -1) */
        t = tok;
        len = tokc.str.size;
        if (tok == TOK_STR && str_tok_source(&raw))
            t = -1, len = raw.size, tokc.str.data = raw.data;
        cstr_cat(pieces, (char *)&t, sizeof(int));
        cstr_cat(pieces, (char *)&len, sizeof(int));
        cstr_cat(pieces, tokc.str.data, len);
        n++;
        next();
    }
    cstr_free(&raw);
    size = str_tok_size(kind);
    cstr_reset(merged);
    for (q = (unsigned char *)pieces->data; n--; q += 2 * sizeof(int) + len) {
        memcpy(&t, q, sizeof(int));
        memcpy(&len, q + sizeof(int), sizeof(int));
        if (t == -1) {
            /* source of an unprefixed piece: read as of this kind */
            CString s;
            cstr_new(&s);
            str_reparse(&s, (char *)q + 2 * sizeof(int), size);
            if (s.size > size)
                cstr_cat(merged, s.data, s.size - size);
            cstr_free(&s);
            continue;
        }
        if (t == kind || size == 1) {
            i = len - str_tok_size(t);
            if (i > 0) /* (cstr_cat takes 0 for "up to the nul") */
                cstr_cat(merged, (char *)q + 2 * sizeof(int), i);
            continue;
        }
        /* a narrow literal in a wide one: its UTF-8 as code points */
        for (i = 0; i < len - 1; ) {
            unsigned char *b = q + 2 * sizeof(int) + i;
            int c = b[0], k = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
            if (k)
                c &= 0x3F >> k;
            for (i++; k-- && i < len - 1; i++)
                c = c << 6 | (q[2 * sizeof(int) + i] & 0x3F);
            cstr_ucat(merged, c, size);
        }
    }
    cstr_ucat(merged, 0, size);
    unget_tok(kind);
    tokc.str.size = merged->size;
    tokc.str.data = merged->data;
}

ST_FUNC CString* parse_mult_str (const char *msg)
{
    /* read the string */
    if (tok != TOK_STR)
        expect(msg);
    cstr_reset(&initstr);
    while (tok == TOK_STR) {
        /* XXX: add \0 handling too ? */
        cstr_cat(&initstr, tokc.str.data, -1);
        next();
    }
    cstr_ccat(&initstr, '\0');
    return &initstr;
}

/* If I is >= 1 and a power of two, returns log2(i)+1.
   If I is 0 returns 0.  */
ST_FUNC int exact_log2p1(int i)
{
  int ret;
  if (!i)
    return 0;
  for (ret = 1; i >= 1 << 8; ret += 8)
    i >>= 8;
  if (i >= 1 << 4)
    ret += 4, i >>= 4;
  if (i >= 1 << 2)
    ret += 2, i >>= 2;
  if (i >= 1 << 1)
    ret++;
  return ret;
}

/* Parse __attribute__((...)) GNUC extension. */
/* one GNU attribute, its name 't' read: 0 if pecc does not know it */
/* constructor(N), destructor(N): N from 0 to 65535, as gcc (0-100 are
 * the implementation's: warned); the function goes to .init_array.N
 * (.fini_array.N), N in five digits, which a linker sorts
 * (ld's SORT_BY_INIT_PRIORITY). */
static unsigned int ctor_priority(void)
{
    next();
    int n = expr_const();
    if (n < 0 || n > 65535)
        pecc_error("constructor priorities are from 0 to 65535");
    if (n <= 100)
        pecc_warning("constructor priorities from 0 to 100 are reserved for the implementation");
    skip(')');
    return (unsigned int)n + 1;
}

static void ctor_prio_note(int v, const AttributeDef *ad)
{
    if (!ad->ctor_prio && !ad->dtor_prio)
        return;
    ctor_prios = pecc_realloc(ctor_prios, (nb_ctor_prios + 1) * sizeof(*ctor_prios));
    ctor_prios[nb_ctor_prios++] = (struct ctor_prio){ v, ad->ctor_prio, ad->dtor_prio };
}

static void ctor_array(const char *sec, int v, int ctor, int c)
{
    char name[32];
    for (int i = nb_ctor_prios; i-- > 0;) {
        unsigned int p = ctor ? ctor_prios[i].ctor : ctor_prios[i].dtor;
        if (ctor_prios[i].v == v && p) {
            snprintf(name, sizeof(name), "%s.%05u", sec, p - 1);
            add_array(pecc_state, name, c);
            return;
        }
    }
    add_array(pecc_state, sec, c);
}

/* pecc: the GNU attributes attribute_one reads, each spelling, and
   whether pecc keeps its meaning (1) or reads it and does nothing that
   gcc would (0): __has_attribute's and __has_c_attribute(gnu::...)'s
   answer (gen_has_attribute); every other name is ignored with a warning.
   Kept where pecc does nothing because nothing is to be done: unused and
   fallthrough (pecc warns of neither), may_alias (pecc assumes nothing
   from types about aliasing), noclone and noipa (pecc clones no function
   and knows nothing of a callee but by inlining it, which they stop).
   Not kept: format (no checking), const and pure (no call removed or
   moved), nodebug (gcc has none; pecc's leaves a struct's type out of the
   debug information only), cdecl and stdcall (one convention on x86_64
   and arm64), dllexport, dllimport and nodecorate (Windows' PE) */
static const struct { int t; unsigned char kept; } gnu_attrs[] = {
    { TOK_SECTION1, 1 }, { TOK_SECTION2, 1 }, { TOK_ALIGNED1, 1 }, { TOK_ALIGNED2, 1 },
    { TOK_PACKED1, 1 }, { TOK_PACKED2, 1 }, { TOK_WEAK1, 1 }, { TOK_WEAK2, 1 },
    { TOK_ALIAS1, 1 }, { TOK_ALIAS2, 1 }, { TOK_VISIBILITY1, 1 }, { TOK_VISIBILITY2, 1 },
    { TOK_CLEANUP1, 1 }, { TOK_CLEANUP2, 1 }, { TOK_CONSTRUCTOR1, 1 }, { TOK_CONSTRUCTOR2, 1 },
    { TOK_DESTRUCTOR1, 1 }, { TOK_DESTRUCTOR2, 1 },
    { TOK_ALWAYS_INLINE1, 1 }, { TOK_ALWAYS_INLINE2, 1 }, { TOK_NOINLINE, 1 }, { TOK_NOINLINE2, 1 },
    { TOK_NOCLONE1, 1 }, { TOK_NOCLONE2, 1 }, { TOK_NOIPA1, 1 }, { TOK_NOIPA2, 1 },
    { TOK_USED1, 1 }, { TOK_USED2, 1 }, { TOK_UNUSED1, 1 }, { TOK_UNUSED2, 1 },
    { TOK_FALLTHROUGH1, 1 }, { TOK_FALLTHROUGH2, 1 },
    { TOK_NORETURN1, 1 }, { TOK_NORETURN2, 1 }, { TOK_RETURNS_TWICE1, 1 }, { TOK_RETURNS_TWICE2, 1 },
    { TOK_NO_STACK_PROTECTOR1, 1 }, { TOK_NO_STACK_PROTECTOR2, 1 },
    { TOK_STACK_PROTECT1, 1 }, { TOK_STACK_PROTECT2, 1 },
    { TOK_MODE, 1 }, { TOK_MODE2, 1 }, { TOK_VECTOR_SIZE1, 1 }, { TOK_VECTOR_SIZE2, 1 },
    { TOK_MAY_ALIAS1, 1 }, { TOK_MAY_ALIAS2, 1 },
#ifdef PECC_TARGET_X86_64
    { TOK_TARGET1, 1 }, { TOK_TARGET2, 1 }, { TOK_TARGET_CLONES1, 1 }, { TOK_TARGET_CLONES2, 1 },
    { TOK_MUSTTAIL1, 1 }, { TOK_MUSTTAIL2, 1 }, { TOK_PRESERVE_NONE1, 1 }, { TOK_PRESERVE_NONE2, 1 },
#else
    { TOK_TARGET1, 0 }, { TOK_TARGET2, 0 }, { TOK_TARGET_CLONES1, 0 }, { TOK_TARGET_CLONES2, 0 },
    { TOK_MUSTTAIL1, 0 }, { TOK_MUSTTAIL2, 0 }, { TOK_PRESERVE_NONE1, 0 }, { TOK_PRESERVE_NONE2, 0 },
#endif
    { TOK_FORMAT1, 0 }, { TOK_FORMAT2, 0 }, { TOK_CONST1, 0 }, { TOK_CONST2, 0 }, { TOK_CONST3, 0 },
    { TOK_PURE1, 0 }, { TOK_PURE2, 0 }, { TOK_NODEBUG1, 0 }, { TOK_NODEBUG2, 0 },
    { TOK_CDECL1, 0 }, { TOK_CDECL2, 0 }, { TOK_CDECL3, 0 },
    { TOK_STDCALL1, 0 }, { TOK_STDCALL2, 0 }, { TOK_STDCALL3, 0 },
    { TOK_DLLEXPORT, 0 }, { TOK_DLLIMPORT, 0 }, { TOK_NODECORATE, 0 },
};

/* the entry of t in gnu_attrs, -1 if none */
static int gnu_attr_find(int t)
{
    int i;
    for (i = 0; i < (int)(sizeof gnu_attrs / sizeof *gnu_attrs); i++)
        if (gnu_attrs[i].t == t)
            return i;
    return -1;
}

/* pecc: __has_attribute(t) (peccpp.c): 1 for a GNU attribute pecc
   keeps the meaning of (gnu_attrs), else 0 */
ST_FUNC int gen_has_attribute(int t)
{
    int i = gnu_attr_find(t);
    return i >= 0 && gnu_attrs[i].kept;
}

/* pecc: musttail was read (attribute_one); the statement after
   the attributes must be a return of a call (block) */
static int musttail_seen;
/* unary's next operand is a musttail return's (unary: its call that ends
   the statement is the jump); the jump was made */
static int tail_want, tail_made;
static Sym *tail_func; /* the function compiled (gen_function) */

/* clang's rule for musttail: the callee's type is the caller's, the same
   result and parameters, the same convention, no variadic or unprototyped
   function, the result not in memory (the caller's own place for it would
   be gone); x86_64-gen.c refuses an argument on the stack */
static void musttail_check(Sym *s, int ret_nregs)
{
    Sym *c = tail_func->type.ref, *a, *b;
    int n;

    if (s->f.func_call != c->f.func_call)
        pecc_error("'musttail': the callee's calling convention is not the caller's (preserve_none)");
    if (s->f.func_type != FUNC_NEW || c->f.func_type != FUNC_NEW)
        pecc_error("'musttail': %s is variadic or unprototyped",
                   s->f.func_type != FUNC_NEW ? "the callee" : "the caller");
    if (!is_compatible_unqualified_types(&s->type, &c->type))
        pecc_error("'musttail': the callee's result type is not the caller's");
    for (a = s->next, b = c->next, n = 1; a && b; a = a->next, b = b->next, n++)
        if (!is_compatible_unqualified_types(&a->type, &b->type))
            pecc_error("'musttail': the callee's parameter %d has another type than the caller's", n);
    if (a || b)
        pecc_error("'musttail': the callee has %s parameters than the caller", a ? "more" : "fewer");
    if (ret_nregs <= 0)
        pecc_error("'musttail': a result returned in memory (a struct of more than 16 bytes)");
    if (cur_scope->cl.s != root_scope->cl.s)
        pecc_error("'musttail': a cleanup would run after the call");
}

/* block(): return f(args); after musttail: the call (unary) is a jump,
   nothing after it runs */
static void musttail_return(void)
{
    if (tok == ';')
        pecc_error("'musttail' needs a return of a call");
    tail_made = 0;
    tail_want = 1;
    unary();
    tail_want = 0;
    if (!tail_made || tok != ';')
        pecc_error("'musttail': the return value is not the result of a call");
    vtop--;
    skip(';');
    CODE_OFF();
}

static int attribute_one(AttributeDef *ad, int t)
{
    int n;
    char *astr;

        switch (t) {
        case TOK_CLEANUP1:
        case TOK_CLEANUP2:
        {
            Sym *s;

            skip('(');
            s = sym_find(tok);
            if (!s) {
                RV_SCAN_STOP();
                pecc_warning_c(warn_implicit_function_declaration)(
                    "implicit declaration of function '%s'", get_tok_str(tok, &tokc));
                s = external_global_sym(tok, &func_old_type);
            } else if ((s->type.t & VT_BTYPE) != VT_FUNC)
                pecc_error("'%s' is not declared as function", get_tok_str(tok, &tokc));
            ad->cleanup_func = s;
            next();
            skip(')');
            break;
        }
        case TOK_CONSTRUCTOR1:
        case TOK_CONSTRUCTOR2:
            ad->f.func_ctor = 1;
            if (tok == '(')
                ad->ctor_prio = ctor_priority();
            break;
        case TOK_DESTRUCTOR1:
        case TOK_DESTRUCTOR2:
            ad->f.func_dtor = 1;
            if (tok == '(')
                ad->dtor_prio = ctor_priority();
            break;
        case TOK_ALWAYS_INLINE1:
        case TOK_ALWAYS_INLINE2:
            ad->f.func_alwinl = 1;
            break;
        case TOK_SECTION1:
        case TOK_SECTION2:
            skip('(');
            astr = parse_mult_str("section name")->data;
            n = pecc_state->nb_sections;
            ad->section = find_section(pecc_state, astr);
            ad->new_section = n < pecc_state->nb_sections;
            skip(')');
            break;
        case TOK_ALIAS1:
        case TOK_ALIAS2:
            skip('(');
            astr = parse_mult_str("alias(\"target\")")->data;
            /* save string as token, for later */
            ad->alias_target = tok_alloc_const(astr);
            skip(')');
            break;
        case TOK_VISIBILITY1:
        case TOK_VISIBILITY2:
            skip('(');
            astr = parse_mult_str("visibility(\"default|hidden|internal|protected\")")->data;
            if (!strcmp (astr, "default"))
                ad->a.visibility = STV_DEFAULT;
            else if (!strcmp (astr, "hidden"))
                ad->a.visibility = STV_HIDDEN;
            else if (!strcmp (astr, "internal"))
                ad->a.visibility = STV_INTERNAL;
            else if (!strcmp (astr, "protected"))
                ad->a.visibility = STV_PROTECTED;
            else
                expect("visibility(\"default|hidden|internal|protected\")");
            skip(')');
            break;
        case TOK_ALIGNED1:
        case TOK_ALIGNED2:
            if (tok == '(') {
                next();
                n = expr_const();
                if (n <= 0 || (n & (n - 1)) != 0)
                    pecc_error("alignment must be a positive power of two");
                skip(')');
            } else {
                n = MAX_ALIGN;
            }
            ad->a.aligned = exact_log2p1(n);
            if (n != 1 << (ad->a.aligned - 1))
              pecc_error("alignment of %d is larger than implemented", n);
            break;
        case TOK_PACKED1:
        case TOK_PACKED2:
            ad->a.packed = 1;
            break;
        case TOK_WEAK1:
        case TOK_WEAK2:
            ad->a.weak = 1;
            break;
        case TOK_NODEBUG1:
        case TOK_NODEBUG2:
            ad->a.nodebug = 1;
            break;
        case TOK_USED1:
        case TOK_USED2:
            /* pecc: a static inline function is emitted though
               nothing calls it (gen_inline_functions); every other
               function and object is */
            ad->f.func_used = 1;
            break;
        case TOK_UNUSED1:
        case TOK_UNUSED2:
        case TOK_FALLTHROUGH1: /* pecc: a statement's */
        case TOK_FALLTHROUGH2:
            /* pecc warns of neither an unused object nor a case falling
               through */
            break;
        case TOK_CONST1:
        case TOK_CONST2:
        case TOK_CONST3:
        case TOK_PURE1:
        case TOK_PURE2:
            /* ignored */
            break;
        case TOK_NOINLINE:
        case TOK_NOINLINE2:
        case TOK_NOCLONE1:
        case TOK_NOCLONE2:
        case TOK_NOIPA1:
        case TOK_NOIPA2:
            /* pecc: no expansion of a call (OPTI_INLINE) */
            ad->f.func_noinl = 1;
            break;
        case TOK_FORMAT1:
        case TOK_FORMAT2:
            /* ignored */
            goto skip_param;
        case TOK_NORETURN1:
        case TOK_NORETURN2:
            ad->f.func_noreturn = 1;
            break;
        case TOK_RETURNS_TWICE1:
        case TOK_RETURNS_TWICE2:
            ad->f.func_rtwice = 1; /* (pecc: OPTI_REGVARS) */
            break;
        case TOK_NO_STACK_PROTECTOR1: /* pecc: -fstack-protector */
        case TOK_NO_STACK_PROTECTOR2:
            ad->f.func_nossp = 1;
            break;
        case TOK_STACK_PROTECT1:
        case TOK_STACK_PROTECT2:
            ad->f.func_ssp = 1;
            break;
        case TOK_CDECL1:
        case TOK_CDECL2:
        case TOK_CDECL3:
            ad->f.func_call = FUNC_CDECL;
            break;
        case TOK_STDCALL1:
        case TOK_STDCALL2:
        case TOK_STDCALL3:
            ad->f.func_call = FUNC_STDCALL;
            break;
        case TOK_PRESERVE_NONE1: /* pecc: clang's (x86_64-gen.c) */
        case TOK_PRESERVE_NONE2:
#ifdef PECC_TARGET_X86_64
            ad->f.func_call = FUNC_PRESERVE_NONE;
#else
            pecc_error("'preserve_none' is not supported on this target");
#endif
            break;
        case TOK_MUSTTAIL1: /* pecc: a return statement's (block) */
        case TOK_MUSTTAIL2:
#ifdef PECC_TARGET_X86_64
            musttail_seen = 1;
#else
            pecc_error("'musttail' is not supported on this target");
#endif
            break;
        case TOK_MODE:
        case TOK_MODE2: {
            /* QI, HI, SI, DI, TI, word (or __QI__ ...): the integer of that size */
            char m[16];
            const char *s;
            size_t l;
            skip('(');
            s = get_tok_str(tok, NULL);
            while (*s == '_')
                s++;
            pstrcpy(m, sizeof m, s);
            for (l = strlen(m); l > 0 && m[l - 1] == '_'; l--)
                m[l - 1] = 0;
            if (!strcmp(m, "DI"))
                ad->attr_mode = VT_LLONG + 1;
            else if (!strcmp(m, "QI"))
                ad->attr_mode = VT_BYTE + 1;
            else if (!strcmp(m, "HI"))
                ad->attr_mode = VT_SHORT + 1;
            else if (!strcmp(m, "SI") || !strcmp(m, "word"))
                ad->attr_mode = VT_INT + 1;
#ifdef PECC_TARGET_X86_64
            else if (!strcmp(m, "TI"))
                ad->attr_mode = VT_QLONG + 1;   /* __int128 */
#endif
            else
                pecc_warning("__mode__(%s) not supported\n", get_tok_str(tok, NULL));
            next();
            skip(')');
            break;
        }
        /* pecc, track pecc/vec (peccvec.c) */
        case TOK_VECTOR_SIZE1:
        case TOK_VECTOR_SIZE2:
            skip('(');
            n = expr_const();
            if (n <= 0 || n > 0x8000)
                pecc_error("invalid vector_size(%d)", n);
            ad->vector_size = n;
            skip(')');
            break;
        case TOK_MAY_ALIAS1:
        case TOK_MAY_ALIAS2:
            /* pecc assumes nothing from types about aliasing */
            break;
        case TOK_TARGET1:
        case TOK_TARGET2:
            vec_attr_target(ad);
            break;
        case TOK_TARGET_CLONES1:
        case TOK_TARGET_CLONES2:
            vec_attr_clones(ad);
            break;
        case TOK_DLLEXPORT:
            ad->a.dllexport = 1;
            break;
        case TOK_NODECORATE:
            ad->a.nodecorate = 1;
            break;
        case TOK_DLLIMPORT:
            ad->a.dllimport = 1;
            break;
        default:
            /* (gnu_attrs lists only the ones read above) */
            if (gnu_attr_find(t) >= 0)
                pecc_error("internal: attribute '%s' in gnu_attrs is not read", get_tok_str(t, NULL));
            pecc_warning_c(warn_unsupported)("'%s' attribute ignored", get_tok_str(t, NULL));
            skip_parenthesized();
            return 0;
skip_param:
            skip_parenthesized();
            break;
        }
    return 1;
}

/* skip a parenthesized token sequence if there is one */
static void skip_parenthesized(void)
{
    if (tok == '(') {
        int parenthesis = 0;
        do {
            if (tok == '(')
                parenthesis++;
            else if (tok == ')')
                parenthesis--;
            next();
        } while (parenthesis && tok != -1);
    }
}

/* C23 [[attributes]] (tok is '[', the next token is read to see if it is
   a second '['); 1 if there were any. noreturn and _Noreturn make a
   function noreturn; deprecated, fallthrough, maybe_unused, nodiscard,
   unsequenced and reproducible are accepted and do nothing; gnu::name is
   the GNU attribute; other prefix::names are ignored. Before C23 too, as
   in gcc: nothing else in C begins with `[[`. */
static int c23_attributes(AttributeDef *ad)
{
    static const char * const std[] = {
        "deprecated", "fallthrough", "maybe_unused", "nodiscard",
        "unsequenced", "reproducible", "noreturn", "_Noreturn", NULL
    };
    AttributeDef ad_tmp;
    const char *name, *const *p;
    char buf[64];
    int found = 0, t, n;

    if (!ad)
        ad = &ad_tmp;
    while (tok == '[') {
        next();
        if (tok != '[') {
            unget_tok('[');
            break;
        }
        next();
        found = 1;
        while (tok != ']') {
            if (tok == ',') {
                next();
                continue;
            }
            if (tok < TOK_IDENT)
                expect("attribute name");
            t = tok;
            next();
            if (tok == ':') {
                /* prefix::name */
                next();
                skip(':');
                if (tok < TOK_IDENT)
                    expect("attribute name");
                name = get_tok_str(t, NULL);
                t = tok;
                next();
                if (!strcmp(name, "gnu") || !strcmp(name, "__gnu__")
                    || ((!strcmp(name, "clang") || !strcmp(name, "_Clang"))
                        && (t == TOK_MUSTTAIL1 || t == TOK_MUSTTAIL2
                            || t == TOK_PRESERVE_NONE1 || t == TOK_PRESERVE_NONE2)))
                    attribute_one(ad, t); /* (clang's two: pecc) */
                else
                    skip_parenthesized();
                continue;
            }
            /* __name__ is name */
            name = get_tok_str(t, NULL);
            n = strlen(name);
            if (n > 4 && !strncmp(name, "__", 2) && !strcmp(name + n - 2, "__")) {
                snprintf(buf, sizeof buf, "%.*s", n - 4, name + 2);
                name = buf;
            }
            for (p = std; *p && strcmp(*p, name); p++)
                ;
            if (!*p)
                pecc_warning("attribute '%s' ignored", name);
            else if (p - std >= 6)
                ad->f.func_noreturn = 1;
            skip_parenthesized();
        }
        next();
        skip(']');
    }
    return found;
}

#if defined PECC_TARGET_ARM64
/* __builtin_va_start(ap) or (ap, last): the target needs ap only (C23
   va_start takes one argument and does not evaluate any other) */
static void parse_va_start(void)
{
    next();
    skip('(');
    expr_eq();
    if (tok == ',') {
        next();
        nocode_wanted++;
        expr_eq();
        nocode_wanted--;
    } else
        vpushi(0);
    skip(')');
}
#endif

static void parse_attribute(AttributeDef *ad)
{
    int t;
    AttributeDef ad_tmp;

redo:
    if (tok != TOK_ATTRIBUTE1 && tok != TOK_ATTRIBUTE2)
        return;
    if (NULL == ad) /* skip over / ignore attributes */
        ad = &ad_tmp;

    next();
    skip('(');
    skip('(');
    while (tok != ')') {
        if (tok < TOK_IDENT)
            expect("attribute name");
        t = tok;
        next();
        attribute_one(ad, t);
        if (tok != ',')
            break;
        next();
    }
    skip(')');
    skip(')');
    goto redo;
}

static Sym * find_field (CType *type, int v, int *cumofs)
{
    Sym *s = type->ref;
    int v1 = v | SYM_FIELD;
    if (!(v & SYM_FIELD)) { /* top-level call */
        if ((type->t & VT_BTYPE) != VT_STRUCT)
            expect("struct or union");
        if (v < TOK_UIDENT)
            expect("field name");
        if (s->c < 0)
            pecc_error("dereferencing incomplete type '%s'",
                get_tok_str(s->v & ~SYM_STRUCT, 0));
    }
    while ((s = s->next) != NULL) {
        if (s->v == v1) {
            *cumofs = s->c;
            return s;
        }
        if ((s->type.t & VT_BTYPE) == VT_STRUCT
          && s->v >= (SYM_FIRST_ANOM | SYM_FIELD)) {
            /* try to find field in anonymous sub-struct/union */
            Sym *ret = find_field (&s->type, v1, cumofs);
            if (ret) {
                *cumofs += s->c;
                return ret;
            }
        }
    }
    if (!(v & SYM_FIELD))
        pecc_error("field not found: %s", get_tok_str(v, NULL));
    return s;
}

static void check_fields (CType *type, int check)
{
    Sym *s = type->ref;

    while ((s = s->next) != NULL) {
        int v = s->v & ~SYM_FIELD;
        if (v < SYM_FIRST_ANOM) {
            TokenSym *ts = table_ident[v - TOK_IDENT];
            if (check && (ts->tok & SYM_FIELD))
                pecc_error("duplicate member '%s'", get_tok_str(v, NULL));
            ts->tok ^= SYM_FIELD;
        } else if ((s->type.t & VT_BTYPE) == VT_STRUCT)
            check_fields (&s->type, check);
    }
}

static void struct_layout(CType *type, AttributeDef *ad)
{
    int size, align, maxalign, offset, c, bit_pos, bit_size;
    int packed, a, bt, prevbt, prev_bit_size;
    int pcc = !pecc_state->ms_bitfields;
    int pragma_pack = *pecc_state->pack_stack_ptr;
    Sym *f;

    maxalign = 1;
    offset = 0;
    c = 0;
    bit_pos = 0;
    prevbt = VT_STRUCT; /* make it never match */
    prev_bit_size = 0;

//#define BF_DEBUG

    for (f = type->ref->next; f; f = f->next) {
        if (f->type.t & VT_BITFIELD)
            bit_size = BIT_SIZE(f->type.t);
        else
            bit_size = -1;
        size = type_size(&f->type, &align);
        a = f->a.aligned ? 1 << (f->a.aligned - 1) : 0;
        packed = 0;

        if (pcc && bit_size == 0) {
            /* in pcc mode, packing does not affect zero-width bitfields */

        } else {
            /* in pcc mode, attribute packed overrides if set. */
            if (pcc && (f->a.packed || ad->a.packed))
                align = packed = 1;

            /* pragma pack overrides align if lesser and packs bitfields always */
            if (pragma_pack) {
                packed = 1;
                if (pragma_pack < align)
                    align = pragma_pack;
                /* in pcc mode pragma pack also overrides individual align */
                if (pcc && pragma_pack < a)
                    a = 0;
            }
        }
        /* some individual align was specified */
        if (a)
            align = a;

        if (type->ref->type.t == VT_UNION) {
            if (pcc && bit_size >= 0)
                size = (bit_size + 7) >> 3;
            offset = 0;
            if (size > c)
                c = size;

        } else if (bit_size < 0) {
            if (pcc)
                c += (bit_pos + 7) >> 3;
            c = (c + align - 1) & -align;
            offset = c;
            if (size > 0)
                c += size;
            bit_pos = 0;
            prevbt = VT_STRUCT;
            prev_bit_size = 0;

        } else {
            /* A bit-field.  Layout is more complicated.  There are two
               options: PCC (GCC) compatible and MS compatible */
            if (pcc) {
                /* In PCC layout a bit-field is placed adjacent to the
                   preceding bit-fields, except if:
                   - it has zero-width
                   - an individual alignment was given
                   - it would overflow its base type container and
                     there is no packing */
                if (bit_size == 0) {
            new_field:
                    c = (c + ((bit_pos + 7) >> 3) + align - 1) & -align;
                    bit_pos = 0;
                } else if (f->a.aligned) {
                    goto new_field;
                } else if (!packed) {
                    int a8 = align * 8;
                    int ofs = ((c * 8 + bit_pos) % a8 + bit_size + a8 - 1) / a8;
                    if (ofs > size / align)
                        goto new_field;
                }

                /* in pcc mode, long long bitfields have type int if they fit */
                if (size == 8 && bit_size <= 32)
                    f->type.t = (f->type.t & ~VT_BTYPE) | VT_INT, size = 4;

                while (bit_pos >= align * 8)
                    c += align, bit_pos -= align * 8;
                offset = c;

                /* In PCC layout named bit-fields influence the alignment
                   of the containing struct using the base types alignment,
                   except for packed fields (which here have correct align).  */
                if (f->v & SYM_FIRST_ANOM
                    // && bit_size // ??? gcc on ARM/rpi does that
                    )
                    align = 1;

            } else {
                bt = f->type.t & VT_BTYPE;
                if ((bit_pos + bit_size > size * 8)
                    || (bit_size > 0) == (bt != prevbt)
                    ) {
                    c = (c + align - 1) & -align;
                    offset = c;
                    bit_pos = 0;
                    /* In MS bitfield mode a bit-field run always uses
                       at least as many bits as the underlying type.
                       To start a new run it's also required that this
                       or the last bit-field had non-zero width.  */
                    if (bit_size || prev_bit_size)
                        c += size;
                }
                /* In MS layout the records alignment is normally
                   influenced by the field, except for a zero-width
                   field at the start of a run (but by further zero-width
                   fields it is again).  */
                if (bit_size == 0 && prevbt != bt)
                    align = 1;
                prevbt = bt;
                prev_bit_size = bit_size;
            }

            f->type.t = (f->type.t & ~(0x3f << VT_STRUCT_SHIFT))
                        | (bit_pos << VT_STRUCT_SHIFT);
            bit_pos += bit_size;
        }
        if (align > maxalign)
            maxalign = align;

#ifdef BF_DEBUG
        printf("set field %s offset %-2d size %-2d align %-2d",
               get_tok_str(f->v & ~SYM_FIELD, NULL), offset, size, align);
        if (f->type.t & VT_BITFIELD) {
            printf(" pos %-2d bits %-2d",
                    BIT_POS(f->type.t),
                    BIT_SIZE(f->type.t)
                    );
        }
        printf("\n");
#endif

        f->c = offset;
        f->r = 0;
    }

    if (pcc)
        c += (bit_pos + 7) >> 3;

    /* store size and alignment */
    a = bt = ad->a.aligned ? 1 << (ad->a.aligned - 1) : 1;
    if (a < maxalign)
        a = maxalign;
    type->ref->r = a;
    if (pragma_pack && pragma_pack < maxalign && 0 == pcc) {
        /* can happen if individual align for some member was given.  In
           this case MSVC ignores maxalign when aligning the size */
        a = pragma_pack;
        if (a < bt)
            a = bt;
    }
    c = (c + a - 1) & -a;
    type->ref->c = c;

#ifdef BF_DEBUG
    printf("struct size %-2d align %-2d\n\n", c, a), fflush(stdout);
#endif

    /* check whether we can access bitfields by their type */
    for (f = type->ref->next; f; f = f->next) {
        int s, px, cx, c0;
        CType t;

        if (0 == (f->type.t & VT_BITFIELD))
            continue;
        f->type.ref = f;
        f->auxtype = -1;
        bit_size = BIT_SIZE(f->type.t);
        if (bit_size == 0)
            continue;
        bit_pos = BIT_POS(f->type.t);
        size = type_size(&f->type, &align);

        if (bit_pos + bit_size <= size * 8 && f->c + size <= c
            )
            continue;

        /* try to access the field using a different type */
        c0 = -1, s = align = 1;
        t.t = VT_BYTE;
        for (;;) {
            px = f->c * 8 + bit_pos;
            cx = (px >> 3) & -align;
            px = px - (cx << 3);
            if (c0 == cx)
                break;
            s = (px + bit_size + 7) >> 3;
            if (s > 4) {
                t.t = VT_LLONG;
            } else if (s > 2) {
                t.t = VT_INT;
            } else if (s > 1) {
                t.t = VT_SHORT;
            } else {
                t.t = VT_BYTE;
            }
            s = type_size(&t, &align);
            c0 = cx;
        }

        if (px + bit_size <= s * 8 && cx + s <= c
            ) {
            /* update offset and bit position */
            f->c = cx;
            bit_pos = px;
            f->type.t = (f->type.t & ~(0x3f << VT_STRUCT_SHIFT))
                        | (bit_pos << VT_STRUCT_SHIFT);
            if (s != size)
                f->auxtype = t.t;
#ifdef BF_DEBUG
            printf("FIX field %s offset %-2d size %-2d align %-2d "
                "pos %-2d bits %-2d\n",
                get_tok_str(f->v & ~SYM_FIELD, NULL),
                cx, s, align, px, bit_size);
#endif
        } else {
            /* fall back to load/store single-byte wise */
            f->auxtype = VT_STRUCT;
#ifdef BF_DEBUG
            printf("FIX field %s : load byte-wise\n",
                 get_tok_str(f->v & ~SYM_FIELD, NULL));
#endif
        }
    }
}

/* Does 'n' fit into integer type 't' ? */
static int in_range(long long n, int t)
{
    unsigned long long m = (1ULL << (btype_size(t & VT_BTYPE) * 8 - 1)) - 1;
    if (t & VT_UNSIGNED)
        return n <= (m << 1) + 1;
    return n >= -(long long)m - 1 && n <= (long long)m;
}

/* the token can start a type name (enum E : type) */
static int type_starts(int t)
{
    Sym *s;
    switch (t) {
    case TOK_CHAR: case TOK_SHORT: case TOK_INT: case TOK_LONG:
    case TOK_SIGNED1: case TOK_SIGNED2: case TOK_SIGNED3: case TOK_UNSIGNED:
    case TOK_BOOL: case TOK_BOOL2: case TOK_BITINT:
    case TOK_CONST1: case TOK_CONST2: case TOK_CONST3:
    case TOK_VOLATILE1: case TOK_VOLATILE2: case TOK_VOLATILE3: case TOK__Atomic:
    case TOK_TYPEOF1: case TOK_TYPEOF2: case TOK_TYPEOF3: case TOK_TYPEOF_UNQUAL:
    case TOK_ENUM: case TOK_ATTRIBUTE1: case TOK_ATTRIBUTE2:
        return 1;
    }
    s = t >= TOK_UIDENT ? sym_find(t) : NULL;
    return s && (s->type.t & VT_TYPEDEF);
}

/* C23: enums with the same tag and the same constants (in any order) */
static int same_enum(Sym *a, Sym *b)
{
    Sym *e1, *e2;
    int n1 = 0, n2 = 0;

    if (!C23 || a->v != b->v || (a->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
        || a->c < 0 || b->c < 0
        || (a->type.t & (VT_BTYPE | VT_UNSIGNED)) != (b->type.t & (VT_BTYPE | VT_UNSIGNED)))
        return 0;
    for (e1 = a->next; e1; e1 = e1->next, n1++) {
        for (e2 = b->next; e2; e2 = e2->next)
            if (e2->v == e1->v)
                break;
        if (!e2 || e2->enum_val != e1->enum_val)
            return 0;
    }
    for (e2 = b->next; e2; e2 = e2->next)
        n2++;
    return n1 == n2;
}

/* C23 _BitInt(N): stored as char, short, int or long long; computed in int
   or long long (its "machine type"), its N bits sign or zero extended */
static int bitint_type(int n, int uns)
{
    return (n <= 8 ? VT_BYTE : n <= 16 ? VT_SHORT : n <= 32 ? VT_INT : VT_LLONG)
        | VT_DEFSIGN | VT_BITINT(n) | (uns ? VT_UNSIGNED : 0);
}

static int bitint_mtype(int t)
{
    return (BITINT_WIDTH(t) <= 32 ? VT_INT : VT_LLONG) | (t & VT_UNSIGNED);
}

/* vtop, in the machine type of _BitInt type t, becomes t: its N bits */
static void bitint_wrap(int t)
{
    int n = BITINT_WIDTH(t), m = n <= 32 ? 32 : 64;

    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
        unsigned long long v = vtop->c.i;
        if (n < 64) {
            v &= (1ULL << n) - 1;
            if (!(t & VT_UNSIGNED) && (v >> (n - 1) & 1))
                v |= ~0ULL << n;
        }
        vtop->c.i = v;
    } else if (n < m) {
        vtop->type.t = m == 32 ? VT_INT : VT_LLONG;
        vpushi(m - n);
        gen_op(TOK_SHL);
        if (t & VT_UNSIGNED)
            vtop->type.t |= VT_UNSIGNED;
        vpushi(m - n);
        gen_op(TOK_SAR);
    }
    vtop->type.t = t & ~VT_QUAL;
    vtop->type.ref = NULL;
}

/* a _BitInt vtop to its machine type, its N bits extended (whatever the
   bits beyond them, as another compiler may have left them) */
static void bitint_to_machine(void)
{
    int t = vtop->type.t, n = BITINT_WIDTH(t);
    CType mt;

    vtop->type.t = t & ~VT_STRUCT_MASK; /* the storage type */
    mt.t = bitint_mtype(t), mt.ref = NULL;
    gen_cast(&mt);
    if (n != 8 * btype_size(t & VT_BTYPE))
        bitint_wrap(t);
    vtop->type = mt;
}

/* the usual arithmetic conversions with a _BitInt: by width, and a standard
   type before a _BitInt of its width; then signedness as for others */
static int bitint_usual(int t1, int t2)
{
    int w[2], b[2], u[2], r[2], i, s, o;
    int t[2];
    t[0] = t1, t[1] = t2;
    for (i = 0; i < 2; i++) {
        b[i] = IS_BITINT(t[i]);
        if (b[i])
            w[i] = BITINT_WIDTH(t[i]), u[i] = !!(t[i] & VT_UNSIGNED);
        else if ((t[i] & VT_BTYPE) == VT_LLONG)
            w[i] = 64, u[i] = !!(t[i] & VT_UNSIGNED);
        else /* promoted to int, or unsigned int */
            w[i] = 32, u[i] = (t[i] & VT_BTYPE) == VT_INT && (t[i] & VT_UNSIGNED)
                && !(t[i] & VT_BITFIELD);
        r[i] = 2 * w[i] + !b[i];
    }
    if (u[0] == u[1])
        i = r[0] >= r[1] ? 0 : 1, s = u[0];
    else {
        o = u[0] ? 0 : 1; /* the unsigned one */
        if (r[o] >= r[!o])
            i = o, s = 1;
        else if (w[!o] > w[o])
            i = !o, s = 0;
        else
            i = !o, s = 1;
    }
    if (b[i])
        return bitint_type(w[i], s);
    return (w[i] == 64 ? (t[i] & (VT_LLONG | VT_LONG)) : VT_INT) | (s ? VT_UNSIGNED : 0);
}

/* C23 tag compatibility: two struct or union definitions with the same
   members (anonymous structs and unions compared member by member) */
static int same_members(Sym *a, Sym *b)
{
    Sym *f1, *f2;

    if (a->c != b->c || a->r != b->r || a->type.t != b->type.t)
        return 0;
    for (f1 = a->next, f2 = b->next; f1 && f2; f1 = f1->next, f2 = f2->next) {
        int anon1 = (f1->v & ~SYM_FIELD) >= SYM_FIRST_ANOM;
        int anon2 = (f2->v & ~SYM_FIELD) >= SYM_FIRST_ANOM;
        if (anon1 != anon2 || (!anon1 && f1->v != f2->v) || f1->c != f2->c
            || ((f1->type.t ^ f2->type.t) & VT_BITFIELD)
            || ((f1->type.t & VT_BITFIELD)
                && (f1->type.t ^ f2->type.t) & VT_STRUCT_MASK))
            return 0;
        if ((f1->type.t & VT_BTYPE) == VT_STRUCT
            && (f1->type.ref->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
            && (f2->type.ref->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM) {
            if (!same_members(f1->type.ref, f2->type.ref))
                return 0;
        } else if (!is_compatible_types(&f1->type, &f2->type))
            return 0;
    }
    return !f1 && !f2;
}

/* enum/struct/union declaration. u is VT_ENUM/VT_STRUCT/VT_UNION */
static void struct_decl(CType *type, int u)
{
    int v, c, size, align, flexible;
    int bit_size, bsize, bt, ut, redef_count = 0;
    Sym *s, *ss, **ps, *redef = NULL, *oe;
    AttributeDef ad, ad1;
    CType type1, btype;

    stack_check();
    memset(&ad, 0, sizeof ad);
    next();
    parse_attribute(&ad);
    c23_attributes(&ad);

    v = 0;
    if (tok >= TOK_IDENT) /* struct/enum tag */
        v = tok, next();

    bt = ut = 0;
    if (u == VT_ENUM) {
        ut = VT_INT;
        if (tok == ':') { /* C2x enum : <type> ... */
            next();
            /* not a type: enum E in "_Generic(x, enum E: 1)" */
            if (!type_starts(tok)) {
                unget_tok(':');
                goto no_enum_type;
            }
            if (!parse_btype(&btype, &ad1, 0)
             || !is_integer_btype(btype.t & VT_BTYPE))
                expect("enum type");
            bt = ut = btype.t & (VT_BTYPE|VT_LONG|VT_UNSIGNED|VT_DEFSIGN);
        }
    no_enum_type: ;
    }

    if (v) {
        /* struct already defined ? return it */
        s = struct_find(v);
        if (s && (s->sym_scope == local_scope || (tok != '{' && tok != ';'))) {
            if (u == s->type.t)
                goto do_decl;
            if (u == VT_ENUM && IS_ENUM(s->type.t)) /* XXX: check integral types */
                goto do_decl;
            pecc_error("redeclaration of '%s'", get_tok_str(v, NULL));
        }
    } else {
        if (tok != '{')
            expect("struct/union/enum name");
        v = anon_sym++;
    }
    /* Record the original enum/struct/union token.  */
    type1.t = u | ut;
    type1.ref = NULL;
    /* we put an undefined size for struct/union */
    s = sym_push(v | SYM_STRUCT, &type1, 0, bt ? 0 : -1);
    s->r = 0; /* default alignment is zero as gcc */
do_decl:
    type->t = s->type.t;
    type->ref = s;

    if (tok == '{') {
#ifdef PECC_REGVARS
        /* a tag of the parameters' scope completed in the body: pass 2
           must find it as -O0 does, incomplete */
        if (rv_state == RV_SCAN && rv_sym_before(s))
            RV_SCAN_STOP();
#endif
        next();
        if (s->c != -1
            && !(u == VT_ENUM && s->c == 0)) { /* not yet defined typed enum */
            /* C23: the same definition again in the same scope is the
               same type: parsed as a new one, compared at the end */
            if (!C23 || s->sym_scope != local_scope
                || (s->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM)
                pecc_error("struct/union/enum already defined");
            redef = s;
            type1.t = u | ut;
            type1.ref = NULL;
            s = sym_push(anon_sym++ | SYM_STRUCT, &type1, 0, bt ? 0 : -1);
            s->r = 0;
            type->t = s->type.t;
            type->ref = s;
        }
        s->c = -2;
        /* cannot be empty */
        /* non empty enums are not allowed */
        ps = &s->next;
        if (u == VT_ENUM) {
            long long ll = 0, pl = 0, nl = 0;
            int et = VT_INT; /* C23: a constant's type during the list */
            int big = 0, huge = 0; /* the value, one of them, is above LLONG_MAX */
            CType t;
            t.ref = s;
            s->sym_scope = local_scope; /* anonymous symbol won't have set */
            /* enum symbols have static storage */
            t.t = VT_INT|VT_STATIC|VT_ENUM_VAL;
            if (bt)
                t.t = bt|VT_STATIC|VT_ENUM_VAL;
            for (;;) {
                v = tok;
                if (v < TOK_UIDENT)
                    expect("identifier");
                next();
                c23_attributes(NULL);
                if (tok == '=') {
                    next();
                    if (!bt) {
                        /* int if it fits, else the expression's type */
                        expr_const1();
                        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM | VT_NONCONST)) != VT_CONST)
                            expect("constant expression");
                        ll = vtop->c.i;
                        big = ll < 0 && (vtop->type.t & VT_UNSIGNED)
                            && btype_size(vtop->type.t & VT_BTYPE) == 8;
                        et = !big && ll == (int)ll
                            ? VT_INT : vtop->type.t & (VT_BTYPE | VT_UNSIGNED | VT_LONG);
                        vpop();
                    } else
                        ll = expr_const64();
                } else if (big)
                    big = ll < 0; /* (0 after the last) */
                else if (ll == (int)ll)
                    et = VT_INT;
                else if (et == VT_INT || !in_range(ll, et))
                    /* the previous one's type if it holds it */
                    et = VT_LLONG | (LONG_SIZE == 8 ? VT_LONG : 0);
                if (bt && !in_range(ll, t.t))
                    pecc_error("enumerator '%s' out of range of its type",
                        get_tok_str(v, NULL));
                if (redef) {
                    /* the same enumerators with the same values, in any order */
                    for (oe = redef->next; oe && oe->v != v; oe = oe->next)
                        ;
                    if (!oe || oe->enum_val != ll)
                        goto redef_error;
                    redef_count++;
                } else {
                    ss = sym_push(v, &t, VT_CONST, 0);
                    ss->enum_val = ll;
                    if (C23 && !bt)
                        ss->type.t = (t.t & ~(VT_BTYPE | VT_UNSIGNED | VT_LONG)) | et;
                    *ps = ss, ps = &ss->next;
                }
                if (big)
                    huge = 1;
                else if (ll < nl)
                    nl = ll;
                if (ll > pl)
                    pl = ll;
                if (tok != ',')
                    break;
                next();
                ll++;
                /* NOTE: we accept a trailing comma */
                if (tok == '}')
                    break;
            }
            skip('}');

            if (bt) {
                t.t = bt;
                s->c = 2;
                goto enum_done;
            }

            /* set integral type of the enum */
            t.t = VT_INT;
            if (nl >= 0) {
                if (huge || pl != (unsigned)pl)
                    t.t = (LONG_SIZE==8 ? VT_LLONG|VT_LONG : VT_LLONG);
                t.t |= VT_UNSIGNED;
            } else if (pl != (int)pl || nl != (int)nl)
                t.t = (LONG_SIZE==8 ? VT_LLONG|VT_LONG : VT_LLONG);

            /* set type for enum members */
            for (ss = s->next; ss; ss = ss->next) {
                ll = ss->enum_val;
                if (C23 && (huge || pl != (int)pl || nl != (int)nl)) {
                    /* C23: some value does not fit int: all constants
                       have the enum's type */
                    ss->type.t = (ss->type.t & ~(VT_BTYPE | VT_UNSIGNED | VT_LONG)) | t.t;
                    continue;
                }
                if (ll == (int)ll && !(huge && ll < 0)) /* default is int if it fits */
                    continue;
                if (t.t & VT_UNSIGNED) {
                    ss->type.t |= VT_UNSIGNED;
                    if (ll == (unsigned)ll)
                        continue;
                }
                ss->type.t = (ss->type.t & ~VT_BTYPE)
                    | (LONG_SIZE==8 ? VT_LLONG|VT_LONG : VT_LLONG);
            }
            s->c = 1;
        enum_done:
            s->type.t = type->t = t.t | VT_ENUM;

        } else {
            c = 0;
            flexible = 0;
            while (tok != '}') {
                if (!parse_btype(&btype, &ad1, 0)) {
                    if (tok == TOK_STATIC_ASSERT || tok == TOK_STATIC_ASSERT2) {
                        do_Static_assert();
                        continue;
                    }
                    skip(';');
                    continue;
                }
                while (1) {
                    if (flexible)
                        pecc_error("flexible array member '%s' not at the end of struct",
                              get_tok_str(v, NULL));
                    bit_size = -1;
                    v = 0;
                    type1 = btype;
                    if (tok != ':') {
                        if (tok != ';')
                            type_decl(&type1, &ad1, &v, TYPE_DIRECT);
                        if (v == 0) {
                            if ((type1.t & VT_BTYPE) != VT_STRUCT)
                                expect("identifier");
                            else {
                                int v = btype.ref->v;
                                if ((v & ~SYM_STRUCT) < SYM_FIRST_ANOM) {
                                    if (pecc_state->ms_extensions == 0)
                                        expect("identifier");
                                }
                            }
                        }
                        if (type_size(&type1, &align) < 0) {
                            if ((u == VT_STRUCT) && (type1.t & VT_ARRAY) && c)
                                flexible = 1;
                            else
                                pecc_error("field '%s' has incomplete type",
                                      get_tok_str(v, NULL));
                        }
                        if ((type1.t & VT_BTYPE) == VT_FUNC ||
                            (type1.t & VT_BTYPE) == VT_VOID ||
                            (type1.t & VT_STORAGE))
                            pecc_error("invalid type for '%s'",
                                  get_tok_str(v, NULL));
                    }
                    if (tok == ':') {
                        next();
                        bit_size = expr_const();
                        /* XXX: handle v = 0 case for messages */
                        if (bit_size < 0)
                            pecc_error("negative width in bit-field '%s'",
                                  get_tok_str(v, NULL));
                        if (v && bit_size == 0)
                            pecc_error("zero width for bit-field '%s'",
                                  get_tok_str(v, NULL));
                        parse_attribute(&ad1);
                    }
                    size = type_size(&type1, &align);
                    if (bit_size >= 0) {
                        bt = type1.t & VT_BTYPE;
                        if (bt != VT_INT &&
                            bt != VT_BYTE &&
                            bt != VT_SHORT &&
                            bt != VT_BOOL &&
                            bt != VT_LLONG)
                            pecc_error("bitfields must have scalar type");
                        bsize = size * 8;
                        if (bit_size > bsize) {
                            pecc_error("width of '%s' exceeds its type",
                                  get_tok_str(v, NULL));
                        } else if (bit_size == bsize
                                    && !*pecc_state->pack_stack_ptr
                                    && !ad.a.packed && !ad1.a.packed) {
                            /* no need for bit fields */
                            ;
                        } else if (bit_size == 64) {
                            pecc_error("field width 64 not implemented");
                        } else {
                            type1.t = (type1.t & ~VT_STRUCT_MASK)
                                | VT_BITFIELD
                                | ((unsigned)bit_size << (VT_STRUCT_SHIFT + 6));
                        }
                    }
                    if (v != 0 || (type1.t & VT_BTYPE) == VT_STRUCT) {
                        /* Remember we've seen a real field to check
                           for placement of flexible array member. */
                        c = 1;
                    }
                    /* If member is a struct or bit-field, enforce
                       placing into the struct (as anonymous).  */
                    if (v == 0 &&
                        ((type1.t & VT_BTYPE) == VT_STRUCT ||
                         bit_size >= 0)) {
                        v = anon_sym++;
                    }
                    if (v) {
                        ss = sym_push(v | SYM_FIELD, &type1, 0, 0);
                        ss->a = ad1.a;
                        *ps = ss;
                        ps = &ss->next;
                    }
                    if (tok == ';' || tok == TOK_EOF)
                        break;
                    skip(',');
                }
                skip(';');
            }
            skip('}');
            parse_attribute(&ad);
            if (ad.cleanup_func) {
                pecc_warning("attribute '__cleanup__' ignored on type");
            }
            check_fields(type, 1);
            check_fields(type, 0);
            struct_layout(type, &ad);
        }
        if (redef) {
            /* C23: the same members (a struct's in the same order): the old type */
            if (u == VT_ENUM) {
                for (oe = redef->next; oe; oe = oe->next)
                    redef_count--;
                if (redef_count || (redef->type.t & ~VT_STRUCT_MASK) != (s->type.t & ~VT_STRUCT_MASK))
                    goto redef_error;
            } else if (!same_members(redef, s))
                goto redef_error;
            type->t = redef->type.t;
            type->ref = redef;
            return;
        redef_error:
            pecc_error("conflicting redefinition of '%s'",
                      get_tok_str(redef->v & ~SYM_STRUCT, NULL));
        }
        if (debug_modes)
            pecc_debug_fix_forw(pecc_state, type);
    }
}

static void sym_to_attr(AttributeDef *ad, Sym *s)
{
    merge_symattr(&ad->a, &s->a);
    merge_funcattr(&ad->f, &s->f);
}

/* Add type qualifiers to a type. If the type is an array then the qualifiers
   are added to the element type, copied because it could be a typedef. */
static void parse_btype_qualify(CType *type, int qualifiers)
{
    while (type->t & VT_ARRAY) {
        type->ref = sym_push(SYM_FIELD, &type->ref->type, 0, type->ref->c);
        type = &type->ref->type;
    }
    if (qualifiers & VT_RESTRICT)
        check_restrict_type(type);
    type->t |= qualifiers;
}

/* return 0 if no type declaration. otherwise, return the basic type
   and skip it.
 */
static int parse_btype(CType *type, AttributeDef *ad, int ignore_label)
{
    int t, u, bt, st, type_found, typespec_found, g, n, auto_seen = 0, bitint_n = 0;
    Sym *s;
    CType type1;

    memset(ad, 0, sizeof(AttributeDef));
    type_found = 0;
    typespec_found = 0;
    t = VT_INT;
    bt = st = -1;
    type->ref = NULL;

    while (1) {
        switch (tok) {
        case TOK_EXTENSION:
            /* currently, we really ignore extension */
            next();
            continue;
        case '[':
            if (c23_attributes(ad))
                continue;
            goto the_end;

            /* basic types */
        case TOK_CHAR:
            u = VT_BYTE;
        basic_type:
            next();
        basic_type1:
            if (u == VT_SHORT || u == VT_LONG) {
                if (st != -1 || (bt != -1 && bt != VT_INT))
                    tmbt: pecc_error("too many basic types");
                st = u;
            } else {
                if (bt != -1 || (st != -1 && u != VT_INT))
                    goto tmbt;
                if ((t & VT_DEFSIGN) && (u == VT_VOID || (u > VT_LLONG && u != VT_QLONG)))
                    goto tmbt;
                bt = u;
            }
            if (u != VT_INT)
                t = (t & ~(VT_BTYPE|VT_LONG)) | u;
            typespec_found = 1;
            break;
        case TOK_VOID:
            u = VT_VOID;
            goto basic_type;
        case TOK_SHORT:
            u = VT_SHORT;
            goto basic_type;
        case TOK_INT:
            u = VT_INT;
            goto basic_type;
        case TOK_ALIGNAS:
        case TOK_ALIGNAS2:
            { int n;
              AttributeDef ad1;
              next();
              skip('(');
              memset(&ad1, 0, sizeof(AttributeDef));
              if (parse_btype(&type1, &ad1, 0)) {
                  type_decl(&type1, &ad1, &n, TYPE_ABSTRACT);
                  if (ad1.a.aligned)
                    n = 1 << (ad1.a.aligned - 1);
                  else
                    type_size(&type1, &n);
              } else {
                  n = expr_const();
                  if (n < 0 || (n & (n - 1)) != 0)
                    pecc_error("alignment must be a positive power of two");
              }
              skip(')');
              ad->a.aligned = exact_log2p1(n);
            }
            continue;
        case TOK_LONG:
            if ((t & VT_BTYPE) == VT_DOUBLE) {
                t = (t & ~(VT_BTYPE|VT_LONG)) | VT_LDOUBLE;
            } else if ((t & (VT_BTYPE|VT_LONG)) == VT_LONG) {
                t = (t & ~(VT_BTYPE|VT_LONG)) | VT_LLONG;
            } else {
                u = VT_LONG;
                goto basic_type;
            }
            next();
            break;
        case TOK_BOOL:
        case TOK_BOOL2:
            u = VT_BOOL;
            goto basic_type;
#ifdef PECC_TARGET_X86_64
        case TOK_INT128:
            /* a pair of 64-bit registers or words (gen_opq) */
            u = VT_QLONG;
            goto basic_type;
#endif
        case TOK_BITINT:
            /* C23 _BitInt(N), N up to 64 (BITINT_MAXWIDTH) */
            next();
            skip('(');
            bitint_n = expr_const();
            if (bitint_n < 1 || bitint_n > 64)
                pecc_error("_BitInt(%d): the width must be 1 to 64", bitint_n);
            if (tok != ')')
                expect("')'");
            u = bitint_n <= 8 ? VT_BYTE : bitint_n <= 16 ? VT_INT : bitint_n <= 32 ? VT_INT : VT_LLONG;
            if (bitint_n > 8 && bitint_n <= 16) {
                /* short is a modifier here: set it as the type */
                if (bt != -1 || st != -1)
                    goto tmbt;
                next();
                t = (t & ~(VT_BTYPE | VT_LONG)) | VT_SHORT;
                bt = VT_SHORT;
                typespec_found = 1;
                break;
            }
            goto basic_type;
        case TOK_COMPLEX:
            pecc_error("_Complex is not yet supported");
        case TOK_FLOAT:
            u = VT_FLOAT;
            goto basic_type;
        case TOK_DOUBLE:
            if ((t & (VT_BTYPE|VT_LONG)) == VT_LONG) {
                t = (t & ~(VT_BTYPE|VT_LONG)) | VT_LDOUBLE;
            } else {
                u = VT_DOUBLE;
                goto basic_type;
            }
            next();
            break;
        case TOK_ENUM:
            struct_decl(&type1, VT_ENUM);
        basic_type2:
            u = type1.t;
            type->ref = type1.ref;
            goto basic_type1;
        case TOK_STRUCT:
            struct_decl(&type1, VT_STRUCT);
            goto basic_type2;
        case TOK_UNION:
            struct_decl(&type1, VT_UNION);
            goto basic_type2;

            /* type modifiers */
        case TOK__Atomic:
            next();
            type->t = t;
            parse_btype_qualify(type, VT_ATOMIC);
            t = type->t;
            if (tok == '(') {
                parse_expr_type(&type1);
                /* remove all storage modifiers except typedef */
                type1.t &= ~(VT_STORAGE&~VT_TYPEDEF);
                if (type1.ref)
                    sym_to_attr(ad, type1.ref);
                goto basic_type2;
            }
            break;
        case TOK_CONST1:
        case TOK_CONST2:
        case TOK_CONST3:
            type->t = t;
            parse_btype_qualify(type, VT_CONSTANT);
            t = type->t;
            next();
            break;
        case TOK_VOLATILE1:
        case TOK_VOLATILE2:
        case TOK_VOLATILE3:
            type->t = t;
            parse_btype_qualify(type, VT_VOLATILE);
            t = type->t;
            next();
            break;
        case TOK_SIGNED1:
        case TOK_SIGNED2:
        case TOK_SIGNED3:
            if ((t & (VT_DEFSIGN|VT_UNSIGNED)) == (VT_DEFSIGN|VT_UNSIGNED))
                pecc_error("signed and unsigned modifier");
            t |= VT_DEFSIGN;
            next();
            typespec_found = 1;
            break;
        case TOK_RESTRICT1:
        case TOK_RESTRICT2:
        case TOK_RESTRICT3:
            t |= VT_RESTRICT;
            next();
            break;
        case TOK_AUTO:
            auto_seen = 1;
        case TOK_REGISTER:
            next();
            break;
        case TOK_UNSIGNED:
            if ((t & (VT_DEFSIGN|VT_UNSIGNED)) == VT_DEFSIGN)
                pecc_error("signed and unsigned modifier");
            t |= VT_DEFSIGN | VT_UNSIGNED;
            next();
            typespec_found = 1;
            break;

            /* storage */
        case TOK_EXTERN:
            g = VT_EXTERN;
            goto storage;
        case TOK_STATIC:
            g = VT_STATIC;
            goto storage;
        case TOK_TYPEDEF:
            g = VT_TYPEDEF;
            goto storage;
       storage:
            if (t & (VT_EXTERN|VT_STATIC|VT_TYPEDEF) & ~g)
                pecc_error("multiple storage classes");
            t |= g;
            next();
            break;
        case TOK_INLINE1:
        case TOK_INLINE2:
        case TOK_INLINE3:
            t |= VT_INLINE;
            next();
            break;
        case TOK_CONSTEXPR:
            /* C23: a const object whose value is a constant (decl(); const
               after the declarator: constexpr int *p is int *const p) */
            ad->a.constexpr_ = 1;
            next();
            break;
        case TOK_NORETURN3:
            next();
            ad->f.func_noreturn = 1;
            break;
            /* GNUC attribute */
        case TOK_ATTRIBUTE1:
        case TOK_ATTRIBUTE2:
            parse_attribute(ad);
            if (ad->attr_mode) {
                u = ad->attr_mode -1;
                t = (t & ~(VT_BTYPE|VT_LONG)) | u;
            }
            continue;
            /* GNUC typeof */
        case TOK_TYPEOF1:
        case TOK_TYPEOF2:
        case TOK_TYPEOF3:
        case TOK_TYPEOF_UNQUAL:
            n = tok;
            next();
            parse_expr_type(&type1);
            /* remove all storage modifiers except typedef */
            type1.t &= ~(VT_STORAGE&~VT_TYPEDEF);
            if (n == TOK_TYPEOF_UNQUAL)
                unqualify_type(&type1);
            if (type1.ref) {
                sym_to_attr(ad, type1.ref);
                if (type1.t & VT_ARRAY)
                    type1.t |= VT_BT_ARRAY;
            }
            goto basic_type2;
        case TOK_THREAD_LOCAL:
        case TOK_THREAD_LOCAL2:
        case TOK___thread:
            if (t & VT_TLS)
                pecc_error("multiple thread-local storage specifiers");
            t |= VT_TLS;
            next();
            break;
        default:
            if (typespec_found)
                goto the_end;
            s = sym_find(tok);
            if (!s || !(s->type.t & VT_TYPEDEF))
                goto the_end;

            n = tok, next();
            if ((tok == ':' && ignore_label)
                /* C23: auto foo = ..., foo the object, not the typedef */
                || (tok == '=' && auto_seen && C23)) {
                /* ignore if it's a label */
                unget_tok(n);
                goto the_end;
            }

            t &= ~(VT_BTYPE|VT_LONG);
            u = t & ~VT_QUAL, t ^= u;
            type->t = (s->type.t & ~VT_TYPEDEF) | u;
            type->ref = s->type.ref;
            if (t)
                parse_btype_qualify(type, t);
            t = type->t;
            if (t & VT_ARRAY)
                t |= VT_BT_ARRAY;
            /* get attributes from typedef */
            sym_to_attr(ad, s);
            typespec_found = 1;
            st = bt = -2;
            break;
        }
        type_found = 1;
    }
the_end:
    if (bitint_n) {
        if (bitint_n < 2 && !(t & VT_UNSIGNED))
            pecc_error("signed _BitInt needs a width of 2 or more");
        if (st != -1 && st != -2 && bitint_n > 16)
            goto tmbt;
        t |= VT_BITINT(bitint_n) | VT_DEFSIGN;
    }
    /* C23: auto and no type: the type of the initializer (decl()) */
    if (auto_seen && !typespec_found && C23)
        ad->auto_type = 1;
    if (pecc_state->char_is_unsigned) {
        if ((t & (VT_DEFSIGN|VT_BTYPE)) == VT_BYTE)
            t |= VT_UNSIGNED;
    }
    /* VT_LONG is used just as a modifier for VT_INT / VT_LLONG */
    bt = t & (VT_BTYPE|VT_LONG);
    if (bt == VT_LONG)
        t |= LONG_SIZE == 8 ? VT_LLONG : VT_INT;
    type->t = t;
    if (ad->vector_size)
        vec_attr(type, ad); /* pecc: among the specifiers (peccvec.c) */
    check_restrict_type(type);
    return type_found;
}

/* C23 typeof_unqual: no qualifiers, of the type or of an array's elements */
static void unqualify_type(CType *type)
{
    type->t &= ~VT_QUAL;
    if (type->t & VT_ARRAY) {
        CType elem = type->ref->type;
        unqualify_type(&elem);
        if (elem.t != type->ref->type.t) {
            Sym *s = sym_push(SYM_FIELD, &elem, 0, type->ref->c);
            s->r = type->ref->r;
            type->ref = s;
        }
    }
}

/* convert a function parameter type (array to pointer and function to
   function pointer) */
static inline void convert_parameter_type(CType *pt)
{
    /* array must be transformed to pointer according to ANSI C */
    pt->t &= ~(VT_ARRAY | VT_VLA);
    if ((pt->t & VT_BTYPE) == VT_FUNC) {
        mk_pointer(pt);
    }
}

/* apply the conversions required for an expression value */
static inline void convert_expression_type(CType *pt)
{
    pt->t &= ~VT_QUAL;
    convert_parameter_type(pt);
}

ST_FUNC CString* parse_asm_str(void)
{
    skip('(');
    return parse_mult_str("string constant");
}

/* Parse an asm label and return the token */
static int asm_label_instr(void)
{
    int v;
    char *astr;

    next();
    astr = parse_asm_str()->data;
    skip(')');
#ifdef ASM_DEBUG
    printf("asm_alias: \"%s\"\n", astr);
#endif
    v = tok_alloc_const(astr);
    return v;
}

static int post_type(CType *type, AttributeDef *ad, int storage, int td)
{
    int n, l, t1, align;
    Sym **plast, *s, *first, **ps, *sr;
    AttributeDef ad1;
    CType pt;
    TokenString *vla_array_tok = NULL;
    int *vla_array_str = NULL;

    c23_attributes(ad);
    if (tok == '(') {
        /* function type, or recursive declarator (return if so) */
        next();
        if (TYPE_DIRECT == (td & (TYPE_DIRECT|TYPE_ABSTRACT)))
          return 0;

        /* we push a anonymous symbol which will contain the function prototype */
        /* it also serves as a boundary for the function parameter scope */
        ps = local_stack ? &local_stack : &global_stack;
        ++local_scope;
        sr = sym_push2(ps, SYM_FIELD, 0, 0);

        if (tok == ')')
          l = 0;
        else if (tok == TOK_DOTS && C23) {
          /* C23: f(...), no named parameter */
          next();
          l = -1;
        } else if (parse_btype(&pt, &ad1, 0))
          l = FUNC_NEW;
        else if (td & (TYPE_DIRECT|TYPE_ABSTRACT)) {
            sym_pop(ps, sr->prev, 0);
            --local_scope;
            merge_attr (ad, &ad1);
            return 0;
        } else if (C23)
          pecc_error("identifier list in a function declarator (C23 has none)");
        else
          l = FUNC_OLD;

        first = NULL;
        plast = &first;
        if (l < 0) {
            l = FUNC_ELLIPSIS;
        } else if (l) {
            for (;;) {
                /* read param name and compute offset */
                if (l != FUNC_OLD) {
                    if ((pt.t & VT_BTYPE) == VT_VOID && tok == ')')
                        break;
                    type_decl(&pt, &ad1, &n, TYPE_DIRECT | TYPE_ABSTRACT | TYPE_PARAM);
                    if ((pt.t & VT_BTYPE) == VT_VOID)
                        pecc_error("parameter declared as void");
                    if (n == 0 || (td & TYPE_PARAM))
                        n |= SYM_FIELD;
                } else {
                    n = tok;
                    pt.t = VT_INT | VT_EXTERN; /* default type */
                    pt.ref = NULL;
                    next();
                }
                if (n < TOK_UIDENT)
                    expect("identifier");
                if ((pt.t & VT_VLA) && pt.ref->vla_array_str) {
                    /* the top dimension: nothing asks for its size */
                    tok_str_free_str(pt.ref->vla_array_str);
                    pt.ref->vla_array_str = NULL;
                }
                convert_parameter_type(&pt);
                /* these symbols may be evaluated for VLArrays (see below, under
                   nocode_wanted) Example: int func(int a, int b[++a]); */
                s = sym_push(n, &pt, VT_LOCAL|VT_LVAL, 0);
                *plast = s;
                plast = &s->next;
                if (tok == ')')
                    break;
                skip(',');
                if (l == FUNC_NEW && tok == TOK_DOTS) {
                    l = FUNC_ELLIPSIS;
                    next();
                    break;
                }
                if (l == FUNC_NEW && !parse_btype(&pt, &ad1, 0))
                    pecc_error("invalid type");
            }
        } else
            /* if no parameters, then old type prototype; in C23, () is
               (void) */
            l = C23 ? FUNC_NEW : FUNC_OLD;
        skip(')');
        c23_attributes(ad);
        /* A function return value has the unqualified version of its
           declared type. */
        type->t &= ~VT_QUAL;
        /* some ancient pre-K&R C allows a function to return an array
           and the array brackets to be put after the arguments, such
           that "int c()[]" means something like "int[] c()" */
        if (tok == '[') {
            next();
            skip(']'); /* only handle simple "[]" */
            mk_pointer(type);
        }
        ad->f.func_type = l;
        sr->type = *type, s = sr;
        s->a = ad->a;
        s->f = ad->f;
        s->next = first;
        type->t = VT_FUNC;
        type->ref = s;
        /* unlink parameter symbols from the token table, keep on stack */
        sym_pop(ps, sr, 1);
        --local_scope;

    } else if (tok == '[') {
        int saved_nocode_wanted = nocode_wanted;
        int array_qualifiers = 0;
        /* array definition */
        next();
        n = -1;
        t1 = 0;
        if (td & TYPE_PARAM) while (1) {
            /* XXX The optional type-quals and static should only be accepted
               in parameter decls.  The '*' as well, and then even only
               in prototypes (not function defs).  */
            switch (tok) {
            case TOK_CONST1: case TOK_CONST2: case TOK_CONST3:
                array_qualifiers |= VT_CONSTANT;
                next();
                continue;
            case TOK_VOLATILE1: case TOK_VOLATILE2: case TOK_VOLATILE3:
                array_qualifiers |= VT_VOLATILE;
                next();
                continue;
            case TOK_RESTRICT1: case TOK_RESTRICT2: case TOK_RESTRICT3:
                array_qualifiers |= VT_RESTRICT;
                next();
                continue;
            case TOK_STATIC:
            case '*':
                next();
                continue;
            default:
                break;
            }
            if (tok != ']') {
                /* Code generation is not done now but has to be done
                   at start of function. Save code here for later use. */
                nocode_wanted = 1;
                skip_or_save_block(&vla_array_tok);
                unget_tok(0);
                vla_array_str = vla_array_tok->str;
                begin_macro(vla_array_tok, 2);
                next();
                gexpr();
                end_macro();
                next();
                goto check;
            }
            break;

        } else if (tok != ']') {
            if (!local_stack || (storage & VT_STATIC)
#ifdef PECC_INLINE
                /* OPTI_INLINE's inl_dry parses without code: no VLA there */
                || inl_dry_c
#endif
                )
                vpushi(expr_const());
            else {
                /* VLAs (which can only happen with local_stack && !VT_STATIC)
                   length must always be evaluated, even under nocode_wanted,
                   so that its size slot is initialized (e.g. under sizeof
                   or typeof).  */
                nocode_wanted &= RV_SCAN_WANTED; /* (none in pass 1 of OPTI_REGVARS) */
                gexpr();
            }
check:
            if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
                n = vtop->c.i;
                if (n < 0)
                    pecc_error("invalid array size");
            } else {
                if (!is_integer_btype(vtop->type.t & VT_BTYPE))
                    pecc_error("size of variable length array should be an integer");
                n = 0;
                t1 = VT_VLA;
            }
        }
        skip(']');
        /* parse next post type */
        post_type(type, ad, storage, (td & ~(TYPE_DIRECT|TYPE_ABSTRACT)) | TYPE_NEST);

        if ((type->t & VT_BTYPE) == VT_FUNC)
            pecc_error("declaration of an array of functions");
        if ((type->t & VT_BTYPE) == VT_VOID
            || type_size(type, &align) < 0)
            pecc_error("declaration of an array of incomplete type elements");

        t1 |= type->t & VT_VLA;

        if (t1 & VT_VLA) {
            if (n < 0) {
                if  (td & TYPE_NEST)
                    pecc_error("need explicit inner array size in VLAs");
            } else {
                ss_pin(); /* OPTI_STACKSHARE: the size's slot */
                loc -= type_size(&int_type, &align);
                loc &= -align;
                n = loc;
                ir_frame_note(loc, loc + 4); /* (OPTI_IR: an object of its own) */

                vpush_type_size(type, &align);
                gen_op('*');
                vset(&int_type, VT_LOCAL|VT_LVAL, n);
                vswap();
                vstore();
            }
        }
        if (n != -1)
            vpop();
        nocode_wanted = saved_nocode_wanted;

        /* we push an anonymous symbol which will contain the array
           element type */
        s = sym_push(SYM_FIELD, type, 0, n);
        type->t = (t1 ? VT_VLA : VT_ARRAY) | VT_PTR;
        type->ref = s;
        type->t |= array_qualifiers;

        if (vla_array_str) {
            /* for function args, the top dimension is converted to pointer
               (the parameter's own, let go there; but int (*a)[n], whose
               size is not the top's: pecc) */
            if (t1 & VT_VLA)
                s->vla_array_str = vla_array_str;
            else
                tok_str_free_str(vla_array_str);
        }
    }
    return 1;
}

/* Parse a type declarator (except basic type), and return the type
   in 'type'. 'td' is a bitmask indicating which kind of type decl is
   expected. 'type' should contain the basic type. 'ad' is the
   attribute definition of the basic type. It can be modified by
   type_decl().  If this (possibly abstract) declarator is a pointer chain
   it returns the innermost pointed to type (equals *type, but is a different
   pointer), otherwise returns type itself, that's used for recursive calls.  */
static CType *type_decl(CType *type, AttributeDef *ad, int *v, int td)
{
    CType *post, *ret;
    int qualifiers, storage;

    stack_check();
    /* recursive type, remove storage bits first, apply them later again */
    storage = type->t & VT_STORAGE;
    type->t &= ~VT_STORAGE;
    post = ret = type;

    while (tok == '*') {
        qualifiers = 0;
    redo:
        next();
        switch (tok) {
        case TOK__Atomic:
            qualifiers |= VT_ATOMIC;
            goto redo;
        case TOK_CONST1:
        case TOK_CONST2:
        case TOK_CONST3:
            qualifiers |= VT_CONSTANT;
            goto redo;
        case TOK_VOLATILE1:
        case TOK_VOLATILE2:
        case TOK_VOLATILE3:
            qualifiers |= VT_VOLATILE;
            goto redo;
        case TOK_RESTRICT1:
        case TOK_RESTRICT2:
        case TOK_RESTRICT3:
            qualifiers |= VT_RESTRICT;
            goto redo;
        /* XXX: clarify attribute handling */
        case TOK_ATTRIBUTE1:
        case TOK_ATTRIBUTE2:
            parse_attribute(ad);
            break;
        }
        mk_pointer(type);
        type->t |= qualifiers;
        if (ret == type)
            /* innermost pointed to type is the one for the first derivation */
            ret = pointed_type(type);
    }

    if (tok == '(') {
        /* This is possibly a parameter type list for abstract declarators
           ('int ()'), use post_type for testing this.  */
        if (!post_type(type, ad, 0, td)) {
            /* It's not, so it's a nested declarator, and the post operations
               apply to the innermost pointed to type (if any).  */
            /* XXX: this is not correct to modify 'ad' at this point, but
               the syntax is not clear */
            parse_attribute(ad);
            post = type_decl(type, ad, v, td);
            skip(')');
        } else
          goto abstract;
    } else if (tok >= TOK_IDENT && (td & TYPE_DIRECT)) {
        /* type identifier */
        *v = tok;
        next();
    } else {
  abstract:
        if (!(td & TYPE_ABSTRACT))
          expect("identifier");
        *v = 0;
    }
    post_type(post, ad, post != ret ? 0 : storage,
              td & ~(TYPE_DIRECT|TYPE_ABSTRACT));
    check_restrict_type(type);
    parse_attribute(ad);
    if (ad->attr_mode && is_integer_btype(ret->t & VT_BTYPE))
        /* mode(DI) after the name: the integer of that size, as before it */
        ret->t = (ret->t & ~(VT_BTYPE | VT_LONG)) | (ad->attr_mode - 1);
    if (ad->vector_size)
        vec_attr(ret, ad); /* pecc: (peccvec.c) */
    type->t |= storage;
    return ret;
}

/* indirection with full error checking */
ST_FUNC void indir(void)
{
    if ((vtop->type.t & VT_BTYPE) != VT_PTR) {
        if ((vtop->type.t & VT_BTYPE) == VT_FUNC)
            return;
        expect("pointer");
    }
    if (vtop->r & VT_LVAL)
#ifdef PECC_REGVARS
        if (!rv_indir()) /* pecc, OPTI_INDEX: a register pointer */
#endif
        gv(RC_INT);
    vtop->obj_size = 0;
    vtop->type = *pointed_type(&vtop->type);
    /* Arrays and functions are never lvalues */
    if (!(vtop->type.t & (VT_ARRAY | VT_VLA))
        && (vtop->type.t & VT_BTYPE) != VT_FUNC) {
        vtop->r |= VT_LVAL;
    }
}

/* pass a parameter to a function and do type checking and casting */
static void gfunc_param_typed(Sym *func, Sym *arg)
{
    int func_type;
    CType type;

    func_type = func->f.func_type;
    if (func_type == FUNC_OLD ||
        (func_type == FUNC_ELLIPSIS && arg == NULL)) {
        /* default casting : only need to convert float to double */
        if ((vtop->type.t & VT_BTYPE) == VT_FLOAT) {
            gen_cast_s(VT_DOUBLE);
        } else if (vtop->type.t & VT_BITFIELD) {
            type.t = vtop->type.t & (VT_BTYPE | VT_UNSIGNED);
            type.ref = vtop->type.ref;
            gen_cast(&type);
        } else if (vtop->r & VT_MUSTCAST) {
            force_charshort_cast();
        } else if ((vtop->type.t & VT_BTYPE) == VT_VOID) {
            pecc_error("an argument of type void");
        }
    } else if (arg == NULL) {
        pecc_error("too many arguments to function");
    } else {
        type = arg->type;
        type.t &= ~VT_CONSTANT; /* need to do that to avoid false warning */
        gen_assign_cast(&type);
    }
}

/* parse an expression and return its type without any side effect. */
static void expr_type(CType *type, void (*expr_fn)(void))
{
    nocode_wanted++;
    expr_fn();
    *type = vtop->type;
    vpop();
    nocode_wanted--;
}

/* parse an expression of the form '(type)' or '(expr)' and return its
   type */
static void parse_expr_type(CType *type)
{
    int n;
    AttributeDef ad;

    skip('(');
    if (parse_btype(type, &ad, 0)) {
        type_decl(type, &ad, &n, TYPE_ABSTRACT);
    } else {
        expr_type(type, gexpr);
    }
    skip(')');
}

static void parse_type(CType *type)
{
    AttributeDef ad;
    int n;

    if (!parse_btype(type, &ad, 0)) {
        expect("type");
    }
    type_decl(type, &ad, &n, TYPE_ABSTRACT);
}

/* the class of a type __builtin_bit_cast takes: 1 an integer or pointer,
   2 float or double, 0 neither */
static int bit_cast_class(CType *type)
{
    int bt = type->t & VT_BTYPE;
    if (type->t & (VT_ARRAY | VT_VLA | VT_BITFIELD) || IS_BITINT(type->t))
        return 0;
    if (bt == VT_FLOAT || bt == VT_DOUBLE)
        return 2;
    return bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG
        || bt == VT_PTR || bt == VT_BOOL ? 1 : 0;
}

/* vtop: its bits as type dt0, an rvalue */
static void gen_bit_cast(CType *dt0)
{
    CType t = *dt0, *dt = &t; /* (dt0 is on the value stack, which may move) */
    int sc = bit_cast_class(&vtop->type), dc = bit_cast_class(dt), a;
    int size = type_size(dt, &a);

    if (!sc || !dc || type_size(&vtop->type, &a) != size)
        pecc_error("__builtin_bit_cast: two scalars of one size");
    /* (with nocode_wanted too: no code, but the value in a register of
       its new class, as the rest of the expression, a return's move to
       xmm0 say, expects; regvars' first pass reads bodies so) */
    if (sc == dc) {
        gv(sc == 2 ? RC_FLOAT : RC_INT);
        vtop->type = *dt;
        return;
    }
#if defined PECC_TARGET_X86_64
    {
        int rs = gv(sc == 2 ? RC_FLOAT : RC_INT), rd = get_reg(dc == 2 ? RC_FLOAT : RC_INT);
        gen_bit_move(rd, rs, size == 8);
        vtop->r = rd;
        vtop->type = *dt;
    }
#else
    {
        /* through a frame slot of its own */
        int off;
        loc = (ir_frame_note((loc - size) & -size, loc), (loc - size) & -size);
        off = loc;
        vset(&vtop->type, VT_LOCAL | VT_LVAL, off);
        vswap();
        vstore();
        vpop();
        vset(dt, VT_LOCAL | VT_LVAL, off);
        gv(dc == 2 ? RC_FLOAT : RC_INT);
    }
#endif
}

/* pecc: GCC's __builtin_add_overflow(a, b, r) and its kin (t one of
   TOK_builtin_add_overflow ... TOK_builtin_umulll_overflow, pecctok.h's
   order). a op b is computed exactly, as by integers of infinite
   precision, then stored in *r wrapped to its type T; the result, a bool,
   is 1 when the exact value is not T's. The _p forms store nothing: their
   third operand gives T and is not evaluated. The typed forms (sadd,
   uaddl, smulll, ...) convert a and b to their type as a call would and
   take a pointer to it.

   Exactly: in long long when a and b have at most 32 bits (a sum or
   difference has at most 34, a product of two of them at most 63 but for
   two unsigned ones, which is in unsigned long long), else in __int128
   (x86_64: at most 65 bits, a product at most 127, two unsigned 64-bit
   ones in unsigned __int128). The exact value P is not T's when
   (W)(T)P != P, or when T is unsigned and P < 0 (W signed), or when T is
   signed and (T)P < 0 (W unsigned, P >= 0): a T as wide as W wraps P
   and back to itself. Each operand is evaluated once, a and b in order,
   then r. */
static void gen_overflow(int t)
{
    static const int ops[3] = { '+', '-', '*' };
    static const int tys[3] = { VT_INT, VT_LONG | (LONG_SIZE == 8 ? VT_LLONG : VT_INT), VT_LLONG };
    CType ty, wt, rt, pt;
    SValue sp;
    int k = t - TOK_builtin_add_overflow, op, isp = 0, typed = 0, i, bt, size, align, wide, uns;

    if (k < 6) {
        op = ops[k % 3], isp = k >= 3;
    } else {
        k -= 6;
        op = ops[k / 6], typed = 1;
        ty.t = tys[k % 3] | ((k / 3) & 1 ? VT_UNSIGNED : 0);
        ty.ref = NULL;
    }
    next();
    skip('(');
    for (i = 0; i < 3; i++) {
        if (i)
            skip(',');
        if (i == 2 && isp)
            nocode_wanted++;
        expr_eq();
        if (i == 2 && isp)
            nocode_wanted--;
        if (typed) {
            if (i < 2) {
                gen_assign_cast(&ty);
            } else {
                pt = ty;
                mk_pointer(&pt);
                gen_assign_cast(&pt);
            }
        }
        if (i == 2 && !isp) {
            if ((vtop->type.t & VT_BTYPE) != VT_PTR)
                pecc_error("%s's third argument is no pointer to an integer", get_tok_str(t, NULL));
            rt = vtop->type.ref->type;
        } else {
            rt = vtop->type;
        }
        bt = rt.t & VT_BTYPE;
        if (!is_integer_btype(bt) || (rt.t & VT_BITFIELD))
            pecc_error("%s needs integers", get_tok_str(t, NULL));
        if (bt == VT_QLONG)
            pecc_error("%s of __int128 is not supported", get_tok_str(t, NULL));
        if (i == 2 && (bt == VT_BOOL || IS_ENUM(rt.t)))
            pecc_error("%s's result is a bool or an enum", get_tok_str(t, NULL));
    }
    skip(')');
    rt.t &= VT_BTYPE | VT_UNSIGNED | VT_LONG | VT_DEFSIGN;
    rt.ref = NULL;

#ifdef PECC_TARGET_X86_64
    {
        /* a, b and T one type of 32 or 64 bits (not two constants): the
           instruction's flags (gen_ovf: add, sub, an unsigned 64-bit mul;
           OF or CF), not the exact value in a wider type */
        int m = VT_BTYPE | VT_UNSIGNED, ta = vtop[-2].type.t & m, tr = rt.t & m, cc;
        if (ta == (vtop[-1].type.t & m) && ta == tr && ((tr & VT_BTYPE) == VT_INT || (tr & VT_BTYPE) == VT_LLONG)
            && !IS_ENUM(vtop[-2].type.t) && !IS_ENUM(vtop[-1].type.t)
            && (op != '*' || tr == (VT_LLONG | VT_UNSIGNED))
            && !((vtop[-2].r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
                 && (vtop[-1].r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST)) {
            vrott(3);           /* r a b */
            cc = gen_ovf(op, tr & VT_UNSIGNED);
            vpushi(0);          /* r s c */
            vset_VT_CMP(cc);
            vtop->type.t = VT_BOOL;
            gv(RC_INT);         /* (setcc: the flags last only to here) */
            vrott(3);           /* c r s */
            if (isp) {
                vpop();
                vpop();
            } else {
                vswap();
                indir();        /* c s *r */
                vswap();
                vstore();
                vpop();
            }
            return;
        }
    }
#endif

    /* the type W the exact value is computed in */
    wide = type_size(&vtop[-2].type, &align) > 4 || type_size(&vtop[-1].type, &align) > 4;
    uns = op == '*' && (vtop[-2].type.t & VT_UNSIGNED) && (vtop[-1].type.t & VT_UNSIGNED)
          && (vtop[-2].type.t & VT_BTYPE) != VT_BOOL && (vtop[-1].type.t & VT_BTYPE) != VT_BOOL;
    wt.ref = NULL;
#ifdef PECC_TARGET_X86_64
    wt.t = (wide ? VT_QLONG : VT_LLONG) | (uns ? VT_UNSIGNED : 0);
#else
    if (wide)
        pecc_error("%s of 64-bit operands needs __int128 (x86_64)", get_tok_str(t, NULL));
    wt.t = VT_LLONG | (uns ? VT_UNSIGNED : 0);
#endif

    /* P = (W)a op (W)b */
    vrotb(3);           /* b r a */
    gen_cast(&wt);
    vrotb(3);           /* r A b */
    gen_cast(&wt);
    gen_op(op);         /* r P */
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
        sp = *vtop;     /* a constant: the result one too */
    } else {
        size = type_size(&wt, &align);
        ir_frame_note((loc - size) & -align, loc);
        loc = (loc - size) & -align;
        ir_frame_scalar(loc, &wt);
        vset(&wt, VT_LOCAL | VT_LVAL, loc);
        sp = *vtop;
        vswap();
        vstore();
    }
    vpop();             /* r */
    if (isp) {
        vpop();
    } else {
        indir();        /* *r */
        vpushv(&sp);
        gen_cast(&rt);
        vstore();
        vpop();
    }
    /* (W)(T)P != P */
    vpushv(&sp);
    gen_cast(&rt);
    gen_cast(&wt);
    vpushv(&sp);
    gen_op(TOK_NE);
    if ((rt.t & VT_UNSIGNED) && !(wt.t & VT_UNSIGNED)) {
        /* || P < 0 */
        vcheck_cmp(); /* (the flags of != in a register: vpushv leaves them) */
        vpushv(&sp);
        vpushi(0);
        gen_op(TOK_LT);
        gen_op('|');
    } else if (!(rt.t & VT_UNSIGNED) && (wt.t & VT_UNSIGNED)) {
        /* || (T)P < 0 (P >= 0, W as wide as T: (W)(T)P is P again) */
        vcheck_cmp();
        vpushv(&sp);
        gen_cast(&rt);
        vpushi(0);
        gen_op(TOK_LT);
        gen_op('|');
    }
    gen_cast_s(VT_BOOL);
}

static void parse_builtin_params(int nc, const char *args)
{
    char c, sep = '(';
    CType type;
    if (nc)
        nocode_wanted++;
    next();
    if (*args == 0)
        skip(sep);
    while ((c = *args++)) {
        skip(sep);
        sep = ',';
        if (c == 't') {
            parse_type(&type);
            vpush(&type);
        } else {                        /* 'e' */
            expr_eq();
        }
    }
    skip(')');
    if (nc)
        nocode_wanted--;
}

static void parse_atomic(int atok)
{
    int size, align, arg, t, save = 0;
    CType *atom, *atom_ptr, atom_ptr_t, ct = {0}, q16 = {0};
    SValue store;
    char buf[40];
    static const char *const templates[] = {
        /*
         * Each entry consists of callback and function template.
         * The template represents argument types and return type.
         *
         * ? void (return-only)
         * b bool
         * a atomic
         * A read-only atomic
         * p pointer to memory
         * v value
         * l load pointer
         * s save pointer
         * m memory model
         */

        /* keep in order of appearance in pecctok.h: */
        /* __atomic_store */            "alm.?",
        /* __atomic_load */             "Asm.v",
        /* __atomic_exchange */         "alsm.v",
        /* __atomic_compare_exchange */ "aplbmm.b",
        /* __atomic_fetch_add */        "avm.v",
        /* __atomic_fetch_sub */        "avm.v",
        /* __atomic_fetch_or */         "avm.v",
        /* __atomic_fetch_xor */        "avm.v",
        /* __atomic_fetch_and */        "avm.v",
        /* __atomic_fetch_nand */       "avm.v",
        /* __atomic_and_fetch */        "avm.v",
        /* __atomic_sub_fetch */        "avm.v",
        /* __atomic_or_fetch */         "avm.v",
        /* __atomic_xor_fetch */        "avm.v",
        /* __atomic_and_fetch */        "avm.v",
        /* __atomic_nand_fetch */       "avm.v"
    };
    const char *template = templates[(atok - TOK___atomic_store)];

    atom = atom_ptr = NULL;
    size = 0; /* pacify compiler */
    next();
    skip('(');
    for (arg = 0;;) {
        expr_eq();
        switch (template[arg]) {
        case 'a':
        case 'A':
            atom_ptr_t = vtop->type; /* (a copy: the stack moves) */
            atom_ptr = &atom_ptr_t;
            if ((atom_ptr->t & VT_BTYPE) != VT_PTR)
                expect("pointer");
            atom = pointed_type(atom_ptr);
            size = type_size(atom, &align);
#ifdef PECC_TARGET_X86_64
            if (size == 16) {
                /* pecc: 16 bytes (__int128, a 16-byte object) by
                   lock cmpxchg16b in the call's place (gen_atomic_inline)
                   with CX16 (x86-64-v2, -mcx16, target("cx16")); an
                   object's values passed as an unsigned __int128 */
                if (!(vec_isa & ISA_CX16))
                    pecc_error("%s of 16 bytes needs __attribute__((target(\"cx16\"))) or -mcx16",
                               get_tok_str(atok, 0));
                if ((atom->t & VT_BTYPE) != VT_QLONG) {
                    if (atok > TOK___atomic_compare_exchange)
                        expect("integral or integer-sized pointer target type");
                    q16.t = VT_QLONG | VT_UNSIGNED;
                    atom = &q16;
                }
                atom_ptr_t = *atom;
                mk_pointer(&atom_ptr_t);
                atom_ptr = &atom_ptr_t;
                gen_cast(atom_ptr);
                atom = pointed_type(atom_ptr);
                break;
            }
#endif
            if (size > 8
                || (size & (size - 1))
                || (atok > TOK___atomic_compare_exchange
                    && (0 == btype_size(atom->t & VT_BTYPE)
                        || (atom->t & VT_BTYPE) == VT_PTR)))
                expect("integral or integer-sized pointer target type");
            /* GCC does not care either: */
            /* if (!(atom->t & VT_ATOMIC))
                pecc_warning("pointer target declaration is missing '_Atomic'"); */
            break;

        case 'p':
            if ((vtop->type.t & VT_BTYPE) != VT_PTR
             || type_size(pointed_type(&vtop->type), &align) != size)
                pecc_error("pointer target type mismatch in argument %d", arg + 1);
            if (size == 16)
                gen_cast(atom_ptr); /* (a 16-byte object's as __int128's) */
            else
                gen_assign_cast(atom_ptr);
            break;
        case 'v':
            gen_assign_cast(atom);
            break;
        case 'l':
            if (size == 16 && (vtop->type.t & VT_BTYPE) == VT_PTR)
                gen_cast(atom_ptr);
            indir();
            gen_assign_cast(atom);
            break;
        case 's':
            save = 1;
            if (size == 16 && (vtop->type.t & VT_BTYPE) == VT_PTR)
                gen_cast(atom_ptr);
            indir();
            store = *vtop;
            vpop();
            break;
        case 'm':
            gen_assign_cast(&int_type);
            break;
        case 'b':
            ct.t = VT_BOOL;
            gen_assign_cast(&ct);
            break;
        }
        if ('.' == template[++arg])
            break;
        skip(',');
    }
    skip(')');

    ct.t = VT_VOID;
    switch (template[arg + 1]) {
    case 'b':
        ct.t = VT_BOOL;
        break;
    case 'v':
        ct = *atom;
        break;
    }

    sprintf(buf, "%s_%d", get_tok_str(atok, 0), size);
    vpush_helper_func(tok_alloc_const(buf));
    vrott(arg - save + 1);
    gfunc_call(arg - save);

    vpush(&ct);
    PUT_R_RET(vtop, ct.t);
    t = ct.t & VT_BTYPE;
    if (t == VT_BYTE || t == VT_SHORT || t == VT_BOOL) {
#ifdef PROMOTE_RET
        vtop->r |= BFVAL(VT_MUSTCAST, 1);
#else
        vtop->type.t = VT_INT;
#endif
    }
    gen_cast(&ct);
    if (save) {
        vpush(&ct);
        *vtop = store;
        vswap();
        vstore();
    }
}

#ifdef PECC_REGVARS
/* pecc, phase TO step 3 (OPTI_INDEX; x86_64-opt.c says when each
   address is the one -O0 computes). base[index] with the index on the
   value stack: the base pending (atype: p->a, of that array type;
   gen_index_pending), else -O0's code. A pending array saved before a call
   in the index is an lvalue of its first element: its address is the
   array's. */
static void index_rest(CType *atype)
{
    if (atype) {
        if (gen_index_pending(pointed_type(atype)))
            return;
        vswap();
        gaddrof();
        if (vtop->r & VT_LVAL) {
            /* saved: the address is in the frame, a pointer there */
            CType pt = *pointed_type(atype);
            mk_pointer(&pt);
            vtop->type = pt;
        } else {
            vtop->type = *atype; /* in a register, as -O0's array */
        }
        vswap();
    }
    if (!gen_index_addrx()) {
        gen_op('+');
        indir();
    }
}

/* base[x], base[x + c], base[x - c]: the index's tokens exactly those, x
   an identifier and c an int constant (tok_peek), the current token the
   index's first. x and c are pushed as gexpr() pushes them (unary(), and
   the sum gen_op() when gen_index_fold() does not take them: then the code
   is -O0's). Returns 0, nothing read, for any other index. */
static int index_fold(CType *atype)
{
    int t[3], n, op = 0, line = file->line_num;
    CValue cv[3];

    if (nocode_wanted || !pecc_opt_on(pecc_state, OPTI_INDEX) || tok < TOK_UIDENT)
        return 0;
    n = tok_peek(t, cv, 3);
    if (n >= 1 && t[0] == ']')
        ;
    else if (n == 3 && (t[0] == '+' || t[0] == '-') && t[1] == TOK_CINT && t[2] == ']')
        op = t[0];
    else
        return 0;
    unary();
    if (op) {
        next();
        unary();
    }
    /* (-fcheck-overflow: x + c is an operation of its own) */
    if ((op && pecc_state->check_overflow) || !gen_index_fold(atype ? pointed_type(atype) : NULL, op)) {
        if (op)
            ub_op(op, line);
        index_rest(atype);
    }
    return 1;
}

/* p->a[index], s.a[index]: vtop the struct's lvalue, s its array member at
   cumofs, the current token the member's name. With the struct's address
   in a register variable, the array stays pending (gen_field_pending)
   while the index is parsed, and the member's offset joins the address.
   Returns 0, nothing read, when not followed by '[' or not such a struct. */
static int field_index(Sym *s, int cumofs, int qualifiers)
{
    CType at;
    int t[1];
    CValue cv[1];

    if (nocode_wanted || !pecc_opt_on(pecc_state, OPTI_INDEX)
        || (s->type.t & (VT_ARRAY | VT_VLA)) != VT_ARRAY
        || tok_peek(t, cv, 1) < 1 || t[0] != '['
        || !gen_field_pending(cumofs, pointed_type(&s->type)))
        return 0;
    /* the array's type as -O0 gives it (field_done) */
    at = s->type;
    if (qualifiers)
        parse_btype_qualify(&at, qualifiers);
    vtop->type = *pointed_type(&at);
    next(); /* the name */
    next(); /* '[' */
    if (!index_fold(&at)) {
        gexpr();
        index_rest(&at);
    }
    skip(']');
    return 1;
}
#endif

#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
/* pecc, OPTI_VECTOR: the loop whose body loop_vectorize compiles
   as vectors: its counter's token, the arrays' element type and the
   vector of w of them. While it is set, base[i] (i the counter, alone) is
   the w elements from base[i] on: an lvalue of the vector type, read and
   written whole (unaligned); a scalar beside it is broadcast, as GCC's
   vector extension does (vstore too, for a[i] = scalar). */

static int vl_subscript(void)
{
    int t[1];
    CValue cv[1];
    if (!vec_loop || tok != vec_loop->ivar || tok_peek(t, cv, 1) != 1 || t[0] != ']')
        return 0;
    gexpr();
    gen_op('+');
    indir();
    if ((vtop->type.t & (VT_BTYPE | VT_UNSIGNED)) != (vec_loop->elem.t & (VT_BTYPE | VT_UNSIGNED)))
        pecc_error("internal: vectorized loop: another element type");
    vtop->type = vec_loop->vtype;
    return 1;
}
#endif

/* pecc: a call of a C library math function or of a GCC bit
   builtin whose result is one instruction's or a few (C Annex F, as
   libc's: no errno; the values libc and pecc's runtime give), made those
   instructions: sqrt, fabs, floor, ceil, trunc, round, rint, nearbyint,
   copysign, fmin, fmax, fma, lrint, llrint and their float forms (also
   as __builtin_sqrt ..., those even with -fno-builtin), and
   __builtin_popcount, parity, clz, ctz, ffs (each with l and ll) and
   __builtin_bswap16, bswap32, bswap64, and pecc's
   __builtin_crc32c_u8, _u16, _u32, _u64 (a CRC-32C taken on by a value:
   SSE4.2's crc32). The
   function at vtop must be an external one (not static) of the standard
   prototype, and the target must have the instructions (gen_mathf_has:
   floor needs SSE4.1, fma FMA3, popcount POPCNT on x86_64); its arguments
   are converted as the call converts them, then folded when all are
   constants, else the target's instructions (gen_mathf). True when the
   call (from its '(') was made so. */

/* a type of a math_call signature: d double, f float, i int, u unsigned,
   l long (or long long), q unsigned long, h unsigned short, b unsigned char,
   P a pointer, v void (a result) */
static int math_sig_type(int c)
{
    return c == 'P' ? VT_PTR : c == 'v' ? VT_VOID : c == 'd' ? VT_DOUBLE : c == 'f' ? VT_FLOAT : c == 'i' ? VT_INT
         : c == 'u' ? VT_INT | VT_UNSIGNED : c == 'l' ? VT_LLONG : c == 'h' ? VT_SHORT | VT_UNSIGNED
         : c == 'b' ? VT_BYTE | VT_UNSIGNED
         : VT_LLONG | VT_UNSIGNED;
}

static int math_nan(double x)
{
    return x != x;
}

/* math_fold of the general-register intrinsics (x86gprintrin.h): the
   instruction's result, of the width of the first operand's type */
static int math_fold_gpr(int op, int n)
{
    CValue *a = &vtop[1 - n].c;
    int bt = vtop[1 - n].type.t & VT_BTYPE, w = bt == VT_BYTE ? 8 : bt == VT_SHORT ? 16 : bt == VT_INT ? 32 : 64;
    unsigned long long m = w == 64 ? ~0ull : (1ull << w) - 1, x = a->i & m, y = n > 1 ? vtop->c.i & m : 0, r = 0, k;
    unsigned s, l;

    switch (op) {
    case MATHF_TZCNT:
        for (r = 0; r < (unsigned)w && !(x >> r & 1); r++)
            ;
        break;
    case MATHF_LZCNT:
        for (r = 0; r < (unsigned)w && !(x >> (w - 1 - r) & 1); r++)
            ;
        break;
    case MATHF_ANDN: r = ~x & y; break;
    case MATHF_BLSR: r = x & (x - 1); break;
    case MATHF_BLSMSK: r = x ^ (x - 1); break;
    case MATHF_BLSI: r = x & -x; break;
    case MATHF_BEXTR:
        /* the start (bits 0-7) at the width or past it: 0; the length
           (bits 8-15) the width or more: every bit from the start */
        s = y & 255, l = (y >> 8) & 255;
        r = s < (unsigned)w ? x >> s : 0;
        if (l < (unsigned)w)
            r &= (1ull << l) - 1;
        break;
    case MATHF_BZHI:
        /* the index (bits 0-7) the width or more: x as it is */
        s = y & 255;
        r = s < (unsigned)w ? x & ((1ull << s) - 1) : x;
        break;
    case MATHF_PDEP:
        for (k = 1; y; y &= y - 1, k <<= 1)
            if (x & k)
                r |= y & -y;
        break;
    case MATHF_PEXT:
        for (k = 1; y; y &= y - 1, k <<= 1)
            if (x & y & -y)
                r |= k;
        break;
    default: /* MATHF_ROL, MATHF_ROR */
        s = (unsigned)(y % w);
        if (op == MATHF_ROR)
            s = (w - s) % w;
        r = s ? (x << s | x >> (w - s)) : x;
        break;
    }
    a->i = r & m;
    return 1;
}

/* the constant result of op on the constants at vtop (n of them, the
   first at vtop[1 - n]) into vtop[1 - n].c; 0 when not folded (lrint out
   of range, clz and ctz of 0: the instruction's) */
static int math_fold(int op, int n, int dbl, int ll)
{
    CValue *a = &vtop[1 - n].c, *b = &vtop[n > 1 ? 2 - n : 0].c;
    unsigned long long u;
    double x, y;
    int k;

    if (op >= MATHF_MULX && op != MATHF_ROL && op != MATHF_ROR)
        return 0;
    if (op >= MATHF_TZCNT)
        return math_fold_gpr(op, n);

    if (op == MATHF_CRC32) {
        /* the CRC-32C of a (its low 32 bits) taken on by b's bytes, the
           lowest first (the reflected polynomial 0x82f63b78, bit by bit) */
        int bt = vtop->type.t & VT_BTYPE;
        uint32_t c = (uint32_t)a->i;
        u = b->i;
        for (k = bt == VT_BYTE ? 8 : bt == VT_SHORT ? 16 : bt == VT_INT ? 32 : 64; k > 0; k--, u >>= 1) {
            c ^= (uint32_t)(u & 1);
            c = c >> 1 ^ (0x82f63b78u & -(c & 1));
        }
        a->i = c;
        return 1;
    }
    if (op == MATHF_BSWAP) {
        /* the bytes in the other order, of 16 bits (the argument an
           unsigned short), 32 or 64 */
        k = ll ? 64 : (vtop->type.t & VT_BTYPE) == VT_SHORT ? 16 : 32;
        u = k == 64 ? a->i : a->i & ((1ull << k) - 1);
        a->i = 0;
        for (; k > 0; k -= 8, u >>= 8)
            a->i = a->i << 8 | (u & 0xff);
        return 1;
    }
    if (op >= MATHF_POPCOUNT) {
        u = ll ? a->i : (uint32_t)a->i;
        if (!u && (op == MATHF_CLZ || op == MATHF_CTZ))
            return 0;
        for (k = 0; k < 64 && u >> k; k++)
            ;
        if (op == MATHF_CLZ)
            a->i = (ll ? 64 : 32) - k;
        else if (op == MATHF_CTZ || op == MATHF_FFS)
            for (k = 0; u && !(u >> k & 1); k++)
                ;
        if (op == MATHF_CTZ)
            a->i = k;
        else if (op == MATHF_FFS)
            a->i = u ? k + 1 : 0;
        else if (op == MATHF_POPCOUNT || op == MATHF_PARITY) {
            for (k = 0; u; u &= u - 1)
                k++;
            a->i = op == MATHF_PARITY ? k & 1 : k;
        }
        return 1;
    }
    x = dbl ? a->d : a->f;
    y = n > 1 ? (dbl ? b->d : b->f) : 0;
    switch (op) {
    case MATHF_LRINT:
        if (!(fabs(x) < 9.2e18))
            return 0;
        a->i = (long long)(dbl ? rint(x) : rintf((float)x));
        return 1;
    case MATHF_FMIN: case MATHF_FMAX:
        /* libc's: x where y is NaN, else y where x is NaN or they are equal */
        x = math_nan(y) ? x : math_nan(x) ? y : (op == MATHF_FMIN ? x < y : x > y) ? x : y;
        break;
    case MATHF_COPYSIGN:
        x = copysign(x, y);             /* (a float's value is its double's) */
        break;
    case MATHF_FMA:
        return 0;                       /* (the instruction's: not every C library pecc
                                           is built on has fma) */
    default:
        /* one argument: what the instruction gives (correctly rounded) */
        if (dbl)
            x = op == MATHF_SQRT ? sqrt(x) : op == MATHF_FABS ? fabs(x) : op == MATHF_FLOOR ? floor(x)
              : op == MATHF_CEIL ? ceil(x) : op == MATHF_TRUNC ? trunc(x) : op == MATHF_ROUND ? round(x)
              : rint(x);                  /* rint, nearbyint: the same value */
        else
            x = op == MATHF_SQRT ? sqrtf((float)x) : op == MATHF_FABS ? fabsf((float)x)
              : op == MATHF_FLOOR ? floorf((float)x) : op == MATHF_CEIL ? ceilf((float)x)
              : op == MATHF_TRUNC ? truncf((float)x) : op == MATHF_ROUND ? roundf((float)x)
              : rintf((float)x);
    }
    if (dbl)
        a->d = x;
    else
        a->f = (float)x;
    return 1;
}

/* sig: the result's type, then the arguments'; builtin: only as
   __builtin_NAME; isa: the extensions it needs (an error without them,
   ext's name in it) */
static const struct { const char *name; int op; const char *sig; int builtin, isa; const char *ext; } math_fns[] = {
    { "sqrt", MATHF_SQRT, "dd" }, { "sqrtf", MATHF_SQRT, "ff" },
    { "fabs", MATHF_FABS, "dd" }, { "fabsf", MATHF_FABS, "ff" },
    { "floor", MATHF_FLOOR, "dd" }, { "floorf", MATHF_FLOOR, "ff" },
    { "ceil", MATHF_CEIL, "dd" }, { "ceilf", MATHF_CEIL, "ff" },
    { "trunc", MATHF_TRUNC, "dd" }, { "truncf", MATHF_TRUNC, "ff" },
    { "round", MATHF_ROUND, "dd" }, { "roundf", MATHF_ROUND, "ff" },
    { "rint", MATHF_RINT, "dd" }, { "rintf", MATHF_RINT, "ff" },
    { "nearbyint", MATHF_NEARBYINT, "dd" }, { "nearbyintf", MATHF_NEARBYINT, "ff" },
    { "copysign", MATHF_COPYSIGN, "ddd" }, { "copysignf", MATHF_COPYSIGN, "fff" },
    { "fmin", MATHF_FMIN, "ddd" }, { "fminf", MATHF_FMIN, "fff" },
    { "fmax", MATHF_FMAX, "ddd" }, { "fmaxf", MATHF_FMAX, "fff" },
    { "fma", MATHF_FMA, "dddd" }, { "fmaf", MATHF_FMA, "ffff" },
    { "lrint", MATHF_LRINT, "ld" }, { "lrintf", MATHF_LRINT, "lf" },
    { "llrint", MATHF_LRINT, "ld" }, { "llrintf", MATHF_LRINT, "lf" },
    { "popcount", MATHF_POPCOUNT, "iu", 1 }, { "popcountl", MATHF_POPCOUNT, "iq", 1 },
    { "popcountll", MATHF_POPCOUNT, "iq", 1 }, { "parity", MATHF_PARITY, "iu", 1 },
    { "parityl", MATHF_PARITY, "iq", 1 }, { "parityll", MATHF_PARITY, "iq", 1 },
    { "clz", MATHF_CLZ, "iu", 1 }, { "clzl", MATHF_CLZ, "iq", 1 }, { "clzll", MATHF_CLZ, "iq", 1 },
    { "ctz", MATHF_CTZ, "iu", 1 }, { "ctzl", MATHF_CTZ, "iq", 1 }, { "ctzll", MATHF_CTZ, "iq", 1 },
    { "ffs", MATHF_FFS, "ii", 1 }, { "ffsl", MATHF_FFS, "il", 1 }, { "ffsll", MATHF_FFS, "il", 1 },
    { "bswap16", MATHF_BSWAP, "hh", 1 }, { "bswap32", MATHF_BSWAP, "uu", 1 },
    { "bswap64", MATHF_BSWAP, "qq", 1 },
    /* (pecc's own names: nmmintrin.h's _mm_crc32_u8 ... are these) */
    { "crc32c_u8", MATHF_CRC32, "uub", 1, ISA_CRC32, "sse4.2" },
    { "crc32c_u16", MATHF_CRC32, "uuh", 1, ISA_CRC32, "sse4.2" },
    { "crc32c_u32", MATHF_CRC32, "uuu", 1, ISA_CRC32, "sse4.2" },
    { "crc32c_u64", MATHF_CRC32, "qqq", 1, ISA_CRC32, "sse4.2" },
    /* (pecc's own names: x86gprintrin.h's intrinsics are these; the
       rotates clang's) */
    { "popcnt_u32", MATHF_POPCOUNT, "iu", 1, ISA_POPCNT, "popcnt" },
    { "popcnt_u64", MATHF_POPCOUNT, "lq", 1, ISA_POPCNT, "popcnt" },
    { "lzcnt_u32", MATHF_LZCNT, "uu", 1, ISA_LZCNT, "lzcnt" },
    { "lzcnt_u64", MATHF_LZCNT, "qq", 1, ISA_LZCNT, "lzcnt" },
    { "tzcnt_u32", MATHF_TZCNT, "uu", 1, ISA_BMI1, "bmi" },
    { "tzcnt_u64", MATHF_TZCNT, "qq", 1, ISA_BMI1, "bmi" },
    { "andn_u32", MATHF_ANDN, "uuu", 1, ISA_BMI1, "bmi" },
    { "andn_u64", MATHF_ANDN, "qqq", 1, ISA_BMI1, "bmi" },
    { "blsr_u32", MATHF_BLSR, "uu", 1, ISA_BMI1, "bmi" },
    { "blsr_u64", MATHF_BLSR, "qq", 1, ISA_BMI1, "bmi" },
    { "blsmsk_u32", MATHF_BLSMSK, "uu", 1, ISA_BMI1, "bmi" },
    { "blsmsk_u64", MATHF_BLSMSK, "qq", 1, ISA_BMI1, "bmi" },
    { "blsi_u32", MATHF_BLSI, "uu", 1, ISA_BMI1, "bmi" },
    { "blsi_u64", MATHF_BLSI, "qq", 1, ISA_BMI1, "bmi" },
    { "bextr_u32", MATHF_BEXTR, "uuu", 1, ISA_BMI1, "bmi" },
    { "bextr_u64", MATHF_BEXTR, "qqq", 1, ISA_BMI1, "bmi" },
    { "bzhi_u32", MATHF_BZHI, "uuu", 1, ISA_BMI2, "bmi2" },
    { "bzhi_u64", MATHF_BZHI, "qqq", 1, ISA_BMI2, "bmi2" },
    { "pdep_u32", MATHF_PDEP, "uuu", 1, ISA_BMI2, "bmi2" },
    { "pdep_u64", MATHF_PDEP, "qqq", 1, ISA_BMI2, "bmi2" },
    { "pext_u32", MATHF_PEXT, "uuu", 1, ISA_BMI2, "bmi2" },
    { "pext_u64", MATHF_PEXT, "qqq", 1, ISA_BMI2, "bmi2" },
    { "mulx_u64", MATHF_MULX, "qqqP", 1, ISA_BMI2, "bmi2" },
    { "rotateleft8", MATHF_ROL, "bbb", 1 }, { "rotateleft16", MATHF_ROL, "hhh", 1 },
    { "rotateleft32", MATHF_ROL, "uuu", 1 }, { "rotateleft64", MATHF_ROL, "qqq", 1 },
    { "rotateright8", MATHF_ROR, "bbb", 1 }, { "rotateright16", MATHF_ROR, "hhh", 1 },
    { "rotateright32", MATHF_ROR, "uuu", 1 }, { "rotateright64", MATHF_ROR, "qqq", 1 },
    { "pecc_rdtsc", MATHF_RDTSC, "q", 1 }, { "pecc_rdtscp", MATHF_RDTSCP, "qP", 1 },
    { "pecc_rdpmc", MATHF_RDPMC, "qi", 1 }, { "pecc_pause", MATHF_PAUSE, "v", 1 },
    { "pecc_xgetbv", MATHF_XGETBV, "qu", 1, ISA_XSAVE, "xsave" },
    { "pecc_xsetbv", MATHF_XSETBV, "vuq", 1, ISA_XSAVE, "xsave" },
    { "pecc_xsave", MATHF_XSAVE, "vPq", 1, ISA_XSAVE, "xsave" },
    { "pecc_xrstor", MATHF_XRSTOR, "vPq", 1, ISA_XSAVE, "xsave" },
    { "pecc_xsave64", MATHF_XSAVE64, "vPq", 1, ISA_XSAVE, "xsave" },
    { "pecc_xrstor64", MATHF_XRSTOR64, "vPq", 1, ISA_XSAVE, "xsave" },
    { "pecc_fxsave", MATHF_FXSAVE, "vP", 1 }, { "pecc_fxrstor", MATHF_FXRSTOR, "vP", 1 },
    { "pecc_fxsave64", MATHF_FXSAVE64, "vP", 1 }, { "pecc_fxrstor64", MATHF_FXRSTOR64, "vP", 1 },
    { "pecc_readeflags", MATHF_RDFLAGS, "q", 1 }, { "pecc_writeeflags", MATHF_WRFLAGS, "vq", 1 },
    { "pecc_prefetch", MATHF_PREFETCH, "vPii", 1 },
};

/* pecc: __has_builtin(t) (peccpp.c): 1 for a builtin pecc makes
   itself: one unary() reads (__builtin_expect, __builtin_bit_cast, the
   overflow ones ...), an __atomic_ one, one of math_call (its
   instructions, or the C library's function where the target lacks
   them), one peccdefs.h declares as the C library's function
   (__builtin_memcpy ...), a __builtin_ia32_ or __builtin_neon_ one of
   the back end's where the target has its extensions (gen_vec_bi_has,
   as gcc says), and a macro of that name
   (peccdefs.h's __builtin_offsetof and va_ ones, what a compatibility
   header such as the build's toolchain/pecc.h gives); 0 for any other
   (__builtin_clrsb: only pecc's runtime for Linux has it) */
ST_FUNC int gen_has_builtin(int t)
{
    static const char libc[] = " memcpy memmove memset memcmp strlen strcpy strncpy strcmp"
        " strncmp strcat strncat strchr strrchr strdup malloc realloc calloc memalign free"
        " alloca abort ";
    const char *name = get_tok_str(t, NULL);
    char buf[64];
    int i;

    if ((t >= TOK_builtin_shufflevector && t <= TOK_builtin_cpu_init)
        || (t >= TOK_builtin_bit_cast && t <= TOK_builtin_umulll_overflow)
#ifdef PECC_TARGET_ARM64
        || t == TOK_builtin_va_start || t == TOK_builtin_va_arg
#endif
        || (t >= TOK___atomic_store && t <= TOK___atomic_nand_fetch))
        return 1;
    if (define_find(t) && (!strncmp(name, "__builtin_", 10) || !strncmp(name, "__atomic_", 9)
                           || !strncmp(name, "__sync_", 7)))
        return 1;
    if (strncmp(name, "__builtin_", 10))
        return 0;
    if (!strncmp(name, "__builtin_ia32_", 15) || !strncmp(name, "__builtin_neon_", 15))
        return gen_vec_bi_has(name);
    name += 10;
    for (i = 0; i < (int)(sizeof math_fns / sizeof *math_fns); i++)
        if (!strcmp(name, math_fns[i].name))
#ifndef PECC_TARGET_X86_64
            return math_fns[i].op < MATHF_CRC32; /* (crc32, the general-register ones: x86_64's) */
#else
            return 1;
#endif
    snprintf(buf, sizeof buf, " %s ", name);
    return strlen(name) < sizeof buf - 2 && strstr(libc, buf) != NULL;
}

static int math_call(void)
{
    Sym *fs, *p;
    const char *name, *sig;
    int i, n, k, builtin, konst;

    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_CONST | VT_SYM)
        || (vtop->type.t & (VT_BTYPE | VT_STATIC)) != VT_FUNC)
        return 0;
    name = get_tok_str(vtop->sym->v, NULL);
    builtin = !strncmp(name, "__builtin_", 10);
    name += builtin ? 10 : 0;
    for (i = 0; i < (int)(sizeof math_fns / sizeof *math_fns); i++)
        if (!strcmp(name, math_fns[i].name))
            break;
    if (i == (int)(sizeof math_fns / sizeof *math_fns) || (!builtin && (math_fns[i].builtin || pecc_state->nobuiltin)))
        return 0;
    /* the standard prototype, nothing else */
    sig = math_fns[i].sig;
    n = strlen(sig) - 1;
    fs = vtop->type.ref;
    if ((fs->type.t & (VT_BTYPE | VT_UNSIGNED)) != math_sig_type(sig[0]) || fs->f.func_type != FUNC_NEW)
        return 0;
    for (k = 1, p = fs->next; k <= n; k++, p = p->next)
        if (!p || (p->type.t & (VT_BTYPE | VT_UNSIGNED)) != math_sig_type(sig[k]))
            return 0;
    if (!p && math_fns[i].isa && (vec_isa & math_fns[i].isa) != math_fns[i].isa)
        pecc_error("__builtin_%s needs __attribute__((target(\"%s\"))) or -m%s", name, math_fns[i].ext,
                   math_fns[i].ext);
    if (p || !gen_mathf_has(math_fns[i].op, math_sig_type(sig[1]) & VT_BTYPE))
        return 0;
    next();
    konst = 1;
    for (k = 1, p = fs->next; k <= n; k++, p = p->next) {
        if (k > 1)
            skip(',');
        expr_eq();
        gen_assign_cast(&p->type);
        konst &= (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    }
    skip(')');
    if (!konst || !math_fold(math_fns[i].op, n, sig[1] == 'd', sig[1] == 'l' || sig[1] == 'q')) {
        gen_mathf(math_fns[i].op);
    } else {
        for (k = 1; k < n; k++)
            vpop();
    }
    vtop->type.t = math_sig_type(sig[0]) | (fs->type.t & VT_LONG); /* (long: the prototype's) */
    vtop->type.ref = NULL;
    /* the result in place of the function's value below it */
    vswap();
    vpop();
    return 1;
}

/* -fcheck-bounds (PECC-RELIABILITY.md CR7): a[i], a an array
   of n >= 2 elements, i not a constant below n, while code is generated
   (not in a constant expression, sizeof or typeof, or dead code), is read
   as

     a[({ __typeof__((i) + 0) __pecc_i = (i);
          (unsigned long long)__pecc_i < n ? (void)0
              : __pecc_bounds_fail("file", line, (unsigned long long)__pecc_i, n);
          __pecc_i; })]

   i evaluated once (its copy in the typeof is not evaluated), a negative
   one huge as unsigned; the check an assertion's shape, its failing arm
   cold. Arrays of 0 or 1 elements are left alone: C code uses them as
   flexible array members. The current token is the index's first; its
   tokens up to the ']' are read and the rewritten ones go in their place.
   0: the index stays as it was (a constant below n) */
static void loop_tok_add(TokenString *s);
static void loop_tok_copy(TokenString *dst, TokenString *src);

static void bt_ident(TokenString *s, const char *name)
{
    tok_str_add(s, tok_alloc(name, strlen(name))->tok);
}

static void bt_ullong(TokenString *s, unsigned long long v)
{
    CValue cv;
    memset(&cv, 0, sizeof cv);
    cv.i = v;
    tok_str_add2(s, TOK_CULLONG, &cv);
}

static void bt_int(TokenString *s, int v)
{
    CValue cv;
    memset(&cv, 0, sizeof cv);
    cv.i = v;
    tok_str_add2(s, TOK_CINT, &cv);
}

/* (unsigned long long) */
static void bt_ull_cast(TokenString *s)
{
    tok_str_add(s, '(');
    tok_str_add(s, TOK_UNSIGNED);
    tok_str_add(s, TOK_LONG);
    tok_str_add(s, TOK_LONG);
    tok_str_add(s, ')');
}

static int bounds_rewrite(unsigned long long n)
{
    TokenString *idx = tok_str_alloc(), *s, *u;
    int level = 0, t, line = file->line_num;
    unsigned long long cst;
    /* (the operand of &: &a[n], one past the end, is an address C allows) */
    unsigned long long lim = n + (constexpr_addr > 0);

    /* the index's tokens, up to its ']' */
    while ((t = tok) != TOK_EOF && (level || t != ']')) {
        loop_tok_add(idx);
        next();
        if (t == '(' || t == '[' || t == '{')
            level++;
        else if (t == ')' || t == ']' || t == '}')
            level--;
    }
    /* a single integer constant below n: no check */
    if (idx->len >= 2 && (idx->str[0] == TOK_CINT || idx->str[0] == TOK_CUINT)
        && idx->len == 2 && (cst = (unsigned)idx->str[1]) < lim)
        s = idx, idx = NULL;
    else {
        s = tok_str_alloc();
        tok_str_add(s, '(');
        tok_str_add(s, '{');
        /* __typeof__((i) + 0) __pecc_i = (i); */
        tok_str_add(s, TOK_TYPEOF3);
        tok_str_add(s, '(');
        tok_str_add(s, '(');
        loop_tok_copy(s, idx);
        tok_str_add(s, ')');
        tok_str_add(s, '+');
        bt_int(s, 0);
        tok_str_add(s, ')');
        bt_ident(s, "__pecc_i");
        tok_str_add(s, '=');
        tok_str_add(s, '(');
        loop_tok_copy(s, idx);
        tok_str_add(s, ')');
        tok_str_add(s, ';');
        /* (__pecc_bounds_fail is declared at the file's start: pecc_predefs) */
        /* (unsigned long long)__pecc_i < n ? (void)0 : __pecc_bounds_fail(__FILE__, __LINE__, (unsigned long long)__pecc_i, n); */
        bt_ull_cast(s);
        bt_ident(s, "__pecc_i");
        tok_str_add(s, TOK_LT);
        bt_ullong(s, lim);
        tok_str_add(s, '?');
        tok_str_add(s, '(');
        tok_str_add(s, TOK_VOID);
        tok_str_add(s, ')');
        bt_int(s, 0);
        tok_str_add(s, ':');
        bt_ident(s, "__pecc_bounds_fail");
        tok_str_add(s, '(');
        {
            /* (the file and line as tokens: __FILE__ and __LINE__ would
               not be expanded in tokens read again) */
            CValue cv;
            memset(&cv, 0, sizeof cv);
            cv.str.data = file->filename;
            cv.str.size = (int)strlen(file->filename) + 1;
            tok_str_add2(s, TOK_STR, &cv);
        }
        tok_str_add(s, ',');
        bt_int(s, line);
        tok_str_add(s, ',');
        bt_ull_cast(s);
        bt_ident(s, "__pecc_i");
        tok_str_add(s, ',');
        bt_ullong(s, n);
        tok_str_add(s, ')');
        tok_str_add(s, ';');
        /* __pecc_i; }) */
        bt_ident(s, "__pecc_i");
        tok_str_add(s, ';');
        tok_str_add(s, '}');
        tok_str_add(s, ')');
        tok_str_free(idx);
    }
    tok_str_add(s, 0);
    /* the current token (the ']') after them, as loop_expr_begin does */
    u = tok_str_alloc();
    if (tok != TOK_EOF)
        loop_tok_add(u);
    tok_str_add(u, 0);
    begin_macro(u, 1);
    begin_macro(s, 1);
    next();
    return 1;
}

ST_FUNC void unary(void)
{
    int n, t, align, size, r;
    CType type;
    Sym *s;
    AttributeDef ad;
    /* pecc: the operand of a musttail return (musttail_return):
       its call, when the statement ends after it, is the jump */
    int tail = tail_want;

    stack_check();
    tail_want = 0;

    /* generate line number info */
    if (debug_modes)
        pecc_debug_line(pecc_state);

    type.ref = NULL;
    /* XXX: GCC 2.95.3 does not generate a table although it should be
       better here */
 tok_next:
    switch (tok) {
    case TOK_EXTENSION:
        next();
        goto tok_next;
    case TOK_LCHAR:
    case TOK_CINT:
    case TOK_CCHAR:
        t = VT_INT;
 push_tokc:
        type.t = t;
        vsetc(&type, VT_CONST, &tokc);
        next();
        break;
    case TOK_CUINT:
    case TOK_U32CHAR:
        t = VT_INT | VT_UNSIGNED;
        goto push_tokc;
    case TOK_U8CHAR:
        t = VT_BYTE | VT_UNSIGNED | VT_DEFSIGN;
        goto push_tokc;
    case TOK_U16CHAR:
        t = VT_SHORT | VT_UNSIGNED;
        goto push_tokc;
    case TOK_CBITINT:
        type.t = tokc.tab[2];
        vsetc(&type, VT_CONST, &tokc);
        next();
        break;
    case TOK_TRUE:
    case TOK_FALSE:
        /* C23: constants of type bool */
        type.t = VT_BOOL;
        tokc.i = tok == TOK_TRUE;
        vsetc(&type, VT_CONST, &tokc);
        next();
        break;
    case TOK_NULLPTR:
        tokc.i = 0;
        vsetc(&nullptr_type, VT_CONST, &tokc);
        next();
        break;
    case TOK_CLLONG:
        t = VT_LLONG;
        goto push_tokc;
    case TOK_CULLONG:
        t = VT_LLONG | VT_UNSIGNED;
        goto push_tokc;
    case TOK_CFLOAT:
        t = VT_FLOAT;
        goto push_tokc;
    case TOK_CDOUBLE:
        t = VT_DOUBLE;
        goto push_tokc;
    case TOK_CLDOUBLE:
        t = VT_LDOUBLE;
        goto push_tokc;
    case TOK_CLONG:
        t = (LONG_SIZE == 8 ? VT_LLONG : VT_INT) | VT_LONG;
        goto push_tokc;
    case TOK_CULONG:
        t = (LONG_SIZE == 8 ? VT_LLONG : VT_INT) | VT_LONG | VT_UNSIGNED;
        goto push_tokc;
    case TOK___FUNCTION__:
        if (!gnu_ext)
            goto tok_identifier;
        /* fall thru */
    case TOK___FUNC__:
        n = TOK___FUNC__;
        tok = TOK_STR;
        cstr_reset(&tokcstr);
        cstr_cat(&tokcstr, funcname, 0);
        tokc.str.size = tokcstr.size;
        tokc.str.data = tokcstr.data;
        goto case_TOK_STR;
    case TOK_LSTR:
    case TOK_U8STR:
    case TOK_U16STR:
    case TOK_U32STR:
    case TOK_STR:
        n = 0;
        str_merge();
    case_TOK_STR:
        /* string parsing */
        t = str_tok_type(tok);
        if ((pecc_state->warn_write_strings & WARN_ON)
            /* __func__ is a static const char[] (C23 mode only, as not
               to change older code's warnings) */
            || (n == TOK___FUNC__ && C23))
            t |= VT_CONSTANT;
        type.t = t;
        mk_pointer(&type);
        type.t |= VT_ARRAY;
        memset(&ad, 0, sizeof(AttributeDef));
        ad.section = rodata_section;
        /* pecc: OPTI_MERGE (merge_section), a literal with no nul
           before its end (__func__ is an object of its own) whose data is
           made */
        if (n != TOK___FUNC__ && !NODATA_WANTED) {
            int es = str_tok_size(tok), i, k;
            for (i = 0; i + es < tokc.str.size; i += es) {
                for (k = 0; k < es && !((unsigned char *)tokc.str.data)[i + k]; k++)
                    ;
                if (k == es)
                    break;
            }
            if (i + es == tokc.str.size)
                ad.section = merge_section(pecc_state, es, 1);
        }
        decl_initializer_alloc(&type, &ad, VT_CONST, 2, 0, 0);
        break;
    case TOK_SOTYPE:
    case '(':
        t = tok;
        next();
        /* cast ? */
        if (parse_btype(&type, &ad, 0)) {
            type_decl(&type, &ad, &n, TYPE_ABSTRACT);
            skip(')');
            /* check ISOC99 compound literal */
            if (tok == '{') {
                int aligned = ad.a.aligned, cx = ad.a.constexpr_;
                if (cx)
                    parse_btype_qualify(&type, VT_CONSTANT);
                    /* data is allocated locally by default; C23: static
                       storage if it says static */
                if (global_expr || (C23 && (type.t & VT_STATIC)))
                    r = VT_CONST;
                else
                    r = VT_LOCAL;
                /* all except arrays are lvalues */
                if (!(type.t & VT_ARRAY))
                    r |= VT_LVAL;
                memset(&ad, 0, sizeof(AttributeDef));
                /* C23: alignas and constexpr apply to it */
                ad.a.aligned = aligned;
                ad.a.constexpr_ = cx;
                if (cx && (r & VT_VALMASK) == VT_LOCAL && local_stack)
                    constexpr_local(&type, &ad, 0, VT_LOCAL);
                else if (!(r == (VT_LOCAL | VT_LVAL) && !aligned
                           && vec_const_literal(&type, &ad)))
                    decl_initializer_alloc(&type, &ad, r, 1, 0, 0);
                /* a static constexpr one: its value too */
                if (cx && (vtop->r & VT_SYM))
                    vtop->sym->a.constexpr_ = 1;
            } else if (t == TOK_SOTYPE) { /* from sizeof/alignof (...) */
                vpush(&type);
                return;
            } else {
                int to = type.t & VT_BTYPE;
                unary();
                /* C23: nullptr's type becomes a pointer, bool or void alone,
                   and only a null pointer constant becomes it */
                if (is_nullptr_type(&type) ? !is_null_pointer(vtop)
                    : is_nullptr_type(&vtop->type) && to != VT_PTR && to != VT_BOOL && to != VT_VOID)
                    cast_error(&vtop->type, &type);
                /* a structure becomes no other one */
                if (to == VT_STRUCT && (vtop->type.t & VT_BTYPE) == VT_STRUCT
                    && !is_compatible_unqualified_types(&type, &vtop->type))
                    cast_error(&vtop->type, &type);
                if (global_expr)
                    literal_fold(&type);
                gen_cast(&type);
            }
        } else if (tok == '{') {
            int saved_nocode_wanted = nocode_wanted;
            if (CONST_WANTED && !NOEVAL_WANTED)
                expect("constant");
            if (0 == local_scope)
                pecc_error("statement expression outside of function");
            /* save all registers */
            save_regs(0);
            /* statement expression : we do not accept break/continue
               inside as GCC does.  We do retain the nocode_wanted state,
               as statement expressions can't ever be entered from the
               outside, so any reactivation of code emission (from labels
               or loop heads) can be disabled again after the end of it. */
            /* default return value is (void) */
            vpushi(0), vtop->type.t = VT_VOID;
            block(STMT_EXPR);
            /* If the statement expr can be entered, then we retain the current
               nocode_wanted state (from e.g. a 'return 0;' in the stmt-expr).
               If it can't be entered then the state is that from before the
               statement expression.  */
            if (saved_nocode_wanted)
              nocode_wanted = saved_nocode_wanted;
            skip(')');
        } else {
            gexpr();
            skip(')');
        }
        break;
    case '*':
        next();
        unary();
        indir();
        break;
    case '&':
        next();
        constexpr_addr++; /* &constexpr_object */
        unary();
        constexpr_addr--;
        /* functions names must be treated as function pointers,
           except for unary '&' and sizeof. Since we consider that
           functions are not lvalues, we only have to handle it
           there and in function calls. */
        /* arrays can also be used although they are not lvalues */
        if ((vtop->type.t & VT_BTYPE) != VT_FUNC &&
            !(vtop->type.t & (VT_ARRAY | VT_VLA)))
            test_lvalue();
        if (vtop->sym)
          vtop->sym->a.addrtaken = 1;
        /* pecc: -fstack-protector-strong: a local's address (not a
           parameter's, which is above the canary, as in gcc) */
        if (((vtop->r & VT_VALMASK) == VT_LOCAL && vtop->c.i < ssp_body_loc)
            || (vtop->r & VT_VALMASK) == VT_LLOCAL)
            ssp_has |= SSP_HAS_ADDR;
        mk_pointer(&vtop->type);
        /* an over-aligned array (decl_initializer_alloc) and a VLA are
           their address kept in an lvalue */
        if (!((vtop->type.ref->type.t & (VT_ARRAY | VT_VLA))
              && (vtop->r & VT_LVAL)))
            gaddrof();
        break;
    case '!':
        next();
        unary();
        gen_test_zero(TOK_EQ);
        break;
    case '~':
        next();
        unary();
        if (IS_VECTOR(vtop->type.t)) { /* pecc, peccvec.c */
            vec_unary('~');
            break;
        }
        t = vtop->type.t;
        vpushi(-1);
        gen_op('^');
        if (IS_BITINT(t)) /* not promoted */
            gen_cast_s(t & ~VT_QUAL);
        break;
    case '+':
        next();
        unary();
        if ((vtop->type.t & VT_BTYPE) == VT_PTR)
            pecc_error("pointer not accepted for unary plus");
        if (IS_VECTOR(vtop->type.t)) /* pecc, peccvec.c */
            break;
        /* In order to force cast, we add zero, except for floating point
           where we really need an noop (otherwise -0.0 will be transformed
           into +0.0).  */
        if (!is_float(vtop->type.t)) {
            t = vtop->type.t;
            vpushi(0);
            gen_op('+');
            if (IS_BITINT(t)) /* not promoted */
                gen_cast_s(t & ~VT_QUAL);
        }
        break;
    case TOK_SIZEOF:
    case TOK_ALIGNOF1:
    case TOK_ALIGNOF2:
    case TOK_ALIGNOF3:
    case TOK_ALIGNOF4:
        t = tok;
        next();
        if (tok == '(')
            tok = TOK_SOTYPE;
        expr_type(&type, unary);
        if (t == TOK_SIZEOF) {
            vpush_type_size(&type, &align);
            gen_cast_s(VT_SIZE_T);
        } else {
            type_size(&type, &align);
            s = NULL;
            if (vtop[1].r & VT_SYM)
                s = vtop[1].sym; /* hack: accessing previous vtop */
            if (s && s->a.aligned)
                align = 1 << (s->a.aligned - 1);
            vpushs(align);
        }
        break;

    /* pecc, track pecc/vec (peccvec.c) */
    case TOK_builtin_shufflevector:
        vec_shufflevector();
        break;
    case TOK_builtin_convertvector:
        vec_convertvector();
        break;
    case TOK_builtin_cpu_supports:
    case TOK_builtin_cpu_init:
        vec_cpu_supports();
        break;

    case TOK_builtin_add_overflow: case TOK_builtin_sub_overflow:
    case TOK_builtin_mul_overflow: case TOK_builtin_add_overflow_p:
    case TOK_builtin_sub_overflow_p: case TOK_builtin_mul_overflow_p:
    case TOK_builtin_sadd_overflow: case TOK_builtin_saddl_overflow:
    case TOK_builtin_saddll_overflow: case TOK_builtin_uadd_overflow:
    case TOK_builtin_uaddl_overflow: case TOK_builtin_uaddll_overflow:
    case TOK_builtin_ssub_overflow: case TOK_builtin_ssubl_overflow:
    case TOK_builtin_ssubll_overflow: case TOK_builtin_usub_overflow:
    case TOK_builtin_usubl_overflow: case TOK_builtin_usubll_overflow:
    case TOK_builtin_smul_overflow: case TOK_builtin_smull_overflow:
    case TOK_builtin_smulll_overflow: case TOK_builtin_umul_overflow:
    case TOK_builtin_umull_overflow: case TOK_builtin_umulll_overflow:
        gen_overflow(tok); /* pecc */
        break;
    case TOK_builtin_expect: {
        /* (OPTI_IRHINT) the value e, which c says it likely is: noted on
           e for the jump a test of it makes (gvtst) */
        int ex = 0;
        parse_builtin_params(0, "ee");
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST && pecc_opt_on(pecc_state, OPTI_IRHINT))
            ex = vtop->c.i ? 1 : 2;
        vpop();
        vtop->expect = ex;
        break;
    }
    case TOK_builtin_isnan:
    case TOK_builtin_isinf:
    case TOK_builtin_isfinite: {
        /* pecc: on a copy of x in a local (read once): isnan x !=
           x, isfinite d == d of d = x - x (an infinity's and a NaN's d is
           a NaN), isinf x == x and d != d; an integer is an error (as
           in gcc). Each a
           comparison of one value with itself: one ucomis and the parity
           flag (gen_opf; in the IR, where the local is a value,
           ir_fcmp_same) */
        int which = tok, at, size, align;
        CType ty;
        parse_builtin_params(0, "e");
        ty = vtop->type;
        if (!is_float(ty.t) || IS_VECTOR(ty.t))
            pecc_error("non-floating-point argument to %s", get_tok_str(which, NULL));
        if (nocode_wanted) {
            vpop();
            vpushi(0);
            break;
        }
        ty.t &= VT_BTYPE;
        size = type_size(&ty, &align);
        loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
        ir_frame_scalar(loc, &ty);
        at = loc;
        vset(&ty, VT_LOCAL | VT_LVAL, at);
        vswap();
        vstore();
        vpop();
        vset(&ty, VT_LOCAL | VT_LVAL, at);
        vset(&ty, VT_LOCAL | VT_LVAL, at);
        if (which == TOK_builtin_isnan) {
            gen_op(TOK_NE);
            break;
        }
        gen_op('-');
        if ((ty.t & VT_BTYPE) == VT_LDOUBLE) {
            /* (the x87 compare pops both: d from a local of its own twice) */
            int d;
            loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
            d = loc;
            vset(&ty, VT_LOCAL | VT_LVAL, d);
            vswap();
            vstore();
            vpop();
            vset(&ty, VT_LOCAL | VT_LVAL, d);
            vset(&ty, VT_LOCAL | VT_LVAL, d);
        } else {
            gv(RC_TYPE(ty.t));
            vdup();
        }
        gen_op(which == TOK_builtin_isfinite ? TOK_EQ : TOK_NE); /* (one value: the parity flag) */
        if (which == TOK_builtin_isinf) {
            vset(&ty, VT_LOCAL | VT_LVAL, at);
            vset(&ty, VT_LOCAL | VT_LVAL, at);
            gen_op(TOK_EQ);
            gen_op('&');
        }
        break;
    }
    case TOK_builtin_bit_cast:
        /* pecc: __builtin_bit_cast(type, e): e's bits as type (as
           clang's): both scalars of one size (integers, pointers, float,
           double); a move between register classes, an expression, so a
           function { return __builtin_bit_cast(T, x); } inlines (OPTI_INLINE) */
        parse_builtin_params(0, "te");
        gen_bit_cast(&vtop[-1].type);
        vswap();
        vpop();
        break;
    case TOK_builtin_types_compatible_p:
        parse_builtin_params(0, "tt");
        n = compare_types(&vtop[-1].type, &vtop[0].type, 1);
        vtop -= 2;
        vpushi(n);
        break;
    case TOK_builtin_choose_expr:
        {
            int64_t c;
            next();
            skip('(');
            c = expr_const64();
            skip(',');
            if (!c) {
                nocode_wanted++;
            }
            expr_eq();
            if (!c) {
                vpop();
                nocode_wanted--;
            }
            skip(',');
            if (c) {
                nocode_wanted++;
            }
            expr_eq();
            if (c) {
                vpop();
                nocode_wanted--;
            }
            skip(')');
        }
        break;
    case TOK_builtin_constant_p:
        parse_builtin_params(1, "e");
        n = 1;
        if ((vtop->r & (VT_VALMASK | VT_LVAL)) != VT_CONST
            || ((vtop->r & VT_SYM) && vtop->sym->a.addrtaken)
            )
            n = 0;
        vtop--;
        vpushi(n);
        break;
    case TOK_builtin_unreachable:
        parse_builtin_params(0, ""); /* just skip '()' */
        type.t = VT_VOID;
        vpush(&type);
        CODE_OFF();
        break;
    case TOK_builtin_frame_address:
    case TOK_builtin_return_address:
        {
            int tok1 = tok;
            int level;
            next();
            skip('(');
            level = expr_const();
            if (level < 0)
                pecc_error("%s only takes positive integers", get_tok_str(tok1, 0));
            skip(')');
            type.t = VT_VOID;
            mk_pointer(&type);
            vset(&type, VT_LOCAL, 0);       /* local frame */
            while (level--) {
                mk_pointer(&vtop->type);
                indir();                    /* -> parent frame */
            }
            if (tok1 == TOK_builtin_return_address) {
                // assume return address is just above frame pointer on stack
                vpushi(PTR_SIZE);
                gen_op('+');
                mk_pointer(&vtop->type);
                indir();
            }
        }
        break;
#ifdef PECC_TARGET_X86_64
    case TOK_builtin_va_arg_types:
        parse_builtin_params(0, "t");
        vpushi(classify_x86_64_va_arg(&vtop->type));
        vswap();
        vpop();
        break;
#endif

#ifdef PECC_TARGET_ARM64
    case TOK_builtin_va_start: {
        parse_va_start();
        //xx check types
        gen_va_start();
        vpushi(0);
        vtop->type.t = VT_VOID;
        break;
    }
    case TOK_builtin_va_arg: {
        parse_builtin_params(0, "et");
        type = vtop->type;
        vpop();
        //xx check types
        gen_va_arg(&type);
        vtop->type = type;
        break;
    }
#endif
#ifdef PECC_TARGET_ARM64
    case TOK___arm64_clear_cache: {
        parse_builtin_params(0, "ee");
        gen_clear_cache();
        vpushi(0);
        vtop->type.t = VT_VOID;
        break;
    }
#endif

    /* atomic operations */
    case TOK___atomic_store:
    case TOK___atomic_load:
    case TOK___atomic_exchange:
    case TOK___atomic_compare_exchange:
    case TOK___atomic_fetch_add:
    case TOK___atomic_fetch_sub:
    case TOK___atomic_fetch_or:
    case TOK___atomic_fetch_xor:
    case TOK___atomic_fetch_and:
    case TOK___atomic_fetch_nand:
    case TOK___atomic_add_fetch:
    case TOK___atomic_sub_fetch:
    case TOK___atomic_or_fetch:
    case TOK___atomic_xor_fetch:
    case TOK___atomic_and_fetch:
    case TOK___atomic_nand_fetch:
        parse_atomic(tok);
        break;

    /* pre operations */
    case TOK_INC:
    case TOK_DEC:
        t = tok;
        next();
        unary();
        inc(0, t);
        break;
    case '-':
        n = file->line_num;
        next();
        unary();
        if (IS_VECTOR(vtop->type.t)) { /* pecc, peccvec.c */
            vec_unary('-');
            break;
        }
        if (is_float(vtop->type.t)) {
            gen_opif(TOK_NEG);
        } else {
            t = vtop->type.t;
            vpushi(0);
            vswap();
            ub_op(TOK_NEG, n);
            if (IS_BITINT(t)) /* not promoted */
                gen_cast_s(t & ~VT_QUAL);
        }
        break;
    case TOK_LAND:
        if (!gnu_ext)
            goto tok_identifier;
        next();
#ifdef PECC_INLINE
        if (inl_dry_c)
            pecc_error("label address"); /* OPTI_INLINE: no expansion */
#endif
        /* allow to take the address of a label */
        if (tok < TOK_UIDENT)
            expect("label identifier");
        s = label_find(tok);
        /* OPTI_IR: a label of the function's own is lifted (an indirect
           jump goes to one of them, x86_64-ir.c's xl_dispatch); a local
           one (__label__) is not */
        {
            Sym *q;
            for (q = local_label_stack; q && s; q = q->prev)
                if (q == s)
                    ir_bad = 1;
        }
        if (!s) {
            s = label_push(&global_label_stack, tok, LABEL_FORWARD);
        } else {
            if (s->r == LABEL_DECLARED)
                s->r = LABEL_FORWARD;
        }
        if ((s->type.t & VT_BTYPE) != VT_PTR) {
            s->type.t = VT_VOID;
            mk_pointer(&s->type);
            s->type.t |= VT_STATIC;
        }
        vpushsym(&s->type, s);
        next();
        break;

    case TOK_GENERIC:
    {
        CType controlling_type;
        int has_default = 0;
        int has_match = 0;
        int learn = 0;
        TokenString *str = NULL;
        int saved_nocode_wanted = nocode_wanted;
        nocode_wanted &= ~CONST_WANTED_MASK;

        next();
        skip('(');
        if (parse_btype(&controlling_type, &ad, 0)) {
            /* C2y: _Generic(type, ...), the type as it is */
            int v;
            type_decl(&controlling_type, &ad, &v, TYPE_ABSTRACT);
            controlling_type.t &= ~VT_STORAGE;
        } else {
            expr_type(&controlling_type, expr_eq);
            convert_expression_type(&controlling_type);
        }

        nocode_wanted = saved_nocode_wanted;

        for (;;) {
            learn = 0;
            skip(',');
            if (tok == TOK_DEFAULT) {
                if (has_default)
                    pecc_error("too many 'default'");
                has_default = 1;
                if (!has_match)
                    learn = 1;
                next();
            } else {
                int v;
                parse_btype(&type, &ad, 0);
                type_decl(&type, &ad, &v, TYPE_ABSTRACT);
                if (compare_types(&controlling_type, &type, 0)) {
                    if (has_match) {
                      pecc_error("type match twice");
                    }
                    has_match = 1;
                    learn = 1;
                }
            }
            skip(':');
            if (learn) {
                if (str)
                    tok_str_free(str);
                skip_or_save_block(&str);
            } else {
                skip_or_save_block(NULL);
            }
            if (tok == ')')
                break;
        }
        if (!str) {
            char buf[60];
            type_to_str(buf, sizeof buf, &controlling_type, NULL);
            pecc_error("type '%s' does not match any association", buf);
        }
        begin_macro(str, 1);
        next();
        expr_eq();
        if (tok != TOK_EOF)
            expect(",");
        end_macro();
        next();
        break;
    }
    // special qnan , snan and infinity values
    case TOK___NAN__:
        n = 0x7fc00000;
special_math_val:
        vpushi(n);
        vtop->type.t = VT_FLOAT;
        next();
        break;
    case TOK___SNAN__:
        n = 0x7f800001;
        goto special_math_val;
    case TOK___INF__:
        n = 0x7f800000;
        goto special_math_val;

    default:
    tok_identifier:
        if (tok < TOK_UIDENT)
            pecc_error("expression expected before '%s'", get_tok_str(tok, &tokc));
        t = tok;
        next();
        s = sym_find(t);
        if (!s && vec_builtin(t)) /* pecc: __builtin_ia32_... (peccvec.c) */
            break;
        if (!s || IS_ASM_SYM(s)) {
            const char *name = get_tok_str(t, NULL);
            if (tok != '(')
                pecc_error("'%s' undeclared", name);
            RV_SCAN_STOP(); /* (an implicit declaration) */
            /* for simple function calls, we tolerate undeclared
               external reference to int() function */
            if (!func_old)
            pecc_warning_c(warn_implicit_function_declaration)(
                "implicit declaration of function '%s'", name);
            s = external_global_sym(t, &func_old_type);
        }
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN) {
            if ((s->type.t & VT_BTYPE) == VT_FUNC)
                rv_name(t); /* setjmp? */
            else if (!NOEVAL_WANTED)
                rv_use(s);
        }
#endif
        if ((s->type.t & VT_BTYPE) == VT_FUNC
            && pecc_opt_on(pecc_state, OPTI_STACKSHARE) && pecc_opt_twice_name(t))
            ss_pin(); /* OPTI_STACKSHARE: setjmp? */
        if ((s->type.t & VT_BTYPE) == VT_FUNC && pecc_opt_twice_name(t))
            ir_bad = 1; /* setjmp and its kin by name (OPTI_IR) */
        if ((s->type.t & VT_BTYPE) == VT_FUNC && (s->type.t & VT_STATIC) && !NOEVAL_WANTED
#ifdef PECC_REGVARS
            && rv_state != RV_SCAN /* (the body's first reading, OPTI_REGVARS: read again) */
#endif
            )
            ir_once_ref(t); /* IR.18: a static function's uses (ir_called_once) */

        r = s->r;
        /* A symbol that has a register is a local register variable,
           which starts out as VT_LOCAL value.  */
        if ((r & VT_VALMASK) < VT_CONST)
            r = (r & ~VT_VALMASK) | VT_LOCAL;

        vset(&s->type, r, s->c);
        /* Point to s as backpointer (even without r&VT_SYM).
           Will be used by at least the x86 inline asm parser for
           regvars.  */
        vtop->sym = s;
        /* OPTI_IR: its address, while unchanged, is the object's own */
        if ((r & (VT_VALMASK | VT_SYM)) == VT_LOCAL && s->c < 0)
            vtop->lstart = 1, vtop->lstart_c = s->c;

        if (r & VT_SYM) {
            vtop->c.i = 0;
        } else if (r == VT_CONST && IS_ENUM_VAL(s->type.t)) {
            vtop->c.i = s->enum_val;
            /* C23: a constant of an enum with a fixed underlying type has
               the enum's type */
            if (C23 && s->type.ref && (s->type.ref->c == 2 || (s->type.ref->c == 1 && (s->type.t & (VT_BTYPE | VT_UNSIGNED)) != VT_INT)))
                vtop->type.t = (vtop->type.t & ~VT_STRUCT_MASK) | VT_ENUM;
        }
#ifdef PECC_INLINE
        else if (r == (VT_CONST | VT_NONCONST))
            vtop->c.i = inl_cval(s->c); /* OPTI_INLINE: a constant parameter */
#endif
        break;
    }

    /* post operations */
    while (1) {
        if (tok == TOK_INC || tok == TOK_DEC) {
            inc(1, tok);
            next();
        } else if (tok == '.' || tok == TOK_ARROW) {
            int qualifiers, cumofs, osize, al;
            /* field */
            if (tok == TOK_ARROW)
                indir();
            qualifiers = vtop->type.t & VT_QUAL;
            test_lvalue();
            /* expect pointer on structure */
            next();
            s = find_field(&vtop->type, tok, &cumofs);
            osize = (vtop->type.t & VT_BTYPE) == VT_STRUCT ? type_size(&vtop->type, &al) : 0;
#ifdef PECC_TARGET_X86_64
            /* pecc: the offset into the address mode */
            if (gen_field_addrx(&s->type, cumofs))
                goto field_done;
#endif
#ifdef PECC_REGVARS
            /* pecc, OPTI_INDEX: p->a[i] */
            if (field_index(s, cumofs, qualifiers))
                continue;
#endif
            /* add field offset to pointer */
            gaddrof();
            vtop->type = char_pointer_type; /* change type to 'char *' */
            vpushi(cumofs);
            gen_op('+');
#ifdef PECC_TARGET_X86_64
        field_done:
#endif
            /* change type to field type, and set to lvalue */
            vtop->type = s->type;
            if (qualifiers)
                parse_btype_qualify(&vtop->type, qualifiers);
            /* an array is never an lvalue */
            if (!(vtop->type.t & VT_ARRAY)) {
                vtop->r |= VT_LVAL;
            }
            /* OPTI_IR: a scalar member: its load lies in the struct, every
               byte of which is there (ir_obj_load) */
            vtop->obj_size = 0;
            if (!(vtop->type.t & (VT_ARRAY | VT_VLA | VT_BITFIELD)) && osize > 0 && cumofs >= 0) {
                int bt = vtop->type.t & VT_BTYPE, fs = type_size(&vtop->type, &al);
                if ((bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG || bt == VT_PTR
                     || bt == VT_BOOL || bt == VT_FLOAT || bt == VT_DOUBLE)
                    && fs > 0 && fs <= 8 && cumofs + fs <= osize) {
                    vtop->obj_off = cumofs, vtop->obj_size = osize;
                    vtop->obj_r = vtop->r, vtop->obj_r2 = vtop->r2, vtop->obj_c = vtop->c.i;
                }
            }
            next();
        } else if (tok == '[') {
            next();
            if (IS_VECTOR(vtop->type.t))
                vec_subscript(); /* pecc: v[i] (peccvec.c) */
            else
            /* -fcheck-bounds: the index checked (bounds_rewrite), then
               the plain path below (none of the fast ones, which read the
               index's tokens themselves) */
            if (pecc_state->check_bounds && !(nocode_wanted & ~RV_SCAN_WANTED) && (vtop->type.t & VT_ARRAY)
                && vtop->type.ref && vtop->type.ref->c >= 2 && bounds_rewrite((unsigned long long)vtop->type.ref->c)) {
                gexpr();
                gen_op('+');
                indir();
            } else
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
            /* pecc, OPTI_VECTOR: base[i] in a vectorized body */
            if (vl_subscript())
                ;
            else
#endif
#ifdef PECC_REGVARS
            /* pecc, OPTI_INDEX: base[x + c] */
            if (index_fold(NULL))
                ;
            else
#endif
            {
            gexpr();
#ifdef PECC_TARGET_X86_64
            /* pecc: base + index * scale as the address mode */
            if (!gen_index_addrx())
#endif
            {
            gen_op('+');
            indir();
            }
            }
            skip(']');
        } else if (tok == '(') {
            SValue ret;
            Sym *sa;
            int nb_args, ret_nregs, ret_align = 1, regsize, variadic;
            int sret_p = 0, sal; /* (x86_64: a pointer slot, gfunc_sret_align) */
            TokenString *p, *p2;

            if (!tail && math_call())
                continue; /* pecc: an instruction */
#ifdef PECC_INLINE
            if (!tail && inl_call())
                continue; /* OPTI_INLINE: expanded */
#endif
            /* function call  */
            if ((vtop->type.t & VT_BTYPE) != VT_FUNC) {
                /* pointer test (no array accepted) */
                if ((vtop->type.t & (VT_BTYPE | VT_ARRAY)) == VT_PTR) {
                    vtop->type = *pointed_type(&vtop->type);
                    if ((vtop->type.t & VT_BTYPE) != VT_FUNC)
                        goto error_func;
                } else {
                error_func:
                    expect("function pointer");
                }
            } else {
                vtop->r &= ~VT_LVAL; /* no lvalue */
            }
            /* get return type */
            s = vtop->type.ref;
            /* pecc: -fstack-protector: alloca, also as __builtin_alloca
               (peccdefs.h's, named alloca) */
            if ((vtop->r & VT_SYM) && (vtop->sym->v == TOK_alloca
                                       || vtop->sym->asm_label == TOK_alloca))
                ssp_has |= SSP_HAS_ALLOCA;
            if ((vtop->r & VT_SYM) && (vtop->sym->v == TOK_alloca
                                       || vtop->sym->asm_label == TOK_alloca))
                ir_alloca = 1; /* the stack moves under the call (OPTI_IR) */
#ifdef PECC_REGVARS
            if (rv_state == RV_SCAN && s->f.func_rtwice)
                rv_no_regs(); /* returns twice (OPTI_REGVARS) */
#endif
            if (s->f.func_rtwice)
                ss_pin(); /* returns twice (OPTI_STACKSHARE) */
            if (s->f.func_rtwice)
                ir_bad = 1; /* returns twice (OPTI_IR) */
            next();
            sa = s->next; /* first parameter */
            nb_args = regsize = 0;
            ret.r2 = VT_CONST;
            /* compute first implicit argument if a structure is returned
               (pecc: or a vector passed as one, peccvec.c) */
            if ((s->type.t & VT_BTYPE) == VT_STRUCT || VEC_SRET(&s->type)) {
                variadic = (s->f.func_type == FUNC_ELLIPSIS);
                ret_nregs = gfunc_sret(&s->type, variadic, &ret.type,
                                       &ret_align, &regsize);
                if (ret_nregs <= 0) {
                    /* get some space for the returned structure */
                    size = type_size(&s->type, &align);
                    ssp_has |= SSP_HAS_ADDR; /* pecc: a return slot, as gcc's -strong */
#ifdef PECC_TARGET_ARM64
                /* On arm64, a small struct is return in registers.
                   It is much easier to write it to memory if we know
                   that we are allowed to write some extra bytes, so
                   round the allocated space up to a power of 2: */
                if (size < 16)
                    while (size & (size - 1))
                        size = (size | (size - 1)) + 1;
#endif
                    loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
                    ret.type = s->type;
                    ret.r = VT_LOCAL | VT_LVAL;
                    /* pass it as 'int' to avoid structure arg passing
                       problems */
                    vseti(VT_LOCAL, loc);
                    ret.c = vtop->c;
#ifdef PECC_TARGET_X86_64
                    if (ret_nregs == 0 && (sal = gfunc_sret_align(&s->type)) > 16) {
                        /* pecc: gcc's callee may store it aligned to
                           more than the frame's 16 (vmovdqa of a vector of
                           32 bytes): the place passed is in a region of its
                           own, at an address aligned here and kept in
                           sret_p, copied to the slot after the call */
                        CType st;
                        int region;
                        st.t = VT_SIZE_T, st.ref = NULL;
                        region = loc = (ir_frame_note((loc - size - sal + 16) & -16, loc), (loc - size - sal + 16) & -16);
                        sret_p = loc = (ir_frame_note(loc - PTR_SIZE, loc), loc - PTR_SIZE);
                        vtop--;
                        vset(&st, VT_LOCAL, region);
                        vpushs(sal - 16);
                        gen_op('+');
                        vpushs(-sal);
                        gen_op('&');
                        vset(&st, VT_LOCAL | VT_LVAL, sret_p);
                        vswap();
                        vstore();
                        vpop();
                        vset(&st, VT_LOCAL | VT_LVAL, sret_p);
                    }
#endif
                    if (ret_nregs < 0)
                      vtop--;
                    else
                      nb_args++;
                }
            } else {
                ret_nregs = 1;
                ret.type = s->type;
            }

            if (ret_nregs > 0) {
                /* return in register */
                ret.c.i = 0;
                PUT_R_RET(&ret, ret.type.t);
            }

            p = NULL;
            if (tok != ')') {
                r = pecc_state->reverse_funcargs;
                for (;;) {
                    if (r) {
                        skip_or_save_block(&p2);
                        p2->prev = p, p = p2;
                    } else {
                        expr_eq();
                        gfunc_param_typed(s, sa);
                    }
                    nb_args++;
                    if (sa)
                        sa = sa->next;
                    if (tok == ')')
                        break;
                    skip(',');
                }
            }
            if (sa)
                pecc_error("too few arguments to function");

            if (p) { /* with reverse_funcargs */
                for (n = 0; p; p = p2, ++n) {
                    p2 = p, sa = s;
                    do {
                        sa = sa->next, p2 = p2->prev;
                    } while (p2 && sa);
                    p2 = p->prev;
                    begin_macro(p, 1), next();
                    expr_eq();
                    gfunc_param_typed(s, sa);
                    end_macro();
                }
                vrev(n);
            }

            next();
            vcheck_cmp(); /* the generators don't like VT_CMP on vtop */
            /* pecc: musttail: the call that ends the statement is a
               jump (x86_64-gen.c), the code after it none */
            if (tail && tok == ';') {
                musttail_check(s, ret_nregs);
                gfunc_tail = 1;
            } else
                tail = 0;
            ir_ncalls_at = ir_ncalls; /* (ir_call_noret: this call's note only) */
            gfunc_call(nb_args);
            gfunc_tail = 0;
            if (sret_p) {
                /* pecc: the result from its aligned place to its slot */
                CType pt = s->type;
                mk_pointer(&pt);
                vset(&s->type, VT_LOCAL | VT_LVAL, ret.c.i);
                vset(&pt, VT_LOCAL | VT_LVAL, sret_p);
                indir();
                vstore();
                vpop();
            }
            if (tail) {
                tail_made = 1;
                CODE_OFF(); /* (what follows the jump: no code) */
            }

#ifndef PECC_TARGET_X86_64
            if (ret_nregs < 0) {
                vsetc(&ret.type, ret.r, &ret.c);
#else
            if (gfunc_ret_part(&s->type, 0, &ret.type) >= 0) {
                /* pecc: a struct in a general and an xmm register
                   (x86_64-gen.c): each part stored into a slot of its own
                   type */
                CType pt;
                int addr;
                size = type_size(&s->type, &align);
                loc = (ir_frame_note((loc - 16) & -align, loc), (loc - 16) & -align);
                addr = loc;
                r = gfunc_ret_part(&s->type, 1, &pt);
                vsetc(&pt, r, &ret.c);  /* (held while the first is stored) */
                r = gfunc_ret_part(&s->type, 0, &pt);
                vset(&pt, VT_LOCAL | VT_LVAL, addr);
                vsetc(&pt, r, &ret.c);
                vstore();
                vtop--;
                gfunc_ret_part(&s->type, 1, &pt);
                vset(&pt, VT_LOCAL | VT_LVAL, addr + 8);
                vswap();
                vstore();
                vtop--;
                vset(&s->type, VT_LOCAL | VT_LVAL, addr);
#endif
            } else {
                /* return value */
#ifndef PECC_TARGET_X86_64
                n = ret_nregs;
                while (n > 1) {
                    int rc = reg_classes[ret.r] & ~(RC_INT | RC_FLOAT);
                    /* We assume that when a structure is returned in multiple
                       registers, their classes are consecutive values of the
                       suite s(n) = 2^n */
                    rc <<= --n;
                    for (r = 0; r < NB_REGS; ++r)
                        if (reg_classes[r] & rc)
                            break;
                    vsetc(&ret.type, r, &ret.c);
                }
#endif
                vsetc(&ret.type, ret.r, &ret.c);
                vtop->r2 = ret.r2;

                /* handle packed struct return */
                if (((s->type.t & VT_BTYPE) == VT_STRUCT || VEC_SRET(&s->type)) && ret_nregs) {
                    int addr, offset;

                    size = type_size(&s->type, &align);
                    /* We're writing whole regs often, make sure there's enough
                       space.  Assume register size is power of 2.  */
                    size = (size + regsize - 1) & -regsize;
                    if (ret_align > align)
                        align = ret_align;
                    loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
                    addr = loc;
                    offset = 0;
                    for (;;) {
                        vset(&ret.type, VT_LOCAL | VT_LVAL, addr + offset);
                        vswap();
                        vstore();
                        /* pecc: not vtop--: a struct of a long double comes
                           in st0, and what stays there fills the x87's stack
                           (tests/opt/165_x87_struct_return.c) */
                        vpop();
                        if (--ret_nregs == 0)
                          break;
                        offset += regsize;
                    }
                    vset(&s->type, VT_LOCAL | VT_LVAL, addr);
                }

                /* Promote char/short return values. This is matters only
                   for calling function that were not compiled by PECC and
                   only on some architectures.  For those where it doesn't
                   matter we expect things to be already promoted to int,
                   but not larger.  */
                t = s->type.t & VT_BTYPE;
                if (t == VT_BYTE || t == VT_SHORT || t == VT_BOOL) {
#ifdef PROMOTE_RET
                    vtop->r |= BFVAL(VT_MUSTCAST, 1);
#else
                    vtop->type.t = VT_INT;
#endif
                }
            }
            if (s->f.func_noreturn) {
                ir_call_noret();
                CODE_OFF();
            }
        } else {
            break;
        }
    }
    /* C23: a constexpr object, its member or element: the value ('sym'
       is something else for VT_CMP) */
    if ((vtop->r & VT_LVAL)
        && ((vtop->r & VT_VALMASK) == VT_CONST || (vtop->r & VT_VALMASK) == VT_LOCAL)
        && vtop->sym && vtop->sym->a.constexpr_)
        constexpr_fold();
}

#ifndef precedence_parser /* original top-down parser */

static void expr_prod(void)
{
    int t;

    unary();
    while ((t = tok) == '*' || t == '/' || t == '%') {
        next();
        unary();
        gen_op(t);
    }
}

static void expr_sum(void)
{
    int t;

    expr_prod();
    while ((t = tok) == '+' || t == '-') {
        next();
        expr_prod();
        gen_op(t);
    }
}

static void expr_shift(void)
{
    int t;

    expr_sum();
    while ((t = tok) == TOK_SHL || t == TOK_SAR) {
        next();
        expr_sum();
        gen_op(t);
    }
}

static void expr_cmp(void)
{
    int t;

    expr_shift();
    while (((t = tok) >= TOK_ULE && t <= TOK_GT) ||
           t == TOK_ULT || t == TOK_UGE) {
        next();
        expr_shift();
        gen_op(t);
    }
}

static void expr_cmpeq(void)
{
    int t;

    expr_cmp();
    while ((t = tok) == TOK_EQ || t == TOK_NE) {
        next();
        expr_cmp();
        gen_op(t);
    }
}

static void expr_and(void)
{
    expr_cmpeq();
    while (tok == '&') {
        next();
        expr_cmpeq();
        gen_op('&');
    }
}

static void expr_xor(void)
{
    expr_and();
    while (tok == '^') {
        next();
        expr_and();
        gen_op('^');
    }
}

static void expr_or(void)
{
    expr_xor();
    while (tok == '|') {
        next();
        expr_xor();
        gen_op('|');
    }
}

static void expr_landor(int op);

static void expr_land(void)
{
    expr_or();
    if (tok == TOK_LAND)
        expr_landor(tok);
}

static void expr_lor(void)
{
    expr_land();
    if (tok == TOK_LOR)
        expr_landor(tok);
}

# define expr_landor_next(op) op == TOK_LAND ? expr_or() : expr_land()
#else /* defined precedence_parser */
# define expr_landor_next(op) unary(), expr_infix(precedence(op) + 1)
# define expr_lor() unary(), expr_infix(1)

static int precedence(int tok)
{
    switch (tok) {
        case TOK_LOR: return 1;
        case TOK_LAND: return 2;
        case '|': return 3;
        case '^': return 4;
        case '&': return 5;
        case TOK_EQ: case TOK_NE: return 6;
 relat: case TOK_ULT: case TOK_UGE: return 7;
        case TOK_SHL: case TOK_SAR: return 8;
        case '+': case '-': return 9;
        case '*': case '/': case '%': return 10;
        default:
            if (tok >= TOK_ULE && tok <= TOK_GT)
                goto relat;
            return 0;
    }
}
static unsigned char prec[256];
static void init_prec(void)
{
    int i;
    for (i = 0; i < 256; i++)
        prec[i] = precedence(i);
}
#define precedence(i) ((unsigned)i < 256 ? prec[i] : 0)

static void expr_landor(int op);

/* pecc: contraction (-ffp-contract=fast, #pragma STDC FP_CONTRACT
   ON): a * b + c, a * b - c, c + a * b and c - a * b of one floating type
   become one fused multiply-add (one rounding) where the target has it.
   The product at vtop[-1], vtop is not made (fma_defer) when the + or -
   that takes it is the next operation at this level: on its left (the
   operator after it is + or - and this loop does it), or on its right
   (this loop does the right side of a + or -, fma_rhs, and the product is
   its last operation); the + or - then makes the three one (fma_fuse).
   fma_at: vtop - vstack of the deferred product's second factor, -1. */
static int fma_at = -1, fma_rhs;

/* contraction here: -ffp-contract, or the last #pragma STDC FP_CONTRACT
   of this file above this line */
static int fp_contract_at(void)
{
    PECCState *s1 = pecc_state;
    int i, on = s1->fp_contract;
    for (i = 0; i < s1->nb_fp_pragmas; i++)
        if (s1->fp_pragmas[i].line <= file->line_num && !strcmp(s1->fp_pragmas[i].file, file->true_filename))
            on = s1->fp_pragmas[i].on;
    return on;
}

static int fma_defer(int p, int rhs)
{
    int bt = vtop->type.t & VT_BTYPE;
    if (nocode_wanted || fma_at >= 0 || !fp_contract_at()
        || (bt != VT_DOUBLE && bt != VT_FLOAT) || (vtop[-1].type.t & VT_BTYPE) != bt
        || IS_VECTOR(vtop->type.t) || IS_VECTOR(vtop[-1].type.t)
        || !gen_mathf_has(MATHF_FMA, bt)
        || ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
            && (vtop[-1].r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
        return 0;
    if (p <= precedence('+') && (tok == '+' || tok == '-')) {
        fma_at = vtop - vstack;     /* the left of the + or - after it */
        return 1;
    }
    if (rhs && precedence(tok) < precedence('*')
        && (is_float(vtop[-2].type.t) ? (vtop[-2].type.t & VT_BTYPE) == bt
                                      : is_integer_btype(vtop[-2].type.t & VT_BTYPE))) {
        fma_at = vtop - vstack;     /* the right of the + or - before it */
        return 1;
    }
    return 0;
}

/* op (+ or -) of the deferred product and the other operand: one fused
   multiply-add; 0 (nothing done) when no product waits there */
static int fma_fuse(int op)
{
    CType type;
    if (fma_at < 0)
        return 0;
    type = vstack[fma_at].type;
    if (fma_at == vtop - vstack - 1) {      /* a b c: a * b op c */
        fma_at = -1;
        if (!is_float(vtop->type.t) ? !is_integer_btype(vtop->type.t & VT_BTYPE)
                                    : (vtop->type.t & VT_BTYPE) != (type.t & VT_BTYPE)) {
            vrott(3);                       /* c a b: the product, then op as ever */
            gen_op('*');
            vswap();
            gen_op(op);
            return 1;
        }
        gen_cast(&type);
        if (op == '-')
            gen_opif(TOK_NEG);              /* a * b + -c */
    } else if (fma_at == vtop - vstack) {   /* c a b: c op a * b */
        fma_at = -1;
        vrotb(3);                           /* a b c */
        vrotb(3);                           /* b c a */
        if (op == '-')
            gen_opif(TOK_NEG);              /* -a * b + c */
        vrott(3);                           /* a b c */
        gen_cast(&type);                    /* c, an integer: the type */
    } else {
        return 0;
    }
    gen_mathf(MATHF_FMA);
    vtop->type = type;
    return 1;
}

static void expr_infix(int p)
{
    int t = tok, p2, rhs = fma_rhs, line;
    fma_rhs = 0;
    while ((p2 = precedence(t)) >= p) {
        if (t == TOK_LOR || t == TOK_LAND) {
            expr_landor(t);
        } else {
            line = file->line_num;
            next();
            unary();
            if (precedence(tok) > p2) {
                fma_rhs = (t == '+' || t == '-') && fma_at < 0; /* (pecc) */
                expr_infix(p2 + 1);
                fma_rhs = 0;
            }
            if (t == '*' && fma_defer(p, rhs))
                ;                           /* (pecc: fma_fuse makes it) */
            else if ((t != '+' && t != '-') || !fma_fuse(t))
                ub_op(t, line);
        }
        t = tok;
    }
}
#endif

/* Assuming vtop is a value used in a conditional context
   (i.e. compared with zero) return 0 if it's false, 1 if
   true and -1 if it can't be statically determined.  */
static int condition_3way(void)
{
    int c = -1;
    if ((vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST &&
        (!(vtop->r & VT_SYM) || !vtop->sym->a.weak)) {
        vdup();
        gen_cast_s(VT_BOOL);
        c = vtop->c.i;
        vpop();
    }
    return c;
}

static void expr_landor(int op)
{
    int t = 0, cc = 1, f = 0, i = op == TOK_LAND, c;
    for (;;) {
        c = f ? i : condition_3way();
        if (c < 0)
            save_regs(1), cc = 0;
        else if (c != i)
            nocode_wanted++, f = 1;
        if (tok != op)
            break;
        if (c < 0)
            t = gvtst(i, t);
        else
            vpop();
        next();
        expr_landor_next(op);
    }
    if (cc || f) {
        vpop();
        if (pp_expr) /* in #if, intmax_t */
            vpush64(VT_LLONG, i ^ f);
        else
            vpushi(i ^ f);
        gsym(t);
        nocode_wanted -= f;
    } else {
        gvtst_set(i, t);
    }
}

static int is_cond_bool(SValue *sv)
{
    if ((sv->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
        && (sv->type.t & VT_BTYPE) == VT_INT)
        return (unsigned)sv->c.i < 2;
    if (sv->r == VT_CMP)
        return 1;
    return 0;
}

#ifdef PECC_REGVARS
/* pecc, phase TO (OPTI_NORETURN, OPTI_COLD
   "Optimizing pecc"): c ? x : f(args) with f noreturn, as Personal C's
   checked index p[i < n ? i : pc_oob(...)] and its check (i < n ? (void)0
   : pc_oob_v(...)).

   OPTI_NORETURN. -O0 saves every register the value stack holds before
   the jump on c (save_regs(1)), so that both operands begin and end with
   the stack in the same places: the two paths join after the third. Here
   they never join: f's call does not return, so the code after the
   expression is reached only through x. So:
   * nothing is saved before the jump: x's code runs straight on from the
     condition's, and what x's code needs (a register, get_reg()) it saves
     itself, on that one path, as any straight code does;
   * f's code reads nothing of the entries below it on the value stack
     (its arguments are expressions of their own: no '{', so no
     statement, label or jump out; tok_peek_cond_call), and what it stores
     before its call would serve only the f path, which ends in the call.
     So the stack is kept aside (x's code left it as the code after the
     expression needs it), the entries below are constants while f's code
     is generated (its call saves no register: none holds anything f's
     path needs; a temporary's frame slot it may take again is never read
     on that path after), and the stack is put back after it, f's value
     dropped. Nothing x86_64-opt.c remembers about registers (opt_last) is
     used in f's code (opt_else_begin): at run time f's path comes from
     the jump, before x's code, so a register x's code loaded holds
     nothing there;
   * x's value is loaded where -O0 loads it, before f's code (an lvalue
     read at the same point), and is the expression's value as it is,
     converted to the type both give; no move into a common register;
   * the call must be f's and not return: f is a declared function (not a
     pointer) with the noreturn attribute, which no inlining expands
     (inl_record), and the call is the whole third operand; after it the
     code must be off (CODE_OFF() after the call), else an internal error
     stops the compile (never wrong code).
   The layout stays -O0's: jcc to f; x; jmp past f; f; past f:.

   OPTI_COLD (with OPTI_NORETURN): f's code goes after the function's end
   (after its epilogue), so x follows the jump on c and the jmp past f is
   gone: the common path falls through with one jump not taken. f's code
   is generated into a section of its own (cold_sec, never output) and
   copied after the function's code by nr_cold_flush(): its relocations
   moved with it, the jumps on c resolved to it. The copy is the same code
   at another address: every jump inside it is relative to it and resolved
   in it (no label outside it is jumped to: no statement in it), and every
   address it takes of anything else is a relocation (calls, data,
   globals), which moves with it. -g gives no line for it (pecc_debug_line()
   writes none outside text_section): its addresses belong to the line of
   the code before. */

#ifndef SHF_PRIVATE
#define SHF_PRIVATE 0x80000000  /* peccelf.c's: not output */
#endif

static void expr_cond(void);

static int nr_cond_ok(void)
{
    int v;
    Sym *s;
    SValue *p;

    if (nocode_wanted || nr_in_else || !pecc_opt_on(pecc_state, OPTI_NORETURN))
        return 0;
    v = tok_peek_cond_call();
    if (!v)
        return 0;
    s = sym_find(v);
    if (!s || (s->type.t & (VT_BTYPE | VT_TYPEDEF)) != VT_FUNC
        || !s->type.ref->f.func_noreturn)
        return 0;
    /* an x87 value (long double) on the stack: its register stack is not
       one pecc's snapshot describes; left to -O0 */
    for (p = vstack; p <= vtop; p++)
        if ((p->type.t & VT_BTYPE) == VT_LDOUBLE)
            return 0;
    return 1;
}

static int nr_cond_begin(void)
{
    return nr_cond_ok() && pecc_opt(pecc_state, OPTI_NORETURN);
}

/* the rest of expr_cond() for such an expression, the current token the
   second operand's first */
static void expr_cond_noreturn(void)
{
    int tt, u = 0, cold, n, saved_ind = 0, saved_ncw = 0, held;
    Section *saved_sec = NULL;
    SValue sv, *keep, *sv2;
    CType type;

    cold = pecc_opt(pecc_state, OPTI_COLD);
    /* OPTI_CHECKS: with f after the function, c is true after the jump */
    held = cold && opt_check_hold();
    tt = gvtst(1, 0); /* to f when c is false */
    if (held)
        opt_check_add();
    gexpr();
    if ((vtop->type.t & VT_BTYPE) == VT_FUNC)
        mk_pointer(&vtop->type);
    /* x's value now, as -O0 loads it here: a comparison's flags into a
       register, an lvalue read */
    vcheck_cmp();
    if ((vtop->r & VT_LVAL) && (vtop->type.t & VT_BTYPE) != VT_VOID
        && (vtop->type.t & VT_BTYPE) != VT_STRUCT && !(vtop->type.t & VT_ARRAY)
        && !VEC_MEM(&vtop->type))
        gv(RC_TYPE(vtop->type.t));
    sv = *vtop;
    vtop--; /* no vpop so that FP stack is not flushed */

    n = vtop - vstack + 1;
    keep = pecc_malloc((n + 1) * sizeof(SValue));
    memcpy(keep, vstack, n * sizeof(SValue));
    if (cold) {
        if (!cold_sec) {
            cold_sec = new_section(pecc_state, ".cold", SHT_PROGBITS, SHF_PRIVATE);
            cold_sec->reloc = new_section(pecc_state, ".rela.cold", SHT_RELX, SHF_PRIVATE);
            cold_sec->reloc->sh_entsize = sizeof(ElfW_Rel);
            cold_sec->reloc->link = symtab_section;
        }
        saved_sec = cur_text_section;
        saved_ind = ind;
        saved_ncw = nocode_wanted;
        CODE_ON(); /* f's code is reached by the jump, as at gsym(tt) */
        cur_text_section = cold_sec;
        ind = cold_sec->data_offset;
        cold_fix = pecc_realloc(cold_fix, (cold_nfix + 2) * sizeof(int));
        cold_fix[cold_nfix++] = tt;
        cold_fix[cold_nfix++] = ind;
    } else {
        u = gjmp(0);
        gsym(tt);
    }
    /* f's code sees no entry below its own: each a constant 0 while it is
       generated, so its call saves none of them (stores only the f path
       would run, before a call that does not return) */
    for (sv2 = vstack; sv2 <= vtop; sv2++) {
        memset(sv2, 0, sizeof *sv2);
        sv2->type.t = VT_INT;
        sv2->r = sv2->r2 = VT_CONST;
    }
    opt_else_begin(cold);
    nr_in_else = 1;
    skip(':');
    expr_cond();
    nr_in_else = 0;
    if (!(nocode_wanted & CODE_OFF_BIT))
        pecc_error("internal compiler error: a noreturn call returns (OPTI_NORETURN)");
    if ((vtop->type.t & VT_BTYPE) == VT_FUNC)
        mk_pointer(&vtop->type);
    if (!combine_types(&type, &sv, vtop, '?'))
        type_incompatibility_error(&sv.type, &vtop->type,
            "type mismatch in conditional expression (have '%s' and '%s')");
    /* the stack as x's code left it (f's value dropped with it) */
    memcpy(vstack, keep, n * sizeof(SValue));
    vtop = vstack + n - 1;
    pecc_free(keep);
    if (cold) {
        cold_sec->data_offset = ind;
        cur_text_section = saved_sec;
        ind = saved_ind;
        nocode_wanted = saved_ncw;
    } else {
        gsym(u); /* reached from x only */
    }
    opt_else_end(cold);
    vtop++;
    *vtop = sv;
    gen_cast(&type);
}

/* gen_function(): f's code after the function's, ind its end */
static void nr_cold_flush(void)
{
    ElfW_Rel *rel, *end;
    int base = ind, len, i;

    if (!cold_nfix) {
        if (cold_sec) {
            cold_sec->data_offset = cold_sec->reloc->data_offset = 0;
            ir_notes_drop(cold_sec); /* (OPTI_IR: the notes of code gone) */
        }
        return;
    }
    len = cold_sec->data_offset;
    if (ind + len > cur_text_section->data_allocated)
        section_realloc(cur_text_section, ind + len);
    memcpy(cur_text_section->data + ind, cold_sec->data, len);
    ind += len;
    rel = (ElfW_Rel *)cold_sec->reloc->data;
    end = (ElfW_Rel *)(cold_sec->reloc->data + cold_sec->reloc->data_offset);
    for (; rel < end; rel++)
        put_elf_reloca(symtab_section, cur_text_section, base + rel->r_offset,
                       ELFW(R_TYPE)(rel->r_info), ELFW(R_SYM)(rel->r_info),
                       rel->r_addend);
    for (i = 0; i < cold_nfix; i += 2)
        gsym_addr(cold_fix[i], base + cold_fix[i + 1]);
    ir_notes_move(cold_sec, cur_text_section, base); /* (OPTI_IR: every note about f's code, f now here) */
    cold_nfix = 0;
    cold_sec->data_offset = cold_sec->reloc->data_offset = 0;
}
#endif

static void expr_cond(void)
{
    int tt, u, r1, r2, rc, t1, t2, islv, c, g;
    SValue sv;
    CType type;

    expr_lor();
    if (tok == '?') {
        next();
#ifdef PECC_REGVARS
        /* OPTI_CHECKS: a check made before, its register unchanged:
           the condition is 1, f(...) not generated (x86_64-opt.c) */
        if (tok != ':' && vtop->r == VT_CMP && nr_cond_ok() && opt_check_known()) {
            vtop->r = VT_CONST;
            vtop->c.i = 1;
            vtop->type.t = VT_INT;
            vtop->type.ref = NULL;
            vtop->sym = NULL;
        }
#endif
        c = condition_3way();
        g = (tok == ':' && gnu_ext);
#ifdef PECC_REGVARS
        if (!g && c < 0 && nr_cond_begin()) {
            expr_cond_noreturn();
            return;
        }
#endif
        tt = 0;
        if (!g) {
            if (c < 0) {
                save_regs(1);
                tt = gvtst(1, 0);
            } else {
                vpop();
            }
        } else if (c < 0) {
            /* needed to avoid having different registers saved in
               each branch */
            save_regs(1);
            gv_dup();
            tt = gvtst(0, 0);
        }

        if (c == 0)
          nocode_wanted++;
        if (!g)
          gexpr();

        if ((vtop->type.t & VT_BTYPE) == VT_FUNC)
          mk_pointer(&vtop->type);
        sv = *vtop; /* save value to handle it later */
        vtop--; /* no vpop so that FP stack is not flushed */

        if (g) {
            u = tt;
        } else if (c < 0) {
            u = gjmp(0);
            gsym(tt);
        } else
          u = 0;

        if (c == 0)
          nocode_wanted--;
        if (c == 1)
          nocode_wanted++;
        skip(':');
        expr_cond();

        if ((vtop->type.t & VT_BTYPE) == VT_FUNC)
          mk_pointer(&vtop->type);

        /* cast operands to correct type according to ISOC rules */
        if (!combine_types(&type, &sv, vtop, '?'))
          type_incompatibility_error(&sv.type, &vtop->type,
            "type mismatch in conditional expression (have '%s' and '%s')");

        if (c < 0 && is_cond_bool(vtop) && is_cond_bool(&sv)) {
            /* optimize "if (f ? a > b : c || d) ..." for example, where normally
               "a < b" and "c || d" would be forced to "(int)0/1" first, whereas
               this code jumps directly to the if's then/else branches. */
            t1 = gvtst(0, 0);
            t2 = gjmp(0);
            gsym(u);
            vpushv(&sv);
            /* combine jump targets of 2nd op with VT_CMP of 1st op */
            gvtst_set(0, t1);
            gvtst_set(1, t2);
            gen_cast(&type);
            //  pecc_warning("two conditions expr_cond");
            return;
        }

        /* keep structs lvalue by transforming `(expr ? a : b)` to `*(expr ? &a : &b)` so
           that `(expr ? a : b).mem` does not error  with "lvalue expected" */
        islv = VT_STRUCT == (type.t & VT_BTYPE) || VEC_MEM(&type);

        /* now we convert second operand */
        if (c != 1) {
            gen_cast(&type);
            if (islv) {
                mk_pointer(&vtop->type);
                gaddrof();
            }
        }

        rc = islv ? RC_INT : RC_TYPE(type.t); /* pecc: a vector in memory (peccvec.c) */
        /* for long longs, we use fixed registers to avoid having
           to handle a complicated move */
        if (USING_TWO_WORDS(type.t))
          rc = RC_RET(type.t);

        tt = r2 = 0;
        if (c < 0) {
            if (type.t != VT_VOID)
                r2 = gv(rc);
            tt = gjmp(0);
        }
        gsym(u);
        if (c == 1)
          nocode_wanted--;

        /* this is horrible, but we must also convert first
           operand */
        if (c != 0) {
            *vtop = sv;
            gen_cast(&type);
            if (islv) {
                mk_pointer(&vtop->type);
                gaddrof();
            }
        }

        if (c < 0) {
            if (type.t != VT_VOID) {
                r1 = gv(rc);
                move_reg(r2, r1, islv ? &vtop->type : &type);
                vtop->r = r2;
            }
            gsym(tt);
        }

        if (islv)
          indir();
    }
}

static void expr_eq(void)
{
    int t, line;

    expr_cond();
    if ((t = tok) == '=' || TOK_ASSIGN(t)) {
        test_lvalue();
        line = file->line_num;
        next();
        if (t == '=') {
            expr_eq();
        } else {
            vdup();
            expr_eq();
            ub_op(TOK_ASSIGN_OP(t), line);
        }
        vstore();
    }
}

ST_FUNC void gexpr(void)
{
    expr_eq();
    if (tok == ',') {
        do {
            vread_volatile();
            vpop();
            next();
            expr_eq();
        } while (tok == ',');

        /* convert array & function to pointer */
        convert_expression_type(&vtop->type);

        /* make builtin_constant_p((1,2)) return 0 (like on gcc) */
        if ((vtop->r & VT_VALMASK) == VT_CONST && nocode_wanted && !CONST_WANTED)
            if (vtop->type.t != VT_VOID && (vtop->type.t & VT_BTYPE) != VT_STRUCT)
                gv(RC_TYPE(vtop->type.t));
    }
}

/* parse a constant expression and return value in vtop.  */
static void expr_const1(void)
{
    nocode_wanted += CONST_WANTED_BIT;
    expr_cond();
    nocode_wanted -= CONST_WANTED_BIT;
}

/* parse an integer constant and return its value. */
static inline int64_t expr_const64(void)
{
    int64_t c;
    expr_const1();
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM | VT_NONCONST)) != VT_CONST)
        expect("constant expression");
    c = vtop->c.i;
    vpop();
    return c;
}

/* parse an integer constant and return its value.
   Complain if it doesn't fit 32bit (signed or unsigned).  */
ST_FUNC int expr_const(void)
{
    int c;
    int64_t wc = expr_const64();
    c = wc;
    if (c != wc && (unsigned)c != wc)
        pecc_error("constant exceeds 32 bit");
    return c;
}

/* ------------------------------------------------------------------------- */
/* return from function */

#ifndef PECC_TARGET_ARM64
static void gfunc_return(CType *func_type)
{
    if ((func_type->t & VT_BTYPE) == VT_STRUCT || VEC_SRET(func_type)) {
        CType type, ret_type;
        int ret_align, ret_nregs, regsize;
        ret_nregs = gfunc_sret(func_type, func_var, &ret_type,
                               &ret_align, &regsize);
        if (0 == ret_nregs) {
            /* if returning structure, must copy it to implicit
               first pointer arg location */
            type = *func_type;
            mk_pointer(&type);
            vset(&type, VT_LOCAL | VT_LVAL, func_vc);
            indir();
            vswap();
            /* copy structure value to pointer */
            vstore();
        } else {
            /* returning structure packed into registers */
            int size, addr, align, rc, n;
            size = type_size(func_type,&align);
            if (ret_nregs * regsize > size ||
                ((align & (ret_align - 1))
                 && ((vtop->r & VT_VALMASK) < VT_CONST /* pointer to struct */
                     || (vtop->c.i & (ret_align - 1))
                     ))) {
                if (ret_nregs * regsize > size)
                    size = ret_nregs * regsize;
                if (ret_align > align)
                    align = ret_align;
                loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
                addr = loc;
                type = *func_type;
                vset(&type, VT_LOCAL | VT_LVAL, addr);
                vswap();
                vstore();
                vpop();
                vset(&ret_type, VT_LOCAL | VT_LVAL, addr);
            }
            vtop->type = ret_type;
            rc = RC_RET(ret_type.t);
#ifdef PECC_TARGET_X86_64
            {
                /* pecc: a struct in a general and an xmm register
                   (x86_64-gen.c): each part of its own type, into its own
                   register */
                CType pt;
                int pr = gfunc_ret_part(func_type, 0, &pt);
                if (pr >= 0)
                    vtop->type = pt, rc = reg_classes[pr] & ~(RC_INT | RC_FLOAT);
            }
#endif
            //printf("struct return: n:%d t:%02x rc:%02x\n", ret_nregs, ret_type.t, rc);
            for (n = ret_nregs; --n > 0;) {
                vdup();
                gv(rc);
                vswap();
                incr_offset(regsize);
                /* We assume that when a structure is returned in multiple
                   registers, their classes are consecutive values of the
                   suite s(n) = 2^n */
                rc <<= 1;
#ifdef PECC_TARGET_X86_64
                {
                    CType pt;
                    int pr = gfunc_ret_part(func_type, ret_nregs - n, &pt);
                    if (pr >= 0)
                        vtop->type = pt, rc = reg_classes[pr] & ~(RC_INT | RC_FLOAT);
                }
#endif
            }
            gv(rc);
            vtop -= ret_nregs - 1;
        }
    } else {
        gv(RC_RET(func_type->t));
    }
    vtop--; /* NOT vpop() because on x86 it would flush the fp stack */
}
#endif

static void check_func_return(void)
{
    if ((func_vt.t & VT_BTYPE) == VT_VOID)
        return;
    if ((!strcmp(funcname, "main") || func_old)
        && (func_vt.t & VT_BTYPE) == VT_INT) {
        /* main returns 0 by default */
        vpushi(0);
        gfunc_return(&func_vt);
    } else {
        pecc_warning("function might return no value: '%s'", funcname);
    }
}

/* ------------------------------------------------------------------------- */
/* switch/case */

static int case_cmp(uint64_t a, uint64_t b)
{
    if (cur_switch->sv.type.t & VT_UNSIGNED)
        return a < b ? -1 : a > b;
    else
        return (int64_t)a < (int64_t)b ? -1 : (int64_t)a > (int64_t)b;
}

static int case_cmp_qs(const void *pa, const void *pb)
{
    return case_cmp((*(struct case_t**)pa)->v1, (*(struct case_t**)pb)->v1);
}

static void case_sort(struct switch_t *sw)
{
    struct case_t **p;
    if (sw->n < 2)
        return;
    qsort(sw->p, sw->n, sizeof *sw->p, case_cmp_qs);
    p = sw->p;
    while (p < sw->p + sw->n - 1) {
        if (case_cmp(p[0]->v2, p[1]->v1) >= 0) {
            int l1 = p[0]->line, l2 = p[1]->line;
            /* using special format "%i:..." to show specific line */
            pecc_error("%i:duplicate case value", l1 > l2 ? l1 : l2);
        } else if (p[0]->v2 + 1 == p[1]->v1 && p[0]->ind == p[1]->ind) {
            /* treat "case 1: case 2: case 3:" like "case 1 ... 3: */
            p[1]->v1 = p[0]->v1;
            pecc_free(p[0]);
            memmove(p, p + 1, (--sw->n - (p - sw->p)) * sizeof *p);
        } else
            ++p;
    }
}

static int gcase(struct case_t **base, int len, int dsym)
{
    struct case_t *p;
    int t, l2, e;

    t = vtop->type.t & VT_BTYPE;
    if (t != VT_LLONG)
        t = VT_INT;
    while (len) {
        /* binary search while len > 8, else linear */
        l2 = len > 8 ? len/2 : 0;
        p = base[l2];
        vdup(), vpush64(t, p->v2);
        if (l2 == 0 && p->v1 == p->v2) {
            gen_op(TOK_EQ); /* jmp to case when equal */
            gsym_addr(gvtst(0, 0), p->ind);
        } else {
            /* case v1 ... v2 */
            gen_op(TOK_GT); /* jmp over when > V2 */
            if (len == 1) /* last case test jumps to default when false */
                dsym = gvtst(0, dsym), e = 0;
            else
                e = gvtst(0, 0);
            vdup(), vpush64(t, p->v1);
            gen_op(TOK_GE); /* jmp to case when >= V1 */
            gsym_addr(gvtst(0, 0), p->ind);
            dsym = gcase(base, l2, dsym);
            gsym(e);
        }
        ++l2, base += l2, len -= l2;
    }
    /* jump automagically will suppress more jumps */
    return gjmp(dsym);
}

#ifdef PECC_TARGET_X86_64
/* IR.3 (-fopt-irjtab, with the IR): a dense switch (XJ_MIN values or more,
   XJ_DENSE of each 100 from the lowest to the highest, at most XJ_SPAN
   apart) as one == a value, in order, the default last: the IR makes such
   a chain one table (x86_64-ir.c's xj_chain), where gcase's binary search
   and ranges would hide it. 0 when it is not one, nothing made */
static int gcase_flat(struct case_t **base, int len)
{
    int t = (vtop->type.t & VT_BTYPE) == VT_LLONG ? VT_LLONG : VT_INT, i;
    uint64_t span, nv = 0, k;
    int64_t lo = 0, hi = 0, a, b;
    if (!len)
        return 0;
    /* (the values as signed numbers of the compare's width, as the IR
       takes them: an unsigned switch on 0xfffffffe, 0, 1 is dense) */
    for (i = 0; i < len; i++) {
        a = t == VT_LLONG ? (int64_t)base[i]->v1 : (int32_t)base[i]->v1;
        b = t == VT_LLONG ? (int64_t)base[i]->v2 : (int32_t)base[i]->v2;
        if (a > b)
            return 0;
        if (!i || a < lo)
            lo = a;
        if (!i || b > hi)
            hi = b;
    }
    if (lo < -0x40000000LL || hi > 0x40000000LL)
        return 0;
    span = (uint64_t)(hi - lo);
    if (span >= XJ_SPAN)
        return 0;
    for (i = 0; i < len; i++)
        nv += (uint64_t)base[i]->v2 - (uint64_t)base[i]->v1 + 1;
    if (nv < XJ_MIN || nv * 100 < XJ_DENSE * (span + 1) || !pecc_opt(pecc_state, OPTI_IRJTAB))
        return 0;
    for (i = 0; i < len; i++)
        for (k = 0; k <= (uint64_t)base[i]->v2 - (uint64_t)base[i]->v1; k++) {
            vdup(), vpush64(t, base[i]->v1 + k);
            gen_op(TOK_EQ);
            gsym_addr(gvtst(0, 0), base[i]->ind);
        }
    return 1;
}
#endif

static void end_switch(void)
{
    struct switch_t *sw = cur_switch;
    dynarray_reset(&sw->p, &sw->n);
    cur_switch = sw->prev;
    pecc_free(sw);
}

/* ------------------------------------------------------------------------- */
/* __attribute__((cleanup(fn))) */

/* The value a scope leaves (a return value, a statement expression's) is
   read before its cleanups run: they may change or free what it is read
   from. Only vtop, and whatever lvalue it is: `return *p` reads through a
   pointer (pecc: upstream saved only named variables, and every
   one on the value stack, so an assignment's target below a statement
   expression, `x = ({ ... })`, was replaced by a temporary). */
static void save_lvalues(void)
{
    if (vtop < vstack || !(vtop->r & VT_LVAL) || (vtop->type.t & VT_BTYPE) == VT_VOID)
        return;
    if (vtop->type.t & VT_BITFIELD) {
        gv(RC_TYPE(vtop->type.t));
        return;
    }
    {
        int align, size = type_size(&vtop->type, &align);
        int r2, l;
        SValue v = *vtop;
        temp_kind = vtop->type.t & VT_BTYPE;
        if (temp_kind == VT_STRUCT)
            temp_kind = 0;
        l = get_temp_local_var(size, align, &r2);
        vset(&v.type, VT_LOCAL | VT_LVAL, l), vtop->r2 = r2;
        vpushv(&v);
        vstore();
        vtop[-1] = vtop[0];
        --vtop;
    }
}

static void try_call_scope_cleanup(Sym *stop)
{
    Sym *cls = cur_scope->cl.s;
    for (; cls != stop; cls = cls->next) {
        Sym *fs = cls->cleanup_func;
        Sym *vs = cls->cleanup_sym;
        save_lvalues();
        vpushsym(&fs->type, fs);
        vset(&vs->type, vs->r, vs->c);
        vtop->sym = vs;
        mk_pointer(&vtop->type);
        gaddrof();
        gfunc_call(1);
    }
}

static void try_call_cleanup_goto(Sym *cleanupstate)
{
    Sym *oc, *cc;
    int ocd, ccd;

    if (!cur_scope->cl.s)
        return;

    /* search NCA of both cleanup chains given parents and initial depth */
    ocd = cleanupstate ? cleanupstate->v & ~SYM_FIELD : 0;
    for (ccd = cur_scope->cl.n, oc = cleanupstate; ocd > ccd; --ocd, oc = oc->next)
      ;
    for (cc = cur_scope->cl.s; ccd > ocd; --ccd, cc = cc->next)
      ;
    for (; cc != oc; cc = cc->next, oc = oc->next, --ccd)
      ;

    try_call_scope_cleanup(cc);
}

/* call 'func' for each __attribute__((cleanup(func))) */
static void block_cleanup(struct scope *o)
{
    int jmp = 0;
    Sym *g, **pg;
    for (pg = &pending_gotos; (g = *pg) && g->c > o->cl.n;) {
        if (g->cleanup_label->r & LABEL_FORWARD) {
            Sym *pcl = g->next;
            if (!jmp)
                jmp = gjmp(0);
            gsym(pcl->jnext);
            try_call_scope_cleanup(o->cl.s);
            pcl->jnext = gjmp(0);
            if (!o->cl.n)
                goto remove_pending;
            g->c = o->cl.n;
            pg = &g->prev;
        } else {
    remove_pending:
            *pg = g->prev;
            sym_free(g);
        }
    }
    gsym(jmp);
    try_call_scope_cleanup(o->cl.s);
}

/* ------------------------------------------------------------------------- */
/* VLA */

static void vla_restore(int loc)
{
    if (loc)
        gen_vla_sp_restore(loc);
}

static void vla_leave(struct scope *o)
{
    struct scope *c = cur_scope, *v = NULL;
    for (; c != o && c; c = c->prev)
      if (c->vla.num)
        v = c;
    if (v)
      vla_restore(v->vla.locorig);
}

/* ------------------------------------------------------------------------- */
/* OPTI_STACKSHARE (pecc, phase LC2, "Optimizing
   pecc"): blocks that cannot be live together share frame space. pecc gives
   each local its frame slot at its declaration (loc goes down) and never
   gives it back, so sibling blocks, `if (x) { char a[4000]; } else { char
   b[4000]; }`, need the sum of their locals. Here a region (a compound
   block, a loop) remembers loc where it begins; where it ends, loc goes
   back there, so what follows is given the same space again, and the frame
   is the lowest loc reached (ss_low; gen_function() puts it into loc
   before the epilogue).

   The condition under which giving the space back keeps the program's
   meaning: nothing that is allocated in the region is used after it ends,
   and the region does not run again after code that used its space unless
   it is entered at its beginning. That holds when:
     - every object allocated in it lives at most until the region ends:
       a block's locals and compound literals (their lifetime is the block,
       C11 6.2.4p6, 6.5.2.5p5: an object whose address escapes keeps its
       slot for the whole block), the temporaries of its expressions (a
       call's return slot, saved registers: their full expression ends in
       it), the iteration statement's compound literals (a loop is a block,
       6.8.5p5); a statement expression's block is no region, as its value
       may be one of its objects, nor a block nested in it through blocks
       only (STMT_EXPR is passed on: pecc keeps the value of such a block's
       last expression statement, `({ { s; } })`);
     - nothing outside the region refers to its space when it ends: the
       value stack holds only constants when it begins (a statement leaves
       nothing on it; a pending value in a statement expression, which a
       call in the region could save to a temporary inside it, means no
       region), and the temporaries pecc reuses (arr_temp_local_vars)
       allocated in it are forgotten;
     - code that runs before the region's end at run time is parsed before
       it: the condition of a do loop, and the condition and increment of
       a loop tested at the bottom (loop_rotate), are parsed after the
       body: the loop is a region, and they are given space below the
       body's (ss_loop_body);
     - the region is entered only at its beginning, and left once: no
       label is defined in it (a goto may come back into it after a
       sibling used its space; case labels come only from their switch's
       head, before its body), nothing in it names setjmp or another
       function that returns twice or calls one declared so (a longjmp may
       come back into it; setjmp called through a pointer whose type does
       not say returns_twice is not seen, as gcc needs the attribute there
       too to keep values in registers, and C11 7.13p3 allows setjmp only
       as a macro), and it has no variably modified type (the
       stack pointer's and the sizes' slots). Each of these pins every
       region open (ss_pin);
     - not in OPTI_REGVARS' pass 1 (which finds locals by their frame
       offsets; it makes no decision).
   Each region given back is one decision (pecc_opt), where it ends; also in
   code pecc then drops (after a return, as the jump peephole), which keeps
   the count the same for the same source. */

struct ss_region {
    int loc;            /* loc where it began */
    int low;            /* the enclosing region's ss_low */
    int pins;           /* ss_pins where it began */
    int on;
    int inl;            /* a loop's: the enclosing inl_low (below) */
    int irs;            /* OPTI_IR: the scope open where it began (ir_scope) */
};

/* OPTI_INLINE's frame given back (inl_call) and a loop tested at the
   bottom (do, loop_rotate), with or without OPTI_STACKSHARE: its condition
   and increment, parsed after the body, run before the body runs again,
   so they get space below what the body's expansions gave back (as
   ss_loop_body), and their own expansions give back nothing (a compound
   literal of the condition lives for the whole loop, 6.8.5p5, and comes
   after them: the next pass's expansion would write it) */
static int inl_low;     /* the lowest loc given back since the loop body
                           began (0: none) */
static int inl_cond;    /* > 0: such a condition or increment is parsed */

static void inl_loop_begin(struct ss_region *r)
{
    r->inl = inl_low;
    inl_low = 0;
}

static void inl_loop_cond(struct ss_region *r)
{
    if (inl_low < loc)
        loc = inl_low;
    if (r->inl < inl_low)
        inl_low = r->inl; /* (the enclosing loop's body has it too) */
    inl_cond++;
}
static int ss_low;      /* the lowest loc in the open regions (0: none) */
static int ss_pins;     /* labels, setjmp calls and VLAs so far (counts) */

static void ss_pin(void)
{
    ++ss_pins;
}

static void ss_begin(struct ss_region *r)
{
    SValue *p;

    r->on = 0;
    if (!pecc_opt_on(pecc_state, OPTI_STACKSHARE))
        return;
#ifdef PECC_REGVARS
    if (rv_state == RV_SCAN)
        return;
#endif
    for (p = vstack; p <= vtop; p++)
        if ((p->r & (VT_VALMASK | VT_LVAL)) != VT_CONST)
            return;
    r->on = 1;
    r->loc = loc;
    r->low = ss_low;
    r->pins = ss_pins;
    ss_low = loc;
#ifdef PECC_TARGET_X86_64
    /* (OPTI_IR: a scope of its own, IR.22) */
    r->irs = ir_scope;
    if (pecc_opt_on(pecc_state, OPTI_IR))
        ir_scope_open();
#endif
}

/* the lowest loc since r began */
static int ss_region_low(struct ss_region *r)
{
    return loc < ss_low ? loc : ss_low;
}

/* a loop's condition and increment, parsed after its body, run before the
   body's region ends: they get space below the body's */
static void ss_loop_body(struct ss_region *r)
{
    if (r->on)
        loc = ss_region_low(r);
}

#define SS_IR_KEEP 512
static void ss_end(struct ss_region *r)
{
    int low, i, n, ir_keep;

    if (!r->on)
        return;
    low = ss_region_low(r);
    ss_low = low < r->low ? low : r->low;
    /* (under the IR, a region of a few scalars keeps its space: the IR
       makes such locals values (ir_promote) when each frame slot holds one
       kind and width of thing, which sharing a slot between sibling
       blocks' locals breaks; the space shared is for arrays and structs.
       IR.22: the IR shares it, after ir_promote, by the region's scope:
       the region's temporaries are forgotten as when its space is given
       back, and its scope ends ok) */
    ir_keep = pecc_opt_on(pecc_state, OPTI_IR) && r->loc - low <= SS_IR_KEEP;
    if (loc < r->loc && ss_pins == r->pins && pecc_opt(pecc_state, OPTI_STACKSHARE)) {
#ifdef PECC_TARGET_X86_64
        if (ir_scope > r->irs)
            ir_scope_ok[ir_scope] = 1;
#endif
        if (!ir_keep)
            loc = r->loc;
        /* the temporaries allocated in it (below where it began): those
           added since it began, the end of the list (one made before it
           is above it, and loc never rises above r->loc in it); a value
           names a temporary by its index, so none before them moves */
        for (n = 0; n < nb_temp_local_vars
                    && arr_temp_local_vars[n].location >= r->loc; n++)
            ;
        for (i = n; i < nb_temp_local_vars; i++)
            if (arr_temp_local_vars[i].location >= r->loc)
                pecc_internal_error("stackshare: a temporary out of order");
        nb_temp_local_vars = n;
    }
#ifdef PECC_TARGET_X86_64
    ir_scope = r->irs;
#endif
}

/* ------------------------------------------------------------------------- */
/* local scopes */

static void new_scope(struct scope *o)
{
    /* copy and link previous scope */
    *o = *cur_scope;
    o->prev = cur_scope;
    cur_scope = o;
    cur_scope->vla.num = 0;

    /* record local declaration stack position */
    o->lstk = local_stack;
    o->llstk = local_label_stack;
    ++local_scope;
}

static void prev_scope(struct scope *o, int is_expr)
{
    vla_leave(o->prev);

    if (o->cl.s != o->prev->cl.s)
        block_cleanup(o->prev);

    if (debug_modes)
        pecc_debug_end_scope(o->lstk, !is_expr);

    /* pop locally defined labels */
    label_pop(&local_label_stack, o->llstk, is_expr);

    /* In the is_expr case (a statement expression is finished here),
       vtop might refer to symbols on the local_stack.  Either via the
       type or via vtop->sym.  We can't pop those nor any that in turn
       might be referred to.  To make it easier we don't roll back
       any symbols in that case; some upper level call to block() will
       do that.  We do have to remove such symbols from the lookup
       tables, though.  sym_pop will do that.  */

    /* pop locally defined symbols */
    sym_pop(&local_stack, o->lstk, is_expr);
    cur_scope = o->prev;
    --local_scope;
}

/* leave a scope via break/continue(/goto) */
static void leave_scope(struct scope *o)
{
    if (!o)
        return;
    try_call_scope_cleanup(o->cl.s);
    vla_leave(o);
}

/* short versiona for scopes with 'if/do/while/switch' which can
   declare only types (of struct/union/enum) */
static void new_scope_s(struct scope *o)
{
    o->lstk = local_stack;
    ++local_scope;
}

static void prev_scope_s(struct scope *o)
{
    sym_pop(&local_stack, o->lstk, 0);
    --local_scope;
}

/* ------------------------------------------------------------------------- */
/* call block from 'for do while' loops */

static void lblock(int *bsym, int *csym)
{
    struct scope *lo = loop_scope, *co = cur_scope;
    int *b = co->bsym, *c = co->csym;
    if (csym) {
        co->csym = csym;
        loop_scope = co;
    }
    co->bsym = bsym;
    block(0);
    co->bsym = b;
    if (csym) {
        co->csym = c;
        loop_scope = lo;
    }
}

/* ------------------------------------------------------------------------- */
/* Loops tested at the bottom (pecc, phase TO: OPTI_LOOPS,
   TO.4)

   -O0:      while:  T: cond; jz X; body; jmp T; X:
             for:    init; T: cond; jz X; jmp B; C: incr; jmp T;
                     B: body; jmp C; X:
   OPTI_LOOPS:
             while:  jmp T; B: body; T: cond; jnz B; X:
             for:    init; jmp T; B: body; C: incr; T: cond; jnz B; X:
                     (no cond: init; B: body; C: incr; jmp B)

   continue goes to C (to T in a while), break to X. The condition and the
   increment are read where they stand as tokens (loop_save: macros already
   expanded, line numbers kept for errors and -g) and parsed and generated
   from them after the body (loop_expr_begin/end).

   The condition under which this keeps the program's meaning: (a) each
   expression is evaluated at the same points of the run as at -O0: cond
   before each iteration (the first through the jump to T, the others after
   the body and incr, continue included), incr after each iteration, break
   past both; and (b) parsing an expression after the body gives it the
   meaning it has where it stands. (a) holds by the jumps above. For (b) a
   name in cond or incr must find the same declaration after the body:
     - The body cannot declare into the loop's scope: it is parsed in a scope
       of its own (only a statement other than a compound one could, with a
       tag or enumerator in an expression statement). That scope ends right
       after the body, earlier than at -O0, where nothing is parsed between
       the end of the body and the end of the loop.
     - cond and incr themselves declare nothing the body or each other could
       see: an expression can declare only tags and enumerators (struct,
       union, enum in casts, sizeof, compound literals; those in statement
       expressions are declarations too). loop_save refuses (-O0 code) every
       struct, union or enum that is not followed by the name of a tag
       visible here, or is followed by '{' or ':' after it: a reference to
       a visible tag declares nothing.
     - The tokens are those after preprocessing, so macros, __LINE__ and
       __COUNTER__ are what they were; an unprefixed string literal keeps
       its source (loop_tok_add), so joined to a wide one it is read as at
       -O0 (str_merge).
     - Labels in a statement expression of cond or incr move with it; a
       jump into a statement expression is not allowed (gcc), a jump out of
       one and the jumps of the body are resolved as before (forward or
       backward, both are handled).
     - The exception, which changes no valid program: a block-scope
       declaration of a name with linkage in the body (`extern int a[10];`,
       a function's) merges into the file-scope symbol in pecc, so cond and
       incr parsed after the body see its type too. C makes the two types
       compatible, so this gives a type only where -O0 has none (an
       incomplete array completed: sizeof(a) is an error at -O0), or a
       prototype where -O0 calls an unprototyped function whose
       definition the prototype describes (a mismatched call there is
       undefined). Refusing it would need the body's declarations before
       the body is generated, which a one-pass parse does not have.
   And (c) the value stack holds nothing in a register, the CPU flags or
   pending jumps (loop_vstack_clear): the first code that needs a register
   saves such a value or makes its jumps land there, and that code is now
   in the body, which the entry jump skips, where at -O0 it was at the head
   that always runs. Only a statement expression has values on the stack
   at a statement (`({ a && b; while (c) ...; })`: the jumps of a && b).
   Not done (the -O0 code): under nocode_wanted (TO.3), for a condition that is a
   single integer constant or true/false (pecc folds it: `while (1)` already
   jumps once per iteration, `while (0)` generates nothing), and a `for`
   with neither condition nor increment (one jump already). `do` already
   tests at the bottom. */

/* add the current token to s; an unprefixed string literal as its source,
   which next() reads again as at -O0 (str_tok_source, str_merge) */
static void loop_tok_add(TokenString *s)
{
    CString raw, src;
    CValue cv;

    if (tok == TOK_STR) {
        cstr_new(&raw);
        if (str_tok_source(&raw)) {
            cstr_new(&src);
            cstr_ccat(&src, '"');
            if (raw.size > 1) /* (cstr_cat takes 0 for strlen) */
                cstr_cat(&src, raw.data, raw.size - 1);
            cstr_ccat(&src, '"');
            cstr_ccat(&src, 0);
            cv = tokc;
            tokc.str.size = src.size;
            tokc.str.data = src.data;
            tok = TOK_PPSTR;
            tok_str_add_tok(s);
            tok = TOK_STR;
            tokc = cv;
            cstr_free(&src);
            cstr_free(&raw);
            return;
        }
        cstr_free(&raw);
    }
    tok_str_add_tok(s);
}

/* the tokens of an expression up to ';' or ')' (or a stray '}', ']') at
   nesting level 0, the current token being its first; *ok = 0 if they might
   declare a tag or enumerator (see above) */
static TokenString *loop_save(int *ok)
{
    TokenString *s = tok_str_alloc();
    int level = 0, tag = 0, t;

    while ((t = tok) != TOK_EOF
           && (level || (t != ';' && t != ')' && t != '}' && t != ']'))) {
        if (tag == 1) {
            /* struct/union/enum: a visible tag's name must follow */
            if (t < TOK_UIDENT || !struct_find(t))
                *ok = 0;
            tag = 2;
        } else {
            /* and no body or enum type after it */
            if (tag == 2 && (t == '{' || t == ':'))
                *ok = 0;
            tag = 0;
        }
        if (t == TOK_STRUCT || t == TOK_UNION || t == TOK_ENUM)
            tag = 1;
        loop_tok_add(s);
        next();
        if (t == '(' || t == '[' || t == '{')
            level++;
        else if (t == ')' || t == ']' || t == '}')
            level--;
    }
    if (tag == 1)
        *ok = 0;
    return s;
}

/* whether the saved condition is a single integer constant or true/false
   in parentheses or none: the ones pecc folds and -O0 handles best */
static int loop_const(TokenString *s)
{
    int i = 0, n = 0, t;

    while (i < s->len) {
        t = s->str[i];
        if (t == '(' || t == ')') {
            i += 1;
        } else if (t == TOK_TRUE || t == TOK_FALSE) {
            i += 1, n++;
        } else if (t == TOK_LINENUM || t == TOK_CINT || t == TOK_CUINT
#if LONG_SIZE == 4
                   || t == TOK_CLONG || t == TOK_CULONG
#endif
                   ) {
            i += 2, n += t != TOK_LINENUM;
        } else if (t == TOK_CLLONG || t == TOK_CULLONG
#if LONG_SIZE == 8
                   || t == TOK_CLONG || t == TOK_CULONG
#endif
                   ) {
            i += 3, n++;
        } else
            return 0;
    }
    return n == 1;
}

/* whether every value on the value stack is a constant or in memory: no
   register, CPU flags or pending jumps (condition (c) above) */
static int loop_vstack_clear(void)
{
    SValue *sv;
    int v;

    for (sv = vstack; sv <= vtop; sv++) {
        v = sv->r & VT_VALMASK;
        if (v < VT_CONST || v == VT_CMP || v == VT_JMP || v == VT_JMPI
            || (sv->r2 & VT_VALMASK) < VT_CONST)
            return 0;
    }
    return 1;
}

/* append the tokens of src to dst */
static void loop_tok_copy(TokenString *dst, TokenString *src)
{
    int i;
    for (i = 0; i < src->len; i++)
        tok_str_add(dst, src->str[i]);
}

/* parse the expression saved in s (freed at its end) as the next tokens;
   the current token comes after it again at loop_expr_end, an unprefixed
   string literal by its source (loop_tok_add; unget_tok would lose it:
   `({ while (c) ...; "\xe9" L"b"; })`).
   The tokens' file is fname, the one they were read in: when the body
   ends in another (`#line 500 "other.c"` in it, or the end of an included
   file) the current file is named fname while they are parsed, for
   messages and -g (pecc_debug_newfile, as `#line` does), and gets its name
   back at loop_expr_end; the old name is returned for it, NULL if the
   same. */
static char *loop_expr_begin(TokenString *s, const char *fname)
{
    TokenString *u = tok_str_alloc();
    char *old = NULL;

    tok_str_add(s, TOK_EOF);
    if (tok != TOK_EOF)
        loop_tok_add(u);
    tok_str_add(u, 0);
    if (strcmp(file->filename, fname)) {
        old = pecc_strdup(file->filename);
        pstrcpy(file->filename, sizeof file->filename, fname);
        pecc_debug_newfile(pecc_state);
    }
    begin_macro(u, 1);
    begin_macro(s, 1);
    next();
    return old;
}

static void loop_expr_end(int c, char *old)
{
    if (tok != TOK_EOF)
        pecc_error("'%c' expected (got '%s')", c, get_tok_str(tok, &tokc));
    if (old) {
        pstrcpy(file->filename, sizeof file->filename, old);
        pecc_free(old);
        pecc_debug_newfile(pecc_state);
    }
    end_macro();
    next();
}

/* a while (is_for 0: the current token is '(') or the rest of a for after
   its init (is_for 1: the current token begins the condition): generated
   tested at the bottom, 1; or 0 and the tokens read are given back, for the
   -O0 code to read them */
static int loop_rotate(int is_for)
{
    TokenString *cond, *incr = NULL, *back;
    struct scope o;
    struct ss_region sr; /* OPTI_STACKSHARE: the loop */
    int ok = 1, semi = 0, a = 0, b = 0, j = 0, d;
    char *fname, *old;

    if (nocode_wanted || !pecc_opt_on(pecc_state, OPTI_LOOPS))
        return 0;
    if (!is_for)
        skip('(');
    fname = pecc_strdup(file->filename);
    cond = loop_save(&ok);
    if (is_for) {
        if (tok == ';') {
            next(), semi = 1;
            incr = loop_save(&ok);
        } else
            ok = 0;
    }
    if (tok != ')' || (cond->len == 0 && !is_for)
        || (cond->len && loop_const(cond))
        || (cond->len == 0 && incr && incr->len == 0)
        || !loop_vstack_clear()
        || strcmp(file->filename, fname)) /* the header in two files */
        ok = 0;

    if (ok && pecc_opt(pecc_state, OPTI_LOOPS)) {
        next(); /* ')' */
        if (cond->len)
            j = gjmp(0);
        d = gind();
        ss_begin(&sr);
        inl_loop_begin(&sr);
        new_scope_s(&o);
        lblock(&a, &b);
        prev_scope_s(&o);
        ss_loop_body(&sr); /* the condition and increment below the body */
        inl_loop_cond(&sr);
        gsym(b);
        if (incr && incr->len) {
            old = loop_expr_begin(incr, fname);
            gexpr();
            vpop();
            loop_expr_end(')', old);
        } else if (incr)
            tok_str_free(incr);
        if (cond->len) {
            gsym(j);
            old = loop_expr_begin(cond, fname);
            gexpr();
#ifdef PECC_REGVARS
            gsym_back(gvtst(0, 0), d); /* OPTI_SHORTJMP */
#else
            gsym_addr(gvtst(0, 0), d);
#endif
            loop_expr_end(is_for ? ';' : ')', old);
        } else {
            tok_str_free(cond);
            gjmp_addr(d);
        }
        inl_cond--;
        ss_end(&sr);
        gsym(a);
        pecc_free(fname);
        return 1;
    }

    /* given back: what was read, then the current token */
    back = tok_str_alloc();
    if (!is_for)
        tok_str_add(back, '(');
    loop_tok_copy(back, cond);
    if (semi) {
        tok_str_add(back, ';');
        loop_tok_copy(back, incr);
    }
    tok_str_add(back, 0);
    tok_str_free(cond);
    if (incr)
        tok_str_free(incr);
    pecc_free(fname);
    unget_tok(0);
    begin_macro(back, 1);
    next();
    return 0;
}

#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
/* ------------------------------------------------------------------------- */
/* pecc, OPTI_VECTOR: a counted loop over arrays, element by element,
   W elements at a time (PECC-OPTIMIZER.md TO.4 "The loop vectorizer"):

       for (init; i < n; i++)              (also ++i, i += 1)
           a[i] = e;  b[i] op= e; ...      (a statement or a block of them)

   e of a[i], b[i] ... (the counter alone as the index), scalars, constants,
   + - * and, for integers, & | ^ ~ << >> (>> not inside a char or short
   expression: C computes those in int), for floating types / , unary -,
   parentheses. Every array (a pointer in a register
   variable, or an array object) has the same element type, a 1, 2, 4 or
   8-byte integer, float or double, and the operations are ones the vector
   unit does (x86_64-vgen.c: no 8-bit or 64-bit multiply, no 8-bit shift,
   no 64-bit >> of a signed); the counter, n (or a constant) and every
   scalar are register variables (so no store through the arrays changes
   them: their addresses are never taken). Before the loop, when no array
   stored to overlaps another within W elements (else the loop as it is),
   or, for an array b only read and never after the first statement that
   stores to a, when a is at b or below it, or W elements or more above
   it (a forward copy into a lower place, memmove's: each round reads its
   W elements of b before it stores any of a):

       if (i < n && (unsigned long long)n - (unsigned long long)i >= W)
           do {
               the body, each a[i] the W elements a[i] ... a[i + W - 1];
               i += W;
           } while ((unsigned long long)n - (unsigned long long)i >= W);

   then the loop as written does the rest (fewer than W, or all of them
   when the arrays overlap). Element by element the vectors compute what
   the scalar code does in its order: each element depends only on the
   elements of its own index, and a later statement reads what an earlier
   one stored. Only in the code-generating pass of a function (RV_GEN), at
   -O2 (`vector`), W = 32 bytes of elements with AVX2 (AVX for float and
   double), 16 below; vzeroupper at the vector loop's exit after 32. */

#define VL_MAX 256      /* tokens of a body */
#define VL_ARRAYS 16

/* the tokens of s, line numbers left out, into t[] and v[] (at most n): how
   many, -1 if more or a string */
static int vl_tokens(TokenString *s, int *t, CValue *v, int n)
{
    const int *p = s->str, *e = s->str + s->len;
    int k = 0, x;
    CValue cv;

    while (p < e) {
        cv.tab[0] = cv.tab[1] = 0;
        tok_get(&x, &p, &cv);
        if (x == TOK_LINENUM)
            continue;
        if (x == 0 || x == TOK_EOF)
            break;
        if (k == n || x == TOK_PPSTR || x == TOK_STR || x == TOK_PPNUM)
            return -1;
        if (!TOK_HAS_VALUE(x))
            x &= ~SYM_FIELD;
        t[k] = x, v[k] = cv, k++;
    }
    return k;
}

static int vl_int_const(int t)
{
    return t == TOK_CINT || t == TOK_CUINT || t == TOK_CLONG || t == TOK_CULONG || t == TOK_CLLONG
        || t == TOK_CULLONG || t == TOK_CCHAR;
}

/* a local in a register variable, of an integer type (int_ok) or of the
   type t (want: VT_BTYPE | VT_UNSIGNED bits) */
static Sym *vl_regvar(int v, int want, int int_ok)
{
    Sym *s = sym_find(v);
    SValue sv;
    int t;
    if (!s || (s->type.t & (VT_STORAGE | VT_VOLATILE | VT_ARRAY | VT_BITFIELD)) & ~VT_STATIC
        || (s->type.t & VT_STATIC) || (s->r & (VT_VALMASK | VT_LVAL)) != (VT_LOCAL | VT_LVAL))
        return NULL;
    memset(&sv, 0, sizeof sv);
    sv.type = s->type, sv.r = s->r, sv.c.i = s->c;
    if (!rv_regmask || rv_reg_of(&sv) < 0)
        return NULL;
    t = s->type.t & (VT_BTYPE | VT_UNSIGNED);
    if (int_ok ? !is_integer_btype(t & VT_BTYPE) || (t & VT_BTYPE) == VT_BOOL : t != want)
        return NULL;
    return s;
}

/* an array of the loop: a pointer in a register variable or an array
   object (local or global); its element type in *elem */
static int vl_array(int v, CType *elem)
{
    Sym *s = sym_find(v);
    SValue sv;
    int bt;
    if (!s || (s->type.t & (VT_VOLATILE | VT_BITFIELD | VT_VLA)) || (s->type.t & VT_TYPEDEF) == VT_TYPEDEF)
        return 0;
    if ((s->type.t & VT_BTYPE) != VT_PTR)
        return 0;
    *elem = *pointed_type(&s->type);
    bt = elem->t & VT_BTYPE;
    if ((elem->t & (VT_VOLATILE | VT_ARRAY | VT_BITFIELD))
        || !(bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG || bt == VT_FLOAT
             || bt == VT_DOUBLE))
        return 0;
    if (s->type.t & VT_ARRAY)                       /* an array object: its address is fixed */
        return ((s->r & (VT_VALMASK | VT_LVAL)) == (VT_LOCAL | VT_LVAL)
                || (s->r & (VT_VALMASK | VT_SYM)) == (VT_CONST | VT_SYM));
    if ((s->type.t & VT_STATIC) || (s->r & (VT_VALMASK | VT_LVAL)) != (VT_LOCAL | VT_LVAL))
        return 0;
    memset(&sv, 0, sizeof sv);
    sv.type = s->type, sv.r = s->r, sv.c.i = s->c;
    return rv_regmask && rv_reg_of(&sv) >= 0;
}

/* whether the vector unit does op on elements of type bt (signed: sgn) */
static int vl_op_ok(int op, int bt, int sgn, int es)
{
    int fp = bt == VT_FLOAT || bt == VT_DOUBLE;
    switch (op) {
    case TOK_A_ADD: case TOK_A_SUB: /* (not '+', '-': either may be unary) */
        return 1;
    case '*': case TOK_A_MUL:
        return fp || es == 2 || es == 4;
    case '/': case TOK_A_DIV:
        return fp;
    case '&': case '|': case '^': case '~': case TOK_A_AND: case TOK_A_OR: case TOK_A_XOR:
        return !fp;
    case TOK_SHL: case TOK_A_SHL:
        return !fp && es > 1;
    case TOK_A_SAR:                                 /* (of the element itself) */
        return !fp && es > 1 && !(es == 8 && sgn);
    case TOK_SAR:
        /* C shifts a char or short promoted to int: what an operation
           before it carried past the element's bits comes back down */
        return !fp && es >= 4 && !(es == 8 && sgn);
    }
    return 0;
}

static int loop_vec_check(TokenString *cond, TokenString *incr, TokenString *body, struct vloop *L,
                          int *arr, int *stored, int *lastrd, int *narr, int *bound, CValue *bval)
{
    static int t[VL_MAX];
    static CValue v[VL_MAX];
    int n, k, iv, bt, es, sgn, depth, nst = 0;
    CType elem;

    /* i < n */
    n = vl_tokens(cond, t, v, VL_MAX);
    if (n != 3 || t[0] < TOK_UIDENT || t[1] != TOK_LT
        || !(t[2] >= TOK_UIDENT || vl_int_const(t[2])))
        return 0;
    iv = t[0];
    *bound = t[2], *bval = v[2];
    if (!vl_regvar(iv, 0, 1) || (t[2] >= TOK_UIDENT && (t[2] == iv || !vl_regvar(t[2], 0, 1))))
        return 0;
    /* i++, ++i, i += 1 */
    n = vl_tokens(incr, t, v, VL_MAX);
    if (!((n == 2 && ((t[0] == iv && t[1] == TOK_INC) || (t[0] == TOK_INC && t[1] == iv)))
          || (n == 3 && t[0] == iv && t[1] == TOK_A_ADD && vl_int_const(t[2]) && v[2].i == 1)))
        return 0;
    /* the body: statements a[i] = e; or a[i] op= e; */
    n = vl_tokens(body, t, v, VL_MAX);
    if (n < 0)
        return 0;
    k = 0;
    if (n && t[0] == '{') {
        if (t[n - 1] != '}')
            return 0;
        k = 1, n--;
    }
    if (k == n)
        return 0;
    *narr = 0;
    elem.t = 0;
    while (k < n) {
        int a = t[k], j;
        CType e;
        nst++;
        /* a [ i ] op */
        if (k + 5 > n || a < TOK_UIDENT || t[k + 1] != '[' || t[k + 2] != iv || t[k + 3] != ']'
            || !(t[k + 4] == '=' || TOK_ASSIGN(t[k + 4])))
            return 0;
        if (!vl_array(a, &e))
            return 0;
        if (!elem.t)
            elem = e;
        else if ((e.t & (VT_BTYPE | VT_UNSIGNED)) != (elem.t & (VT_BTYPE | VT_UNSIGNED)))
            return 0;
        for (j = 0; j < *narr && arr[j] != a; j++)
            ;
        if (j == *narr) {
            if (j == VL_ARRAYS)
                return 0;
            arr[j] = a, stored[j] = lastrd[j] = 0, ++*narr;
        }
        if (!stored[j])
            stored[j] = nst;
        bt = elem.t & VT_BTYPE;
        sgn = !(elem.t & VT_UNSIGNED);
        es = bt == VT_BYTE ? 1 : bt == VT_SHORT ? 2 : bt == VT_INT || bt == VT_FLOAT ? 4 : 8;
        if (t[k + 4] != '=' && !vl_op_ok(t[k + 4], bt, sgn, es))
            return 0;
        /* e up to ';' */
        depth = 0;
        for (k += 5; k < n && (t[k] != ';' || depth); k++) {
            int x = t[k];
            if (x == '(') {
                depth++;
            } else if (x == ')') {
                if (--depth < 0)
                    return 0;
            } else if (x >= TOK_UIDENT) {
                if (x == iv)
                    return 0;                       /* the counter itself: no */
                if (k + 1 < n && t[k + 1] == '[') {
                    if (k + 3 >= n || t[k + 2] != iv || t[k + 3] != ']' || !vl_array(x, &e)
                        || (e.t & (VT_BTYPE | VT_UNSIGNED)) != (elem.t & (VT_BTYPE | VT_UNSIGNED)))
                        return 0;
                    for (j = 0; j < *narr && arr[j] != x; j++)
                        ;
                    if (j == *narr) {
                        if (j == VL_ARRAYS)
                            return 0;
                        arr[j] = x, stored[j] = 0, ++*narr;
                    }
                    lastrd[j] = nst;
                    k += 3;
                } else if (!vl_regvar(x, elem.t & (VT_BTYPE | VT_UNSIGNED), 0)) {
                    return 0;                       /* a scalar of the element type */
                }
            } else if (vl_int_const(x)) {
                if (bt == VT_FLOAT || bt == VT_DOUBLE)
                    return 0;
            } else if (x == TOK_CFLOAT || x == TOK_CDOUBLE) {
                if (bt != (x == TOK_CFLOAT ? VT_FLOAT : VT_DOUBLE))
                    return 0;
            } else if (x == '-' || x == '+') {
                ;                                   /* (unary or binary) */
            } else if (!vl_op_ok(x, bt, sgn, es)) {
                return 0;
            }
        }
        if (k == n || depth)
            return 0;
        k++;                                        /* ';' */
    }
    L->ivar = iv;
    L->elem = elem;
    L->elem.t &= VT_BTYPE | VT_UNSIGNED | VT_DEFSIGN | VT_LONG;
    bt = elem.t & VT_BTYPE;
    es = bt == VT_BYTE ? 1 : bt == VT_SHORT ? 2 : bt == VT_INT || bt == VT_FLOAT ? 4 : 8;
    L->w = ((vec_isa & ISA_AVX2) || ((vec_isa & ISA_AVX) && (bt == VT_FLOAT || bt == VT_DOUBLE)) ? 32 : 16) / es;
    vec_make(&L->vtype, &L->elem, L->w);
    return 1;
}

/* token helpers for the generated conditions */
static void vl_add(TokenString *s, int t)
{
    tok_str_add(s, t);
}

static void vl_add_int(TokenString *s, int x)
{
    CValue cv;
    cv.i = x;
    tok_str_add2(s, TOK_CINT, &cv);
}

/* (unsigned long long)(x), x a token (and its value) */
static void vl_add_ull(TokenString *s, int x, CValue *xv)
{
    vl_add(s, '('), vl_add(s, TOK_UNSIGNED), vl_add(s, TOK_LONG), vl_add(s, TOK_LONG), vl_add(s, ')');
    vl_add(s, '(');
    if (x >= TOK_UIDENT)
        vl_add(s, x);
    else
        tok_str_add2(s, x, xv);
    vl_add(s, ')');
}

/* the current token begins the condition of a for whose init is done:
   the vector loop made before it when the loop is one (above); 1 when it
   was, and the tokens read given back, for the loop as written to be made
   (its last rounds) */
static int loop_vectorize(void)
{
    TokenString *cond, *incr = NULL, *body = NULL, *back, *cur, *g;
    struct vloop L;
    int arr[VL_ARRAYS], stored[VL_ARRAYS], lastrd[VL_ARRAYS], narr = 0, bound, ok = 1, level, i, j, a, top, x, made = 0;
    CValue bval;
    char *fname, *old;

    /* (not under -mgeneral-regs-only, the kernel's: its vectors would be
       memory, element by element; nor with -fcheck-bounds, whose checked
       index is no vector subscript: a vector body stored one element of
       its W, as the plain loop with its checks is right; nor with the
       checks of ub_op(), which a vector's operators have none of) */
    if (nocode_wanted || rv_state == RV_SCAN || vec_loop || pecc_state->nosse
        || pecc_state->check_bounds || pecc_state->check_undefined || pecc_state->check_overflow
        || !pecc_opt_on(pecc_state, OPTI_VECTOR))
        return 0;
    /* (x86-64-v4: the IR's vectorizer has the loop, x86_64-vloop.c) */
    if ((vec_isa & (ISA_AVX512F | ISA_AVX512BW | ISA_AVX512DQ | ISA_AVX512VL)) == (ISA_AVX512F | ISA_AVX512BW | ISA_AVX512DQ | ISA_AVX512VL)
        && pecc_opt_on(pecc_state, OPTI_IR) && pecc_opt_on(pecc_state, OPTI_IRVECTOR))
        return 0;
    fname = pecc_strdup(file->filename);
    cond = loop_save(&ok);
    if (tok == ';') {
        next();
        incr = loop_save(&ok);
        if (tok == ')') {
            next();
            body = tok_str_alloc();
            /* a statement: a block, or up to its ';' */
            level = 0;
            while (tok != TOK_EOF) {
                x = tok;
                loop_tok_add(body);
                next();
                if (x == '{' || x == '(' || x == '[')
                    level++;
                else if (x == '}' || x == ')' || x == ']')
                    level--;
                if (level <= 0 && (x == ';' || x == '}'))
                    break;
            }
        }
    }
    if (body && ok && loop_vstack_clear() && !strcmp(file->filename, fname)
        && loop_vec_check(cond, incr, body, &L, arr, stored, lastrd, &narr, &bound, &bval)
        && pecc_opt(pecc_state, OPTI_VECTOR)) {
        /* the arrays stored to apart from the others, or the same */
        int bt = L.elem.t & VT_BTYPE;
        int vb = L.w * (bt == VT_BYTE ? 1 : bt == VT_SHORT ? 2 : bt == VT_INT || bt == VT_FLOAT ? 4 : 8);
        g = tok_str_alloc();
        for (i = 0; i < narr; i++)
            for (j = 0; j < narr; j++) {
                if (!stored[i] || j == i || (stored[j] && j < i))
                    continue;
                if (!stored[j] && lastrd[j] <= stored[i]) {
                    /* b only read, and never after a's first store: each
                       round reads b's W elements before it stores to a.
                       a at or below b, or W elements or more above it:
                       no round reads what an earlier element of it
                       stored; at most W - 1 elements above, it would.
                       (a == b || (ull)(a) - (ull)(b) >= W bytes) && */
                    vl_add(g, '('), vl_add(g, arr[i]), vl_add(g, TOK_EQ), vl_add(g, arr[j]);
                    vl_add(g, TOK_LOR), vl_add_ull(g, arr[i], NULL), vl_add(g, '-'), vl_add_ull(g, arr[j], NULL);
                    vl_add(g, TOK_GE), vl_add_int(g, vb), vl_add(g, ')'), vl_add(g, TOK_LAND);
                    continue;
                }
                /* (a == b || a + W <= b || b + W <= a) && */
                vl_add(g, '('), vl_add(g, arr[i]), vl_add(g, TOK_EQ), vl_add(g, arr[j]);
                vl_add(g, TOK_LOR), vl_add(g, arr[i]), vl_add(g, '+'), vl_add_int(g, L.w);
                vl_add(g, TOK_LE), vl_add(g, arr[j]);
                vl_add(g, TOK_LOR), vl_add(g, arr[j]), vl_add(g, '+'), vl_add_int(g, L.w);
                vl_add(g, TOK_LE), vl_add(g, arr[i]), vl_add(g, ')'), vl_add(g, TOK_LAND);
            }
        /* && i < n && (ull)n - (ull)i >= W: the vector loop runs at
           least once, tested at its bottom (in it i < n holds while n - i
           >= W does: i grows by W from below n) */
        vl_add(g, L.ivar), vl_add(g, TOK_LT);
        if (bound >= TOK_UIDENT)
            vl_add(g, bound);
        else
            tok_str_add2(g, bound, &bval);
        vl_add(g, TOK_LAND);
        vl_add_ull(g, bound, &bval), vl_add(g, '-'), vl_add_ull(g, L.ivar, NULL);
        vl_add(g, TOK_GE), vl_add_int(g, L.w);
        old = loop_expr_begin(g, fname);
        gexpr();
        a = gvtst(1, 0);
        loop_expr_end(';', old);
        top = gind();
        /* the body, as vectors */
        g = tok_str_alloc();
        loop_tok_copy(g, body);
        old = loop_expr_begin(g, fname);
        vec_loop = &L;
        block(0);
        vec_loop = NULL;
        loop_expr_end(';', old);
        /* i += W */
        g = tok_str_alloc();
        vl_add(g, L.ivar), vl_add(g, TOK_A_ADD), vl_add_int(g, L.w);
        old = loop_expr_begin(g, fname);
        gexpr();
        vpop();
        loop_expr_end(';', old);
        /* again while (ull)n - (ull)i >= W */
        g = tok_str_alloc();
        vl_add_ull(g, bound, &bval), vl_add(g, '-'), vl_add_ull(g, L.ivar, NULL);
        vl_add(g, TOK_GE), vl_add_int(g, L.w);
        old = loop_expr_begin(g, fname);
        gexpr();
        gsym_back(gvtst(0, 0), top); /* OPTI_SHORTJMP */
        loop_expr_end(';', old);
        /* no vector value lives on: the loop as written (scalar SSE
           code) without the upper halves' cost on Intel's cores */
        if (vec_ymm)
            o(0x77f8c5); /* vzeroupper */
        gsym(a);
        made = 1;
    }
    /* given back: what was read, then the current token */
    back = tok_str_alloc();
    loop_tok_copy(back, cond);
    tok_str_free(cond);
    if (incr) {
        tok_str_add(back, ';');
        loop_tok_copy(back, incr);
        tok_str_free(incr);
    }
    if (body) {
        tok_str_add(back, ')');
        loop_tok_copy(back, body);
        tok_str_free(body);
    }
    tok_str_add(back, 0);
    pecc_free(fname);
    /* the current token after them in a string of its own: a string
       literal by its source (loop_tok_add; unget_tok would lose it) */
    cur = tok_str_alloc();
    if (tok != TOK_EOF)
        loop_tok_add(cur);
    tok_str_add(cur, 0);
    begin_macro(cur, 1);
    begin_macro(back, 1);
    next();
    return made;
}
#endif

#ifdef PECC_INLINE
/* ------------------------------------------------------------------------- */
/* Small static functions expanded where they are called (pecc, phase
   TO step 3: OPTI_INLINE, TO.4,
   track inline)

   A candidate (inl_record, where it is defined): a static function with a
   prototype, not variadic, noreturn, returns_twice or noinline (noclone,
   noipa), whose parameters are named, all passed in registers (x86_64: at
   most six integers and pointers and eight floating) and of a scalar type
   pecc keeps in one register (an integer but _BitInt, bool, an enum,
   float, double, or a pointer that is not to a variably modified type),
   whose return type is one of those, and whose body is `{ return e; }`: no
   declaration, no other statement but empty ones before return (an
   assertion's macro compiled out). Vectors (inl_type_ok 3): a parameter or
   the result may be a vector the callee keeps in a register under its
   own extensions (vec_in_reg): then it is passed in one too
   (gen_vec_abi_reg), a floating parameter. With a
   vector, a vector builtin (inl_vec_builtin) or a vector's compound
   literal in e (below), the callee is expanded only where the caller has
   its extensions (c->isa) and no parameter is a constant. e is kept as tokens after
   preprocessing (loop_tok_add), at most INL_MAXTOK of them but the cold
   ones (inl_cold, below) and INL_MAXALL in all, and only if it
   has no '{' or '}' (no statement expression, compound literal or
   initializer) but a vector's compound literal `( name ) { ... }` (name
   a typedef of a vector kept in a register, no '{' in it: _mm_set_epi32),
   string literal, asm, __func__, _Generic or __attribute__,
   and calls nothing that returns twice, alloca, __builtin_frame_address,
   __builtin_return_address, __builtin_unreachable or the va_ builtins;
   every other name in it is a parameter, a member after '.' or '->', or
   declared at file scope where the function is defined, which the record
   keeps (a tag after struct, union and enum too), and none is the
   function's own.

   OPTI_INLVOID (with OPTI_INLINE): a function whose return type is void
   is a candidate too when its body is `{ return e; }` (INL_VRET; e must
   be void where it is called, inl_dry: return then drops it as the
   expansion does, `return x;` would warn and drop x unread) or a
   sequence of expression statements, `{ e1; e2; ... en; }` (INL_STMTS:
   no empty statement, nothing but expression statements: each begins
   with a name that is no typedef's (a parameter's may hide one), '(',
   '*', '&', '-', '+', '!', '~', '++', '--', sizeof or alignof, and no
   name is followed by ':', a label), each statement as e above and all of
   them together within the limits, kept as e1 ';' e2 ... en. Expanded,
   each ei is parsed as block() parses an expression statement (a
   volatile lvalue read, the value dropped), in order: the statements'
   sequence points are where the body has them (the end of each full
   expression), as `(void)(e1), (void)(e2), ...` would have them; the
   expansion's value is void, a constant as a cast to void leaves.
   Everything else (the arguments, the names, the constants, the
   decision, the frame) is as for `{ return e; }`.

   inl_cold: with OPTI_INLCALLS, OPTI_NORETURN and OPTI_COLD on, the tokens
   of a conditional's third operand that is a noreturn call, as
   tok_peek_cond_call takes it (`: [(void)] f ( args )` then ')', ']',
   ',', ';', ':' or '}'; f a function declared noreturn, not a macro's
   name; no '?', '=', assignment, '++' or '--' in args; not GNU's `x ?:
   y`), count against INL_MAXALL only: expr_cond_noreturn generates that
   code after the function (cold_sec), and the expansion's own path is
   the condition and its jump. The count decides only whether a function
   is a candidate, never what an expansion means; a call this shape
   misjudges (a constant condition, a long double on the value stack:
   nr_cond_ok) is only a larger expansion. INL_MAXALL bounds the tokens
   kept and parsed (inl_dry, the expansion) per call.

   A call (inl_call): of the candidate by its name, not through a pointer,
   where code is generated (pass 1 of OPTI_REGVARS too, which reads the body
   without code: the parameters are register candidates there), not with
   -freverse-funcargs, and not inside an
   expansion of the same function or deeper than INL_DEPTH. Every name e
   uses must name here what it named at the definition (a local of the
   caller, or a parameter of an enclosing expansion, of that name means no
   expansion), and e must parse here (inl_dry: without code, as sizeof
   parses, errors and all messages caught: an incomplete type where a
   static inline function is called, whose code -O0 makes at the end of the
   file, a VLA or label address), take the address of no parameter and
   call nothing but candidates (a call costs what the expansion saves, the
   code would only grow), unless OPTI_INLCALLS: then any call stays a call
   in the expansion, made where the body would make it (after the
   arguments, as e's operands are evaluated); a candidate is expanded in
   it too, the function's own never (by name, and no expansion in an
   expansion of itself), and pass 1 of OPTI_REGVARS reads the expansion
   and its calls (no leaf, OPTI_LEAFREGS). A noreturn call ends the
   expansion's code as it ends a body's: what follows it is not reached
   either way. The decision (pecc_opt) is made in pass 1 of
   OPTI_REGVARS, which must see each call pass 2 makes (a leaf has none,
   OPTI_LEAFREGS), and replayed in pass 2 for the same call (the callee,
   the line, its place among the calls of the callee on the line); made
   where the call is without OPTI_REGVARS, and in pass 2 for a call pass 1
   did not reach (an error ended it).

   The arguments are evaluated in order, each converted to its parameter's
   type as the call converts it (gfunc_param_typed: its messages are the
   call's), and after the last each is stored, the last first, in a new
   local of the caller (a register variable with OPTI_REGVARS when pass 1
   chose it, peccopt.c's rv_decl_key): an argument still an lvalue is read
   then, after all of them and the last first, as the call reads its
   register arguments (gfunc_call: `f(x, g())` with g changing x reads the
   new x; two volatile lvalues are read in the call's order). Or it is kept
   as the value, when it is an integer constant and the parameter an
   integer that e never stores to (vstore: =, op=, ++, --), and nothing e
   reaches is floating, volatile or a member. A constant folded as pecc
   folds it gives what the code gives at run time (shift counts masked as
   the CPU masks them, wrapping arithmetic, conversions between integers
   that truncate and extend) but for: a division of INT_MIN by -1, which
   traps at run time; a conversion of or to a floating value, which the
   folding does with the host's long double (out of an integer's range as
   the host may, an unsigned long long rounded once); and `x * 0`, `x & 0`,
   `0 << x` and the like, which drop x, a volatile read too. So no
   parameter is a constant when e has '/', '%', a floating constant, float,
   double, volatile, _Atomic, struct, union, '.', '->', typeof or
   __builtin_constant_p (which says 0 for a parameter at -O0), or when a
   parameter, the result or a name e uses has a type that is, points to,
   returns or takes a floating, volatile or struct type (inl_plain).

   The parameters are then declared, in a scope of their own above the
   caller's, each as that local or that constant (a VT_CONST | VT_NONCONST
   symbol: no integer constant expression, as a variable is not), and e is
   parsed from the tokens (loop_expr_begin: its file's name, its lines for
   -g) and converted to the return type as return converts it, its
   messages not given again (the definition gave them); then a char, short
   or bool is an int and the value is in a register, as a call's. The frame
   below where the parameters' slots begin is given back (in pass 2 and
   without OPTI_REGVARS) when no value on the value stack is there (a value
   saved during the expansion) and the temporaries there are the last ones
   made, which are forgotten; the lowest loc reached stays the frame's.

   The condition under which this keeps the program's meaning: the
   expansion evaluates the same expressions, in the order the call and the
   body would (the arguments in order, each once, lvalues read after all
   of them, the last first, then e), with the same conversions (to the
   parameters' types, to the return type, and of the result as a call's),
   and no name of the callee is captured by the caller (each name e uses
   names the definition's: checked above), nor a name of the caller by the
   callee (the arguments are evaluated before the parameters are
   declared). The parameters' locals are reached only through e's names,
   and e takes no address of one, so they are register candidates as other
   locals (peccopt.c), and are dead when e's value is in its register: the
   frame given back holds nothing a later access reads, as no value on the
   stack is there, and no object allocated after it is live when an
   expansion parsed before runs again: a goto back to a label before the
   expansion comes to the later objects' declarations again before their
   names are in scope, which makes their values indeterminate (6.2.4p6);
   a loop's next pass ends the body's objects, but for a loop tested at the
   bottom, whose condition and increment are parsed after the body and
   whose compound literals live for the whole loop (inl_low, inl_cond).
   For INL_STMTS the same with e1, ..., en for e, in their order. */

#define INL_MAXP 16         /* parameters at most */
#ifndef INL_MAXTOK
#define INL_MAXTOK 160      /* tokens of e at most, but inl_cold's */
#endif
#define INL_MAXALL 1024     /* tokens of e at most, inl_cold's too */
#define INL_DEPTH 4         /* expansions in expansions at most */
#define INL_FAKE 0x20000000 /* inl_dry's offsets of the parameters: no frame's */
#define INL_RET 0           /* { return e; }, the result e */
#define INL_VRET 1          /* a void function's { return e; }, e void */
#define INL_STMTS 2         /* a void function's { e1; e2; ... } */

struct inl_cand {
    Sym *f;
    TokenString *ex;        /* e */
    int nnames, *names;     /* the names e uses (a tag | SYM_STRUCT) */
    Sym **syms;             /* what each named at the definition */
    unsigned intp;          /* the parameters of integer type, not volatile */
    unsigned char nocst;    /* no constant parameters (above) */
    unsigned char bad;      /* e takes a parameter's address: no expansion */
    unsigned char kind;     /* INL_RET, INL_VRET, INL_STMTS (OPTI_INLVOID) */
    unsigned char vec;      /* a vector parameter, result, compound literal
                               or builtin: the callee's extensions (isa) a
                               caller must have */
    vec_isa_t isa;          /* the callee's vec_isa */
    TokenString *decls;     /* OPTI_INLLOCALS: the declarations before
                               return, NULL if none */
    char filename[1];       /* e's file */
};

/* OPTI_INLLOCALS: the locals an expansion declares (inl_call: replayed
   by decl()) are register candidates keyed as its parameters are
   (peccopt.c's rv_decl_key: the call's line, the callee, the call's place
   among its calls there, 16 + the local's index); on: 0 none, 1 an
   expansion's, 2 inl_dry's (no register variables) */
static struct { int on, line, k1, k2; } inl_let;

static struct inl_cand **inl_tab;   /* by function, open addressing */
static int inl_tab_size, inl_ncand;
static struct inl_cand *inl_act[INL_DEPTH]; /* the expansions being parsed */
static int inl_depth, inl_wn;
static uint64_t *inl_cv;            /* the constant parameters' values */
static int inl_ncv, inl_acv;
static struct inl_ord { int v, line, n; } *inl_ord; /* expansions per line */
static int inl_nord, inl_aord;
static struct inl_dec { int v, line, ord, yes; } *inl_dec; /* pass 1's decisions */
static int inl_ndec, inl_adec;
static char inl_fname[sizeof file->filename]; /* the caller's file's name */
/* inl_dry_c: inl_dry is parsing it; inl_dry_addr, inl_dry_store: the
   parameters whose address it takes, which it stores to (declared above) */

static unsigned inl_hash(Sym *f)
{
    return (unsigned)(((uintptr_t)f >> 4) * 2654435761u) & (inl_tab_size - 1);
}

static struct inl_cand *inl_find(Sym *f)
{
    unsigned h;
    if (!inl_tab_size)
        return NULL;
    for (h = inl_hash(f); inl_tab[h]; h = (h + 1) & (inl_tab_size - 1))
        if (inl_tab[h]->f == f)
            return inl_tab[h];
    return NULL;
}

static void inl_add(struct inl_cand *c)
{
    struct inl_cand **old = inl_tab;
    int i, n = inl_tab_size;
    unsigned h;

    if (2 * (inl_ncand + 1) > inl_tab_size) {
        inl_tab_size = n ? 2 * n : 64;
        inl_tab = pecc_mallocz(inl_tab_size * sizeof *inl_tab);
        for (i = 0; i < n; i++)
            if (old[i]) {
                for (h = inl_hash(old[i]->f); inl_tab[h]; h = (h + 1) & (inl_tab_size - 1))
                    ;
                inl_tab[h] = old[i];
            }
        pecc_free(old);
    }
    for (h = inl_hash(c->f); inl_tab[h]; h = (h + 1) & (inl_tab_size - 1))
        ;
    inl_tab[h] = c;
    inl_ncand++;
}

/* the compilation ends */
static void inl_free(void)
{
    int i;
    inl_reset();
    for (i = 0; i < inl_tab_size; i++)
        if (inl_tab[i]) {
            tok_str_free(inl_tab[i]->ex);
            pecc_free(inl_tab[i]->names);
            pecc_free(inl_tab[i]->syms);
            pecc_free(inl_tab[i]);
        }
    pecc_free(inl_tab), inl_tab = NULL, inl_tab_size = inl_ncand = 0;
    pecc_free(inl_cv), inl_cv = NULL, inl_ncv = inl_acv = 0;
    pecc_free(inl_ord), inl_ord = NULL, inl_nord = inl_aord = 0;
    pecc_free(inl_dec), inl_dec = NULL, inl_ndec = inl_adec = 0;
}

/* a function's code begins (pass2 0), or pass 2 of OPTI_REGVARS (1),
   which replays pass 1's decisions */
static void inl_func_begin(int pass2)
{
    inl_nord = 0;
    if (!pass2)
        inl_ndec = 0;
}

/* an error ended OPTI_REGVARS' pass 1 (rv_body), maybe in an expansion:
   the messages and the file's name are the caller's again */
static void inl_reset(void)
{
    if (inl_depth) {
        pecc_state->warn_none = inl_wn;
        if (strcmp(file->filename, inl_fname)) {
            pstrcpy(file->filename, sizeof file->filename, inl_fname);
            pecc_debug_newfile(pecc_state);
        }
    }
    inl_depth = inl_ncv = 0;
    inl_dry_c = NULL;
    rv_nocall = 0;
}

/* pass 1's decision for the ord-th call of v on line, -1 if none */
static int inl_dec_find(int v, int line, int ord)
{
    int i;
    for (i = 0; i < inl_ndec; i++)
        if (inl_dec[i].v == v && inl_dec[i].line == line && inl_dec[i].ord == ord)
            return inl_dec[i].yes;
    return -1;
}

static void inl_dec_add(int v, int line, int ord, int yes)
{
    if (inl_ndec == inl_adec) {
        inl_adec = inl_adec ? 2 * inl_adec : 16;
        inl_dec = pecc_realloc(inl_dec, inl_adec * sizeof *inl_dec);
    }
    inl_dec[inl_ndec].v = v, inl_dec[inl_ndec].line = line;
    inl_dec[inl_ndec].ord = ord, inl_dec[inl_ndec++].yes = yes;
}

/* how many calls of v were seen before on this line in this pass */
static int inl_ord_next(int v, int line)
{
    int i;
    for (i = 0; i < inl_nord; i++)
        if (inl_ord[i].v == v && inl_ord[i].line == line)
            return inl_ord[i].n++;
    if (inl_nord == inl_aord) {
        inl_aord = inl_aord ? 2 * inl_aord : 16;
        inl_ord = pecc_realloc(inl_ord, inl_aord * sizeof *inl_ord);
    }
    inl_ord[inl_nord].v = v, inl_ord[inl_nord].line = line;
    inl_ord[inl_nord++].n = 1;
    return 0;
}

static int inl_cv_add(uint64_t v)
{
    if (inl_ncv == inl_acv) {
        inl_acv = inl_acv ? 2 * inl_acv : 16;
        inl_cv = pecc_realloc(inl_cv, inl_acv * sizeof *inl_cv);
    }
    inl_cv[inl_ncv] = v;
    return inl_ncv++;
}

/* unary(): the value of a constant parameter (symbol c is its index) */
static uint64_t inl_cval(int c)
{
    return inl_cv[c];
}

/* 1: a type a parameter or the result may have (above); 2: an integer;
   3: a vector the callee keeps in a register (vec_in_reg, under its
   extensions: inl_record sets vec_isa) */
static int inl_type_ok(CType *type)
{
    CType *p = type;
    int t = type->t, bt = t & VT_BTYPE;

    if ((t & (VT_ARRAY | VT_VLA | VT_BITFIELD)) || IS_BITINT(t))
        return 0;
    switch (bt) {
    case VT_BYTE: case VT_SHORT: case VT_INT: case VT_LLONG: case VT_BOOL:
        return 2;
    case VT_FLOAT: case VT_DOUBLE:
        return 1;
    case VT_VECTOR:
        return vec_in_reg(type) ? 3 : 0;
    case VT_PTR:
        while ((p->t & VT_BTYPE) == VT_PTR) {
            if (p->t & VT_VLA)
                return 0;
            p = &p->ref->type;
        }
        return !(p->t & VT_VLA);
    }
    return 0;
}

/* whether a value of type t, or one it points to, returns or takes, is an
   integer, a bool, an enum or void: no floating type, struct, union,
   vector, volatile or atomic (constant parameters, above) */
static int inl_plain(CType *t, int depth)
{
    Sym *s;
    if (depth > 8 || (t->t & VT_VOLATILE))
        return 0;
    switch (t->t & VT_BTYPE) {
    case VT_FLOAT: case VT_DOUBLE: case VT_LDOUBLE: case VT_STRUCT:
    case VT_VECTOR:
        return 0;
    case VT_PTR:
        return inl_plain(&t->ref->type, depth + 1);
    case VT_FUNC:
        for (s = t->ref; s; s = s->next)
            if (!inl_plain(&s->type, depth + 1))
                return 0;
        return 1;
    }
    return 1;
}

/* inl_dry: a store to sv, or its address taken (mask: whose) */
static void inl_dry_note(SValue *sv, unsigned *mask)
{
    long c = (long)sv->c.i - INL_FAKE;
    if ((sv->r & (VT_VALMASK | VT_SYM)) == VT_LOCAL
        && c >= 0 && c < 64 * INL_MAXP)
        *mask |= 1u << (c >> 6);
}

/* e parsed (the current token its first) as the body parses it: INL_RET's
   converted to the return type as return converts it (the value left on
   the stack); INL_VRET's dropped as return drops it in a void function
   (nothing left; 0 when e is not void: return would warn and drop it
   without reading a volatile lvalue); INL_STMTS' each as an expression
   statement (block(): a volatile lvalue read, the value popped; nothing
   left), the ';' between them read */
static int inl_body(struct inl_cand *c, Sym *ref)
{
    if (c->kind == INL_STMTS) {
        for (;;) {
            gexpr();
            vread_volatile();
            vpop();
            if (tok != ';')
                return 1;
            next();        }
    }
    gexpr();
    if (c->kind == INL_RET) {
        gen_assign_cast(&ref->type);
        return 1;
    }
    if ((vtop->type.t & VT_BTYPE) != VT_VOID)
        return 0;
    vtop--;
    return 1;
}

/* where c is called, the current token its '(': whether e parses here,
   without code (as sizeof does), and what it does with the parameters
   (inl_dry_addr, inl_dry_store); errors are caught and say nothing
   (opt_quiet, as in OPTI_REGVARS' pass 1), and the parse leaves nothing:
   the current token is the '(' again */
static int inl_dry(struct inl_cand *c, Sym *ref)
{
    static struct {
        int vdepth; /* (a depth: the stack may move) */
        Sym *locals;
        int local_scope, nocode, loc, ntmp, ssp, cx, global_expr, quiet, qstk;
        char debug_modes;
        jmp_buf jb;
    } d; /* (static: the setjmp) */
    TokenString *u = tok_str_alloc(), *copy = tok_str_alloc();
    Sym *sa;
    int i, ok;
    static __typeof__(inl_let) let; /* (static: the setjmp) */

    loop_tok_add(u); /* the '(' */
    tok_str_add(u, 0);
    if (c->decls)
        loop_tok_copy(copy, c->decls);
    loop_tok_copy(copy, c->ex);
    tok_str_add(copy, TOK_EOF);

    d.vdepth = vtop - vstack, d.locals = local_stack, d.local_scope = local_scope;
    d.nocode = nocode_wanted, d.loc = loc, d.ntmp = nb_temp_local_vars;
    d.ssp = ssp_has, d.cx = constexpr_addr, d.global_expr = global_expr;
    d.debug_modes = debug_modes;
    d.quiet = pecc_state->opt_quiet, d.qstk = pecc_state->opt_quiet_stk;
    memcpy(d.jb, pecc_state->error_jmp_buf, sizeof d.jb);

    ++local_scope;
    for (i = 0, sa = ref->next; sa; sa = sa->next, i++)
        sym_push(sa->v, &sa->type, VT_LOCAL | VT_LVAL, INL_FAKE + 64 * i);
    nocode_wanted++; /* (NOEVAL: no code, no data) */
    debug_modes = 0;
    inl_dry_c = c;
    inl_dry_addr = inl_dry_store = inl_dry_call = inl_dry_ncall = 0;
    pecc_state->opt_quiet_stk = nb_stk_data;
    pecc_state->opt_quiet = 1;
    rv_nocall = 1; /* (pass 1: a call it parses may be expanded) */
    begin_macro(copy, 1);
    let = inl_let;
    if (setjmp(pecc_state->error_jmp_buf) == 0) {
        next();
        if (c->decls) {
            inl_let.on = 2; /* (no register variables) */
            decl(VT_LOCAL);
        }
        inl_let = let;
        ok = inl_body(c, ref) && tok == TOK_EOF;
    } else
        ok = 0;
    inl_let = let;
    end_macro_to(copy);
    memcpy(pecc_state->error_jmp_buf, d.jb, sizeof d.jb);
    pecc_state->opt_quiet = d.quiet, pecc_state->opt_quiet_stk = d.qstk;
    inl_dry_c = NULL;
    rv_nocall = 0;
    vtop = vstack + d.vdepth;
    sym_pop(&local_stack, d.locals, 0);
    local_scope = d.local_scope, nocode_wanted = d.nocode, loc = d.loc;
    nb_temp_local_vars = d.ntmp, ssp_has = d.ssp, constexpr_addr = d.cx;
    global_expr = d.global_expr, debug_modes = d.debug_modes;

    begin_macro(u, 1);
    next(); /* '(' */
    return ok;
}

/* inl_record: the name t (no member's) that e or a declaration's
   initializer uses: 0 a parameter, a local declared before (ln, nl) or a
   builtin unary() knows; 1 one declared at file scope (*ps), whose meaning
   inl_call checks; -1 none of them, or the function's own, alloca, a
   function that returns twice: no candidate */
/* inl_record: e uses a builtin of the back end's instructions */
static unsigned char inl_rec_vec;

/* whether t names a builtin of the back end's instructions that
   vec_builtin takes (__builtin_ia32_..., __builtin_neon_...) */
static int inl_vec_builtin(int t)
{
    const char *name = get_tok_str(t, NULL), *sig;
    return (!strncmp(name, "__builtin_ia32_", 15) || !strncmp(name, "__builtin_neon_", 15))
           && gen_vec_bi_find(name, &sig) >= 0;
}

static int inl_name(int t, Sym *f, Sym *ref, const int *ln, int nl, Sym **ps,
                    unsigned char *nocst)
{
    Sym *sa, *s;
    int i;

    *ps = NULL;
    for (sa = ref->next; sa && sa->v != t; sa = sa->next)
        ;
    if (sa)
        return 0;
    for (i = 0; i < nl; i++)
        if (ln[i] == t)
            return 0;
    if (t == f->v || t == TOK_alloca
        || t == TOK_builtin_frame_address
        || t == TOK_builtin_return_address
        || t == TOK_builtin_unreachable
        || t == TOK_builtin_va_arg_types
        || pecc_opt_twice_name(t))
        return -1;
    if (t == TOK_builtin_expect
        || t == TOK_builtin_types_compatible_p
        || t == TOK_builtin_choose_expr
        || t == TOK_builtin_bit_cast
        || t == TOK_builtin_isnan || t == TOK_builtin_isinf || t == TOK_builtin_isfinite)
        return 0;
    if (t == TOK_builtin_constant_p) {
        *nocst = 1;
        return 0;
    }
    if (!(s = sym_find(t)) && inl_vec_builtin(t)) {
        /* __builtin_ia32_... (vec_builtin): its arguments and result as
           its signature says; the expansion parses it in the caller,
           whose extensions inl_call checks */
        *nocst = 1;
        inl_rec_vec = 1;
        return 0;
    }
    if (!s
        || ((s->type.t & VT_BTYPE) == VT_FUNC
            && (s->type.ref->f.func_rtwice || s->asm_label == TOK_alloca)))
        return -1;
    if (!inl_plain(&s->type, 0))
        *nocst = 1;
    *ps = s;
    return 1;
}

/* OPTI_INLLOCALS: whether t can begin a declaration inl_record takes: a
   type keyword or a typedef's name (no parameter's, no local's) */
static int inl_decl_first(int t, Sym *ref, const int *ln, int nl)
{
    Sym *s;
    int i;
    switch (t) {
    case TOK_CONST1: case TOK_CONST2: case TOK_CONST3:
    case TOK_UNSIGNED: case TOK_SIGNED1: case TOK_SIGNED2: case TOK_SIGNED3:
    case TOK_CHAR: case TOK_SHORT: case TOK_INT: case TOK_LONG: case TOK_BOOL:
    case TOK_FLOAT: case TOK_DOUBLE:
        return 1;
    }
    if (t < TOK_UIDENT || t >= SYM_FIRST_ANOM)
        return 0;
    for (s = ref->next; s; s = s->next)
        if (s->v == t)
            return 0;
    for (i = 0; i < nl; i++)
        if (ln[i] == t)
            return 0;
    return (s = sym_find(t)) && (s->type.t & VT_TYPEDEF);
}

/* decl(): function f is defined, the current token is its body's '{':
   whether it is a candidate. The tokens read are given back, so the body
   is then read as without this; reading stops at the first that does not
   fit and at the body's '}' (no token after it is read: what follows the
   function, a #line or #pragma, waits until its code is done). One case
   changes what -O0 reads: when a token read comes from another file (an
   #include in the body before that), those before it are read again under
   that file's name, which only messages and -g see. */
static void inl_record(Sym *f)
{
    Sym *ref = f->type.ref, *sa, *s;
    TokenString *back, *ex = NULL;
    BufferedFile *bf = file;
    struct inl_cand *c;
    int t, prev = 0, depth = 0, ntok = 0, tag = 0, ok = 0, n, nf, i, k = 0;
    int nnames = 0, anames = 0, *names = NULL;
    int cold, cs = 0, cvoid = 0, cdepth = 0, pend = 0, ncold = 0;
    int isvoid, kind = INL_RET, sti = 0, ended = 0;
    unsigned intp = 0;
    unsigned char nocst = 0, vec = 0;
    int cl = 0, cldepth = 0, p2 = 0, p3 = 0;
    vec_isa_t isa, isa0;
    Sym **syms = NULL;
    char *fname;
    TokenString *ds = NULL;     /* OPTI_INLLOCALS: the declarations */
    int ln[32], nl = 0;         /* their names */

    /* a void function: OPTI_INLVOID's (INL_VRET, INL_STMTS) */
    isvoid = (ref->type.t & VT_BTYPE) == VT_VOID
             && pecc_opt_on(pecc_state, OPTI_INLVOID);
    if (!(f->type.t & VT_STATIC) || ref->f.func_type != FUNC_NEW
        || ref->f.func_noreturn || ref->f.func_rtwice || ref->f.func_noinl
        || inl_find(f)
        || pecc_state->reverse_funcargs)
        return;
    /* the types under the callee's extensions (target(...): a vector of
       32 bytes is in a register only with AVX2) */
    inl_rec_vec = 0;
    isa0 = vec_isa;
    vec_isa = vec_isa_of(ref->f.func_isa);
    isa = vec_isa;
    if (!(isvoid || (k = inl_type_ok(&ref->type)))) {
        vec_isa = isa0;
        return;
    }
    vec = !isvoid && k == 3;
    for (n = nf = 0, sa = ref->next; sa; sa = sa->next, n++) {
        if (n == INL_MAXP || sa->v < TOK_UIDENT || sa->v >= SYM_FIRST_ANOM
            || !(k = inl_type_ok(&sa->type))) {
            vec_isa = isa0;
            return;
        }
        if (k == 3)
            vec = 1;
        /* passed in registers (x86_64: six integers, eight floating, a
           vector as a floating value): the call reads them last to first
           (gfunc_call), and so does inl_call */
        if ((is_float(sa->type.t & VT_BTYPE) || k == 3)
            ? ++nf > 8 : n - nf >= 6) {
            vec_isa = isa0;
            return;
        }
        if (k == 2 && !(sa->type.t & VT_VOLATILE))
            intp |= 1u << n;
        if (!inl_plain(&sa->type, 0))
            nocst = 1;
    }
    if (!inl_plain(&ref->type, 0))
        nocst = 1;
    /* a noreturn call that OPTI_COLD puts after the function is not
       counted against INL_MAXTOK (inl_cold, above INL_MAXP) */
    cold = pecc_opt_on(pecc_state, OPTI_INLCALLS)
           && pecc_opt_on(pecc_state, OPTI_NORETURN)
           && pecc_opt_on(pecc_state, OPTI_COLD);

    fname = pecc_strdup(file->filename);
    back = tok_str_alloc();
    loop_tok_add(back); /* '{' */
    next();
    if (file != bf || strcmp(file->filename, fname))
        goto give_back;
    /* empty statements (an assertion's macro compiled out: libopus's
       silk_assert(c);) before the declarations, between them and before
       return: nothing to expand */
#define INL_SKIP_EMPTY() \
    while (tok == ';') { \
        loop_tok_add(back); \
        next(); \
        if (file != bf || strcmp(file->filename, fname)) \
            goto give_back; \
    }
    if (!isvoid)
        INL_SKIP_EMPTY();
    /* OPTI_INLLOCALS: declarations first, each `type declarators ;`: the
       type of keywords (const, signed and unsigned, the arithmetic ones)
       or a typedef's name; each declarator `*... name = initializer`
       (pointers, const, restrict; no array or function); the initializer
       an expression whose names are as e's may be, the locals declared
       before it among them; then return */
    while (!isvoid && pecc_opt_on(pecc_state, OPTI_INLLOCALS)
           && inl_decl_first(tok, ref, ln, nl)) {
        int st = 0, dname = 0, ddepth = 0, nbase = 0;
        if (!ds)
            ds = tok_str_alloc();
        for (;;) {
            t = tok;
            if (file != bf || strcmp(file->filename, fname))
                goto give_back;
            if (st == 0) {
                /* the type */
                /* (a typedef's name only where no type was given yet:
                   after one, a name is the declarator's) */
                if (inl_decl_first(t, ref, ln, nl)
                    && !(nbase && t >= TOK_UIDENT)) {
                    if (t >= TOK_UIDENT) {
                        if (inl_name(t, f, ref, ln, nl, &s, &nocst) < 0)
                            goto give_back;
                        if (s) {
                            for (i = 0; i < nnames && names[i] != t; i++)
                                ;
                            if (i == nnames) {
                                if (nnames == anames) {
                                    anames = anames ? 2 * anames : 8;
                                    names = pecc_realloc(names, anames * sizeof *names);
                                    syms = pecc_realloc(syms, anames * sizeof *syms);
                                }
                                names[nnames] = t, syms[nnames++] = s;
                            }
                        }
                    }
                    if (t != TOK_CONST1 && t != TOK_CONST2 && t != TOK_CONST3)
                        nbase++;
                } else if (nbase) {
                    st = 1;
                    continue; /* this token: the first declarator's */
                } else
                    goto give_back;
            } else if (st == 1) {
                /* a declarator */
                if (t == '*' || t == TOK_CONST1 || t == TOK_CONST2 || t == TOK_CONST3
                    || t == TOK_RESTRICT1 || t == TOK_RESTRICT2 || t == TOK_RESTRICT3) {
                    if (dname)
                        goto give_back;
                } else if (t >= TOK_UIDENT && t < SYM_FIRST_ANOM && !dname) {
                    for (sa = ref->next; sa && sa->v != t; sa = sa->next)
                        ;
                    for (i = 0; i < nl && ln[i] != t; i++)
                        ;
                    if (sa || i < nl || t == f->v)
                        goto give_back; /* (declared again) */
                    dname = t;
                } else if (t == '=' && dname) {
                    st = 2, ddepth = 0;
                } else
                    goto give_back;
            } else if (ddepth == 0 && (t == ',' || t == ';')) {
                /* an initializer's end: the name declared from here on */
                if (nl == (int)(sizeof ln / sizeof ln[0]))
                    goto give_back;
                ln[nl++] = dname;
                dname = 0;
                if (t == ';') {
                    loop_tok_add(back);
                    loop_tok_add(ds);
                    next();
                    break;
                }
                st = 1;
            } else {
                /* an initializer: as e's tokens are taken below */
                switch (t) {
                case '{': case '}': case ';': case TOK_EOF:
                case TOK_STR: case TOK_LSTR: case TOK_U8STR: case TOK_U16STR:
                case TOK_U32STR: case TOK_PPSTR:
                case TOK_ASM1: case TOK_ASM2: case TOK_ASM3:
                case TOK___FUNC__: case TOK___FUNCTION__: case TOK_GENERIC:
                case TOK_ATTRIBUTE1: case TOK_ATTRIBUTE2:
                case TOK_STRUCT: case TOK_UNION: case TOK_ENUM:
                    goto give_back;
                case '(': case '[':
                    ddepth++;
                    break;
                case ')': case ']':
                    if (--ddepth < 0)
                        goto give_back;
                    break;
                case TOK_CFLOAT: case TOK_CDOUBLE: case TOK_CLDOUBLE:
                case TOK_FLOAT: case TOK_DOUBLE: case TOK_COMPLEX:
                case TOK___NAN__: case TOK___SNAN__: case TOK___INF__:
                case '/': case '%': case TOK_A_DIV: case TOK_A_MOD: case TOK_PDIV:
                case TOK_TYPEOF1: case TOK_TYPEOF2: case TOK_TYPEOF3:
                case TOK_TYPEOF_UNQUAL: case TOK_VOLATILE1: case TOK_VOLATILE2:
                case TOK_VOLATILE3: case TOK__Atomic: case '.': case TOK_ARROW:
                    nocst = 1;
                    break;
                }
                if (t >= TOK_UIDENT && t < SYM_FIRST_ANOM
                    && prev != '.' && prev != TOK_ARROW) {
                    if ((k = inl_name(t, f, ref, ln, nl, &s, &nocst)) < 0)
                        goto give_back;
                    if (k) {
                        for (i = 0; i < nnames && names[i] != t; i++)
                            ;
                        if (i == nnames) {
                            if (nnames == anames) {
                                anames = anames ? 2 * anames : 8;
                                names = pecc_realloc(names, anames * sizeof *names);
                                syms = pecc_realloc(syms, anames * sizeof *syms);
                            }
                            names[nnames] = t, syms[nnames++] = s;
                        }
                    }
                }
            }
            if (++ntok > INL_MAXTOK)
                goto give_back;
            loop_tok_add(back);
            loop_tok_add(ds);
            prev = t;
            next();
        }
        if (!isvoid)
            INL_SKIP_EMPTY();
    }
#undef INL_SKIP_EMPTY
    if (ds && tok != TOK_RETURN)
        goto give_back;
    prev = 0;
    if (tok == TOK_RETURN) {
        kind = isvoid ? INL_VRET : INL_RET;
        loop_tok_add(back);
        next();
    } else if (isvoid) {
        kind = INL_STMTS;
    } else
        goto give_back;
    ex = tok_str_alloc();
    for (;;) {
        t = tok;
        s = NULL;
        if (file != bf || strcmp(file->filename, fname))
            goto give_back;
        if (cs == 7) {
            /* the call is the whole third operand when t ends it */
            if (t == ')' || t == ']' || t == ',' || t == ';' || t == ':'
                || t == '}')
                ncold += pend;
            else
                ntok += pend;
            pend = cs = 0;
            if (ntok > INL_MAXTOK)
                goto give_back;
        }
        if (kind == INL_STMTS) {
            /* an expression statement: no empty one, no declaration (a
               keyword or a typedef's name first), no label (`name :`),
               no other statement (a keyword first) */
            if (sti == 0) {
                if (t >= TOK_UIDENT && t < SYM_FIRST_ANOM) {
                    for (sa = ref->next; sa && sa->v != t; sa = sa->next)
                        ;
                    if (!sa && (s = sym_find(t)) && (s->type.t & VT_TYPEDEF))
                        goto give_back;
                    s = NULL;
                } else if (!(t == '(' || t == '*' || t == '&' || t == '-'
                             || t == '+' || t == '!' || t == '~'
                             || t == TOK_INC || t == TOK_DEC
                             || t == TOK_SIZEOF || t == TOK_ALIGNOF1
                             || t == TOK_ALIGNOF2 || t == TOK_ALIGNOF3
                             || t == TOK_ALIGNOF4))
                    goto give_back;
            } else if (sti == 1 && t == ':')
                goto give_back;
            sti++;
            if (t == ';' && depth == 0) {
                /* its end: the body's, or another statement follows */
                ntok += pend;
                pend = cs = 0;
                if (tag)
                    goto give_back;
                loop_tok_add(back);
                next();
                if (tok == '}') {
                    ended = 1;
                    break;
                }
                tok_str_add(ex, ';');
                if (++ntok > INL_MAXTOK || ntok + ncold > INL_MAXALL)
                    goto give_back;
                prev = ';';
                sti = 0;
                continue;
            }
        }
        if (t == ';' && depth == 0)
            break;
        if (t == '{' && !cl && prev == ')' && p3 == '('
            && p2 >= TOK_UIDENT && p2 < SYM_FIRST_ANOM) {
            /* a vector's compound literal, `( name ) {`, the name a
               typedef's (no parameter's, no local's) of a vector kept in a
               register (the intrinsics' _mm_set_epi32 and kin): its
               elements expressions as e's, no '{' among them. Its object
               is the caller's, below the parameters' slots, used where
               the expansion makes it (nothing reaches it after its block
               but through a pointer the callee could not have kept either:
               its object ended with the call) */
            for (sa = ref->next; sa && sa->v != p2; sa = sa->next)
                ;
            for (i = 0; i < nl && ln[i] != p2; i++)
                ;
            if (sa || i < nl || !(s = sym_find(p2)) || !(s->type.t & VT_TYPEDEF)
                || !IS_VECTOR(s->type.t) || !vec_in_reg(&s->type))
                goto give_back;
            s = NULL;
            cl = 1, cldepth = depth++, vec = 1, nocst = 1;
        } else if (t == '}' && cl && depth == cldepth + 1) {
            cl = 0, depth--;
        } else switch (t) {
        case '{': case '}': case ';': case TOK_EOF:
        case TOK_STR: case TOK_LSTR: case TOK_U8STR: case TOK_U16STR:
        case TOK_U32STR: case TOK_PPSTR:
        case TOK_ASM1: case TOK_ASM2: case TOK_ASM3:
        case TOK___FUNC__: case TOK___FUNCTION__: case TOK_GENERIC:
        case TOK_ATTRIBUTE1: case TOK_ATTRIBUTE2:
            goto give_back;
        case '(': case '[':
            depth++;
            break;
        case ')': case ']':
            if (--depth < 0)
                goto give_back;
            break;
        case TOK_CFLOAT: case TOK_CDOUBLE: case TOK_CLDOUBLE:
        case TOK_FLOAT: case TOK_DOUBLE: case TOK_COMPLEX:
        case TOK___NAN__: case TOK___SNAN__: case TOK___INF__:
        case '/': case '%': case TOK_A_DIV: case TOK_A_MOD: case TOK_PDIV:
        case TOK_TYPEOF1: case TOK_TYPEOF2: case TOK_TYPEOF3:
        case TOK_TYPEOF_UNQUAL: case TOK_VOLATILE1: case TOK_VOLATILE2:
        case TOK_VOLATILE3: case TOK__Atomic: case '.': case TOK_ARROW:
        case TOK_STRUCT: case TOK_UNION:
            nocst = 1;
            break;
        }
        if (tag == 2 && (t == '{' || t == ':'))
            goto give_back; /* (an enum's type: ':') */
        if (tag == 1 && (t < TOK_UIDENT || t >= SYM_FIRST_ANOM))
            goto give_back; /* struct, union, enum without a tag */
        if (t >= TOK_UIDENT && t < SYM_FIRST_ANOM
            && prev != '.' && prev != TOK_ARROW) {
            /* a name: a tag, a parameter, a builtin unary() knows, or
               declared at file scope; never the function's own */
            s = NULL;
            if (tag == 1) {
                if (!(s = struct_find(t)))
                    goto give_back;
                k = t | SYM_STRUCT;
            } else {
                if ((k = inl_name(t, f, ref, ln, nl, &s, &nocst)) < 0)
                    goto give_back;
                k = k ? t : 0;
            }
            if (k) {
                for (i = 0; i < nnames && names[i] != k; i++)
                    ;
                if (i == nnames) {
                    if (nnames == anames) {
                        anames = anames ? 2 * anames : 8;
                        names = pecc_realloc(names, anames * sizeof *names);
                        syms = pecc_realloc(syms, anames * sizeof *syms);
                    }
                    names[nnames] = k, syms[nnames++] = s;
                }
            }
        }
        tag = tag == 1 ? 2 : 0;
        if (t == TOK_STRUCT || t == TOK_UNION || t == TOK_ENUM)
            tag = 1;
        /* inl_cold: ':' [(void)] f ( args ) END, f a declared noreturn
           function; its tokens are pend until END says they are cold */
        k = 0;
        switch (cs) {
        case 1: /* after the ':' */
            if (t == '(' && !cvoid)
                cs = 2, k = 1;
            else if (s && (s->type.t & (VT_BTYPE | VT_TYPEDEF)) == VT_FUNC
                     && s->type.ref->f.func_noreturn && !define_find(t))
                cs = 4, k = 1;
            break;
        case 2: /* (void */
            if (t == TOK_VOID)
                cs = 3, k = 1;
            break;
        case 3: /* (void) */
            if (t == ')')
                cs = 1, cvoid = 1, k = 1;
            break;
        case 4: /* f( */
            if (t == '(')
                cs = 6, cdepth = depth - 1, k = 1;
            break;
        case 6: /* the arguments, to the call's ')' */
            if (t == '?' || t == '=' || TOK_ASSIGN(t)
                || t == TOK_INC || t == TOK_DEC)
                break;
            if (depth == cdepth && t != ')')
                break;
            k = 1;
            if (depth == cdepth)
                cs = 7;
            break;
        }
        if (k) {
            pend++;
        } else {
            ntok += pend + 1;
            pend = cs = 0;
            if (t == ':' && prev != '?' && cold)
                cs = 1, cvoid = 0;
        }
        if (ntok > INL_MAXTOK || ntok + pend + ncold > INL_MAXALL)
            goto give_back;
        loop_tok_add(back);
        loop_tok_add(ex);
        p3 = p2, p2 = prev;
        prev = t;
        next();
    }
    ntok += pend; /* (a call cut short by the ';': cs 1 to 4) */
    if (ntok > INL_MAXTOK)
        goto give_back;
    if (!ended) {
        loop_tok_add(back); /* ';' */
        next();
    }
    if (tok == '}' && ntok && tag == 0 && !cl && file == bf
        && !strcmp(file->filename, fname))
        ok = 1;

give_back:
    vec_isa = isa0;
    if (ok) {
        c = pecc_mallocz(sizeof *c + strlen(fname));
        c->f = f, c->ex = ex;
        c->nnames = nnames, c->names = names, c->syms = syms;
        c->intp = intp, c->nocst = nocst, c->kind = kind;
        c->vec = vec || inl_rec_vec, c->isa = isa;
        c->decls = ds;
        strcpy(c->filename, fname);
        inl_add(c);
    } else {
        if (ex)
            tok_str_free(ex);
        if (ds)
            tok_str_free(ds);
        pecc_free(names);
        pecc_free(syms);
    }
    pecc_free(fname);
    /* given back: what was read, then the current token */
    if (tok != TOK_EOF)
        loop_tok_add(back);
    tok_str_add(back, 0);
    begin_macro(back, 1);
    next();
}

/* unary(), the value on the stack the function called, the current token
   the call's '(': 1 if the call is expanded (the result on the stack, the
   current token the one after the call), 0 for the call (nothing read) */
static int inl_call(void)
{
    struct inl_cand *c;
    Sym *f, *ref, *sa, *locals;
    int i, k, n, line, ord, a, reg, size, align, v, yes, loc0, loc1;
    unsigned cmask, cst = 0;
    int addr[INL_MAXP];
    uint64_t cv[INL_MAXP];
    TokenString *copy;
    CType pt;
    char *old;

    if (inl_dry_c) {
        /* inl_dry: a call of anything but a candidate (the call costs
           what the expansion saves, which only makes the code larger;
           OPTI_INLCALLS takes such a function too: the call stays a call
           in the expansion) */
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_CONST | VT_SYM)
            || vtop->c.i || !(f = vtop->sym)
            || (vtop->type.t & VT_BTYPE) != VT_FUNC
            || !(c = inl_find(f)) || c->bad || f->type.ref->f.func_noinl)
            inl_dry_call = 1;
        /* the calls (OPTI_INLVOID's limit), a noreturn function's but
           (a check's, after the function with OPTI_COLD) */
        f = vtop->sym;
        if (!((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == (VT_CONST | VT_SYM)
              && f && (vtop->type.t & VT_BTYPE) == VT_FUNC
              && f->type.ref->f.func_noreturn))
            inl_dry_ncall++;
        return 0;
    }
    if (!inl_ncand || !pecc_opt_on(pecc_state, OPTI_INLINE)
        || (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_CONST | VT_SYM)
        || vtop->c.i || !(f = vtop->sym)
        || (vtop->type.t & VT_BTYPE) != VT_FUNC
        || vtop->type.ref != f->type.ref
        || !(c = inl_find(f)))
        return 0;
    /* the call's place among the calls of f on its line, the same in both
       passes of OPTI_REGVARS but where pass 2 reads a loop's condition
       after its body (inl_dec_find, peccopt.c's rv_decl_key) */
    line = file->line_num;
    ord = inl_ord_next(f->v, line);
    /* noinline also when only a declaration after the definition says it
       (patch_type merges it into the type; inl_record saw the definition) */
    if (c->bad || f->type.ref->f.func_noinl)
        return 0;
    /* vectors: only where the caller has the callee's extensions (as GCC
       inlines; then each vector type the callee keeps in a register the
       caller keeps there too) */
    if (c->vec && (c->isa & ~vec_isa))
        return 0;
    /* where code is generated: pass 1 of OPTI_REGVARS reads all without
       code, so only sizeof and constant expressions are left out there */
    if (rv_state == RV_SCAN ? (nocode_wanted & ~RV_SCAN_WANTED) != 0
                            : nocode_wanted != 0)
        return 0;
    if (pecc_state->reverse_funcargs || inl_depth == INL_DEPTH)
        return 0;
    for (i = 0; i < inl_depth; i++)
        if (inl_act[i] == c)
            return 0; /* recursion through another expansion */
    for (i = 0; i < c->nnames; i++) {
        v = c->names[i];
        if (((v & SYM_STRUCT) ? struct_find(v & ~SYM_STRUCT) : sym_find(v))
            != c->syms[i])
            return 0; /* a name the caller declares again */
    }
    ref = f->type.ref;
    if (!inl_dry(c, ref))
        return 0;
    if (inl_dry_addr || (inl_dry_call && !pecc_opt_on(pecc_state, OPTI_INLCALLS))) {
        c->bad = 1;
        return 0;
    }
    /* a void function's statements that call more than once: the
       expansion makes more calls than the one it saves (write64le's two
       write32le, a wrapper's two calls), the code only grows */
    if (c->kind != INL_RET && inl_dry_ncall > 1)
        return 0;
    cmask = c->nocst ? 0 : c->intp & ~inl_dry_store;
    /* the decision: in pass 1 of OPTI_REGVARS, which must see the calls
       pass 2 makes (no leaf with a call: OPTI_LEAFREGS), replayed in pass
       2 (made there only for a call pass 1 did not reach: pass 1 ended by
       an error); without OPTI_REGVARS where the call is */
    if (rv_state == RV_SCAN) {
        yes = pecc_opt(pecc_state, OPTI_INLINE)
              && (!inl_dry_call || pecc_opt(pecc_state, OPTI_INLCALLS))
              && (c->kind == INL_RET || pecc_opt(pecc_state, OPTI_INLVOID));
        inl_dec_add(f->v, line, ord, yes);
    } else if (rv_state != RV_GEN || (yes = inl_dec_find(f->v, line, ord)) < 0)
        yes = pecc_opt(pecc_state, OPTI_INLINE)
              && (!inl_dry_call || pecc_opt(pecc_state, OPTI_INLCALLS))
              && (c->kind == INL_RET || pecc_opt(pecc_state, OPTI_INLVOID));
    if (!yes)
        return 0;

    vtop--; /* the function: a constant, no code */
    next(); /* '(' */
    sa = ref->next, n = 0;
    if (tok != ')') {
        for (;;) {
            expr_eq();
            gfunc_param_typed(ref, sa); /* (too many: its error) */
            n++, sa = sa->next;
            if (tok == ')')
                break;
            skip(',');
        }
    }
    if (sa)
        pecc_error("too few arguments to function");
    next(); /* ')' */
    /* then each, the last first, to its parameter: an lvalue is read now,
       after all of them and in that order, as the call reads its
       arguments (gfunc_call) */
    loc0 = loc;
    for (i = n - 1; i >= 0; i--) {
        for (sa = ref->next, v = 0; v < i; v++)
            sa = sa->next;
        if ((cmask >> i & 1)
            && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
            cv[i] = vtop->c.i;
            cst |= 1u << i;
            vtop--;
            continue;
        }
        pt = sa->type;
        pt.t &= ~VT_CONSTANT;
        reg = rv_decl_reg_key(sa->v, line, sa->type.t, f->v, ord << 8 | i);
        if (reg >= 0) {
            a = RV_C(reg);
        } else {
            size = type_size(&pt, &align);
            loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align);
            a = loc;
            ir_frame_scalar(loc, &pt);
        }
        if (rv_state == RV_SCAN)
            rv_decl_key(sa->v, line, sa->type.t, f->v, ord << 8 | i, a);
        vset(&pt, VT_LOCAL | VT_LVAL, a);
        vswap();
        vstore();
        vpop();
        addr[i] = a;
    }

    /* the parameters, in a scope of their own */
    copy = tok_str_alloc();
    if (c->decls)
        loop_tok_copy(copy, c->decls);
    loop_tok_copy(copy, c->ex);
    locals = local_stack;
    ++local_scope;
    v = inl_ncv;
    for (i = 0, sa = ref->next; sa; sa = sa->next, i++) {
        if (cst >> i & 1)
            sym_push(sa->v, &sa->type, VT_CONST | VT_NONCONST, inl_cv_add(cv[i]));
        else
            sym_push(sa->v, &sa->type, VT_LOCAL | VT_LVAL, addr[i]);
    }
    if (!inl_depth) {
        inl_wn = pecc_state->warn_none;
        pstrcpy(inl_fname, sizeof inl_fname, file->filename);
    }
    inl_act[inl_depth++] = c;
    pecc_state->warn_none = 1;
    old = loop_expr_begin(copy, c->filename);
    if (c->decls) {
        /* OPTI_INLLOCALS: the locals, declared and initialized in order */
        __typeof__(inl_let) let = inl_let;
        inl_let.on = 1, inl_let.line = line, inl_let.k1 = f->v, inl_let.k2 = ord << 8 | INL_MAXP;
        decl(VT_LOCAL);
        inl_let = let;
    }
    inl_body(c, ref); /* (e's type: inl_dry) */
    if (--inl_depth == 0)
        pecc_state->warn_none = inl_wn;
    sym_pop(&local_stack, locals, 0);
    --local_scope;
    inl_ncv = v;
    loop_expr_end(';', old);

    /* the result as a call's */
    if (c->kind != INL_RET) {
        /* void: a constant, as a cast to void leaves (gen_cast) */
        vpushi(0);
        vtop->type.t = VT_VOID;
    } else {
        i = ref->type.t & VT_BTYPE;
        if (i == VT_BYTE || i == VT_SHORT || i == VT_BOOL)
            gen_cast_s(VT_INT);
        /* in a register; or the flags or jumps of a comparison, but only
           as an int (as which the code that takes them sees them: `a &&
           f()` leaves the type of a comparison in f's to its result) */
        v = vtop->r & VT_VALMASK;
        if ((vtop->r & VT_LVAL) || (v >= VT_CONST
            && (!(v == VT_CMP || v == VT_JMP || v == VT_JMPI)
                || (vtop->type.t & (VT_BTYPE | VT_UNSIGNED | VT_LONG)) != VT_INT)))
            gv(RC_TYPE(vtop->type.t));
        if ((vtop->r & VT_VALMASK) < VT_CONST)
            vtop->sym = NULL; /* (no parameter's: they are gone) */
    }
    /* the frame below where the parameters' slots begin back (the slots
       and what e's code put there: nested expansions' slots, temporaries
       a value was saved to), when no value on the stack is there (one
       saved while they were stored: save_reg) and the temporaries there
       are the last ones made (a value names one by its index: they are
       forgotten); the lowest loc reached stays the frame's (ss_low:
       gen_function, the regions). Not in pass 1, whose frame offsets name
       its variables (peccopt.c), nor in the condition or increment of a
       loop tested at the bottom (inl_cond; inl_low: below them). The
       lowest loc given back so is inl_back_low: under the IR a temporary
       made later goes below it (get_temp_local_var), not into a
       parameter's slot given back, where two kinds or widths in one slot
       keep both in memory (ir_promote; QuickJS-ng's string_cmp:
       string_get's p and the saved c1). Expansions still share their
       space (sha256's ror) */
    loc1 = loc < loc0; /* (anything below?) */
    if (rv_state != RV_SCAN && loc1 && !inl_cond) {
        SValue *p;
        for (p = vstack; p <= vtop; p++) {
            v = p->r & VT_VALMASK;
            if ((v == VT_LOCAL || v == VT_LLOCAL) && !RV_IS(p->c.i)
                && (int)p->c.i < loc0)
                loc1 = 0;
        }
        for (n = nb_temp_local_vars;
             n > 0 && arr_temp_local_vars[n - 1].location < loc0; n--)
            ;
        for (i = 0; i < n; i++)
            if (arr_temp_local_vars[i].location < loc0)
                loc1 = 0;
        if (loc1) {
            nb_temp_local_vars = n;
            if (loc < inl_low)
                inl_low = loc;
            if (loc < ss_low)
                ss_low = loc;
            if (loc < inl_back_low)
                inl_back_low = loc;
            loc = loc0;
        }
    }
    return 1;
}
#endif /* PECC_INLINE */

/* c2y if/switch declaration */
static void gexpr_decl(void)
{
    int v = decl(VT_JMP);
    if (v > 1 && tok != ';') {
        Sym *s = sym_find(v);
        vset(&s->type, s->r, (s->r & VT_SYM) ? 0 : s->c);
        vtop->sym = s;
    } else {
        if (v)
            skip(';');
        gexpr();
    }
}

/* the line of the last statement's start (block) */
static int stmt_line;

/* a '#pragma omp simd reduction(+: ...)' of this file after line from,
   before the current one */
static int omp_simd_at(int from)
{
    PECCState *s1 = pecc_state;
    int i;
    for (i = 0; i < s1->nb_simd_pragmas; i++)
        if (s1->simd_pragmas[i].line > from && s1->simd_pragmas[i].line < file->line_num
            && !strcmp(s1->simd_pragmas[i].file, file->true_filename))
            return 1;
    return 0;
}

static void block(int flags)
{
    int a, b, c, d, e, t, simd;
    struct scope o;
    struct ss_region sr; /* OPTI_STACKSHARE */
    Sym *s;
#ifdef PECC_REGVARS
    int rv_lp = 0; /* a loop: rv_loop(1) was called */
#endif

    stack_check();
again:
    t = tok;
    /* pecc: a statement's attributes where no declaration may be
       (an if's body: if (x) __attribute__((musttail)) return f();) */
    if (t == TOK_ATTRIBUTE1 || t == TOK_ATTRIBUTE2 || t == '[') {
        AttributeDef ad1;
        memset(&ad1, 0, sizeof ad1);
        if (t == '[') {
            if (c23_attributes(&ad1))
                goto again;
        } else {
            parse_attribute(&ad1);
            goto again;
        }
    }
    if (musttail_seen && t != TOK_RETURN) {
        musttail_seen = 0;
        pecc_error("'musttail' applies to a return statement only");
    }
    /* OPTI_IR: '#pragma omp simd reduction' is for the statement after it
       alone, when it is a for: one of this file's lines after the last
       statement's start and before this one (by place: regvars read a
       body twice) */
    simd = t == TOK_FOR && omp_simd_at(stmt_line);
    stmt_line = file->line_num;
    /* If the token carries a value, next() might destroy it. Only with
       invalid code such as f(){"123"4;} */
    if (TOK_HAS_VALUE(t))
        goto expr;
    next();

    if (t == TOK_IF) {
        new_scope_s(&o);
        skip('(');
        gexpr_decl();
        a = gvtst(1, 0);
        skip(')');
        block(0);
        if (tok == TOK_ELSE) {
            d = gjmp(0);
            gsym(a);
            next();
            block(0);
            gsym(d); /* patch else jmp */
        } else {
            gsym(a);
        }
        prev_scope_s(&o);

    } else if (t == TOK_WHILE) {
        new_scope_s(&o);
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_loop(1), rv_lp = 1; /* the uses in a loop weigh more */
#endif
        if (loop_rotate(0)) {
            prev_scope_s(&o);
            goto loop_done;
        }
        d = gind();
        skip('(');
        gexpr();
        a = gvtst(1, 0);
        skip(')');
        b = 0;
        lblock(&a, &b);
        gjmp_addr(d);
        gsym_addr(b, d);
        gsym(a);
        prev_scope_s(&o);

    } else if (t == '{') {
        /* OPTI_STACKSHARE: a block is a region, but the function's (the
           frame) and a statement expression's (its value) */
        int ssr = local_scope && !(flags & STMT_EXPR);
        if (ssr)
            ss_begin(&sr);
        if (debug_modes)
            pecc_debug_block(pecc_state, 1, ind - func_ind);
        new_scope(&o);

        /* handle local labels declarations */
        while (tok == TOK_LABEL) {
            do {
                next();
                if (tok < TOK_UIDENT)
                    expect("label identifier");
                label_push(&local_label_stack, tok, LABEL_DECLARED);
                next();
            } while (tok == ',');
            skip(';');
        }

        while (tok != '}') {
            decl(VT_LOCAL);
            if (tok != '}') {
                block(flags | STMT_COMPOUND);
            }
        }

        prev_scope(&o, flags & STMT_EXPR);
        if (debug_modes)
            pecc_debug_block(pecc_state, 0, ind - func_ind);
        if (ssr)
            ss_end(&sr);
        if (local_scope)
            next();
        else if (!nocode_wanted)
            check_func_return();

    } else if (t == TOK_RETURN && musttail_seen) {
        musttail_seen = 0;
        musttail_return(); /* pecc: clang's musttail */
    } else if (t == TOK_RETURN) {
        b = (func_vt.t & VT_BTYPE) != VT_VOID;
        if (tok != ';') {
            gexpr();
            if (b) {
                gen_assign_cast(&func_vt);
            } else {
                if (vtop->type.t != VT_VOID)
                    pecc_warning("void function returns a value");
                vtop--;
            }
        } else if (b && func_old && (func_vt.t & VT_BTYPE) == VT_INT) {
            vpushi(0);
        } else if (b) {
            pecc_warning("'return' with no value");
            b = 0;
        }
        leave_scope(root_scope);
        if (b)
            gfunc_return(&func_vt);
        skip(';');
        /* jump unless last stmt in top-level block */
        if (tok != '}' || local_scope != 1)
            rsym = gjmp(rsym);
        CODE_OFF();

    } else if (t == TOK_BREAK) {
        /* compute jump */
        if (!cur_scope->bsym)
            pecc_error("cannot break");
        if (cur_switch && cur_scope->bsym == cur_switch->bsym)
            leave_scope(cur_switch->scope);
        else
            leave_scope(loop_scope);
        *cur_scope->bsym = gjmp(*cur_scope->bsym);
        skip(';');

    } else if (t == TOK_CONTINUE) {
        /* compute jump */
        if (!cur_scope->csym)
            pecc_error("cannot continue");
        leave_scope(loop_scope);
        *cur_scope->csym = gjmp(*cur_scope->csym);
        skip(';');

    } else if (t == TOK_FOR) {
        int fstart = ind;
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
        int vtail = -1; /* OPTI_VECTOR made a vector loop: where the loop as written starts */
#endif
        new_scope(&o);

        skip('(');
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_for(0); /* a loop counter? (OPTI_INDEX) */
#endif
        if (tok != ';') {
            /* c99 for-loop init decl? */
            if (!decl(VT_JMP)) {
                /* no, regular for-loop init expr */
                gexpr();
                vpop();
            }
        }
        skip(';');
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_loop(1), rv_lp = 1, rv_for(1);
#endif
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
        if (loop_vectorize()) /* pecc, OPTI_VECTOR: a vector loop first */
            vtail = ind;
#endif
        if (loop_rotate(1)) {
#ifdef PECC_REGVARS
            if (rv_state == RV_SCAN)
                rv_for(2);
#endif
            if (simd)
                ir_simd_note(fstart, ind);
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
            if (vtail >= 0)
                ir_vtail_note(vtail, ind);
#endif
            prev_scope(&o, 0);
            goto loop_done;
        }
        a = b = 0;
        c = d = gind();
        if (tok != ';') {
            gexpr();
            a = gvtst(1, 0);
        }
        skip(';');
        if (tok != ')') {
            e = gjmp(0);
            d = gind();
            gexpr();
            vpop();
            gjmp_addr(c);
            gsym(e);
        }
        skip(')');
        lblock(&a, &b);
        gjmp_addr(d);
        gsym_addr(b, d);
        gsym(a);
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_for(2);
#endif
        if (simd)
            ir_simd_note(fstart, ind);
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
        if (vtail >= 0)
            ir_vtail_note(vtail, ind);
#endif
        prev_scope(&o, 0);

    } else if (t == TOK_DO) {
        new_scope_s(&o);
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_loop(1), rv_lp = 1;
#endif
        a = b = 0;
        d = gind();
        ss_begin(&sr);
        inl_loop_begin(&sr);
        lblock(&a, &b);
        ss_loop_body(&sr); /* the condition below the body */
        inl_loop_cond(&sr);
        gsym(b);
        skip(TOK_WHILE);
        skip('(');
        gexpr();
        c = gvtst(0, 0);
        skip(')');
        inl_cond--;
        ss_end(&sr);
        skip(';');
#ifdef PECC_REGVARS
        gsym_back(c, d); /* OPTI_SHORTJMP */
#else
        gsym_addr(c, d);
#endif
        gsym(a);
        prev_scope_s(&o);

    } else if (t == TOK_SWITCH) {
        struct switch_t *sw;

        sw = pecc_mallocz(sizeof *sw);
        sw->bsym = &a;
        sw->scope = cur_scope;
        sw->prev = cur_switch;
        sw->nocode_wanted = nocode_wanted;
        cur_switch = sw;

        new_scope_s(&o);
        skip('(');
        gexpr_decl();
        if (!is_integer_btype(vtop->type.t & VT_BTYPE))
            pecc_error("switch value not an integer");
        skip(')');
        sw->sv = *vtop--; /* save switch value */
        a = 0;
        b = gjmp(0); /* jump to first case */
        lblock(&a, NULL);
        a = gjmp(a); /* add implicit break */
        /* case lookup */
        gsym(b);
        prev_scope_s(&o);
        if (sw->nocode_wanted)
            goto skip_switch;
        case_sort(sw);
        sw->bsym = NULL; /* marker for 32bit:gen_opl() */
        vpushv(&sw->sv);
        gv(RC_INT);
#ifdef PECC_TARGET_X86_64
        if (pecc_opt_on(pecc_state, OPTI_IR) && pecc_opt_on(pecc_state, OPTI_IRJTAB) && gcase_flat(sw->p, sw->n))
            d = gjmp(0);
        else
#endif
        d = gcase(sw->p, sw->n, 0);
        vpop();
        if (sw->def_sym)
            gsym_addr(d, sw->def_sym);
        else
            gsym(d);
    skip_switch:
        /* break label */
        gsym(a);
        end_switch();

    } else if (t == TOK_CASE) {
        struct case_t *cr;
        if (!cur_switch)
            expect("switch");
        cr = pecc_malloc(sizeof(struct case_t));
        dynarray_add(&cur_switch->p, &cur_switch->n, cr);
        t = cur_switch->sv.type.t;
        cr->v1 = cr->v2 = value64(expr_const64(), t);
        if (tok == TOK_DOTS && gnu_ext) {
            next();
            cr->v2 = value64(expr_const64(), t);
            if (case_cmp(cr->v2, cr->v1) < 0)
                pecc_warning("empty case range");
        }
        /* case and default are unreachable from a switch under nocode_wanted */
        if (!cur_switch->nocode_wanted)
            cr->ind = gind();
        cr->line = file->line_num;
        skip(':');
        goto block_after_label;

    } else if (t == TOK_DEFAULT) {
        if (!cur_switch)
            expect("switch");
        if (cur_switch->def_sym)
            pecc_error("too many 'default'");
        cur_switch->def_sym = cur_switch->nocode_wanted ? -1 : gind();
        skip(':');
        goto block_after_label;

    } else if (t == TOK_GOTO) {
        vla_restore(cur_scope->vla.locorig);
        if (tok == '*' && gnu_ext) {
            /* computed goto */
            next();
            gexpr();
            if ((vtop->type.t & VT_BTYPE) != VT_PTR)
                expect("pointer");
            ggoto();

        } else if (tok >= TOK_UIDENT) {
            s = label_find(tok);
            /* put forward definition if needed */
            if (!s)
              s = label_push(&global_label_stack, tok, LABEL_FORWARD);
            else if (s->r == LABEL_DECLARED)
              s->r = LABEL_FORWARD;

            if (s->r & LABEL_FORWARD) {
                /* start new goto chain for cleanups, linked via label->next */
                if (cur_scope->cl.s && !nocode_wanted) {
                    sym_push2(&pending_gotos, SYM_FIELD, 0, cur_scope->cl.n);
                    pending_gotos->cleanup_label = s;
                    s = sym_push2(&s->next, SYM_FIELD, 0, 0);
                    pending_gotos->next = s;
                }
                s->jnext = gjmp(s->jnext);
            } else {
                try_call_cleanup_goto(s->cleanupstate);
                gjmp_addr(s->jind);
            }
            next();

        } else {
            expect("label identifier");
        }
        skip(';');

    } else if (t == TOK_ASM1 || t == TOK_ASM2 || t == TOK_ASM3) {
#ifdef PECC_REGVARS
        opt_check_label(); /* OPTI_CHECKS: nothing known across asm */
#endif
        asm_instr();

    } else {
        if (tok == ':' && t >= TOK_UIDENT) {
            /* label case */
            next();
            s = label_find(t);
            if (s) {
                if (s->r == LABEL_DEFINED)
                    pecc_error("duplicate label '%s'", get_tok_str(s->v, NULL));
                s->r = LABEL_DEFINED;
                if (s->next) {
                    Sym *pcl; /* pending cleanup goto */
                    for (pcl = s->next; pcl; pcl = pcl->prev)
                      gsym(pcl->jnext);
                    sym_pop(&s->next, NULL, 0);
                } else
                  gsym(s->jnext);
            } else {
                s = label_push(&global_label_stack, t, LABEL_DEFINED);
            }
            s->jind = gind();
            s->cleanupstate = cur_scope->cl.s;
            ss_pin(); /* OPTI_STACKSHARE: a goto may enter here */

    block_after_label:
#ifdef PECC_REGVARS
            if (rv_state == RV_SCAN)
                rv_label(); /* a loop with one has no counter (OPTI_INDEX) */
#endif
            /* Accept attributes after labels (e.g. 'unused') */
            parse_attribute(NULL);

            vla_restore(cur_scope->vla.loc);

            if (tok != '}') {
                if (0 == (flags & STMT_COMPOUND))
                    goto again;
                /* C23: insert implicit null-statement whithin compound statement */
            } else {
                /* we accept this, but it is a mistake */
                pecc_warning_c(warn_all)("deprecated use of label at end of compound statement");
            }
        } else {
            /* expression case */
            if (t != ';') {
                unget_tok(t);
    expr:
                if (flags & STMT_EXPR) {
                    vpop();
                    gexpr();
                } else {
                    gexpr();
                    vread_volatile();
                    vpop();
                }
                skip(';');
            }
        }
    }

loop_done: /* a loop tested at the bottom (loop_rotate) */
#ifdef PECC_REGVARS
    if (rv_lp)
        rv_loop(-1);
#endif
}

/* This skips over a stream of tokens containing balanced {} and ()
   pairs, stopping at outer ',' ';' and '}' (or matching '}' if we started
   with a '{').  If STR then allocates and stores the skipped tokens
   in *STR.  This doesn't check if () and {} are nested correctly,
   i.e. "({)}" is accepted.  */
/* pecc: a local compound literal of a vector kept in a register,
   the current token its '{': when its elements are all constants (no
   designator, no braces) the vector is written once in .rodata and the
   literal's object is stored from it, one vector load and one store (the
   intrinsics' _mm_set_epi32(0, 0, 7, 1) in a loop: built element by
   element, a narrow store each, then read whole, it waited on every
   store each time). Only where code is made (not in regvars' pass 1, not
   under sizeof): the object is allocated as decl_initializer_alloc
   allocates it, so the frame is the same either way. 1: done, its lvalue
   on the stack; 0: the tokens given back, nothing done. */
static int vec_const_literal(CType *type, AttributeDef *ad)
{
    TokenString *str;
    CType et;
    int n, k = 0, ok = 1, wn, size, align, es, ea, i;
    long v0 = vtop - vstack; /* (an index: the stack may move as it grows) */
    init_params p = { rodata_section };
    unsigned long offset;

    if (nocode_wanted || !IS_VECTOR(type->t) || !vec_in_reg(type) || tok != '{')
        return 0;
    et = *VEC_ELEM(type);
    n = VEC_COUNT(type);
    skip_or_save_block(&str);
    unget_tok(0);
    begin_macro(str, 1);
    next(); /* '{' */
    /* the elements, without code (their messages given once, below or
       when the initializer is parsed again) */
    wn = pecc_state->warn_none;
    pecc_state->warn_none = 1;
    nocode_wanted++;
    next();
    while (tok != '}') {
        if (tok == '[' || tok == '.' || tok == '{' || k == n) {
            ok = 0;
            break;
        }
        expr_eq();
        gen_assign_cast(&et);
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != VT_CONST
            || (vtop->r & VT_NONCONST)) {
            ok = 0;
            break;
        }
        k++;
        if (tok != ',')
            break;
        next();
    }
    nocode_wanted--;
    pecc_state->warn_none = wn;
    if (!ok || tok != '}') {
        vtop = vstack + v0;
        if (vec_splat_literal(type, ad, str, n))
            return 1; /* (pecc: n copies of one variable, peccvec.c) */
        macro_ptr = str->str; /* again, as the initializer */
        next();
        decl_initializer_alloc(type, ad, VT_LOCAL | VT_LVAL, 1, 0, 0);
        end_macro();
        next();
        return 1;
    }
    /* the constant in .rodata (zeros after the last element given; one of 64
       bytes in one cache line) */
    size = type_size(type, &align);
    es = type_size(&et, &ea);
    offset = section_add(p.sec, size, size == 64 ? 64 : align);
    for (i = k - 1; i >= 0; i--)
        init_putv(&p, &et, offset + i * es);
    /* the object, stored from it */
    decl_initializer_alloc(type, ad, VT_LOCAL | VT_LVAL, 0, 0, 0);
    vdup();
    vpush_ref(type, p.sec, offset, size);
    vtop->r |= VT_LVAL;
    vstore();
    vpop();
    end_macro();
    next();
    return 1;
}

static void skip_or_save_block(TokenString **str)
{
    int braces = tok == '{';
    int level = 0;
    if (str)
      *str = tok_str_alloc();

    while (1) {
        int t = tok;
        if (level == 0
            && (t == ','
             || t == ';'
             || t == '}'
             || t == ')'
             || t == ']'))
             break;
        if (t == TOK_EOF) {
             if (str || level > 0)
               pecc_error("unexpected end of file");
             else
               break;
        }
        if (str)
          tok_str_add_tok(*str);
        next();
        if (t == '{' || t == '(' || t == '[') {
            level++;
        } else if (t == '}' || t == ')' || t == ']') {
            level--;
            if (level == 0 && braces && t == '}')
              break;
        }
    }
    if (str)
        tok_str_add(*str, TOK_EOF);
}

#define EXPR_CONST 1
#define EXPR_ANY   2

static void parse_init_elem(int expr_type)
{
    int saved_global_expr;
    switch (expr_type) {
    case EXPR_CONST:
        /* compound literals must be allocated globally in this case */
        saved_global_expr = global_expr;
        global_expr = 1;
        expr_const1();
        global_expr = saved_global_expr;
        /* NOTE: symbols are accepted, as well as lvalue for anon symbols
           (compound literals).  */
        /* C23: and constexpr objects (an aggregate one here) */
        if (((vtop->r & (VT_VALMASK | VT_LVAL)) != VT_CONST
             && ((vtop->r & (VT_SYM|VT_LVAL)) != (VT_SYM|VT_LVAL)
                 || (vtop->sym->v < SYM_FIRST_ANOM && !vtop->sym->a.constexpr_)))
           )
            pecc_error("initializer element is not constant");
        break;
    case EXPR_ANY:
        expr_eq();
        break;
    }
}

#if 1
static void init_assert(init_params *p, int offset)
{
    if (p->sec ? !NODATA_WANTED && offset > p->sec->data_offset
               : !nocode_wanted && offset > p->local_offset)
        pecc_internal_error("initializer overflow");
}
#else
#define init_assert(sec, offset)
#endif

/* C23: a constexpr object's initializer (vtop) is a constant that its
   type represents exactly; a pointer is null */
static void constexpr_check(CType *type)
{
    int dbt = type->t & VT_BTYPE, sbt = vtop->type.t & VT_BTYPE, bits, neg;
    long double d;
    long long v;

    /* a struct or union: another constexpr object */
    if (dbt == VT_STRUCT && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == (VT_CONST | VT_LVAL | VT_SYM)
        && vtop->sym->a.constexpr_)
        return;
    if ((vtop->r & (VT_VALMASK | VT_LVAL)) != VT_CONST || (vtop->r & VT_NONCONST))
        pecc_error("constexpr initializer is not a constant");
    if (dbt == VT_PTR) {
        /* a null pointer constant, or another constexpr null pointer */
        if (!is_null_pointer(vtop) && ((vtop->r & VT_SYM) || vtop->c.i != 0
                                       || (vtop->type.t & VT_BTYPE) != VT_PTR))
            pecc_error("constexpr pointer is not null");
        return;
    }
    if (vtop->r & VT_SYM)
        pecc_error("constexpr initializer is not a constant");
#ifdef PECC_TARGET_X86_64
    if ((dbt == VT_QLONG && (is_integer_btype(sbt) || is_float(sbt)))
        || (sbt == VT_QLONG && dbt != VT_BOOL && (is_integer_btype(dbt) || is_float(dbt)))) {
        /* __int128 on one side: converted to the type and back, it is the
           value it was, and as negative */
        CType to = *type, from = vtop->type, q = { VT_QLONG };
        int same;
        if (to.t & VT_BITFIELD)
            to.t &= ~VT_STRUCT_MASK;
        if (is_float(sbt))
            q.t = VT_LDOUBLE;
        vdup(), gen_cast(&q);
        vpushv(vtop - 1), gen_cast(&to);
        neg = !is_float(sbt) && !is_float(dbt) && !(to.t & VT_UNSIGNED)
              && (dbt == VT_QLONG ? q_hi(vtop) : vtop->c.i) >> 63;
        v = vtop->c.i;
        gen_cast(&from), gen_cast(&q);
        same = is_float(sbt) ? vtop->c.ld == vtop[-1].c.ld
             : vtop->c.i == vtop[-1].c.i && q_hi(vtop) == q_hi(vtop - 1)
               && (is_float(dbt) || neg == (!(from.t & VT_UNSIGNED) && q_hi(vtop) >> 63));
        vpop(), vpop();
        if (!same)
            goto not_exact;
        if (type->t & VT_BITFIELD)
            goto check_int;
        return;
    }
#endif
    if (is_float(sbt)) {
        d = sbt == VT_FLOAT ? vtop->c.f : sbt == VT_DOUBLE ? vtop->c.d : vtop->c.ld;
        if (is_integer_btype(dbt)) {
            neg = d < 0;
            v = neg ? (long long)d : (long long)(unsigned long long)d;
            if ((neg ? (long double)v : (long double)(unsigned long long)v) != d)
                goto not_exact;
            goto check_int;
        }
    } else if (is_integer_btype(sbt) || sbt == VT_PTR) {
        v = vtop->c.i;
        neg = !(vtop->type.t & VT_UNSIGNED) && v < 0;
        if (is_float(dbt)) {
            if (neg)
                d = v;
            else
                d = (unsigned long long)v;
            goto check_float;
        }
    check_int:
        if (dbt == VT_BOOL || !is_integer_btype(dbt)) /* any value converts; an error's */
            return;
        bits = type->t & VT_BITFIELD ? BIT_SIZE(type->t) : IS_BITINT(type->t) ? BITINT_WIDTH(type->t)
             : btype_size(dbt) * 8;
        if ((type->t & VT_UNSIGNED)
            ? neg || (bits < 64 && (unsigned long long)v >> bits)
            : (v < 0 && !neg) || (bits < 64 && (v < -(1LL << (bits - 1)) || v >= 1LL << (bits - 1))))
            goto not_exact;
        return;
    } else
        return;
 check_float:
    if ((dbt == VT_FLOAT && (long double)(float)d != d)
        || (dbt == VT_DOUBLE && (long double)(double)d != d))
        goto not_exact;
    return;
 not_exact:
    pecc_error("constexpr initializer not representable exactly in its type");
}

/* C23: a constexpr object at block scope: a local initialized from a
   hidden static object (in the local symbol's 'next'), which has the value
   (constexpr_fold()). The token is the initializer; v 0: a compound
   literal, pushed */
static void constexpr_local(CType *type, AttributeDef *ad, int v, int l)
{
    CType ht = *type;
    Sym *hs, *ls;
    int size, align, lv = (type->t & VT_ARRAY) ? 0 : VT_LVAL;

    ht.t |= VT_STATIC;
    /* the data, even in a constant expression (static_assert) */
    size = nocode_wanted;
    nocode_wanted = DATA_ONLY_WANTED;
    decl_initializer_alloc(&ht, ad, VT_CONST | lv, 1, 0, l);
    nocode_wanted = size;
    hs = vtop->sym;
    if (!v)
        v = anon_sym++;
    decl_initializer_alloc(type, ad, VT_LOCAL | lv, 0, v, l);
    for (ls = local_stack; ls && ls->v != v; ls = ls->prev)
        ;
    ls->next = hs;
    ls->a.constexpr_ = 1;
#ifdef PECC_REGVARS
    if (rv_state == RV_SCAN)
        rv_addr_off(ls->c); /* its address, to memcpy (OPTI_REGVARS) */
#endif
    if (!NODATA_WANTED && !nocode_wanted) {
        size = type_size(type, &align);
        vpush_helper_func(TOK_memcpy);
        vseti(VT_LOCAL, ls->c);
        vpushv(vtop - 2);
        gaddrof();
        vtop->type = char_pointer_type; /* its address */
        vpushs(size);
        gfunc_call(3);
    }
    vpop();
    if (v >= SYM_FIRST_ANOM) {
        /* the compound literal */
        vset(type, VT_LOCAL | lv, ls->c);
        vtop->sym = ls;
    }
}

/* C23: vtop is an lvalue in a constexpr object (the object, a member, an
   element at a constant index), its address not wanted: its value, read
   from the object's initialized data */
static void constexpr_fold(void)
{
    Sym *s = vtop->sym;
    int v = vtop->r & VT_VALMASK;

    if (!s || !s->a.constexpr_ || !(vtop->r & VT_LVAL) || constexpr_addr)
        return;
    if (v == VT_CONST && (vtop->r & VT_SYM))
        constexpr_value(s, vtop->c.i, &vtop->type);
    else if (v == VT_LOCAL && s->next && (s->r & VT_VALMASK) == VT_LOCAL)
        constexpr_value(s->next, vtop->c.i - s->c, &vtop->type);
}

/* the scalar of type t at offset off of the initialized static object s
   replaces vtop; 0 if it cannot */
static int constexpr_value(Sym *s, long off, CType *type)
{
    ElfSym *esym;
    Section *sec;
    CType t = *type;
    int bt = t.t & VT_BTYPE, size, align, bitpos = 0, bits = 0;
    unsigned char *p;
    CValue cv;

    if ((t.t & VT_ARRAY) || bt == VT_STRUCT || bt == VT_FUNC
        || !(s->r & VT_SYM) || !s->c || off < 0)
        return 0;
    if (t.t & VT_BITFIELD) {
        /* the bits, from the unit of its type */
        bitpos = BIT_POS(t.t), bits = BIT_SIZE(t.t);
        t.t &= ~VT_STRUCT_MASK;
    }
    esym = elfsym(s);
    if (!esym || esym->st_shndx == SHN_UNDEF || esym->st_shndx >= SHN_LORESERVE)
        return 0;
    sec = pecc_state->sections[esym->st_shndx];
    size = type_size(&t, &align);
    if (sec->sh_type == SHT_NOBITS || esym->st_value + off + size > sec->data_offset)
        return 0;
    p = sec->data + esym->st_value + off;
    memset(&cv, 0, sizeof cv);
    switch (bt) {
    case VT_BOOL: cv.i = *p != 0; break;
    case VT_BYTE: cv.i = (t.t & VT_UNSIGNED) ? *p : (signed char)*p; break;
    case VT_SHORT: { int16_t x; memcpy(&x, p, 2);
        cv.i = (t.t & VT_UNSIGNED) ? (uint16_t)x : x; break; }
    case VT_INT: { int32_t x; memcpy(&x, p, 4);
        cv.i = (t.t & VT_UNSIGNED) ? (uint32_t)x : x; break; }
    case VT_LLONG: case VT_PTR: memcpy(&cv.i, p, size); break;
    case VT_FLOAT: memcpy(&cv.f, p, 4); break;
    case VT_DOUBLE: memcpy(&cv.d, p, 8); break;
    case VT_LDOUBLE: memcpy(&cv.ld, p, size < sizeof cv.ld ? size : sizeof cv.ld); break;
#ifdef PECC_TARGET_X86_64
    case VT_QLONG: memcpy(&cv, p, 16); break; /* (q_hi) */
#endif
    default: return 0; /* (a vector) */
    }
    if (bits) {
        unsigned long long u = (unsigned long long)cv.i >> bitpos;
        if (bits < 64)
            u &= (1ULL << bits) - 1;
        if (!(t.t & VT_UNSIGNED) && bt != VT_BOOL && bits < 64 && (u >> (bits - 1)) & 1)
            u |= ~0ULL << bits;
        cv.i = u;
        if (btype_size(bt) < 4) /* as a bit-field read: int */
            t.t = VT_INT;
    }
    /* (qualifiers kept: typeof(x)) */
    vpop();
    vsetc(&t, VT_CONST, &cv);
    return 1;
}

/* in the initializer of a static object: vtop, about to become of the type
   given, is a scalar compound literal or an element of a string: its value,
   read from its data. One with an address in it stays the object, which is
   copied with its relocation, where the type has room for that */
static void literal_fold(CType *type)
{
    int bt = vtop->type.t & VT_BTYPE, dbt = type->t & VT_BTYPE, align;
    unsigned long at, o;
    ElfSym *esym;
    Section *rs;

    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_CONST | VT_LVAL | VT_SYM)
        || vtop->sym->v < SYM_FIRST_ANOM || bt == VT_STRUCT || bt == VT_VECTOR || dbt == VT_VOID)
        return;
    esym = elfsym(vtop->sym);
    if ((bt == VT_PTR || bt == VT_LLONG) && esym && esym->st_shndx != SHN_UNDEF
        && esym->st_shndx < SHN_LORESERVE && (rs = pecc_state->sections[esym->st_shndx]->reloc)) {
        at = esym->st_value + vtop->c.i;
        for (o = 0; o < rs->data_offset; o += sizeof(ElfW_Rel)) {
            ElfW_Rel *rel = (ElfW_Rel *)(rs->data + o);
            if (rel->r_offset < at || rel->r_offset >= at + type_size(&vtop->type, &align))
                continue;
            if (dbt != VT_PTR && dbt != VT_LLONG)
                pecc_error("initializer element is not computable at load time");
            return;
        }
    }
    constexpr_value(vtop->sym, vtop->c.i, &vtop->type);
}

/* put zeros for variable based init */
static void init_putz(init_params *p, unsigned long c, int size)
{
    init_assert(p, c + size);
    if (p->sec) {
        /* nothing to do because globals are already set to zero */
    } else {
#ifdef PECC_REGVARS
        if (rv_state == RV_SCAN)
            rv_addr_off(c); /* its address, to memset (OPTI_REGVARS) */
#endif
        vpush_helper_func(TOK_memset);
        vseti(VT_LOCAL, c);
        vpushi(0);
        vpushs(size);
        gfunc_call(3);
    }
}

#define DIF_FIRST     1
#define DIF_SIZE_ONLY 2
#define DIF_HAVE_ELEM 4
#define DIF_CLEAR     8

/* delete relocations for specified range c ... c + size. Unfortunatly
   in very special cases, relocations may occur unordered */
static void decl_design_delrels(Section *sec, int c, int size)
{
    ElfW_Rel *rel, *rel2, *rel_end;
    if (!sec || !sec->reloc)
        return;
    rel = rel2 = (ElfW_Rel*)sec->reloc->data;
    rel_end = (ElfW_Rel*)(sec->reloc->data + sec->reloc->data_offset);
    while (rel < rel_end) {
        if (rel->r_offset >= c && rel->r_offset < c + size) {
            sec->reloc->data_offset -= sizeof *rel;
        } else {
            if (rel2 != rel)
                memcpy(rel2, rel, sizeof *rel);
            ++rel2;
        }
        ++rel;
    }
}

static void decl_design_flex(init_params *p, Sym *ref, int index)
{
    if (ref == p->flex_array_ref) {
        if (index >= ref->c)
            ref->c = index + 1;
    } else if (ref->c < 0 && index >= 0)
        pecc_error("flexible array has zero size in this context");
}

static int decl_designator(init_params *p, CType *type, unsigned long c, Sym **cur_field, int flags, int al, int field);

/* After an initializer in a list whose braces are left out: whether the next
   one is for the same object, its ',' read then. Not at the end, and not
   before a designator: that is of the object with the braces. */
static int decl_init_goes_on(void)
{
    int l, ends;

    if (tok != ',')
        return 0;
    next();
    ends = tok == '}' || tok == '[' || tok == '.';
    if (gnu_ext && tok >= TOK_UIDENT) {
        l = tok, next();
        ends = tok == ':';
        unget_tok(l);
    }
    if (ends)
        unget_tok(',');
    return !ends;
}

/* The rest of a designator, in the element of type 'type' at 'c' that its
   first step names, and what follows it: that goes to this element's next
   subobjects, until there is none or another designator. 'corig', 'al' and
   the result are decl_designator's. */
static int decl_design_inner(init_params *p, CType *type, unsigned long c,
                             unsigned long corig, int flags, int al, int field)
{
    Sym index = { 0 }, *f = &index;
    int is_array = (type->t & VT_ARRAY) || IS_VECTOR(type->t);
    int before = c - corig, len = al > before ? al - before : 0;

    for (;;) {
        len = decl_designator(p, type, c, &f, flags, len, field);
        field = 0;
        if (is_array) {
            if (++index.c >= type->ref->c && type->ref != p->flex_array_ref)
                break;
        } else {
            /* (as there, the padding of bit-fields takes nothing) */
            do {
                f = type->ref->type.t == VT_UNION ? NULL : f->next;
            } while (f && (f->v & SYM_FIRST_ANOM) && is_integer_btype(f->type.t & VT_BTYPE));
            if (!f)
                break;
        }
        if (!decl_init_goes_on())
            break;
    }
    return before + len > al ? before + len : al;
}

/* t is the array or struct type. c is the array or struct
   address. cur_field is the pointer to the current
   field, for arrays the 'c' member contains the current start
   index.  'flags' is as in decl_initializer.
   'al' contains the already initialized length of the
   current container (starting at c).  This returns the new length of that.
   'field' is a member whose name was read already, or 0.  */
static int decl_designator(init_params *p, CType *type, unsigned long c,
                           Sym **cur_field, int flags, int al, int field)
{
    Sym *s, *f;
    int index, index_last, align, l, nb_elems, elem_size;
    unsigned long corig = c;

    elem_size = 0;
    nb_elems = 1;

    if (flags & DIF_HAVE_ELEM)
        goto no_designator;

    l = field, field = 0;
    if (l)
        goto struct_field;
    if (gnu_ext && tok >= TOK_UIDENT) {
        l = tok, next();
        if (tok == ':') {
            next();
            goto struct_field;
        }
        unget_tok(l);
    }

    if (tok == '[' || tok == '.') {
        if (tok == '[') {
            if (!(type->t & VT_ARRAY) && !IS_VECTOR(type->t)) /* pecc: a vector too */
                expect("array type");
            next();
            index = index_last = expr_const();
            if (tok == TOK_DOTS && gnu_ext) {
                next();
                index_last = expr_const();
            }
            skip(']');
            s = type->ref;
            decl_design_flex(p, s, index_last);
            if (index < 0 || index_last >= s->c || index_last < index)
                pecc_error("index exceeds array bounds or range is empty");
            (*cur_field)->c = index_last;
            type = pointed_type(type);
            elem_size = type_size(type, &align);
            c += index * elem_size;
            nb_elems = index_last - index + 1;
        } else {
            int cumofs;
            next();
            l = tok;
            next();
        struct_field:
            find_field(type, l, &cumofs);       /* (an error when there is none) */
            for (f = type->ref->next; f->v != (l | SYM_FIELD); f = f->next) {
                if ((f->type.t & VT_BTYPE) == VT_STRUCT && f->v >= (SYM_FIRST_ANOM | SYM_FIELD)
                    && find_field(&f->type, l | SYM_FIELD, &cumofs)) {
                    field = l;                  /* in this member without a name */
                    break;
                }
            }
            *cur_field = f;
            type = &f->type;
            c += f->c;
        }
        /* NOTE: we only support ranges for last designator */
        if (field || (nb_elems == 1 && (tok == '[' || tok == '.')))
            return decl_design_inner(p, type, c, corig, flags, al, field);
        if (tok == '=') /* (GNU's old [index] value has none) */
            next();
    } else {
    no_designator:
        if ((type->t & VT_ARRAY) || IS_VECTOR(type->t)) { /* pecc: a vector too */
            index = (*cur_field)->c;
            s = type->ref;
            decl_design_flex(p, s, index);
            if (index >= s->c)
                pecc_error("too many initializers");
            type = pointed_type(type);
            elem_size = type_size(type, &align);
            c += index * elem_size;
        } else {
            f = *cur_field;
            /* Skip bitfield padding. Also with size 32 and 64. */
            while (f && (f->v & SYM_FIRST_ANOM) &&
                   is_integer_btype(f->type.t & VT_BTYPE))
                *cur_field = f = f->next;
            if (!f)
                pecc_error("too many initializers");
            type = &f->type;
            c += f->c;
        }
    }

    if (!elem_size) /* for structs */
        elem_size = type_size(type, &align);

    /* Using designators the same element can be initialized more
       than once.  In that case we need to delete possibly already
       existing relocations. */
    if (!(flags & DIF_SIZE_ONLY) && c - corig < al) {
        decl_design_delrels(p->sec, c, elem_size * nb_elems);
        flags &= ~DIF_CLEAR; /* mark stack dirty too */
    }

    decl_initializer(p, type, c, flags & ~DIF_FIRST);

    if (!(flags & DIF_SIZE_ONLY) && nb_elems > 1) {
        Sym aref = {0};
        CType t1;
        int i;
        if (p->sec || (type->t & VT_ARRAY)) {
            /* make init_putv/vstore believe it were a struct */
            aref.c = elem_size;
            t1.t = VT_STRUCT, t1.ref = &aref;
            type = &t1;
        }
        if (p->sec)
            vpush_ref(type, p->sec, c, elem_size);
        else
            vset(type, VT_LOCAL|VT_LVAL, c);
        for (i = 1; i < nb_elems; i++) {
            vdup();
            init_putv(p, type, c + elem_size * i);
        }
        vpop();
    }

    c += nb_elems * elem_size;
    if (c - corig > al)
      al = c - corig;
    return al;
}

static void write_ldouble(unsigned char *d, void *s)
{
    //printf("long double %Lf\n", *(long double*)s);
#ifdef PECC_CROSS_TEST
    if (LDOUBLE_SIZE >= 10) {
        double b = *(long double*)s;
        s = &b;
#else
    if (sizeof (long double) == 8 && LDOUBLE_SIZE >= 10) {
#endif
        /* our 'long double' is a double really (a host whose long double is a double) */
        uint64_t m = *(uint64_t*)s;
        int e = m >> 48;
        int f = e >> 4 & 0x7FF;
        m <<= 11;
        if (0 == f) {
            if (0 == m)
                goto set;
            for (f = 1; !(m & 1ULL<<63); --f)
                m <<= 1;
        }
        if (f == 0x7ff)
            f = 0x43FF;
        e = (e & 0x8000) | (f + 0x3C00);
        m |= 1ULL<<63;
    set:
    #if defined PECC_TARGET_X86_64
        /* double -> extended */
        write64le(d, m);
        write16le(d+8, e);
    #elif LDOUBLE_SIZE == 16
        /* double -> quad */
        write64le(d+6, m << 1);
        write16le(d+14, e);
    #endif
        ;
    } else {
    #if LDOUBLE_SIZE == 8
        /* long double -> double */
        double b = *(long double*)s;
        memcpy(d, &b, 8);
    #elif __x86_64__ && defined PECC_TARGET_X86_64
        /* extended -> extended */
        memcpy(d, s, 10);
    #elif __x86_64__ && defined PECC_TARGET_ARM64
        /* extended -> quad */
        uint64_t m = *(uint64_t*)s;
        int e = *(uint16_t*)((char*)s + 8);
        write64le(d+6, m << 1);
        write16le(d+14, e);
    #elif __aarch64__ && defined PECC_TARGET_X86_64
        /* quad -> extended */
        uint64_t m = read64le((char*)s + 6);
        int e = read16le((char*)s + 14);
        (e & 0x7fff) && (m & 1) && 0 == ++m && ++e;
        write64le(d, m >> 1 | ((e & 0x7fff) ? 1ULL<<63 : 0));
        write16le(d+8, e);
    #else
        /* unknown */
        if (sizeof (long double) == LDOUBLE_SIZE)
            memcpy(d, s, LDOUBLE_SIZE);
    #endif
    }
}

/* store a value or an expression directly in global data or in local array */
static void init_putv(init_params *p, CType *type, unsigned long c)
{
    int bt;
    void *ptr;
    CType dtype;
    int size, align;
    Section *sec = p->sec;
    uint64_t val;

    dtype = *type;
    dtype.t &= ~VT_CONSTANT; /* need to do that to avoid false warning */

    size = type_size(type, &align);
    if (type->t & VT_BITFIELD)
        size = (BIT_POS(type->t) + BIT_SIZE(type->t) + 7) / 8;
    init_assert(p, c + size);

    if (p->constexpr_)
        constexpr_check(type);
    if (sec) {
        /* XXX: not portable */
        /* XXX: generate error if incorrect relocation */
        literal_fold(&dtype);
        gen_assign_cast(&dtype);
        bt = type->t & VT_BTYPE;

        if ((vtop->r & VT_SYM)
            && bt != VT_PTR
            && (bt != (PTR_SIZE == 8 ? VT_LLONG : VT_INT)
                || (type->t & VT_BITFIELD))
            && !((vtop->r & VT_CONST) && (vtop->sym->v >= SYM_FIRST_ANOM
                                           || vtop->sym->a.constexpr_))
            )
            pecc_error("initializer element is not computable at load time");

        if (NODATA_WANTED) {
            vtop--;
            return;
        }

        ptr = sec->data + c;
        val = vtop->c.i;

        if ((vtop->r & (VT_SYM|VT_CONST)) == (VT_SYM|VT_CONST)
            && (vtop->sym->v >= SYM_FIRST_ANOM || vtop->sym->a.constexpr_)
            && ((vtop->r & VT_LVAL) /* compound literal, constexpr */
                || bt == VT_STRUCT /* designator */
                )) {
            /* memcpy stuff over.  */
            Section *ssec;
            ElfSym *esym;
            ElfW_Rel *rel;
            esym = elfsym(vtop->sym);
            ssec = pecc_state->sections[esym->st_shndx];
            memmove (ptr, ssec->data + esym->st_value + (int)vtop->c.i, size);
            if (ssec->reloc) {
                /* We need to copy over all memory contents, and that
                   includes relocations.  Use the fact that relocs are
                   created it order, so look from the end of relocs
                   until we hit one before the copied region.  */
                unsigned long relofs = ssec->reloc->data_offset;
                while (relofs >= sizeof(*rel)) {
                    relofs -= sizeof(*rel);
                    rel = (ElfW_Rel*)(ssec->reloc->data + relofs);
                    if (rel->r_offset >= esym->st_value + size)
                      continue;
                    if (rel->r_offset < esym->st_value)
                      break;
                    put_elf_reloca(symtab_section, sec,
                                   c + rel->r_offset - esym->st_value,
                                   ELFW(R_TYPE)(rel->r_info),
                                   ELFW(R_SYM)(rel->r_info),
#if PTR_SIZE == 8
                                   rel->r_addend
#else
                                   0
#endif
                                  );
                }
            }
        } else {
            if (type->t & VT_BITFIELD) {
                int bit_pos, bit_size, bits, n;
                unsigned char *p, v, m;
                bit_pos = BIT_POS(vtop->type.t);
                bit_size = BIT_SIZE(vtop->type.t);
                p = (unsigned char*)ptr + (bit_pos >> 3);
                bit_pos &= 7, bits = 0;
                while (bit_size) {
                    n = 8 - bit_pos;
                    if (n > bit_size)
                        n = bit_size;
                    v = val >> bits << bit_pos;
                    m = ((1 << n) - 1) << bit_pos;
                    *p = (*p & ~m) | (v & m);
                    bits += n, bit_size -= n, bit_pos = 0, ++p;
                }
            } else
            switch (bt) {
            case VT_BOOL:
                *(char *)ptr = val != 0;
                break;
            case VT_BYTE:
                *(char *)ptr = val;
                break;
            case VT_SHORT:
                write16le(ptr, val);
                break;
            case VT_FLOAT:
                write32le(ptr, val);
                break;
            case VT_DOUBLE:
                write64le(ptr, val);
                break;
            case VT_LDOUBLE:
                write_ldouble(ptr, &vtop->c.ld);
                break;

#if PTR_SIZE == 8
            /* intptr_t may need a reloc too, see pecctest.c:relocation_test() */
            case VT_LLONG:
            case VT_PTR:
                if (vtop->r & VT_SYM)
                  greloca(sec, vtop->sym, c, R_DATA_PTR, val);
                else
                  write64le(ptr, val);
                break;
            case VT_INT:
                write32le(ptr, val);
                break;
#ifdef PECC_TARGET_X86_64
            case VT_QLONG:
                /* __int128: the low half, then the high one (q_hi) */
                write64le(ptr, val);
                write64le(ptr + 8, q_hi(vtop));
                break;
#endif
#else
            case VT_LLONG:
                write64le(ptr, val);
                break;
            case VT_PTR:
            case VT_INT:
                if (vtop->r & VT_SYM)
                  greloc(sec, vtop->sym, c, R_DATA_PTR);
                write32le(ptr, val);
                break;
#endif
            default: /* cover: cannot happen: a structure or vector is an object, copied above: gen_cast() makes none of a number */
                pecc_internal_error("an initializer of an unexpected type");
            }
        }
        vtop--;
    } else {
        vset(&dtype, VT_LOCAL|VT_LVAL, c);
        vswap();
        vstore();
        vpop();
    }
}

/* 't' contains the type and storage info. 'c' is the offset of the
   object in section 'sec'. If 'sec' is NULL, it means stack based
   allocation. 'flags & DIF_FIRST' is true if array '{' must be read (multi
   dimension implicit array init handling). 'flags & DIF_SIZE_ONLY' is true if
   size only evaluation is wanted (only for arrays). */
static void decl_initializer(init_params *p, CType *type, unsigned long c, int flags)
{
    int len, n, no_oblock, i;
    int size1, align1;
    Sym *s, *f;
    Sym indexsym;
    CType *t1;

    stack_check();
    /* generate line number info */
    if (debug_modes && !(flags & DIF_SIZE_ONLY) && !p->sec)
        pecc_debug_line(pecc_state);

    if (!(flags & DIF_HAVE_ELEM) && tok != '{' &&
        /* In case of strings we have special handling for arrays, so
           don't consume them as initializer value (which would commit them
           to some anonymous symbol).  */
        !TOK_IS_STR(tok) &&
        (!(flags & DIF_SIZE_ONLY)
            /* a struct may be initialized from a struct of same type, as in
                    struct {int x,y;} a = {1,2}, b = {3,4}, c[] = {a,b};
               In that case we need to parse the element in order to check
               it for compatibility below */
            || (type->t & VT_BTYPE) == VT_STRUCT)
        ) {
        int ncw_prev = nocode_wanted;
        if ((flags & DIF_SIZE_ONLY) && !p->sec)
            ++nocode_wanted;
        parse_init_elem(!p->sec ? EXPR_ANY : EXPR_CONST);
        nocode_wanted = ncw_prev;
        flags |= DIF_HAVE_ELEM;
    }

    if ((type->t & VT_ARRAY)
        /* pecc, peccvec.c: a vector is initialized as an array, but
           from a vector value as a whole */
        || (IS_VECTOR(type->t) && !((flags & DIF_HAVE_ELEM) && IS_VECTOR(vtop->type.t)))) {
        no_oblock = 1;
        if (((flags & DIF_FIRST) && !TOK_IS_STR(tok)) ||
            tok == '{') {
            skip('{');
            no_oblock = 0;
        }

        s = type->ref;
        n = s->c;
        t1 = pointed_type(type);
        size1 = type_size(t1, &align1);

        if (TOK_IS_STR(tok))
            str_merge();
        /* only parse strings here if correct type (otherwise: handle
           them as ((w)char *) expressions: an array of integers of the
           size of the literal's elements */
        if (TOK_IS_STR(tok) && size1 == str_tok_size(tok)
            && is_integer_btype(t1->t & VT_BTYPE)
            && (t1->t & VT_BTYPE) != VT_BOOL) {
            int stok = tok;
            len = 0;
            cstr_reset(&initstr);
            while (TOK_IS_STR(tok)) {
                if (initstr.size)
                  initstr.size -= size1;
                len += tokc.str.size / size1;
                len--;
                cstr_cat(&initstr, tokc.str.data, tokc.str.size);
                next();
            }
            if (tok != ')' && tok != '}' && tok != ',' && tok != ';'
                && tok != TOK_EOF) {
                /* Not a lone literal but part of a bigger expression.  */
                unget_tok(stok);
                tokc.str.size = initstr.size;
                tokc.str.data = initstr.data;
                goto do_init_array;
            }

            decl_design_flex(p, s, len);
            if (!(flags & DIF_SIZE_ONLY)) {
                int nb = n, ch;
                if (len < nb)
                    nb = len;
                if (len > nb)
                  pecc_warning("initializer-string for array is too long");
                /* in order to go faster for common case (char
                   string in global variable, we handle it
                   specifically */
                if (p->sec && size1 == 1) {
                    init_assert(p, c + nb);
                    if (!NODATA_WANTED)
                      memcpy(p->sec->data + c, initstr.data, nb);
                } else {
                    for (i=0;i<n;i++) {
                        if (i >= nb) {
                          /* only add trailing zero if enough storage (no
                             warning in this case since it is standard) */
                          if (flags & DIF_CLEAR)
                            break;
                          if (n - i >= 4) {
                            init_putz(p, c + i * size1, (n - i) * size1);
                            break;
                          }
                          ch = 0;
                        } else if (size1 == 1)
                          ch = ((unsigned char *)initstr.data)[i];
                        else if (size1 == 2)
                          ch = ((uint16_t *)initstr.data)[i];
                        else
                          ch = ((uint32_t *)initstr.data)[i];
                        vpushi(ch);
                        init_putv(p, t1, c + i * size1);
                    }
                }
            }
            if (tok == ',' && !no_oblock) /* static const char s[] = { "123", }; */
                next();
        } else {

          do_init_array:
            indexsym.c = 0;
            f = &indexsym;

          do_init_list:
            /* zero memory once in advance */
            if (!(flags & (DIF_CLEAR | DIF_SIZE_ONLY))) {
                if (IS_VECTOR(type->t) && !p->sec)
                    vec_putz(type, c, n*size1); /* pecc: no memset */
                else
                init_putz(p, c, n*size1);
                flags |= DIF_CLEAR;
            }

            len = 0;
            /* GNU extension: if the initializer is empty for a flex array,
               it's size is zero.  We won't enter the loop, so set the size
               now.  */
            decl_design_flex(p, s, len - 1);
            while (tok != '}' || (flags & DIF_HAVE_ELEM)) {
                len = decl_designator(p, type, c, &f, flags, len, 0);
                flags &= ~DIF_HAVE_ELEM;
                if ((type->t & VT_ARRAY) || IS_VECTOR(type->t)) {
                    ++indexsym.c;
                    /* special test for multi dimensional arrays (may not
                       be strictly correct if designators are used at the
                       same time) */
                    if (no_oblock && len >= n*size1)
                        break;
                } else {
                    if (s->type.t == VT_UNION)
                        f = NULL;
                    else
                        f = f->next;
                    if (no_oblock && f == NULL)
                        break;
                }

                if (tok == '}')
                    break;
                if (!no_oblock)
                    skip(',');
                else if (!decl_init_goes_on())
                    break;
            }
        }
        if (!no_oblock)
            skip('}');

    } else if ((flags & DIF_HAVE_ELEM)
        /* Use i_c_parameter_t, to strip toplevel qualifiers.
           The source type might have VT_CONSTANT set, which is
           of course assignable to non-const elements.  */
            && is_compatible_unqualified_types(type, &vtop->type)) {
        goto one_elem;

    } else if ((type->t & VT_BTYPE) == VT_STRUCT) {
        no_oblock = 1;
        if ((flags & DIF_FIRST) || tok == '{') {
            skip('{');
            no_oblock = 0;
        }
        s = type->ref;
        f = s->next;
        n = s->c;
        size1 = 1;
        goto do_init_list;

    } else if (tok == '{') {
        if (flags & DIF_HAVE_ELEM)
          skip(';');
        next();
        if (tok == '}') {
            /* C23 empty initializer of a scalar: zero */
            if (!(flags & (DIF_CLEAR | DIF_SIZE_ONLY))) {
                int align;
                init_putz(p, c, type_size(type, &align));
            }
        } else
            decl_initializer(p, type, c, flags & ~DIF_HAVE_ELEM);
        skip('}');

    } else one_elem: if ((flags & DIF_SIZE_ONLY)) {
        /* If we supported only ISO C we wouldn't have to accept calling
           this on anything than an array if DIF_SIZE_ONLY (and even then
           only on the outermost level, so no recursion would be needed),
           because initializing a flex array member isn't supported.
           But GNU C supports it, so we need to recurse even into
           subfields of structs and arrays when DIF_SIZE_ONLY is set.  */
        /* just skip expression */
        if (flags & DIF_HAVE_ELEM)
            vpop();
        else
            skip_or_save_block(NULL);

    } else {
        if (!(flags & DIF_HAVE_ELEM)) {
            /* This should happen only when we haven't parsed
               the init element above for fear of committing a
               string constant to memory too early.  */
            if (!TOK_IS_STR(tok))
              expect("string constant");
            parse_init_elem(!p->sec ? EXPR_ANY : EXPR_CONST);
        }
        if (!p->sec && (flags & DIF_CLEAR) /* container was already zero'd */
            && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
            && vtop->c.i == 0
            && btype_size(type->t & VT_BTYPE) /* not for fp constants */
            )
            vpop();
        else
            init_putv(p, type, c);
    }
}

/* pecc: -fstack-protector.
   A local of this type, in gcc's classes (stack_protect_classify_type):
   an array of char, signed or unsigned char of 8 bytes or more (gcc's
   ssp-buffer-size) is a buffer, any array is an array, a struct or union
   has what its members have; an array's elements do not count */
static int ssp_classify(CType *type)
{
    Sym *f;
    int bits = 0;

    if (type->t & VT_VLA) {
        bits = SSP_HAS_ARRAY | SSP_HAS_ALLOCA;
        if ((type->ref->type.t & VT_BTYPE) == VT_BYTE)
            bits |= SSP_HAS_CHARBUF; /* of unknown size: as large */
    } else if (type->t & VT_ARRAY) {
        bits = SSP_HAS_ARRAY;
        if ((type->ref->type.t & VT_BTYPE) == VT_BYTE
            && (type->ref->c < 0 || type->ref->c >= 8))
            bits |= SSP_HAS_CHARBUF;
    } else if ((type->t & VT_BTYPE) == VT_STRUCT) {
        for (f = type->ref->next; f; f = f->next)
            bits |= ssp_classify(&f->type);
    }
    return bits;
}

/* gfunc_epilog(): whether the function just compiled gets a canary: gcc's
   rules for each option (-fstack-protector: a buffer or alloca; -strong:
   also any array, a local whose address is taken, a call returning a
   struct in memory; -all: every function; -explicit: none), then the
   function's attributes (stack_protect: yes, no_stack_protector: no) */
ST_FUNC int ssp_protect(Sym *func_sym)
{
    struct FuncAttr *f = &func_sym->type.ref->f;
    int mode = pecc_state->ssp;

    if (!mode || f->func_nossp)
        return 0;
    if (f->func_ssp || mode == SSP_ALL)
        return 1;
    if (mode == SSP_STRONG)
        return ssp_has != 0;
    if (mode == SSP_DEFAULT)
        return (ssp_has & (SSP_HAS_CHARBUF | SSP_HAS_ALLOCA)) != 0;
    return 0;
}

/* parse an initializer for type 't' if 'has_init' is non zero, and
   allocate space in local or global data space ('r' is either
   VT_LOCAL or VT_CONST). If 'v' is non zero, then an associated
   variable 'v' of scope 'scope' is declared before initializers
   are parsed. If 'v' is zero, then a reference to the new object
   is put in the value stack. If 'has_init' is 2, a special parsing
   is done to handle string constants. */
/* -fdata-sections: the name in the section name of object v, its symbol's
   (its asm label if it has one); a static of a block's name.N, as gcc's, so
   that two of one name in two functions are two sections */
static const char *data_section_name(char *buf, int size, int v, AttributeDef *ad,
                                     Sym *sym, int scope)
{
    const char *name = get_tok_str(ad->asm_label ? ad->asm_label
                                   : sym && sym->asm_label ? sym->asm_label : v, NULL);
    if (scope == VT_CONST)
        return name;
    snprintf(buf, size, "%s.%d", name, pecc_state->data_section_n++);
    return buf;
}

static void decl_initializer_alloc(CType *type, AttributeDef *ad, int r,
                                   int has_init, int v, int scope)
{
    int size, align, addr, over_slot = 0;
    TokenString *init_str = NULL;
#ifdef PECC_REGVARS
    int rv_reg, rv_nodata = 0;
#endif

    Section *sec;
    Sym *flexible_array;
    Sym *sym = NULL;
    int saved_nocode_wanted = nocode_wanted;
    init_params p = {0};

    p.constexpr_ = ad->a.constexpr_;

    if (scope == VT_CONST) {
        /* see if a global symbol was already defined */
        sym = sym_find(v);
        if (sym) {
            patch_storage(sym, ad, type);
            /* we accept several definitions of the same global variable. */
            if (!has_init && sym->c && elfsym(sym)->st_shndx != SHN_UNDEF)
                return;
            type = &sym->type;
        }
    }

#ifdef PECC_REGVARS
    /* OPTI_REGVARS' pass 1 (rv_body): a constexpr object's data (static
       constexpr, or constexpr_local()'s copy) is read where its value is
       used, so pass 1 would need it allocated, and pass 2 allocates it
       again (a second copy, a second symbol): pass 1 stops instead, and
       the function has no register variables */
    if (rv_state == RV_SCAN && ad->a.constexpr_ && (r & VT_VALMASK) == VT_CONST)
        RV_SCAN_STOP();
#endif
    /* Always allocate static or global variables (and C23 static
       compound literals) */
    if ((v || (type->t & VT_STATIC)) && (r & VT_VALMASK) == VT_CONST
#ifdef PECC_REGVARS
        /* not in pass 1 of OPTI_REGVARS (rv_body), pass 2 allocates them */
        && !(rv_nodata = (nocode_wanted & RV_SCAN_WANTED) != 0)
#endif
        )
        nocode_wanted |= DATA_ONLY_WANTED;

    flexible_array = NULL;
    size = type_size(type, &align);

    /* exactly one flexible array may be initialized, either the
       toplevel array or the last member of the toplevel struct */

    if (size < 0) {
        // error out except for top-level incomplete arrays
        // (arrays of incomplete types are handled in array parsing)
        if (!(type->t & VT_ARRAY))
            pecc_error("initialization of incomplete type");
        /* If the base type itself was an array type of unspecified
           size (like in 'typedef int arr[]; arr x = {1};') then
           we will overwrite the unknown size by the real one for
           this decl.  We need to unshare the ref symbol holding
           that size.  */
        if (IS_BT_ARRAY(type->t))
            type->ref = sym_push(SYM_FIELD, &type->ref->type, 0, type->ref->c);
        p.flex_array_ref = type->ref;

    } else if (has_init && (type->t & VT_BTYPE) == VT_STRUCT) {
        Sym *field = type->ref->next;
        if (field) {
            while (field->next)
                field = field->next;
            if (field->type.t & VT_ARRAY && field->type.ref->c < 0) {
                flexible_array = field;
                p.flex_array_ref = field->type.ref;
                size = -1;
            }
        }
    }

    if (size < 0) {
        /* If unknown size, do a dry-run 1st pass */
        if (!has_init)
            goto err_size;
        if (has_init == 2) {
            /* only get strings */
            init_str = tok_str_alloc();
            while (TOK_IS_STR(tok)) {
                tok_str_add_tok(init_str);
                next();
            }
            tok_str_add(init_str, TOK_EOF);
        } else
            skip_or_save_block(&init_str);
        unget_tok(0);

        /* compute size */
        begin_macro(init_str, 1);
        next();
        decl_initializer(&p, type, 0, DIF_FIRST | DIF_SIZE_ONLY);
        /* prepare second initializer parsing */
        macro_ptr = init_str->str;
        next();

        /* if still unknown size, error */
        size = type_size(type, &align);
        if (size < 0)
    err_size:
            pecc_error("unknown type size");

        /* If there's a flex member and it was used in the initializer
           adjust size.  */
        if (flexible_array && flexible_array->type.ref->c > 0)
            size += flexible_array->type.ref->c
                    * pointed_size(&flexible_array->type);
    }

    /* take into account specified alignment if bigger */
    if (ad->a.aligned) {
        int speca = 1 << (ad->a.aligned - 1);
        if (speca > align)
            align = speca;
    } else if (ad->a.packed) {
        align = 1;
    }

    if (!v && NODATA_WANTED)
        size = 0, align = 1;
#ifdef PECC_REGVARS
    else if (rv_nodata)
        size = 0, align = 1; /* a static local in pass 1 (above) */
#endif

    /* (the frame's offsets are ints; 64 KiB left for what has no name) */
    if ((r & VT_VALMASK) == VT_LOCAL && (int64_t)loc - size - align < -0x7fff0000LL)
        pecc_error("the local objects of '%s' are larger than 2 GiB", funcname);
    if ((r & VT_VALMASK) == VT_LOCAL)
        ssp_has |= ssp_classify(type); /* pecc: -fstack-protector */
#ifdef PECC_REGVARS
    if (rv_state == RV_SCAN && (r & VT_VALMASK) == VT_LOCAL)
        rv_decl_leaf(v, type, ad, align); /* a call only pass 2 makes? (OPTI_LEAFREGS) */
#endif
    if ((r & VT_VALMASK) == VT_LOCAL && align > 16
        && !(type->t & VT_VLA) && !NODATA_WANTED) {
        /* an alignment the frame (16) does not give (alignas(64)): the
           object is in a region of size + align - 1 bytes, at an address
           computed here and kept in a pointer slot; an initializer is
           made beside it and copied */
        CType st;
        int region;
        sec = NULL;
        loc = (ir_frame_note((loc - size - align + 1) & -16, loc), (loc - size - align + 1) & -16);
        region = loc;
        loc = (ir_frame_note((loc - PTR_SIZE) & -PTR_SIZE, loc), (loc - PTR_SIZE) & -PTR_SIZE);
        over_slot = loc;
        st.t = VT_SIZE_T, st.ref = NULL;
        vset(&st, VT_LOCAL, region);
        vpushs(align - 1);
        gen_op('+');
        vpushs(-align);
        gen_op('&');
        vset(&st, VT_LOCAL | VT_LVAL, over_slot);
        vswap();
        vstore();
        vpop();
        addr = 0;
        if (has_init) {
            loc = (ir_frame_note((loc - size) & -16, loc), (loc - size) & -16);
            addr = loc;
        }
        p.local_offset = addr + size;
        /* an object: an lvalue at the address in the slot; an array (whose
           value is its address): the slot, as an lvalue (unary &) */
        r = (type->t & VT_ARRAY) ? VT_LOCAL | VT_LVAL : VT_LLOCAL | VT_LVAL;
        if (v) {
            sym = sym_push(v, type, r, over_slot);
            sym->a = ad->a;
        } else
            vset(type, r, over_slot); /* a compound literal */
    } else if ((r & VT_VALMASK) == VT_LOCAL) {
        sec = NULL;
#ifdef PECC_REGVARS
        /* OPTI_REGVARS, pass 2: a register variable has no frame slot */
        if (v && rv_regmask && inl_let.on != 2
            && (rv_reg = inl_let.on ? rv_decl_reg_key(v, inl_let.line, type->t, inl_let.k1, inl_let.k2)
                                    : rv_decl_reg(v, type, r, ad)) >= 0)
            addr = RV_C(rv_reg);
        else
#endif
        loc = (ir_frame_note((loc - size) & -align, loc), (loc - size) & -align),
        addr = loc, ir_frame_scalar(loc, type);
        p.local_offset = addr + size;
        if (v) {
            /* local variable */
#ifdef CONFIG_PECC_ASM
            if (ad->asm_label) {
                int reg = asm_parse_regvar(ad->asm_label);
                if (reg >= 0)
                    r = (r & ~VT_VALMASK) | reg;
#ifdef PECC_REGVARS
                if (rv_state == RV_SCAN)
                    rv_reserve(reg); /* an explicit register variable's */
#endif
            }
#endif
#ifdef PECC_REGVARS
            if (rv_state == RV_SCAN && inl_let.on != 2) {
                if (inl_let.on) /* OPTI_INLLOCALS: an expansion's */
                    rv_decl_key(v, inl_let.line, type->t, inl_let.k1, inl_let.k2, addr);
                else
                    rv_decl(v, type, r, ad, addr);
            }
            if (inl_let.on)
                inl_let.k2++;
#endif
            sym = sym_push(v, type, r, addr);
            if (ad->cleanup_func) {
                Sym *cls = sym_push2(&all_cleanups,
                    SYM_FIELD | ++cur_scope->cl.n, 0, 0);
                cls->cleanup_sym = sym;
                cls->cleanup_func = ad->cleanup_func;
                cls->next = cur_scope->cl.s;
                cur_scope->cl.s = cls;
            }

            sym->a = ad->a;
        } else {
            /* push local reference */
            vset(type, r, addr);
        }
    } else {
        CType *tp = type;
        int is_const;
        char dsbuf[256];

        while ((tp->t & (VT_BTYPE|VT_ARRAY)) == (VT_PTR|VT_ARRAY))
            tp = &tp->ref->type;
        is_const = tp->t & VT_CONSTANT;

        /* allocate symbol in corresponding section */
        sec = ad->section;
        if (!sec) {
            if (type->t & VT_TLS) {
                if (v && size && pecc_state->data_sections) {
                    /* pecc: -fdata-sections (below) */
                    sec = own_section(pecc_state, has_init ? ".tdata" : ".tbss",
                                      has_init ? SHT_PROGBITS : SHT_NOBITS,
                                      SHF_ALLOC | SHF_WRITE | SHF_TLS,
                                      data_section_name(dsbuf, sizeof dsbuf, v, ad, sym, scope));
                    goto own;
                }
                sec = find_section(pecc_state, has_init ? ".tdata" : ".tbss");
                sec->sh_flags = SHF_ALLOC | SHF_WRITE | SHF_TLS;
                sec->sh_type = has_init ? SHT_PROGBITS : SHT_NOBITS;
            } else if (is_const) {
                sec = rodata_section;
            } else if (has_init) {
                sec = data_section;
                /*if (g_debug & 4)
                    pecc_warning("rw data: %s", get_tok_str(v, 0));*/
            } else if (pecc_state->nocommon || !v || (type->t & VT_STATIC))
                sec = bss_section; /* (a common symbol is never a local one) */
            /* pecc: -fdata-sections, a named object in a section
               of its own (a compound literal stays, one of no size (as
               OPTI_REGVARS' pass 1 allocates a static) too, and so does a
               writable 'ro', whose .data.ro would be the constants') */
            if (sec && v && size && pecc_state->data_sections) {
                const char *name = data_section_name(dsbuf, sizeof dsbuf, v, ad, sym, scope);
                if (!(sec == data_section && !strcmp(name, "ro")))
                    sec = own_section(pecc_state, sec->name, sec->sh_type, sec->sh_flags, name);
            }
        own:;
        } else if (ad->new_section) {
            /* XXX: DWIM logic: set section flags according to first usage */
            if (!is_const) {
                sec->sh_flags |= SHF_WRITE;
                if (!has_init)
                    sec->sh_type = SHT_NOBITS;
            }
        }

        if (sec) {
            addr = section_add(sec, size, align);
        } else {
            addr = align; /* SHN_COMMON is special, symbol value is align */
            sec = common_section;
        }

        if (v) {
            if (!sym) {
                sym = sym_push(v, type, r | VT_SYM, 0);
                patch_storage(sym, ad, NULL);
            }
            /* update symbol definition */
            put_extern_sym(sym, sec, addr, size);
        } else {
            /* push global reference */
            vpush_ref(type, sec, addr, size);
            sym = vtop->sym;
            vtop->r |= r;
        }

    }

    if (type->t & VT_VLA) {
        int a, vla_zero = 0;

        if (has_init) {
            /* C23: a VLA may have the empty initializer, = {} */
            if (!C23 || tok != '{')
                pecc_error("variable length array cannot be initialized");
            next();
            if (tok != '}')
                pecc_error("variable length array cannot be initialized");
            next();
            vla_zero = 1;
        }

        ss_pin(); /* OPTI_STACKSHARE: the stack pointer's slots */
        if (NODATA_WANTED)
            goto no_alloc;

        /* save before-VLA stack pointer if needed */
        if (cur_scope->vla.num == 0) {
            if (cur_scope->prev && cur_scope->prev->vla.num) {
                cur_scope->vla.locorig = cur_scope->prev->vla.loc;
            } else {
                loc -= PTR_SIZE;
                ir_frame_note(loc, loc + PTR_SIZE); /* (OPTI_IR: an object of its own) */
                gen_vla_sp_save(loc);
                cur_scope->vla.locorig = loc;
            }
        }

        vpush_type_size(type, &a);
        {
            /* pecc: the elements' own alignment too (an array of
               32-byte vectors), as gcc */
            CType *et = type;
            int ea;
            while (et->t & VT_VLA)
                et = &et->ref->type;
            type_size(et, &ea);
            if (ea > align)
                align = ea;
        }
        if (align > 16) {
            /* room to align it beyond the stack's 16 */
            vpushs(align - 1);
            gen_op('+');
        }
        gen_vla_alloc(type, a);
        if (align > 16) {
            /* the stack pointer in a slot of its own, the array at the
               aligned address in the variable's */
            CType st;
            int sp = loc = (ir_frame_note((loc - PTR_SIZE) & -PTR_SIZE, loc), (loc - PTR_SIZE) & -PTR_SIZE);
            gen_vla_sp_save(sp);
            cur_scope->vla.loc = sp;
            st.t = VT_SIZE_T, st.ref = NULL;
            vset(&st, VT_LOCAL | VT_LVAL, sp);
            vpushs(align - 1);
            gen_op('+');
            vpushs(-align);
            gen_op('&');
            vset(&st, VT_LOCAL | VT_LVAL, addr);
            vswap();
            vstore();
            vpop();
        } else {
            gen_vla_sp_save(addr);
            cur_scope->vla.loc = addr;
        }
        cur_scope->vla.num++;
        if (vla_zero) {
            vpush_helper_func(TOK_memset);
            vset(&char_pointer_type, VT_LOCAL | VT_LVAL, addr);
            vpushi(0);
            vpush_type_size(type, &a);
            gfunc_call(3);
        }
    } else if (has_init) {
        p.sec = sec;
        decl_initializer(&p, type, addr, DIF_FIRST);
        if (sec && sym && sym->c > 0)
            ir_data_final(sym->c); /* OPTI_IR: its bytes are written */
        if (over_slot) {
            /* copy to the aligned object */
            vpush_helper_func(TOK_memcpy);
            vset(&char_pointer_type, VT_LOCAL | VT_LVAL, over_slot);
            vseti(VT_LOCAL, addr);
            vpushs(size);
            gfunc_call(3);
        }
        /* patch flexible array member size back to -1, */
        /* for possible subsequent similar declarations */
        if (flexible_array)
            flexible_array->type.ref->c = -1;
    }

 no_alloc:
    /* restore parse state if needed */
    if (init_str) {
        end_macro();
        next();
    }

    nocode_wanted = saved_nocode_wanted;
}

/* generate vla code saved in post_type() */
static void func_vla_arg_code(Sym *arg)
{
    int align;
    TokenString *vla_array_tok = NULL;

    if ((arg->type.t & VT_BTYPE) == VT_PTR)
        func_vla_arg_code(arg->type.ref);

    if ((arg->type.t & VT_VLA) && arg->type.ref->vla_array_str) {
        loc -= type_size(&int_type, &align);
        loc &= -align;
        arg->type.ref->c = loc;

        unget_tok(0);
        vla_array_tok = tok_str_alloc();
        vla_array_tok->str = arg->type.ref->vla_array_str;
        arg->type.ref->vla_array_str = NULL; /* (end_macro frees it) */
        begin_macro(vla_array_tok, 1);
        next();
        gexpr();
        end_macro();
        next();
        vpush_type_size(&arg->type.ref->type, &align);
        gen_op('*');
        vset(&int_type, VT_LOCAL|VT_LVAL, arg->type.ref->c);
        vswap();
        vstore();
        vpop();
    }
}

static void func_vla_arg(Sym *sym)
{
    Sym *arg;

    for (arg = sym->type.ref->next; arg; arg = arg->next)
        if ((arg->type.t & VT_BTYPE) == VT_PTR)
            func_vla_arg_code(arg->type.ref);
}

/* set the local stack address for function parameter from gfunc_prolog() */
ST_FUNC Sym *gfunc_set_param(Sym *s, int c, int byref)
{
    s = sym_find(s->v);
    if (!s) /* unnamed parameters, not enabled */
        return NULL;
    s->c = c;
    if (byref)
        s->r = VT_LLOCAL | VT_LVAL; /* otherwise VT_LOCAL */
    return s;
}

/* push parameters (and their types), last first */
static void sym_push_params(Sym *ref)
{
    Sym *s = ref;
    while (s->next)
        s = s->next;
    while (s != ref) {
        if ((s->v & ~SYM_STRUCT) < SYM_FIRST_ANOM)
            sym_copy(s, &local_stack);
        s = s->prev;
    }
}

#ifdef PECC_REGVARS
/* OPTI_REGVARS (phase TO step 2; peccopt.c says which locals get registers
   and why that keeps the meaning): a function's body is recorded as tokens,
   read once without code (pass 1, rv_state RV_SCAN: peccopt.c's hooks take
   notes), and then read again from the same tokens to generate its code
   (pass 2, RV_GEN). The body is preprocessed once, when it is recorded, as
   loop_rotate's tokens are (loop_tok_add): both passes read what -O0
   reads. What preprocessing changes besides tokens is recorded with them as
   marks: the file's name (an #include or #line in the body: messages, -g)
   and #pragma pack (struct layout); each pass starts with the state at the
   '{' and ends with the state after the '}'.
   Pass 1 leaves nothing that pass 2 or the object sees: no code
   (RV_SCAN_WANTED, which labels and loop heads do not turn off; a VLA's
   size is not generated either), no data or symbols (a static local:
   decl_initializer_alloc; inline asm is parsed, not assembled: asm_instr),
   no decisions (pecc_opt), no messages (opt_quiet: pass 2 gives them), no
   debug information; the frame offset, the labels, the cleanups, the
   anonymous symbols' numbers and the value stack are reset to what they
   were before it. What would change the file's symbols (a declaration with
   linkage in the body, an implicit one; a tag of the parameters completed
   in the body) stops pass 1 (RV_SCAN_STOP), as an error does: pass 1 is
   left (rv_body's setjmp), and pass 2, with no register variables, reads
   the body as -O0, messages and errors included. */

static struct rv_mark {
    char *filename;
    int pack[PACK_STACK_SIZE], npack;
} *rv_marks, rv_mark_end;
static int rv_nmarks, rv_amarks;

static void rv_mark_get(struct rv_mark *m)
{
    m->filename = pecc_strdup(file->filename);
    m->npack = pecc_state->pack_stack_ptr - pecc_state->pack_stack;
    memcpy(m->pack, pecc_state->pack_stack, sizeof m->pack);
}

static int rv_mark_same(struct rv_mark *m)
{
    return m->npack == pecc_state->pack_stack_ptr - pecc_state->pack_stack
        && !memcmp(m->pack, pecc_state->pack_stack, (m->npack + 1) * sizeof (int))
        && !strcmp(m->filename, file->filename);
}

static void rv_mark_set(struct rv_mark *m)
{
    memcpy(pecc_state->pack_stack, m->pack, sizeof m->pack);
    pecc_state->pack_stack_ptr = pecc_state->pack_stack + m->npack;
    if (strcmp(file->filename, m->filename)) {
        pstrcpy(file->filename, sizeof file->filename, m->filename);
        pecc_debug_newfile(pecc_state);
    }
}

static void rv_mark_add(void)
{
    if (rv_nmarks == rv_amarks) {
        rv_amarks = rv_amarks ? 2 * rv_amarks : 8;
        rv_marks = pecc_realloc(rv_marks, rv_amarks * sizeof *rv_marks);
    }
    rv_mark_get(&rv_marks[rv_nmarks++]);
}

static void rv_marks_free(void)
{
    while (rv_nmarks)
        pecc_free(rv_marks[--rv_nmarks].filename);
    pecc_free(rv_marks);
    rv_marks = NULL, rv_amarks = 0;
    pecc_free(rv_mark_end.filename);
    rv_mark_end.filename = NULL;
}

/* peccpp.c's next(): mark k of the body being read */
ST_FUNC void rv_marker(int k)
{
    if (k < rv_nmarks)
        rv_mark_set(&rv_marks[k]);
}

/* OPTI_IRINLINE: a body recorded before gen_function() (rv_record), which
   rv_body() takes; its marks are set aside while other functions are
   generated (rv_marks_take, rv_marks_give) */
static TokenString *rv_pre;
static int rv_pre_line = -1; /* the line after it */
/* (left by an error: the next file's first function would end on that line) */
static void rv_pre_free(void)
{
    if (rv_pre)
        tok_str_free(rv_pre);
    rv_pre = NULL, rv_pre_line = -1;
}
struct rv_marks_saved {
    struct rv_mark *marks, end;
    int n, a;
};

static void rv_marks_take(struct rv_marks_saved *s)
{
    s->marks = rv_marks, s->end = rv_mark_end, s->n = rv_nmarks, s->a = rv_amarks;
    rv_marks = NULL, rv_nmarks = rv_amarks = 0;
    rv_mark_end.filename = NULL;
}

static void rv_marks_give(struct rv_marks_saved *s)
{
    rv_marks_free();
    rv_marks = s->marks, rv_mark_end = s->end, rv_nmarks = s->n, rv_amarks = s->a;
}

/* the body, the current token its '{', as tokens up to its '}', which
   stays the current token (gen_function() reads the next one last) */
static TokenString *rv_record(void)
{
    TokenString *s = tok_str_alloc();
    int level = 0, t;

    rv_marks_free(); /* (left by an error) */
    rv_mark_add();
    for (;;) {
        t = tok;
        if (t == TOK_EOF)
            pecc_error("unexpected end of file");
        if (!rv_mark_same(&rv_marks[rv_nmarks - 1])) {
            rv_mark_add();
            tok_str_add_mark(s, rv_nmarks - 1);
        }
        loop_tok_add(s);
        if (t == '{')
            level++;
        else if (t == '}' && --level == 0)
            break;
        next();
    }
    tok_str_add(s, TOK_EOF);
    rv_mark_get(&rv_mark_end);
    return s;
}

/* labels from ptop's top down to last go, as label_pop() does it but
   without a word: pass 1 ended by an error */
static void rv_labels_drop(Sym **ptop, Sym *last)
{
    Sym *s, *s1;
    for (s = *ptop; s != last; s = s1) {
        s1 = s->prev;
        if (s->r != LABEL_GONE)
            table_ident[s->v - TOK_IDENT]->sym_label = s->prev_tok;
        sym_free(s);
    }
    *ptop = last;
}

/* the state before pass 1, which it gets back after (static: rv_body's
   setjmp) */
static struct {
    struct scope f;
    struct scope *loop;
    struct switch_t *sw;
    int loc, ind, local_scope, ntmp, anon, global_expr, parse_flags, ended;
    char debug_modes;
    Sym *labels, *local_labels, *cleanups, *gotos, *locals;
    int vdepth; /* (a depth: the stack may move) */
    jmp_buf jb;
} rv0;

/* pass 1: whether s was there before it (not one of its own symbols) */
static int rv_sym_before(Sym *s)
{
    Sym *p;
    for (p = local_stack; p && p != rv0.locals; p = p->prev)
        if (p == s)
            return 0;
    return 1;
}

/* gen_function(), after the prologue: pass 1 and the choice; the body is
   then read from the tokens returned (pass 2), which gen_function() ends
   (rv_body_end). NULL: OPTI_REGVARS is off, the body is read as at -O0. */
static TokenString *rv_body(Sym *sym)
{
    TokenString *body, *p1;
    int line;
    Sym *s;

    if (!pecc_opt_on(pecc_state, OPTI_REGVARS) || (tok != '{' && !rv_pre) || nocode_wanted)
        return NULL;
    line = file->line_num;
    if (rv_pre)
        body = rv_pre, rv_pre = NULL; /* OPTI_IRINLINE: recorded already */
    else
        body = rv_record();

    rv0.f = *cur_scope, rv0.loop = loop_scope, rv0.sw = cur_switch;
    rv0.loc = loc, rv0.ind = ind, rv0.local_scope = local_scope;
    rv0.ntmp = nb_temp_local_vars, rv0.anon = anon_sym;
    rv0.global_expr = global_expr, rv0.parse_flags = parse_flags;
    rv0.debug_modes = debug_modes, rv0.vdepth = vtop - vstack;
    rv0.labels = global_label_stack, rv0.local_labels = local_label_stack;
    rv0.cleanups = all_cleanups, rv0.gotos = pending_gotos;
    rv0.locals = local_stack;

    /* pass 1 */
    rv_scan_begin(sym, line);
    inl_func_begin(0);
    debug_modes = 0;
    nocode_wanted = RV_SCAN_WANTED;
    p1 = tok_str_alloc();
    p1->str = body->str; /* (alloc 2: end_macro() frees p1, not str) */
    rv_mark_set(&rv_marks[0]);
    begin_macro(p1, 2);
    memcpy(rv0.jb, pecc_state->error_jmp_buf, sizeof rv0.jb);
    rv0.ended = 0;
    pecc_state->opt_quiet_stk = nb_stk_data;
    pecc_state->opt_quiet = 1;
    if (setjmp(pecc_state->error_jmp_buf) == 0) {
        next();
        stmt_line = file->line_num;
        block(0);
        end_macro_to(p1);
        rv0.ended = 1;
        for (s = global_label_stack; s != rv0.labels; s = s->prev)
            if (s->r == LABEL_FORWARD)
                pecc_error("label used but not defined"); /* (before any goes) */
        label_pop(&global_label_stack, rv0.labels, 0);
        pecc_state->opt_quiet = 0;
    } else {
        /* an error (not said: opt_quiet): pass 1 is left where it was,
           and pass 2, with no register variables, gives the messages of
           -O0 */
        pecc_state->opt_quiet = 0;
        rv_no_regs();
        inl_reset();
        vtop = vstack + rv0.vdepth;
        if (!rv0.ended)
            end_macro_to(p1);
        cur_scope = root_scope;
        rv_labels_drop(&local_label_stack, rv0.local_labels);
        rv_labels_drop(&global_label_stack, rv0.labels);
        sym_pop(&local_stack, rv0.locals, 0);
        pending_gotos = rv0.gotos;
        loop_scope = rv0.loop, cur_switch = rv0.sw;
        global_expr = rv0.global_expr, parse_flags = rv0.parse_flags;
        constexpr_addr = 0;
    }
    memcpy(pecc_state->error_jmp_buf, rv0.jb, sizeof rv0.jb);
    sym_pop(&all_cleanups, rv0.cleanups, 0);
    rv_mark_set(&rv_mark_end);
    if (ind != rv0.ind || vtop != vstack + rv0.vdepth || pending_gotos != rv0.gotos
        || local_label_stack != rv0.local_labels || local_stack != rv0.locals)
        pecc_internal_error("regvars: pass 1 left something behind");
    *cur_scope = rv0.f, loc = rv0.loc, rsym = 0, local_scope = rv0.local_scope;
    nb_temp_local_vars = rv0.ntmp, debug_modes = rv0.debug_modes;
    /* pass 1's anonymous symbols (string literals, tags) are gone with
       its scopes: pass 2 numbers its own as -O0 does */
    anon_sym = rv0.anon;
    nocode_wanted = 0;

    rv_scan_end();
    if (rv_regmask)
        rv_prolog();

    /* pass 2 */
    inl_func_begin(1);
    rv_mark_set(&rv_marks[0]);
    begin_macro(body, 1);
    next();
    return body;
}

/* gen_function(): pass 2 is done, the current token the '}' */
static void rv_body_end(TokenString *body)
{
    end_macro_to(body);
    rv_mark_set(&rv_mark_end);
    rv_marks_free();
}
#endif

/* the section of function sym's code: .text, with -ffunction-sections
   .text.<name> (its asm label if it has one) */
ST_FUNC Section *func_text_section(Sym *sym)
{
    if (!pecc_state->function_sections)
        return text_section;
    return own_section(pecc_state, text_section->name, text_section->sh_type,
                       text_section->sh_flags,
                       get_tok_str(sym->asm_label ? sym->asm_label : sym->v, NULL));
}

/* parse a function defined by symbol 'sym' and generate its code in
   'cur_text_section' */
static void gen_function(Sym *sym)
{
    struct scope f = { 0 };
#ifdef PECC_TARGET_X86_64
    int ir_on, ir_rel = 0;
#endif
#ifdef PECC_REGVARS
    TokenString *body;
#endif

    cur_scope = root_scope = &f;
    nocode_wanted = 0;
    tail_func = sym, musttail_seen = 0; /* pecc: musttail_check */

    ind = cur_text_section->data_offset;
    if (sym->a.aligned) {
        size_t newoff = section_add(cur_text_section, 0,
                                    1 << (sym->a.aligned - 1));
        gen_fill_nops(newoff - ind);
    }

    funcname = get_tok_str(sym->v, NULL);
    func_ind = ind;
    func_vt = sym->type.ref->type;
    func_var = sym->type.ref->f.func_type == FUNC_ELLIPSIS;
    func_old = sym->type.ref->f.func_type == FUNC_OLD;

    /* NOTE: we patch the symbol size later */
    put_extern_sym(sym, cur_text_section, ind, 0);

    if (sym->type.ref->f.func_ctor)
        ctor_array(".init_array", sym->v, 1, sym->c);
    if (sym->type.ref->f.func_dtor)
        ctor_array(".fini_array", sym->v, 0, sym->c);

#ifdef PECC_TARGET_X86_64
    /* OPTI_IR: the line program kept from here, the relocations counted */
    ir_bad = ir_alloca = ir_rewritten = ir_noframe = ir_wrap_pro = ir_wrap_r0 = ir_wrap_r1 = ir_nregions = ir_nkeeps = ir_ncalls = ir_nvols = ir_nobjs = ir_nsimds = ir_nlstarts = 0;
    ir_nhints = 0;
    ir_nscopes = ir_scope = 0;
    ir_scope_open(); /* (0: the function's) */
    ir_scope_ok[0] = 1;
    ir_on = pecc_opt_on(pecc_state, OPTI_IR) && !nocode_wanted;
    if (ir_on) {
        ir_rel = cur_text_section->reloc ? cur_text_section->reloc->data_offset : 0;
        pecc_debug_ir_begin(pecc_state);
    }
#endif
    /* put debug symbol */
    pecc_debug_funcstart(pecc_state, sym);

    /* push a dummy symbol to enable local sym storage */
    sym_push2(&local_stack, SYM_FIELD, 0, 0);
    /* push parameters */
    local_scope = 1;
    sym_push_params(sym->type.ref);

    local_scope = 0;
    rsym = 0;
    nb_temp_local_vars = 0;
#ifdef PECC_REGVARS
    cold_nfix = 0; /* OPTI_COLD */
    nr_in_else = 0;
#endif
    ss_low = 0; /* OPTI_STACKSHARE */
    inl_low = inl_cond = inl_back_low = 0; /* OPTI_INLINE in loops; what expansions gave back */
    /* pecc: the instructions this function may use (peccvec.c) */
    vec_isa = vec_isa_of(sym->type.ref->f.func_isa);
    vec_ymm = 0;

    gfunc_prolog(sym);
    ssp_body_loc = loc; /* pecc: -fstack-protector */
    pecc_debug_prolog_epilog(pecc_state, 0);
    func_vla_arg(sym);
#ifdef PECC_INLINE
    inl_func_begin(0);
#endif
#ifdef PECC_REGVARS
    body = rv_body(sym); /* OPTI_REGVARS: pass 1, pass 2 follows */
    if (rv_pre)
        pecc_internal_error("irinline: a body recorded and not read");
#endif
    stmt_line = file->line_num; /* (omp_simd_at: a pragma above the function is not its loop's) */
    block(0);
    gsym(rsym);
    nocode_wanted = 0;
    if (ss_low < loc)
        loc = ss_low; /* OPTI_STACKSHARE: the frame, the lowest loc reached */
    pecc_debug_end_scope(NULL, !func_var);
    pecc_debug_prolog_epilog(pecc_state, 1);
    gfunc_epilog();
#ifdef PECC_REGVARS
    nr_cold_flush(); /* OPTI_COLD: after the epilogue */
#endif
#ifdef PECC_TARGET_X86_64
    /* OPTI_IR: the function lifted and written again (one decision) */
    if (ir_on) {
        if (!ir_bad && !sym->type.ref->f.func_rtwice && pecc_opt(pecc_state, OPTI_IR)) {
            /* the labels whose address the code or data took (label_pop
               below gives each its ELF symbol at s->jind, which the IR
               moves) */
            Sym *ls;
            ir_nlbls = 0;
            for (ls = global_label_stack; ls; ls = ls->prev)
                if (ls->r == LABEL_DEFINED && ls->c) {
                    if (ir_nlbls >= ir_albls) {
                        ir_albls = ir_albls ? 2 * ir_albls : 64;
                        ir_lbls = pecc_realloc(ir_lbls, ir_albls * sizeof *ir_lbls);
                    }
                    ir_lbls[ir_nlbls++] = ls;
                }
            ir_function(sym, ir_rel, pecc_state->ir_dump);
            ir_nlbls = 0;
        } else
            pecc_debug_ir_end(pecc_state);
    }
#endif

    /* end of function */
    pecc_debug_funcend(pecc_state, ind - func_ind);
#ifdef PECC_REGVARS
    if (body)
        rv_body_end(body);
    rv_func_end();
#endif

    /* patch symbol size */
    elfsym(sym)->st_size = ind - func_ind;
    cur_text_section->data_offset = ind;

    sym_pop(&local_stack, NULL, 0);
    label_pop(&global_label_stack, NULL, 0);
    sym_pop(&all_cleanups, NULL, 0);
    local_scope = 0;

    /* It's better to crash than to generate wrong code */
    cur_text_section = NULL;
    funcname = ""; /* for safety */
    func_vt.t = VT_VOID; /* for safety */
    func_var = 0; /* for safety */
    ind = 0; /* for safety */
    func_ind = -1;
    nocode_wanted = DATA_ONLY_WANTED;
    vec_isa = vec_isa_of(0);
    check_vstack();

#ifdef PECC_REGVARS
    if (rv_pre_line >= 0)
        file->line_num = rv_pre_line, rv_pre_line = -1; /* OPTI_IRINLINE */
#endif
    /* do this after funcend debug info */
    next();
}

static void gen_inline_functions(PECCState *s)
{
    Sym *sym;
    int inline_generated, i;
    struct InlineFunc *fn;

    pecc_open_bf(s, ":inline:", 0);
    /* iterate while inline function are referenced */
    do {
        inline_generated = 0;
        for (i = 0; i < s->nb_inline_fns; ++i) {
            fn = s->inline_fns[i];
            sym = fn->sym;
            if (sym && (sym->c || !(sym->type.t & VT_INLINE)
                        || sym->type.ref->f.func_used)) {
                /* the function was used or forced (and then not internal),
                   or is attribute((used)): generate its code and convert
                   it to a normal function */
                fn->sym = NULL;
                peccpp_putfile(fn->filename);
                begin_macro(fn->func_str, 1);
                next();
                cur_text_section = func_text_section(sym);
                gen_function(sym);
                end_macro();

                inline_generated = 1;
            }
        }
    } while (inline_generated);
    pecc_close();
}

#ifdef PECC_TARGET_X86_64
/* OPTI_IRINLINE: functions generated in the order they are used, so the IR
   keeps a static inline function (x86_64-ir.c's xk_keep) before a function
   calling it is written. A function's body is saved as tokens; the static
   inline functions it names that are not generated yet are generated
   first (theirs before them), then it. Each from its tokens, as
   gen_inline_functions does at the file's end, in a file of its own (the
   tokens' line numbers stay out of the real one's) */
static int inl_early_on(void)
{
    return pecc_opt_on(pecc_state, OPTI_IR) && pecc_opt_on(pecc_state, OPTI_IRINLINE)
        && pecc_opt_on(pecc_state, OPTI_REGVARS);
}

static void inl_gen_tokens(const char *filename, TokenString *str, Sym *sym, Section *sec)
{
    int saved_tok = tok;
    CValue saved_tokc = tokc;
    pecc_open_bf(pecc_state, ":inline:", 0);
    peccpp_putfile(filename);
    begin_macro(str, 1);
    next();
    cur_text_section = sec;
    gen_function(sym);
    end_macro();
    pecc_close();
    tok = saved_tok, tokc = saved_tokc;
}

static void inl_gen_early(int v)
{
    Sym *sym = sym_find(v);
    struct InlineFunc *fn = NULL;
    int i;
    if (!sym || (sym->type.t & VT_BTYPE) != VT_FUNC || !(sym->type.t & VT_INLINE))
        return;
    for (i = 0; i < pecc_state->nb_inline_fns && !fn; i++)
        if (pecc_state->inline_fns[i]->sym == sym)
            fn = pecc_state->inline_fns[i];
    if (!fn)
        return;
    fn->sym = NULL; /* generated (gen_inline_functions passes it by) */
    tok_str_idents(fn->func_str, inl_gen_early);
    inl_gen_tokens(fn->filename, fn->func_str, sym, func_text_section(sym));
}
#endif

static void free_inline_functions(PECCState *s)
{
    int i;
    /* free tokens of unused inline functions */
    for (i = 0; i < s->nb_inline_fns; ++i) {
        struct InlineFunc *fn = s->inline_fns[i];
        if (fn->sym)
            tok_str_free(fn->func_str);
    }
    dynarray_reset(&s->inline_fns, &s->nb_inline_fns);
}

static void do_Static_assert(void)
{
    int c;
    const char *msg;

    next();
    skip('(');
    c = expr_const();
    msg = "_Static_assert fail";
    if (tok == ',') {
        next();
        msg = parse_mult_str("string constant")->data;
    }
    skip(')');
    if (c == 0)
        pecc_error("%s", msg);
    skip(';');
}

/* C23 auto x = initializer: the type of the initializer after lvalue,
   array and function conversion, with the declaration's storage class
   and qualifiers. The initializer is read twice: '=' is the next token */
static void infer_auto_type(CType *type)
{
    TokenString *init_str = NULL, *copy;
    CType it;
    int i;

    if (tok != '=')
        pecc_error("auto object without initializer");
    next();
    skip_or_save_block(&init_str);
    unget_tok(0);
    /* its type, from a copy */
    copy = tok_str_alloc();
    for (i = 0; i < init_str->len; i++)
        tok_str_add(copy, init_str->str[i]);
    begin_macro(copy, 1);
    next();
    expr_type(&it, expr_eq);
    if (tok != TOK_EOF)
        expect("',' or ';'");
    end_macro();
    /* then the declaration reads '=' and the initializer */
    init_str->str[init_str->len - 1] = 0;
    begin_macro(init_str, 1);
    next();
    unget_tok('=');

    convert_parameter_type(&it);
    it.t &= ~VT_QUAL;
    if ((it.t & VT_BTYPE) != VT_STRUCT && (IS_ENUM_VAL(it.t) || (it.t & VT_BITFIELD)))
        it.t &= ~VT_STRUCT_MASK;
    if ((it.t & VT_BTYPE) == VT_VOID)
        pecc_error("auto object of type void");
    type->t = it.t | (type->t & (VT_STORAGE | VT_QUAL));
    type->ref = it.ref;
}

/* 'l' is VT_LOCAL or VT_CONST to define default storage type
   or VT_CMP if parsing old style parameter list
   or VT_JMP if parsing c99 for decl: for (int i = 0, ...) */
/* pecc: an array of const scalars declared in a function with an
   initializer of numbers only is allocated as a static one (one copy in
   .rodata), as gcc and clang allocate it: not built on the stack at every
   call, and a vector loaded from it is a load the IR takes (a vector
   reading bytes stored one by one keeps a function out of the IR,
   PECC-IR.md IR.15: libvpx's vp8_fast_quantize_b_ssse3 and its
   zig-zag table, 16 % of a VP8 encoder's time).
   The object is const, so only its address could tell the copies of a
   recursion apart. tok is the initializer's first token; when it is taken,
   the initializer is saved in *str and replayed (end_macro after it). */
static int const_local_static(CType *type, TokenString **str)
{
    if (!(type->t & VT_ARRAY) || (type->t & (VT_VLA | VT_VOLATILE)) || type->ref->c < 0)
        return 0;
    CType *e = &type->ref->type;
    while (e->t & VT_ARRAY) {
        if ((e->t & VT_VLA) || e->ref->c < 0)
            return 0;
        e = &e->ref->type;
    }
    int bt = e->t & VT_BTYPE;
    if (!(e->t & VT_CONSTANT) || (e->t & VT_VOLATILE) || bt == VT_STRUCT || bt == VT_PTR || bt == VT_FUNC
        || bt == VT_VOID || bt == VT_VECTOR || tok != '{')
        return 0;
    skip_or_save_block(str);
    unget_tok(0);
    int ok = 1;
    const int *p = (*str)->str;
    for (;;) {
        int t;
        CValue cv;
        tok_get(&t, &p, &cv);
        if (t == TOK_EOF)
            break;
        if (!(t == '{' || t == '}' || t == ',' || t == '-' || t == '+' || t == TOK_LINENUM
              || (t >= TOK_CCHAR && t <= TOK_CULONG) || t == TOK_CFLOAT || t == TOK_CDOUBLE)) {
            ok = 0;
            break;
        }
    }
    begin_macro(*str, 1);
    next();
    return ok;
}

static int decl(int l)
{
    int v, has_init, r, oldint;
    CType type, btype;
    Sym *sym, *sa;
    AttributeDef ad, adbase;
    ElfSym *esym;

    while (1) {

        oldint = 0;
        if (!parse_btype(&btype, &adbase, l == VT_LOCAL)) {
            if (l == VT_JMP)
                return 0;
            /* skip redundant ';' if not in old parameter decl scope */
            if (tok == ';' && l != VT_CMP) {
                next();
                continue;
            }
            if (tok == TOK_STATIC_ASSERT || tok == TOK_STATIC_ASSERT2) {
                do_Static_assert();
                continue;
            }
            if (l != VT_CONST)
                break;
            if (tok == TOK_ASM1 || tok == TOK_ASM2 || tok == TOK_ASM3) {
                /* global asm block */
                asm_global_instr();
                continue;
            }
            if (tok >= TOK_UIDENT) {
               /* special test for old K&R protos without explicit int
                  type. Only accepted when defining global data */
                btype.t = VT_INT;
                oldint = 1;
            } else {
                if (tok != TOK_EOF)
                    expect("declaration");
                break;
            }
        }

        if (tok == ';') {
            if ((btype.t & VT_BTYPE) == VT_STRUCT
                && (btype.ref->v & ~SYM_STRUCT) < SYM_FIRST_ANOM)
                ; /* struct decl with named tag */
            else if (IS_ENUM(btype.t))
                ; /* enum decl */
            else
                pecc_warning("useless type defines no instances");
            if (l == VT_JMP)
                return 1;
            next();
            continue;
        }

        while (1) { /* iterate thru each declaration */
            type = btype;
            ad = adbase;
            type_decl(&type, &ad, &v, l == VT_CMP ? TYPE_DIRECT | TYPE_PARAM : TYPE_DIRECT);
            if (ad.auto_type) {
                if (type.t != btype.t || type.ref != btype.ref)
                    pecc_error("auto needs a plain identifier as declarator");
                infer_auto_type(&type);
            }
            if (ad.a.constexpr_)
                parse_btype_qualify(&type, VT_CONSTANT);
            /*ptype("decl", &type, v);*/
            if ((type.t & VT_BTYPE) == VT_FUNC) {
                if ((type.t & VT_STATIC) && (l != VT_CONST))
                    pecc_error("function without file scope cannot be static");
                /* if old style function prototype, we accept a
                   declaration list */
                sym = type.ref;
                if (sym->f.func_type == FUNC_OLD && l == VT_CONST) {
                    func_vt = type;
                    ++local_scope;
                    decl(VT_CMP);
                    --local_scope;
                }
                if ((type.t & (VT_EXTERN|VT_INLINE)) == (VT_EXTERN|VT_INLINE)) {
                    /* always_inline functions must be handled as if they
                       don't generate multiple global defs, even if extern
                       inline, i.e. GNU inline semantics for those.  Rewrite
                       them into static inline.  */
                    if (pecc_state->gnu89_inline || sym->f.func_alwinl)
                        type.t = (type.t & ~VT_EXTERN) | VT_STATIC;
                    else
                        type.t &= ~VT_INLINE; /* always compile otherwise */
                }

            } else if (oldint) {
                pecc_warning("type defaults to int");
            }

            if (gnu_ext && (tok == TOK_ASM1 || tok == TOK_ASM2 || tok == TOK_ASM3)) {
                ad.asm_label = asm_label_instr();
                /* parse one last attribute list, after asm label */
                parse_attribute(&ad);
            #if 0
                /* gcc does not allow __asm__("label") with function definition,
                   but why not ... */
                if (tok == '{')
                    expect(";");
            #endif
            }

            if (tok == '{') {
                if (l != VT_CONST)
                    pecc_error("cannot use local functions");
                if ((type.t & VT_BTYPE) != VT_FUNC)
                    expect("function definition");

                /* apply post-declaraton attributes */
                merge_funcattr(&type.ref->f, &ad.f);
                /* put function symbol */
                type.t &= ~VT_EXTERN;
                sym = external_sym(v, &type, 0, &ad);
                ctor_prio_note(v, &ad); /* constructor(N) */

                /* reject abstract declarators in function definition
                   make old-style float params double */
                for (sa = sym->type.ref; (sa = sa->next) != NULL;) {
                    /* C23: a parameter needs no name */
                    if (!(sa->v & ~SYM_FIELD) && !C23)
                        expect("identifier");
                    if (sa->type.t == VT_FLOAT
                        && sym->type.ref->f.func_type == FUNC_OLD) {
                        sa->type.t = VT_DOUBLE;
                    }
                }

                /* pecc: target_clones, one function per target and
                   a dispatcher (peccvec.c) */
                if (vec_clones(sym, &ad))
                    break;
#ifdef PECC_INLINE
                if (pecc_opt_on(pecc_state, OPTI_INLINE))
                    inl_record(sym); /* OPTI_INLINE: a candidate? */
#endif
                /* static inline functions are just recorded as a kind
                   of macro. Their code will be emitted at the end of
                   the compilation unit only if they are used */
                if (sym->type.t & VT_INLINE) {
                    struct InlineFunc *fn;
                    fn = pecc_malloc(sizeof *fn + strlen(file->filename));
                    strcpy(fn->filename, file->filename);
                    fn->sym = sym;
                    dynarray_add(&pecc_state->inline_fns,
                                 &pecc_state->nb_inline_fns, fn);
                    skip_or_save_block(&fn->func_str);
                } else {
                    Section *sec;
                    /* compute text section */
                    if (ad.section) {
                        sec = ad.section;
                        if (ad.new_section)
                            ad.section->sh_flags = text_section->sh_flags;
                    } else
                        sec = func_text_section(sym);
#if defined PECC_TARGET_X86_64 && defined PECC_REGVARS
                    if (inl_early_on() && tok == '{') {
                        /* OPTI_IRINLINE: the body recorded (rv_body takes
                           it), the static inline functions it names
                           generated first */
                        struct rv_marks_saved ms;
                        int line = file->line_num;
                        TokenString *body = rv_record();
                        rv_marks_take(&ms);
                        tok_str_idents(body, inl_gen_early);
                        rv_marks_give(&ms);
                        rv_pre = body;
                        rv_pre_line = file->line_num;
                        file->line_num = line; /* (the function's own, rv_pre_line after it) */
                    }
#endif
                    cur_text_section = sec;
                    gen_function(sym);
                }
                break;
            } else {
                has_init = 0;
                if (l == VT_CMP) {
                    /* find parameter in function parameter list */
                    for (sym = func_vt.ref->next; sym; sym = sym->next)
                        if ((sym->v & ~SYM_FIELD) == v)
                            goto found;
                    pecc_error("declaration for parameter '%s' but no such parameter",
                              get_tok_str(v, NULL));
                found:
                    if (type.t & VT_STORAGE) /* 'register' is okay */
                        pecc_error("storage class specified for '%s'",
                                  get_tok_str(v, NULL));
                    if (!(sym->type.t & VT_EXTERN))
                        pecc_error("redefinition of parameter '%s'",
                                  get_tok_str(v, NULL));
                    convert_parameter_type(&type);
                    sym->type = type;
                } else if (type.t & VT_TYPEDEF) {
                    /* save typedefed type  */
                    /* XXX: test storage specifiers ? */
                    sym = sym_find(v);
                    if (sym && sym->sym_scope == local_scope) {
                        if (!is_compatible_types(&sym->type, &type)
                            || !(sym->type.t & VT_TYPEDEF))
                            pecc_error("incompatible redefinition of '%s'",
                                get_tok_str(v, NULL));
                        sym->type = type;
                    } else {
                        sym = sym_push(v, &type, 0, 0);
                    }
                    sym->a = ad.a;
                    if ((type.t & VT_BTYPE) == VT_FUNC)
                      merge_funcattr(&sym->type.ref->f, &ad.f);
                    if (debug_modes)
                        pecc_debug_typedef (pecc_state, sym);
                } else if ((type.t & VT_BTYPE) == VT_VOID
                           && !(type.t & VT_EXTERN)) {
                    pecc_error("declaration of void object");
                } else {
                    r = 0;
                    if ((type.t & VT_BTYPE) == VT_FUNC) {
                        /* external function definition */
                        /* specific case for func_call attribute */
                        merge_funcattr(&type.ref->f, &ad.f);
                    } else if (!(type.t & VT_ARRAY)) {
                        /* not lvalue if array */
                        r |= VT_LVAL;
                    }

                    if (tok == '=')
                        has_init = 1;

                    if (ad.a.constexpr_) {
                        /* C23 constexpr: initialized and read-only; uses
                           read the value from its data (constexpr_fold());
                           internal linkage at file scope */
                        if (!has_init)
                            pecc_error("constexpr object without initializer");
                        if ((type.t & (VT_EXTERN | VT_TLS | VT_VLA))
                            || (type.t & VT_BTYPE) == VT_FUNC
                            || (type.t & VT_VOLATILE))
                            pecc_error("invalid constexpr declaration");
                        if (l == VT_CONST || (type.t & VT_STATIC)) {
                            type.t |= VT_STATIC;
                        } else {
                            /* automatic: a copy of a hidden static one,
                               which has the value */
                            next();
                            constexpr_local(&type, &ad, v, l);
                            goto next_declarator;
                        }
                    }

                    if (((type.t & VT_EXTERN) && (!has_init || l != VT_CONST))
                        || (type.t & VT_BTYPE) == VT_FUNC
                        /* as with GCC, uninitialized global arrays with no size
                           are considered extern: */
                        || ((type.t & VT_ARRAY) && !has_init
                            && l == VT_CONST && type.ref->c < 0)
                        ) {
                        /* external variable or function */
                        type.t |= VT_EXTERN;
                        external_sym(v, &type, r, &ad);
                    } else {
                        if (l == VT_CONST || (type.t & VT_STATIC))
                            r |= VT_CONST;
                        else
                            r |= VT_LOCAL;
                        type.t &= ~VT_EXTERN;
                        if (has_init)
                            next();
                        else if (l == VT_CONST)
                            /* uninitialized global variables may be overridden */
                            type.t |= VT_EXTERN;
                        TokenString *cl_str = NULL;
                        if (has_init == 1 && (r & VT_VALMASK) == VT_LOCAL && !nocode_wanted
                            && const_local_static(&type, &cl_str)) {
                            r = (r & ~VT_VALMASK) | VT_CONST;   /* (static: in .rodata) */
                            type.t |= VT_STATIC;
                        }
                        decl_initializer_alloc(&type, &ad, r, has_init, v, l);
                        if (cl_str) {
                            end_macro();
                            next();
                        }
                    }

                    if (ad.alias_target && l == VT_CONST) {
                        /* Aliases need to be emitted when their target symbol
                           is emitted, even if perhaps unreferenced.
                           We only support the case where the base is already
                           defined, otherwise we would need deferring to emit
                           the aliases until the end of the compile unit.  */
                        esym = elfsym(sym_find(ad.alias_target));
                        if (!esym)
                            pecc_error("unsupported forward __alias__ attribute");
                        put_extern_sym2(sym_find(v), esym->st_shndx,
                                        esym->st_value, esym->st_size, 1);
                    }
                }
            next_declarator:
                if (tok != ',') {
                    if (l == VT_JMP)
                        return has_init ? v : 1;
                    skip(';');
                    break;
                }
                next();
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* pecc, track pecc/vec: GCC's vector types */
#include "peccvec.c"

/* ------------------------------------------------------------------------- */
#undef gjmp_addr
#undef gjmp
/* ------------------------------------------------------------------------- */
