/* x86-64 code generator for PECC */
#ifdef TARGET_DEFS_ONLY

/* number of available registers */
#define NB_REGS         25
#define NB_ASM_REGS     16
#define CONFIG_PECC_ASM

/* a register can belong to several classes. The classes must be
   sorted from more general to more precise (see gv2() code which does
   assumptions on it). */
#define RC_INT     0x0001 /* generic integer register */
#define RC_FLOAT   0x0002 /* generic float register */
#define RC_RAX     0x0004
#define RC_RDX     0x0008
#define RC_RCX     0x0010
#define RC_RSI     0x0020
#define RC_RDI     0x0040
#define RC_ST0     0x0080 /* only for long double */
#define RC_R8      0x0100
#define RC_R9      0x0200
#define RC_R10     0x0400
#define RC_R11     0x0800
#define RC_XMM0    0x1000
#define RC_XMM1    0x2000
#define RC_XMM2    0x4000
#define RC_XMM3    0x8000
#define RC_XMM4    0x10000
#define RC_XMM5    0x20000
#define RC_XMM6    0x40000
#define RC_XMM7    0x80000
#define RC_IRET    RC_RAX /* function return: integer register */
#define RC_IRE2    RC_RDX /* function return: second integer register */
#define RC_FRET    RC_XMM0 /* function return: float register */
#define RC_FRE2    RC_XMM1 /* function return: second float register */

/* pretty names for the registers */
enum {
    TREG_RAX = 0,
    TREG_RCX = 1,
    TREG_RDX = 2,
    TREG_RSP = 4,
    TREG_RSI = 6,
    TREG_RDI = 7,

    TREG_R8  = 8,
    TREG_R9  = 9,
    TREG_R10 = 10,
    TREG_R11 = 11,

    TREG_XMM0 = 16,
    TREG_XMM1 = 17,
    TREG_XMM2 = 18,
    TREG_XMM3 = 19,
    TREG_XMM4 = 20,
    TREG_XMM5 = 21,
    TREG_XMM6 = 22,
    TREG_XMM7 = 23,

    TREG_ST0 = 24,

    TREG_MEM = 0x20
};

#define REX_BASE(reg) (((reg) >> 3) & 1)
#define REG_VALUE(reg) ((reg) & 7)

/* return registers for function */
#define REG_IRET TREG_RAX /* single word int return register */
#define REG_IRE2 TREG_RDX /* second word return register (for long long) */
#define REG_FRET TREG_XMM0 /* float return register */
#define REG_FRE2 TREG_XMM1 /* second float return register */

/* defined if function parameters must be evaluated in reverse order */
#define INVERT_FUNC_PARAMS

/* pointer size, in bytes */
#define PTR_SIZE 8

/* long double size and alignment, in bytes */
#define LDOUBLE_SIZE  16
#define LDOUBLE_ALIGN 16
/* maximum alignment (for aligned attribute support) */
#define MAX_ALIGN     16

/* define if return values need to be extended explicitely
   at caller side (for interfacing with non-PECC compilers) */
#define PROMOTE_RET

#define PECC_TARGET_NATIVE_STRUCT_COPY
ST_FUNC void gen_struct_copy(int size);

/******************************************************/
#else /* ! TARGET_DEFS_ONLY */
/******************************************************/
#define USING_GLOBALS
#include "pecc.h"
#include <assert.h>

ST_DATA const char * const target_machine_defs =
    "__x86_64__\0"
    "__x86_64\0"
    "__amd64__\0"
    ;

/* pecc, phase TO: not const, rsi, rdi and r8-r10 join RC_INT in a
   function compiled with OPTI_REGS (x86_64-opt.c, opt_regs_begin) */
ST_DATA int reg_classes[NB_REGS] = {
    /* eax */ RC_INT | RC_RAX,
    /* ecx */ RC_INT | RC_RCX,
    /* edx */ RC_INT | RC_RDX,
    0,
    0,
    0,
    RC_RSI,
    RC_RDI,
    RC_R8,
    RC_R9,
    RC_R10,
    RC_R11,
    0,
    0,
    0,
    0,
    /* xmm0 */ RC_FLOAT | RC_XMM0,
    /* xmm1 */ RC_FLOAT | RC_XMM1,
    /* xmm2 */ RC_FLOAT | RC_XMM2,
    /* xmm3 */ RC_FLOAT | RC_XMM3,
    /* xmm4 */ RC_FLOAT | RC_XMM4,
    /* xmm5 */ RC_FLOAT | RC_XMM5,
    /* xmm6 an xmm7 are included so gv() can be used on them,
       but they are not tagged with RC_FLOAT because they are
       callee saved on Windows */
    RC_XMM6,
    RC_XMM7,
    /* st0 */ RC_ST0
};

static unsigned long func_sub_sp_offset;
static int func_ret_sub;

/* pecc: -fstack-protector */
static Sym *ssp_func;   /* the function being compiled */
static int ssp_slot;    /* its canary's frame offset; 0: none */
static int ssp_jmp;     /* the 5 bytes after the prologue: a jump to the
                           canary's store, or a nop (gfunc_epilog) */

/* pecc, phase TO: x86_64-opt.c, included at the end */
static int x86_wide;
static void opt_regs_begin(void);
static void opt_regs_end(void);
static int opt_byte_rex(int r);
static int opt_xor_zero(int r);
static int opt_test_zero(int ll, int r);
static int opt_jmp_next(int t);
static void opt_mem_write(void);
static void opt_cmp_note(int s, int r, int ll, int op, int64_t c);
static void opt_fact_label(void);
static void opt_fact_kill(int reg);
static void opt_args_unshare(int nb_args);
static int gfunc_arg_keep(int r, int d, int d2, int below, unsigned char *kept);
static void gfunc_arg_kept(unsigned char *kept, int n);
static void gen_modrm_addrx(int opcode, int ll, int op_reg, SValue *sv, int force_rex);
/* OPTI_INPLACE, OPTI_ROTATE: what gen_opi() emitted (opt_op_note) */
enum { OPK_ALU_IMM = 1, OPK_ALU_REG, OPK_IMUL, OPK_SHIFT_IMM, OPK_SHIFT_CL, OPK_ROR };
static void opt_inplace_begin(void);
static void opt_ld_note(int s, int r, SValue *sv);
static void opt_op_note(int s, int r, int ll, int kind, int opc, int src, int64_t c);
static int opt_rotate(int ll);
/* pecc, track pecc/vec: x86_64-vgen.c, included at the end */
static int vg_mov_opc(CType *type, int st);
static int vg_vexmem(CType *type);
static int vg_bytes(CType *type);
static void vg_mem(int r, int fr, SValue *sv, int fc, int st);
static void vg_move(int r, int v, int size);
#ifdef PECC_REGVARS
static void rv_load(int r, SValue *sv);
static void rv_store(int r, SValue *v);
static void rv_epilog(void);
static void rv_pn_save(int save);          /* preserve_none calls */
static int rv_operand(int ll);
static void rv_arrive(int off, int reg);   /* OPTI_LEAFREGS */
static void rv_fsave(int save);            /* OPTI_FPREGS */
static int rv_arrives_xmm(int off);        /* OPTI_FPREGS */
static int rv_prolog_end;
static int opt_inplace_order(int ll, int *r, int *fr);
#endif

/* XXX: make it faster ? */
ST_FUNC void g(int c)
{
    int ind1;
    if (nocode_wanted)
        return;
    ind1 = ind + 1;
    if (ind1 > cur_text_section->data_allocated)
        section_realloc(cur_text_section, ind1);
    cur_text_section->data[ind] = c;
    ind = ind1;
}

ST_FUNC void o(unsigned int c)
{
    while (c) {
        g(c);
        c = c >> 8;
    }
}

ST_FUNC void gen_le16(int v)
{
    g(v);
    g(v >> 8);
}

ST_FUNC void gen_le32(int c)
{
    g(c);
    g(c >> 8);
    g(c >> 16);
    g(c >> 24);
}

ST_FUNC void gen_le64(int64_t c)
{
    g(c);
    g(c >> 8);
    g(c >> 16);
    g(c >> 24);
    g(c >> 32);
    g(c >> 40);
    g(c >> 48);
    g(c >> 56);
}

/* pecc: with -fopt-irvex in a function whose level has AVX
   (vec_isa), the SSE instructions this code generator makes on xmm
   registers in their VEX forms, as x86_64-ir.c's lowering makes them
   (xs_sse_rr): no legacy SSE instruction beside VEX code, which on Intel's
   Skylake family waits on a merge of a dirty ymm register's upper half.
   The IR's lifter takes them as the legacy ones (xd_vex_scalar) */
static int sse_vex_on(void)
{
    return (vec_isa & ISA_AVX) && !pecc_state->nosse && pecc_opt_on(pecc_state, OPTI_IRVEX);
}

/* the VEX form of legacy SSE instruction b (o()'s order: prefixes 66, f2
   or f3, 0f, [3a,] the opcode byte) when sse_vex_on() and b is one this code
   generator makes: its VEX prefix and opcode byte emitted, 1 returned (the
   ModRM and the rest are the legacy form's). w, r, x, rb: REX's bits; reg,
   rm: the registers of the reg field and of rm (rm_reg: rm is a register,
   not memory). A merging instruction (addsd, sqrtsd, cvtsi2sd, roundsd, a
   movss or movsd between registers ...) gets in vvvv the register whose
   rest its legacy form keeps; the others none. 0, nothing emitted, else */
static int sse_vex(unsigned b, int w, int r, int x, int rb, int reg, int rm, int rm_reg)
{
    int pp = 0, map = 1, opc, vvvv = -1, v;
    if (!sse_vex_on())
        return 0;
    for (; (b & 0xff) == 0x66 || (b & 0xff) == 0xf2 || (b & 0xff) == 0xf3; b >>= 8)
        pp = (b & 0xff) == 0x66 ? 1 : (b & 0xff) == 0xf3 ? 2 : 3;
    if ((b & 0xff) != 0x0f)
        return 0;
    b >>= 8;
    if ((b & 0xff) == 0x3a)
        map = 3, b >>= 8;
    opc = b & 0xff;
    if (b >> 8)
        return 0;
    if (map == 3) {
        if (pp != 1 || (opc != 0x0a && opc != 0x0b))
            return 0;
        vvvv = reg;                                 /* roundss/sd */
    } else if (pp >= 2) {
        switch (opc) {
        case 0x10:                                  /* movss/sd */
            vvvv = rm_reg ? reg : -1;
            break;
        case 0x11:
            vvvv = rm_reg ? rm : -1;
            break;
        case 0x2a: case 0x51: case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5d:
        case 0x5e: case 0x5f: case 0xc2:            /* cvtsi2s, sqrt, add ... cmp */
            vvvv = reg;
            break;
        case 0x2c: case 0x2d:                       /* cvt(t)s2si */
            break;
        case 0x6f: case 0x7f:                       /* movdqu */
        case 0x7e:                                  /* movq to xmm */
            if (pp != 2)
                return 0;
            break;
        default:
            return 0;
        }
    } else {
        switch (opc) {
        case 0x10: case 0x11: case 0x28: case 0x29: /* movups/pd, movaps/pd */
        case 0x2e: case 0x2f: case 0x5a:            /* ucomis, comis, cvtps2pd, cvtpd2ps */
            break;
        case 0x14: case 0x54: case 0x55: case 0x56: case 0x57: /* unpckl, and, andn, or, xor */
            vvvv = reg;
            break;
        case 0x6e: case 0x7e: case 0xd6: case 0x6f: case 0x7f: /* movd/q, movdqa */
            if (pp != 1)
                return 0;
            break;
        case 0xef:                                  /* pxor */
            if (pp != 1)
                return 0;
            vvvv = reg;
            break;
        default:
            return 0;
        }
    }
    v = (vvvv < 0 ? 0 : vvvv) ^ 15;
    if (map == 1 && !w && !x && !rb) {
        g(0xc5);
        g((r ^ 1) << 7 | v << 3 | pp);
    } else {
        g(0xc4);
        g((r ^ 1) << 7 | (x ^ 1) << 6 | (rb ^ 1) << 5 | map);
        g(w << 7 | v << 3 | pp);
    }
    g(opc);
    return 1;
}

/* force: a REX prefix even if no bit is set (pecc: %sil and %dil,
   phase TO's OPTI_REGS; without it the byte register is %dh or %bh) */
static void orex1(int ll, int r, int r2, int b, int force)
{
    /* (rm a register: not memory, which gen_modrm_impl1 marks) */
    int rm_reg = !(r & (VT_LVAL | TREG_MEM)) && (r & VT_VALMASK) < VT_CONST;
    if ((r & VT_VALMASK) >= VT_CONST)
        r = 0;
    if ((r2 & VT_VALMASK) >= VT_CONST)
        r2 = 0;
    if (sse_vex(b, ll != 0, REX_BASE(r2), 0, REX_BASE(r), r2 & 15, r & 15, rm_reg))
        return;
    if (ll || REX_BASE(r) || REX_BASE(r2) || force) {
        /* output prefix before rex byte (pecc: f2 and f3 too, for
           r8-r11 as a base, which OPTI_REGS brings) */
        while ((b & 0xff) == 0x66 || (b & 0xff) == 0xf2 || (b & 0xff) == 0xf3)
            o(b & 0xff), b >>= 8;
        o(0x40 | REX_BASE(r) | (REX_BASE(r2) << 2) | (ll << 3));
    }
    o(b);
}

static void orex(int ll, int r, int r2, int b)
{
    orex1(ll, r, r2, b, 0);
}

/* output a symbol and patch all calls to it */
ST_FUNC void gsym_addr(int t, int a)
{
    if (t) {
        opt_code_mark(a); /* pecc: a label (OPTI_INPLACE, OPTI_ROTATE) */
        opt_fact_label(); /* (OPTI_CHECKS) */
    }
    if (t && t == ind - 4 && a == ind)
        t = opt_jmp_next(t); /* pecc: a jump to the next instruction */
    while (t) {
        unsigned char *ptr = cur_text_section->data + t;
        uint32_t n = read32le(ptr); /* next value */
        write32le(ptr, a < 0 ? -a : a - t - 4);
        t = n;
    }
}

static int is64_type(int t)
{
    return ((t & VT_BTYPE) == VT_PTR ||
            (t & VT_BTYPE) == VT_FUNC ||
            (t & VT_BTYPE) == VT_LLONG ||
            (t & VT_BTYPE) == VT_QLONG); /* (__int128: a register of its pair) */
}

/* instruction + 4 bytes data. Return the address of the data */
static int oad(int c, int s)
{
    int t;
    if (nocode_wanted)
        return s;
    o(c);
    t = ind;
    gen_le32(s);
    return t;
}

/* generate jmp to a label */
#define gjmp2(instr,lbl) oad(instr,lbl)

ST_FUNC void gen_addr32(int r, Sym *sym, int c)
{
    if (r & VT_SYM)
        greloca(cur_text_section, sym, ind, R_X86_64_32S, c), c=0;
    gen_le32(c);
}

/* output constant with relocation if 'r & VT_SYM' is true */
ST_FUNC void gen_addrpc32(int r, Sym *sym, int c)
{
    if (r & VT_SYM)
        greloca(cur_text_section, sym, ind, R_X86_64_PC32, c-4), c=4;
    gen_le32(c-4);
}

/* output got address with relocation */
static void gen_gotpcrel(int r, Sym *sym, int c)
{
    greloca(cur_text_section, sym, ind, R_X86_64_GOTPCREL, -4);
    gen_le32(0);
    if (c) {
        /* we use add c, %xxx for displacement */
        orex(1, r, 0, 0x81);
        o(0xc0 + REG_VALUE(r));
        gen_le32(c);
    }
}

/* generate a modrm reference. 'op_reg' contains the additional 3
   opcode rsp. second register bits */
static void gen_modrm_impl(int opcode, int ll, int op_reg_0, int r, Sym *sym, int c);

static void gen_modrm_impl1(int opcode, int ll, int op_reg_0, int r, Sym *sym, int c, int force_rex)
{
    int op_reg = REG_VALUE(op_reg_0) << 3;

    if ((r & VT_SYM) && (sym->type.t & VT_TLS)) {
        o(0x64); /* fs segment prefix */
        orex1(ll, r, op_reg_0, opcode, force_rex);
        o(0x04 | op_reg); /* [sib] | destreg */
        oad(0x25, 0);     /* disp32 (relocated) */
        greloca(cur_text_section, sym, ind - 4, R_X86_64_TPOFF32, c);
        return;
    }

    orex1(ll, r, op_reg_0, opcode, force_rex);

    if ((r & VT_VALMASK) == VT_CONST) {
        /* constant memory reference */
        if (!(r & VT_SYM)) {
            /* Absolute memory reference */
            o(0x04 | op_reg); /* [sib] | destreg */
            oad(0x25, c);     /* disp32 */
        } else {
            o(0x05 | op_reg); /* (%rip)+disp32 | destreg */
            if (op_reg_0 & TREG_MEM) {
                gen_gotpcrel(r, sym, c);
            } else {
                gen_addrpc32(r, sym, c);
            }
        }
    } else if ((r & VT_VALMASK) == VT_LOCAL) {
#ifdef PECC_REGVARS
        if (RV_IS(c))
            rv_no_memory(); /* pecc: a register variable (OPTI_REGVARS) */
#endif
        /* currently, we use only ebp as base */
        if (c == (signed char)c) {
            /* short reference */
            o(0x45 | op_reg);
            g(c);
        } else {
            oad(0x85 | op_reg, c);
        }
    /* 'c' (mostly from vtop->c.i) is not valid unless when TREG_MEM is set */
    } else if ((r & TREG_MEM) && c) {
        g(0x80 | op_reg | REG_VALUE(r));
        gen_le32(c);
    } else if (r & VT_LVAL) {
        g(0x00 | op_reg | REG_VALUE(r));
    } else {
        g(0xc0 | op_reg | REG_VALUE(r));
    }
}

static void gen_modrm_impl(int opcode, int ll, int op_reg_0, int r, Sym *sym, int c)
{
    gen_modrm_impl1(opcode, ll, op_reg_0, r, sym, c, 0);
}

static void gen_modrm64(int opcode, int op_reg, int r, Sym *sym, int c)
{
    gen_modrm_impl(opcode, 1, op_reg, r, sym, c);
}

static void gen_modrm32(int opcode, int op_reg, int r, Sym *sym, int c)
{
    gen_modrm_impl(opcode, 0, op_reg, r, sym, c);
}

/* load 'r' from value 'sv' */
/* OPTI_IR: load() and store() mark the code of a volatile access
   (ir_vol_note); load() the instruction that reads a struct's member
   (ir_obj_load: load1 notes where it puts the load of sv itself, after
   any load of its address) */
static void load1(int r, SValue *sv);
static void store1(int r, SValue *v);
static int xg_ld_at;
static SValue *xg_ld_sv;

void load(int r, SValue *sv)
{
    int at = ind, vol = sv->type.t & VT_VOLATILE;
    xg_ld_sv = NULL;
    load1(r, sv);
    if (vol)
        ir_vol_note(at, ind);
    else if (xg_ld_sv == sv && sv->obj_size)
        ir_obj_load(sv, xg_ld_at, ind);
}

void store(int r, SValue *v)
{
    int at = ind, vol = v->type.t & VT_VOLATILE;
    store1(r, v);
    if (vol)
        ir_vol_note(at, ind);
}

static void load1(int r, SValue *sv)
{
    int v, t, ft, fc, fr;
    SValue v1;

    fr = sv->r;
    ft = sv->type.t & ~(VT_DEFSIGN|VT_QUAL);
    fc = sv->c.i;

#ifdef PECC_REGVARS
    if ((fr & VT_VALMASK) == VT_LOCAL && RV_IS(fc) && (fr & VT_LVAL)) {
        rv_load(r, sv); /* pecc: a register variable (OPTI_REGVARS) */
        return;
    }
#endif
    if ((fr & (VT_VALMASK | VT_LVAL)) == (VT_LOCAL | VT_LVAL) && (sv->type.t & VT_VOLATILE)) {
        int al;
        ir_frame_keep(fc, fc + type_size(&sv->type, &al)); /* stays memory (OPTI_IR) */
    }
    if (fc != sv->c.i && (fr & VT_SYM))
      pecc_error("64 bit addend in load");
    if (r >= TREG_XMM0 && r <= TREG_ST0 && pecc_state->nosse)
      pecc_error("floating point with SSE disabled");

    /* we use indirect access via got */
    if ((fr & (VT_VALMASK|VT_SYM|VT_LVAL)) == (VT_CONST|VT_SYM|VT_LVAL)
        && !(sv->sym->type.t & (VT_STATIC|VT_TLS))) {
        /* use the result register as a temporal register */
        int tr = r | TREG_MEM;
        if (is_float(ft) || (ft & VT_BTYPE) == VT_VECTOR) {
            /* we cannot use float registers as a temporal register */
            tr = get_reg(RC_INT) | TREG_MEM;
        }
        gen_modrm64(0x8b, tr, fr, sv->sym, 0);

        /* load from the temporal register */
        fr = tr | VT_LVAL;
    }

    v = fr & VT_VALMASK;
    if (fr & VT_LVAL) {
        int b, ll;
        if (v == VT_LLOCAL) {
            v1.type.t = VT_PTR;
            v1.r = VT_LOCAL | VT_LVAL;
            v1.c.i = fc;
            v1.sym = NULL;
            fr = r;
            if (!(reg_classes[fr] & (RC_INT|RC_R11)))
                fr = get_reg(RC_INT);
            load(fr, &v1);
            fr |= VT_LVAL;
        }
        if (fc != sv->c.i) {
            /* If the addends doesn't fit into a 32bit signed
               we must use a 64bit move.  We've checked above
               that this doesn't have a sym associated.  */
            v1.type.t = VT_LLONG;
            v1.r = VT_CONST;
            v1.c.i = sv->c.i;
            v1.sym = NULL;
            fr = r;
            if (!(reg_classes[fr] & (RC_INT|RC_R11)))
                fr = get_reg(RC_INT);
            load(fr, &v1);
            fr |= VT_LVAL;
            fc = 0;
        }
        ll = 0;
        if ((ft & VT_BTYPE) == VT_VECTOR && vg_vexmem(&sv->type)) {
            vg_mem(r, fr, sv, fc, 0); /* pecc: by VEX (x86_64-vgen.c) */
            return;
        }
        /* Like GCC we can load from small enough properly sized
           structs and unions as well.
           XXX maybe move to generic operand handling, but should
           occur only with asm, so peccasm.c might also be a better place */
        if ((ft & VT_BTYPE) == VT_STRUCT) {
            int align;
            switch (type_size(&sv->type, &align)) {
                case 1: ft = VT_BYTE; break;
                case 2: ft = VT_SHORT; break;
                case 4: ft = VT_INT; break;
                case 8: ft = VT_LLONG; break;
                default:
                    pecc_error("invalid aggregate type for register load");
                    break;
            }
        }
        if ((ft & VT_BTYPE) == VT_VECTOR) {
            b = vg_mov_opc(&sv->type, 0); /* pecc: x86_64-vgen.c */
            r = REG_VALUE(r);
        } else if ((ft & VT_BTYPE) == VT_FLOAT) {
            b = 0x6e0f66;
            r = REG_VALUE(r); /* movd */
        } else if ((ft & VT_BTYPE) == VT_DOUBLE) {
            b = 0x7e0ff3; /* movq */
            r = REG_VALUE(r);
        } else if ((ft & VT_BTYPE) == VT_LDOUBLE) {
            b = 0xdb, r = 5; /* fldt */
        } else if ((ft & VT_TYPE) == VT_BYTE || (ft & VT_TYPE) == VT_BOOL) {
            b = 0xbe0f;   /* movsbl */
        } else if ((ft & VT_TYPE) == (VT_BYTE | VT_UNSIGNED)) {
            b = 0xb60f;   /* movzbl */
        } else if ((ft & VT_TYPE) == VT_SHORT) {
            b = 0xbf0f;   /* movswl */
        } else if ((ft & VT_TYPE) == (VT_SHORT | VT_UNSIGNED)) {
            b = 0xb70f;   /* movzwl */
        } else if ((ft & VT_TYPE) == (VT_VOID)) {
            /* Can happen with zero size structs */
            return;
        } else {
            assert(((ft & VT_BTYPE) == VT_INT)
                   || ((ft & VT_BTYPE) == VT_LLONG)
                   || ((ft & VT_BTYPE) == VT_PTR)
                   || ((ft & VT_BTYPE) == VT_FUNC)
                );
            ll = is64_type(ft);
            b = 0x8b;
        }
        xg_ld_at = ind, xg_ld_sv = sv; /* (ir_obj_load) */
        if (fr & VT_ADDRX) /* pecc: OPTI_ADDR */
            gen_modrm_addrx(b, ll, r, sv, 0);
        else
        gen_modrm_impl(b, ll, r, fr, sv->sym, fc);
    } else {
        if (v == VT_CONST) {
            if (fr & VT_SYM) {
                if (sv->sym->type.t & VT_TLS) {
                    /* mov fs:0, r */
                    o(0x64), gen_modrm64(0x8b, r, VT_CONST, NULL, 0);
                    /* add $tpoff,r (pecc: r is the r/m operand,
                       REX.B, for r8-r10 with OPTI_REGS; was REX.R) */
                    orex(1,r,0,0x81), oad(0xC0 | REG_VALUE(r), 0);
                    greloca(cur_text_section, sv->sym, ind - 4, R_X86_64_TPOFF32, fc);
                } else if (sv->sym->type.t & VT_STATIC) {
                    orex(1,0,r,0x8d);
                    o(0x05 + REG_VALUE(r) * 8); /* lea xx(%rip), r */
                    gen_addrpc32(fr, sv->sym, fc);
                } else {
                    orex(1,0,r,0x8b);
                    o(0x05 + REG_VALUE(r) * 8); /* mov xx(%rip), r */
                    gen_gotpcrel(r, sv->sym, fc);
                }
            } else if (is64_type(ft)) {
                if (sv->c.i >> 32) {
                    orex(1,r,0, 0xb8 + REG_VALUE(r)); /* movabs $xx, r */
                    gen_le64(sv->c.i);
                } else if (sv->c.i > 0) {
                    orex(0,r,0, 0xb8 + REG_VALUE(r)); /* mov $xx, r */
                    gen_le32(sv->c.i);
                } else {
                    orex(0, r, r, 0x31); /* xor r, r */
                    o(0xc0 + REG_VALUE(r) * 9);
                }
            } else if (fc == 0 && opt_xor_zero(r)) {
                /* xor r, r (pecc, OPTI_REGS) */
            } else {
                orex(0,r,0, 0xb8 + REG_VALUE(r)); /* mov $xx, r */
                gen_le32(fc);
            }
        } else if (v == VT_LOCAL) {
            /* OPTI_IR: a local object's own address (ir_lstart_note) */
            if (sv >= vstack && sv <= vtop && sv->lstart && sv->c.i == sv->lstart_c && !(fr & VT_SYM))
                ir_lstart_note(ind, (int)fc);
            gen_modrm64(0x8d, r, VT_LOCAL, sv->sym, fc);
        } else if (v == VT_CMP) {
            /* pecc: %sil and %dil need a REX prefix, and r8-r10 it
               in both fields of the movzbl (OPTI_REGS) */
            int br = opt_byte_rex(r);
            if (fc & 0x100)
              {
                v = vtop->cmp_r;
                fc &= ~0x100;
                /* This was a float compare.  If the parity bit is
                   set the result was unordered, meaning false for everything
                   except TOK_NE, and true for TOK_NE.  */
                orex1(0, r, 0, 0xb0 + REG_VALUE(r), br); /* mov $0/1,%al */
                g(v ^ fc ^ (v == TOK_NE));
                o(0x037a + ((REX_BASE(r) | br) << 8));
              }
            orex1(0,r,0, 0x0f, br); /* setxx %br */
            o(fc);
            o(0xc0 + REG_VALUE(r));
            orex1(0,r,r, 0x0f, br);
            o(0xc0b6 + REG_VALUE(r) * 0x900); /* movzbl %al, %eax */
        } else if (v == VT_JMP || v == VT_JMPI) {
            t = v & 1;
            orex(0,r,0,0);
            oad(0xb8 + REG_VALUE(r), t); /* mov $1, r */
            o(0x05eb + (REX_BASE(r) << 8)); /* jmp after */
            gsym(fc);
            orex(0,r,0,0);
            oad(0xb8 + REG_VALUE(r), t ^ 1); /* mov $0, r */
        } else if (v != r) {
            if ((r >= TREG_XMM0) && (r <= TREG_XMM7)) {
                if (v == TREG_ST0) {
                    /* gen_cvt_ftof(VT_DOUBLE); */
                    o(0xf0245cdd); /* fstpl -0x10(%rsp) */
                    /* movsd -0x10(%rsp),%xmmN */
                    orex(0, VT_CONST, REG_VALUE(r), 0x100ff2);
                    o(0x44 + REG_VALUE(r)*8); /* %xmmN */
                    o(0xf024);
                } else {
                    assert((v >= TREG_XMM0) && (v <= TREG_XMM7));
                    if ((ft & VT_BTYPE) == VT_VECTOR) {
                        vg_move(r, v, vg_bytes(&sv->type)); /* pecc: a vector (x86_64-vgen.c) */
                        return;
                    } else if ((ft & VT_BTYPE) == VT_FLOAT) {
                        /* pecc: movaps, not movss: movss keeps the
                           rest of r, which the IR lifts as an insert of the
                           low 32 bits into r's old value (fmaf: 18
                           instructions), and waits for r */
                        orex(0, REG_VALUE(v), REG_VALUE(r), 0x280f);
                    } else {
                        assert((ft & VT_BTYPE) == VT_DOUBLE);
                        orex(0, REG_VALUE(v), REG_VALUE(r), 0x100ff2);
                    }
                    o(0xc0 + REG_VALUE(v) + REG_VALUE(r)*8);
                }
            } else if (r == TREG_ST0) {
                assert((v >= TREG_XMM0) && (v <= TREG_XMM7));
                /* gen_cvt_ftof(VT_LDOUBLE); */
                /* movsd %xmmN,-0x10(%rsp) */
                orex(0, VT_CONST, REG_VALUE(r), 0x110ff2);
                o(0x44 + REG_VALUE(r)*8); /* %xmmN */
                o(0xf024);
                o(0xf02444dd); /* fldl -0x10(%rsp) */
            } else {
                orex(is64_type(ft), r, v, 0x89);
                o(0xc0 + REG_VALUE(r) + REG_VALUE(v) * 8); /* mov v, r */
            }
        }
    }
}

/* store register 'r' in lvalue 'v' */
static void store1(int r, SValue *v)
{
    int fr, bt, fc;
    /* store the REX prefix in this variable when PIC is enabled */
    int opc = 0, ll = 0, force_rex = 0;

    fr = v->r;
    fc = v->c.i;
    opt_mem_write(); /* pecc: memory changes (OPTI_ADDR) */
#ifdef PECC_REGVARS
    if ((fr & VT_VALMASK) == VT_LOCAL && RV_IS(fc) && (fr & VT_LVAL)) {
        rv_store(r, v); /* pecc: a register variable (OPTI_REGVARS) */
        return;
    }
#endif
    if ((fr & (VT_VALMASK | VT_LVAL)) == (VT_LOCAL | VT_LVAL) && (v->type.t & VT_VOLATILE)) {
        int al;
        ir_frame_keep(fc, fc + type_size(&v->type, &al)); /* stays memory (OPTI_IR) */
    }
    if (fc != v->c.i && (fr & VT_SYM))
        pecc_error("64 bit addend in store");
    if (r >= TREG_XMM0 && r <= TREG_ST0 && pecc_state->nosse)
        pecc_error("floating point with SSE disabled");
    bt = v->type.t & VT_BTYPE;

    /* we need to access the variable via got */
    if ((fr & (VT_VALMASK|VT_SYM)) == (VT_CONST|VT_SYM)
        && !(v->sym->type.t & (VT_STATIC|VT_TLS))) {
        /* mov xx(%rip), %r11 */
        o(0x1d8b4c);
        gen_gotpcrel(TREG_R11, v->sym, v->c.i);
        fr = TREG_R11 | VT_LVAL;
    }
    if ((fr & (VT_VALMASK|VT_SYM)) == VT_CONST && fc != v->c.i) {
        /* an absolute address beyond 32 bits: through %r11 */
        SValue v1;
        v1.type.t = VT_LLONG;
        v1.r = VT_CONST;
        v1.c.i = v->c.i;
        v1.sym = NULL;
        load(TREG_R11, &v1);
        fr = TREG_R11 | VT_LVAL;
        fc = 0;
    }

    if (bt == VT_VECTOR && vg_vexmem(&v->type)) {
        vg_mem(r, fr, v, fc, 1); /* pecc: by VEX (x86_64-vgen.c) */
        return;
    }
    /* XXX: incorrect if float reg to reg */
    if (bt == VT_VECTOR) {
        opc = vg_mov_opc(&v->type, 1); /* pecc: x86_64-vgen.c */
        r = REG_VALUE(r);
    } else if (bt == VT_FLOAT) {
        opc = 0x7e0f66;
        r = REG_VALUE(r);
    } else if (bt == VT_DOUBLE) {
        opc = 0xd60f66;
        r = REG_VALUE(r);
    } else if (bt == VT_LDOUBLE) {
        o(0xc0d9); /* fld %st(0) */
        opc = 0xdb;
        r = 7;
    } else if (bt == VT_BYTE || bt == VT_BOOL) {
        opc = 0x88;
        force_rex = opt_byte_rex(r); /* %sil, %dil (pecc) */
    } else {
        opc = 0x89;
        if (bt == VT_SHORT)
            opc = 0x8966;
        else if (is64_type(bt))
            ll = 1;
    }
    if (fr & VT_ADDRX) /* pecc: OPTI_ADDR */
        gen_modrm_addrx(opc, ll, r, v, force_rex);
    else
        gen_modrm_impl1(opc, ll, r, fr, v->sym, fc, force_rex);
}

/* 'is_jmp' is '1' if it is a jump */
/* pecc: an instruction on the atom of size bytes: the lock prefix,
   0x66 for 2 bytes, REX.W for 8, a REX for 1 (sil and dil as bytes), 0x0f
   when twobyte, the opcode (op8 the byte form's), modrm */
static void atomic_ins(int size, int lock, int twobyte, int op8, int op, int modrm)
{
    if (lock)
        g(0xf0);
    if (size == 2)
        g(0x66);
    if (size == 8)
        g(0x48);
    else if (size == 1)
        g(0x40);
    if (twobyte)
        g(0x0f);
    g(size == 1 ? op8 : op);
    g(modrm);
}

/* pecc: a call of an __atomic_ helper (parse_atomic's names,
   lib/atomic.S and stdatomic.c) as its instructions in the call's place,
   as gcc inlines them: the arguments are in rdi (the atom), rsi (the value,
   compare_exchange's expected's address) and rdx (compare_exchange's
   desired value, a store's memory order), the result goes to rax; rcx,
   rdx and the flags are the call's to clobber. A load is a mov (x86's
   loads are acquire), a store a mov unless it is seq_cst or its order is
   not known (order -1: xchg, a full barrier), exchange xchg, fetch_add and
   fetch_sub lock xadd, compare_exchange lock cmpxchg (the value seen
   stored to the expected on failure), and, or, xor and nand a lock
   cmpxchg loop. 1 when it was made, 0 for any other name */
/* which of gen_atomic_inline's helpers name is (0 load, 1 store, 2
   exchange, 3 compare_exchange, 4-15 the others), its size in *psize; -1
   for any other name */
static int atomic_inline_op(const char *name, int *psize)
{
    static const char *const ops[] = {
        "load", "store", "exchange", "compare_exchange", "fetch_add", "fetch_sub",
        "add_fetch", "sub_fetch", "fetch_and", "fetch_or", "fetch_xor", "fetch_nand",
        "and_fetch", "or_fetch", "xor_fetch", "nand_fetch" };
    int size, len, op;
    if (strncmp(name, "__atomic_", 9))
        return -1;
    name += 9;
    len = (int)strlen(name);
    if (len > 4 && !strcmp(name + len - 3, "_16"))
        len--, size = 16; /* (lock cmpxchg16b: gen_atomic16) */
    else if (len < 3 || name[len - 2] != '_')
        return -1;
    else
        size = name[len - 1] - '0';
    if (size != 1 && size != 2 && size != 4 && size != 8 && size != 16)
        return -1;
    for (op = 0; op < 16; op++)
        if ((int)strlen(ops[op]) == len - 2 && !strncmp(name, ops[op], len - 2)) {
            *psize = size;
            return op;
        }
    return -1;
}

/* pecc: the 16-byte ones (parse_atomic's with CX16), each a lock
   cmpxchg16b, which compares rdx:rax with the memory and stores rcx:rbx
   if they match, else loads it to rdx:rax. Arguments: the atom in rdi, an
   __int128 value in rsi:rdx (compare_exchange: the expected's address in
   rsi, the desired value in rdx:rcx), the result in rax (rdx:rax); rbx,
   which the call keeps, is kept in r11. A load stores what it read
   (cmpxchg16b of 0 with 0, as gcc's: the memory must be writable); a
   store, an exchange and the fetch operations are a loop of cmpxchg16b */
static void gen_atomic16(int op)
{
    static const unsigned char lo[8] = { 0x01, 0x29, 0x01, 0x29, 0x21, 0x09, 0x31, 0x21 },
        hi[8] = { 0x11, 0x19, 0x11, 0x19, 0x21, 0x09, 0x31, 0x21 }; /* adc sbb and or xor */
    int loop, m;
    o(0xdb8949);                                    /* mov %rbx,%r11 */
    switch (op) {
    case 0: /* load */
        o(0xc031), o(0xd231), o(0xdb31), o(0xc931); /* xor %eax,%eax; edx; ebx; ecx */
        o(0xc70f48f0), g(0x0f);                     /* lock cmpxchg16b (%rdi) */
        break;
    case 3: /* compare_exchange: the bool in rax, what was seen to (%rsi) on failure */
        o(0xd38948);                                /* mov %rdx,%rbx */
        o(0x068b48), o(0x08568b48);                 /* mov (%rsi),%rax; mov 8(%rsi),%rdx */
        o(0xc70f48f0), g(0x0f);                     /* lock cmpxchg16b (%rdi) */
        o(0xc1940f);                                /* sete %cl */
        g(0x74), g(7);                              /* je over the stores */
        o(0x068948), o(0x08568948);                 /* mov %rax,(%rsi); mov %rdx,8(%rsi) */
        o(0xc1b60f);                                /* movzbl %cl,%eax */
        break;
    default: /* store and exchange (the old value in rdx:rax), the fetch operations */
        o(0xf08949), o(0xd18949);                   /* mov %rsi,%r8; mov %rdx,%r9 */
        o(0x078b48), o(0x08578b48);                 /* mov (%rdi),%rax; mov 8(%rdi),%rdx */
        loop = ind;
        if (op == 1 || op == 2) {
            o(0xc3894c), o(0xc9894c);               /* mov %r8,%rbx; mov %r9,%rcx */
        } else {
            /* (fetch_add sub, add_fetch sub, fetch_and or xor nand, and_fetch ...) */
            m = op >= 12 ? op - 8 : op - 4;
            o(0xc38948), o(0xd18948);               /* mov %rax,%rbx; mov %rdx,%rcx */
            o(0x4c | lo[m] << 8 | 0xc3 << 16);      /* add/sub/and/or/xor %r8,%rbx */
            o(0x4c | hi[m] << 8 | 0xc9 << 16);      /* adc/sbb/and/or/xor %r9,%rcx */
            if (m == 7)
                o(0xd3f748), o(0xd1f748);           /* not %rbx; not %rcx */
        }
        o(0xc70f48f0), g(0x0f);                     /* lock cmpxchg16b (%rdi) */
        g(0x75), g(loop - (ind + 1));               /* jne loop */
        if (op == 6 || op == 7 || op >= 12)
            o(0xd88948), o(0xca8948);               /* mov %rbx,%rax; mov %rcx,%rdx */
        break;
    }
    o(0xdb894c);                                    /* mov %r11,%rbx */
}

static int gen_atomic_inline(const char *name, int order)
{
    static const unsigned char logic[4] = { 0x21, 0x09, 0x31, 0x21 }; /* and or xor and(+not) */
    int size = 0, op = atomic_inline_op(name, &size), m, loop;

    if (size == 16) {
        gen_atomic16(op);
        return 1;
    }

    switch (op) {
    case 0: /* load: mov (%rdi), zero-extended */
        if (size < 4)
            g(0x0f), g(size == 1 ? 0xb6 : 0xb7), g(0x07);  /* movzbl/movzwl (%rdi),%eax */
        else
            atomic_ins(size, 0, 0, 0x8a, 0x8b, 0x07);       /* mov (%rdi),%eax */
        return 1;
    case 1: /* store */
        if (order >= 0 && order != 5 /* __ATOMIC_SEQ_CST */)
            atomic_ins(size, 0, 0, 0x88, 0x89, 0x37);       /* mov %esi,(%rdi) */
        else
            atomic_ins(size, 0, 0, 0x86, 0x87, 0x37);       /* xchg %esi,(%rdi) */
        return 1;
    case 2: /* exchange */
        o(0xf08948);                                        /* mov %rsi,%rax */
        atomic_ins(size, 0, 0, 0x86, 0x87, 0x07);           /* xchg %eax,(%rdi) */
        return 1;
    case 3: /* compare_exchange: the bool in rax */
        atomic_ins(size, 0, 0, 0x8a, 0x8b, 0x06);           /* mov (%rsi),%eax */
        atomic_ins(size, 1, 1, 0xb0, 0xb1, 0x17);           /* lock cmpxchg %edx,(%rdi) */
        g(0x0f), g(0x94), g(0xc2);                          /* sete %dl */
        g(0x74), g((size == 2) + (size == 1 || size == 8) + 2); /* je over the store */
        atomic_ins(size, 0, 0, 0x88, 0x89, 0x06);           /* mov %eax,(%rsi) */
        g(0x0f), g(0xb6), g(0xc2);                          /* movzbl %dl,%eax */
        return 1;
    case 4: case 5: case 6: case 7: /* fetch_add, fetch_sub, add_fetch, sub_fetch */
        o(0xf08948);                                        /* mov %rsi,%rax */
        if (op == 5 || op == 7)
            atomic_ins(size, 0, 0, 0xf6, 0xf7, 0xd8);       /* neg %eax */
        atomic_ins(size, 1, 1, 0xc0, 0xc1, 0x07);           /* lock xadd %eax,(%rdi) */
        if (op == 6)
            atomic_ins(size, 0, 0, 0x00, 0x01, 0xf0);       /* add %esi,%eax */
        else if (op == 7)
            atomic_ins(size, 0, 0, 0x28, 0x29, 0xf0);       /* sub %esi,%eax */
        return 1;
    case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15:
        m = (op - 8) & 3;
        atomic_ins(size, 0, 0, 0x8a, 0x8b, 0x07);           /* mov (%rdi),%eax */
        loop = ind;
        atomic_ins(size, 0, 0, 0x88, 0x89, 0xc1);           /* mov %eax,%ecx */
        atomic_ins(size, 0, 0, logic[m] - 1, logic[m], 0xf1); /* and/or/xor %esi,%ecx */
        if (m == 3)
            atomic_ins(size, 0, 0, 0xf6, 0xf7, 0xd1);       /* not %ecx */
        atomic_ins(size, 1, 1, 0xb0, 0xb1, 0x0f);           /* lock cmpxchg %ecx,(%rdi) */
        g(0x75), g(loop - (ind + 1));                       /* jne loop (eax: the value seen) */
        if (op >= 12)
            atomic_ins(size, 0, 0, 0x88, 0x89, 0xc8);       /* mov %ecx,%eax */
        return 1;
    }
    return 0;
}

static void gcall_or_jmp(int is_jmp)
{
    int r, size = 0;
    if (!is_jmp && (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == (VT_CONST | VT_SYM)
        && (!pecc_opt_on(pecc_state, OPTI_IR)
            || (atomic_inline_op(get_tok_str(vtop->sym->v, NULL), &size) >= 0 && size == 16))
        && gen_atomic_inline(get_tok_str(vtop->sym->v, NULL), -1))
        return; /* pecc: not under the IR, which makes them so itself (its calls),
                   but the 16-byte ones (cmpxchg16b: the IR leaves the function) */
    if ((vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST &&
        ((vtop->r & VT_SYM) && (vtop->c.i-4) == (int)(vtop->c.i-4))) {
        /* constant symbolic case -> simple relocation */
        greloca(cur_text_section, vtop->sym, ind + 1, R_X86_64_PLT32, (int)(vtop->c.i-4));
        oad(0xe8 + is_jmp, 0); /* call/jmp im */
    } else {
        /* otherwise, indirect call */
        r = TREG_R11;
        load(r, vtop);
        o(0x41); /* REX */
        o(0xff); /* call/jmp *r */
        o(0xd0 + REG_VALUE(r) + (is_jmp << 4));
    }
}

static void ssp_tail_site(void);

static void gadd_sp(int val)
{
    if (val == (signed char)val) {
        o(0xc48348);
        g(val);
    } else {
        oad(0xc48148, val); /* add $xxx, %rsp */
    }
}

/* pecc: how an argument or a result passes (AMD64 psABI 3.2.3): in
   general registers, in xmm registers, on the x87 stack (a result only),
   in memory, or a struct of two eightbytes of different classes in one of
   each: int_sse its first eightbyte in a general register and its second
   in an xmm one, sse_int the other way round */
typedef enum X86_64_Mode {
  x86_64_mode_none,
  x86_64_mode_memory,
  x86_64_mode_integer,
  x86_64_mode_sse,
  x86_64_mode_x87,
  x86_64_mode_int_sse,
  x86_64_mode_sse_int
} X86_64_Mode;

#define X86_64_MIXED(m) ((m) == x86_64_mode_int_sse || (m) == x86_64_mode_sse_int)

/* the classes of an aggregate's eightbytes */
enum { CL_NONE, CL_INT, CL_SSE, CL_SSEUP, CL_X87, CL_X87UP, CL_MEM };

static int classify_merge(int a, int b)
{
    if (a == b)
        return a;
    if (a == CL_NONE)
        return b;
    if (b == CL_NONE)
        return a;
    if (a == CL_MEM || b == CL_MEM)
        return CL_MEM;
    if (a == CL_INT || b == CL_INT)
        return CL_INT;
    if (a == CL_X87 || a == CL_X87UP || b == CL_X87 || b == CL_X87UP)
        return CL_MEM;
    return CL_SSE;
}

/* the classes of the eightbytes that ty, at byte offset off of an
   aggregate of n eightbytes, covers, merged into cl[0] ... cl[n - 1]: each
   field by itself, each element of an array, the fields of a union over
   one another, a bit-field INTEGER; a field not at a multiple of its size
   (in a packed struct) puts the aggregate in memory, as gcc does */
static void classify_eightbytes(CType *ty, int off, int *cl, int n)
{
    int bt = ty->t & VT_BTYPE, size, align, c, k;
    Sym *f;

    if (ty->t & VT_ARRAY) {
        CType *et = pointed_type(ty);
        int esize = type_size(et, &align);
        size = type_size(ty, &align);
        for (k = 0; esize > 0 && k < size / esize; k++)
            classify_eightbytes(et, off + k * esize, cl, n);
        return;
    }
    if (bt == VT_STRUCT) {
        for (f = ty->ref->next; f; f = f->next) {
            if (f->type.t & VT_BITFIELD) {
                int bits = BIT_SIZE(f->type.t);
                int lo = (off + (int)f->c) * 8 + BIT_POS(f->type.t);
                for (k = lo / 64; bits && k <= (lo + bits - 1) / 64 && k < n; k++)
                    cl[k] = classify_merge(cl[k], CL_INT);
            } else {
                classify_eightbytes(&f->type, off + f->c, cl, n);
            }
        }
        return;
    }
    size = type_size(ty, &align);
    if (size <= 0)
        return;
    if (bt == VT_FLOAT || bt == VT_DOUBLE)
        c = CL_SSE;
    else if (bt == VT_LDOUBLE)
        c = CL_X87;
    else if (bt == VT_VECTOR)
        c = size >= 8 && size <= 64 ? CL_SSE : CL_MEM;
    else
        c = CL_INT;
    if (off % size)
        c = CL_MEM;
    k = off / 8;
    if (k < n)
        cl[k] = classify_merge(cl[k], c);
    for (k++; k < n && k < (off + size + 7) / 8; k++)
        cl[k] = classify_merge(cl[k], c == CL_SSE ? CL_SSEUP : c == CL_X87 ? CL_X87UP : c);
}

/* the vector a struct of 16 bytes whose classes are SSE, SSEUP holds (its
   only member, maybe nested): it passes in one xmm register as that
   vector */
static CType *classify_struct_vector(CType *ty)
{
    while ((ty->t & VT_BTYPE) == VT_STRUCT && ty->ref->next)
        ty = (ty->t & VT_ARRAY) ? pointed_type(ty) : &ty->ref->next->type;
    while (ty->t & VT_ARRAY)
        ty = pointed_type(ty);
    return (ty->t & VT_BTYPE) == VT_VECTOR ? ty : NULL;
}

/* a vector of size bytes in ty (a member of a struct or union, maybe
   nested, an array's element), NULL if none: what a struct of 32 bytes
   whose classes are SSE, SSEUP, SSEUP, SSEUP passes in a ymm register as
   (a union may hold smaller ones over it) */
static CType *classify_find_vector(CType *ty, int size)
{
    int align;
    Sym *f;
    CType *v;
    while (ty->t & VT_ARRAY)
        ty = pointed_type(ty);
    if ((ty->t & VT_BTYPE) == VT_VECTOR)
        return type_size(ty, &align) == size ? ty : NULL;
    if ((ty->t & VT_BTYPE) != VT_STRUCT)
        return NULL;
    for (f = ty->ref->next; f; f = f->next)
        if (!(f->type.t & VT_BITFIELD) && f->c == 0 && (v = classify_find_vector(&f->type, size)))
            return v;
    return NULL;
}

/* the alignment gcc gives ty as an argument on the stack: a vector's its
   size (pecc's type: 16 at most), a struct's or array's the greatest of
   its members' so, any other type's its own */
static int arg_align(CType *ty)
{
    int align, size = type_size(ty, &align), a, fa, own = align;
    Sym *f;
    if (ty->t & VT_ARRAY)
        return arg_align(pointed_type(ty));
    if ((ty->t & VT_BTYPE) == VT_VECTOR)
        return size > align ? size : align;
    if ((ty->t & VT_BTYPE) == VT_STRUCT)
        for (f = ty->ref->next; f; f = f->next)
            /* (a packed member aligns nothing) */
            if (!(f->type.t & VT_BITFIELD) && (type_size(&f->type, &fa), fa <= own)
                && (a = arg_align(&f->type)) > align)
                align = a;
    return align;
}

static X86_64_Mode classify_x86_64_arg(CType *ty, CType *ret, int *psize, int *palign, int *reg_count)
{
    X86_64_Mode mode;
    int size, align, ret_t = 0;

    if (ty->t & (VT_BITFIELD|VT_ARRAY)) {
        *psize = 8;
        *palign = 8;
        *reg_count = 1;
        ret_t = ty->t;
        mode = x86_64_mode_integer;
    } else if ((ty->t & VT_BTYPE) == VT_VECTOR) {
        /* pecc: a vector of 8 or 16 bytes in one xmm register, of
           32 in one ymm register at AVX2, any other in memory
           (x86_64-vgen.c); on the stack at its size's alignment, as gcc
           puts it whatever the target (pecc's type aligns one of 32 or
           64 bytes to 16 only) */
        size = type_size(ty, &align);
        *psize = (size + 7) & ~7;
        *palign = (arg_align(ty) + 7) & ~7;
        *reg_count = 1;
        if (!gen_vec_abi_reg(ty))
            return x86_64_mode_memory;
        if (ret)
            *ret = *ty;
        return x86_64_mode_sse;
    } else {
        int rsize;
        size = type_size(ty, &align);
        *psize = (size + 7) & ~7;
        *palign = (arg_align(ty) + 7) & ~7;
        *reg_count = 0; /* avoid compiler warning */
        rsize = size;

        switch (ty->t & VT_BTYPE) {
        case VT_VOID: mode = x86_64_mode_none; break;
        case VT_FLOAT:
        case VT_DOUBLE: mode = x86_64_mode_sse; break;
        case VT_LDOUBLE: mode = x86_64_mode_x87; break;
        default: mode = x86_64_mode_integer; break;
        case VT_STRUCT: {
            /* pecc: each eightbyte has its own class (it was the
               whole struct's merged into one) */
            int cl[8] = { CL_NONE, CL_NONE, CL_NONE, CL_NONE, CL_NONE, CL_NONE, CL_NONE, CL_NONE }, i;
            if (size == 32 || size == 64) {
                /* a struct or union of one vector of 32 or 64 bytes
                   (others over it the classes allow): SSE, then SSEUP,
                   in a ymm or zmm register as that vector where the
                   vector is in one (the psABI's rule for more than two
                   eightbytes) */
                CType *vt;
                classify_eightbytes(ty, 0, cl, size / 8);
                for (i = 1; i < size / 8 && cl[i] == CL_SSEUP; i++)
                    ;
                if (cl[0] != CL_SSE || i < size / 8
                    || !(vt = classify_find_vector(ty, size)) || !gen_vec_abi_reg(vt)) {
                    mode = x86_64_mode_memory;
                    break;
                }
                *reg_count = 1;
                if (ret)
                    *ret = *vt;
                return x86_64_mode_sse;
            }
            if (size > 16) {
                mode = x86_64_mode_memory;
                break;
            }
            classify_eightbytes(ty, 0, cl, 2);
            if (cl[0] == CL_MEM || cl[1] == CL_MEM
                || (cl[1] == CL_X87UP) != (cl[0] == CL_X87)) {
                mode = x86_64_mode_memory;
            } else if (cl[0] == CL_X87) {
                mode = x86_64_mode_x87;
            } else if (cl[0] == CL_SSE && cl[1] == CL_SSEUP) {
                CType *vt = classify_struct_vector(ty);
                if (!vt || !gen_vec_abi_reg(vt))
                    return x86_64_mode_memory;
                *reg_count = 1;
                if (ret)
                    *ret = *vt;
                return x86_64_mode_sse;
            } else {
                if (cl[0] == CL_SSEUP)
                    cl[0] = CL_SSE;
                if (cl[1] == CL_SSEUP)
                    cl[1] = CL_SSE;
                if (cl[1] == CL_NONE && size > 8)
                    rsize = 8; /* nothing in the second eightbyte */
                if (cl[0] == CL_NONE)
                    cl[0] = cl[1];
                if (cl[0] == CL_NONE)
                    mode = x86_64_mode_none;
                else if (rsize > 8 && cl[0] != cl[1]) {
                    *reg_count = 2;
                    ret_t = cl[0] == CL_INT ? VT_LLONG : VT_DOUBLE;
                    mode = cl[0] == CL_INT ? x86_64_mode_int_sse : x86_64_mode_sse_int;
                } else
                    mode = cl[0] == CL_SSE ? x86_64_mode_sse : x86_64_mode_integer;
            }
            break;
        }
        }
        switch (mode) {
        case x86_64_mode_integer:
            if (rsize > 8) {
                *reg_count = 2;
                ret_t = VT_QLONG;
            } else {
                *reg_count = 1;
                if (rsize > 4)
                    ret_t = VT_LLONG;
                else if (rsize > 2)
                    ret_t = VT_INT;
                else if (rsize > 1)
                    ret_t = VT_SHORT;
                else
                    ret_t = VT_BYTE;
                if ((ty->t & VT_BTYPE) == VT_STRUCT || (ty->t & VT_UNSIGNED))
                    ret_t |= VT_UNSIGNED;
            }
            break;

        case x86_64_mode_x87:
            *reg_count = 1;
            ret_t = VT_LDOUBLE;
            break;

        case x86_64_mode_sse:
            if (rsize > 8) {
                *reg_count = 2;
                ret_t = VT_QFLOAT;
            } else {
                *reg_count = 1;
                ret_t = (rsize > 4) ? VT_DOUBLE : VT_FLOAT;
            }
            break;
        default: break; /* nothing to be done for memory, none and the mixed ones (above) */
        }
    }

    if (ret) {
        ret->ref = NULL;
        ret->t = ret_t;
    }

    return mode;
}

/* pecc: eightbyte i (0, 1) of a struct of mode int_sse or sse_int:
   its type (8 bytes but for the second one's last bytes: what of the
   struct is there, rounded up to 1, 2, 4 or 8) and whether it is in an
   xmm register */
static int x86_64_part(CType *ty, X86_64_Mode mode, int i, CType *pt)
{
    int align, rest = type_size(ty, &align) - 8;
    int sse = (mode == x86_64_mode_sse_int) == (i == 0);
    pt->ref = NULL;
    if (i == 0)
        pt->t = sse ? VT_DOUBLE : VT_LLONG;
    else if (sse)
        pt->t = rest > 4 ? VT_DOUBLE : VT_FLOAT;
    else
        pt->t = (rest > 4 ? VT_LLONG : rest > 2 ? VT_INT : rest > 1 ? VT_SHORT : VT_BYTE) | VT_UNSIGNED;
    return sse;
}

/* pecc: a struct result of two eightbytes of different classes:
   part i's register (rax or xmm0, each class's first) and type in *pt;
   -1 for any other result (peccgen.c's calls and returns) */
ST_FUNC int gfunc_ret_part(CType *vt, int i, CType *pt)
{
    int size, align, rc;
    X86_64_Mode mode;
    if ((vt->t & VT_BTYPE) != VT_STRUCT)
        return -1;
    mode = classify_x86_64_arg(vt, NULL, &size, &align, &rc);
    if (!X86_64_MIXED(mode))
        return -1;
    return x86_64_part(vt, mode, i, pt) ? TREG_XMM0 : TREG_RAX;
}

ST_FUNC int classify_x86_64_va_arg(CType *ty)
{
    /* This definition must be synced with stdarg.h */
    enum __va_arg_type {
        __va_gen_reg, __va_float_reg, __va_stack,
        /* pecc: a struct in a general and an xmm register, in
           that order and the other way (peccdefs.h's __builtin_va_arg
           gives __va_arg a place to put them together); a vector of 16
           bytes in one xmm register */
        __va_int_sse, __va_sse_int, __va_vector_reg
    };
    int size, align, reg_count;
    CType rt;
    X86_64_Mode mode = classify_x86_64_arg(ty, &rt, &size, &align, &reg_count);
    switch (mode) {
    default:
    stack:
        /* (and its alignment there above the low byte, gcc's: arg_align,
           which __alignof__ may not be; lib/va_list.c) */
        return __va_stack | align << 8;
    case x86_64_mode_integer: return __va_gen_reg;
    case x86_64_mode_sse:
        /* (one of 32 bytes, in a ymm register when named, is on the
           stack when not: gfunc_call) */
        if (size > 16)
            goto stack;
        return size == 16 && reg_count == 1 ? __va_vector_reg : __va_float_reg;
    case x86_64_mode_int_sse: return __va_int_sse;
    case x86_64_mode_sse_int: return __va_sse_int;
    }
}

/* pecc: gcc gives a result in memory the alignment it gives the type
   (a vector of 32 or 64 bytes, or a struct of one: more than pecc's 16) */
ST_FUNC int gfunc_sret_align(CType *vt)
{
    return arg_align(vt);
}

/* pecc: whether a function of return type vt returns in ymm0 (a
   vector of 32 bytes, or a struct of one, at AVX2) */
static int gfunc_ret_ymm(CType *vt)
{
    int size, align, rc;
    return (vt->t & VT_BTYPE) != VT_VOID
        && classify_x86_64_arg(vt, NULL, &size, &align, &rc) == x86_64_mode_sse && size > 16;
}

/* pecc: the result's bits for ir_call_ymm: 256 a vector of 32
   bytes in ymm0, 512 one of 16 in xmm0 (a vector, or a struct of one),
   256 + 1024 one of 64 in zmm0 */
static int gfunc_ret_vbits(CType *vt)
{
    int size, align, rc;
    CType rt;
    if ((vt->t & VT_BTYPE) == VT_VOID
        || classify_x86_64_arg(vt, &rt, &size, &align, &rc) != x86_64_mode_sse
        || (rt.t & VT_BTYPE) != VT_VECTOR)
        return 0;
    return size > 32 ? 256 | 1024 : size > 16 ? 256 : size == 16 ? 512 : 0;
}

/* pecc: the registers a function of return type vt returns in, as
   pecc's code reads them: rax 1, rdx 2, xmm0 4, xmm1 8 (the IR's lifter:
   what a return keeps, what a call gives) */
static int gfunc_retmask(CType *vt)
{
    int size, align, rc, m;
    X86_64_Mode mode;
    if ((vt->t & VT_BTYPE) == VT_VOID)
        return 0;
    mode = classify_x86_64_arg(vt, NULL, &size, &align, &rc);
    if (mode == x86_64_mode_integer)
        m = rc == 2 ? 3 : 1;
    else if (mode == x86_64_mode_sse)
        m = rc == 2 ? 12 : 4;
    else if (X86_64_MIXED(mode))
        m = 1 | 4;  /* rax and xmm0, in either order */
    else if (mode == x86_64_mode_memory)
        m = 1;      /* the address of the result */
    else
        m = 15;     /* (x87: the lifter keeps such code) */
    if (pecc_state->nosse)
        m &= 3;     /* -mgeneral-regs-only: nothing returns in xmm */
    return m;
}

/* Return the number of registers needed to return the struct, or 0 if
   returning via struct pointer. */
ST_FUNC int gfunc_sret(CType *vt, int variadic, CType *ret, int *ret_align, int *regsize)
{
    int size, align, reg_count;
    X86_64_Mode mode = classify_x86_64_arg(vt, ret, &size, &align, &reg_count);
    if (mode == x86_64_mode_memory)
        return 0;
    *ret_align = 1; // Never have to re-align return values for x86-64
    if (X86_64_MIXED(mode)) {
        /* pecc: two registers of different classes, each part's
           register and type from gfunc_ret_part */
        *regsize = 8;
        return 2;
    }
    *regsize = 8 * reg_count; /* the (virtual) regsize is 16 for VT_QLONG/QFLOAT */
    return 1;
}

#define REGN 6
static const uint8_t arg_regs[REGN] = {
    TREG_RDI, TREG_RSI, TREG_RDX, TREG_RCX, TREG_R8, TREG_R9
};

/* pecc: clang's preserve_none (FUNC_PRESERVE_NONE): its integer
   argument registers (floating ones and results as the psABI's); the
   callee keeps no register but rsp and rbp */
#define PN_REGN 12
static const uint8_t pn_regs[PN_REGN] = {
    12, 13, 14, 15, TREG_RDI, TREG_RSI, TREG_RDX, TREG_RCX, TREG_R8, TREG_R9, TREG_R11, TREG_RAX
};
/* the function compiled is preserve_none's (gfunc_prolog); the general
   registers its parameters arrive in, a mask (the IR's lifter:
   xl_entry_undef) */
static int gfunc_pn, gfunc_pn_mask;

/* pecc: preserve_none's argument registers as clang 21 (LLVM's
   CC_X86_64_Preserve_None) gives them: an eightbyte of the integer class
   whose LLVM type is i32 or i64 (int, long, a pointer, a struct's part
   coerced to i24 ... i64) takes the first free of pn_regs; one of i8 or
   i16 (char, short, _Bool, a struct's part coerced to them) the first
   free of the psABI's six (LLVM's CC_X86_64_C, which the convention
   delegates the rest to); none free: the stack. Floating arguments as the
   psABI's. clang's front end decides by the psABI's counts (six general,
   eight xmm registers) whether a struct goes by value: one past them, or
   of the memory class, goes as a pointer in a general register, which
   pecc refuses (PECC.md 16) */
typedef struct PNState { unsigned used; int fe_int, fe_sse, nsse; } PNState;

/* the integer scalar that begins at byte off of t, as clang's
   GetINTEGERTypeAtOffset finds it (a struct's member there, an array's
   element, a union's most aligned member): its size, 0 if none */
static int pn_int_at(CType *t, int off)
{
    int bt = t->t & VT_BTYPE, al, sz;
    if (t->t & VT_ARRAY) {
        CType *et = pointed_type(t);
        int es = type_size(et, &al);
        return es > 0 ? pn_int_at(et, off % es) : 0;
    }
    if (bt == VT_STRUCT) {
        Sym *s, *pick = NULL;
        int best = -1, bsz = 0;
        for (s = t->ref->next; s; s = s->next) {
            int fs = type_size(&s->type, &al);
            if (off < s->c || off >= s->c + fs)
                continue;
            if (IS_UNION(t->t)) {
                if (al > best || (al == best && fs > bsz))
                    best = al, bsz = fs, pick = s;
            } else {
                pick = s;
                break;
            }
        }
        return pick && !(pick->type.t & VT_BITFIELD) ? pn_int_at(&pick->type, off - pick->c) : 0;
    }
    if (off || bt == VT_FLOAT || bt == VT_DOUBLE || bt == VT_LDOUBLE)
        return 0;
    sz = type_size(t, &al);
    return sz == 1 || sz == 2 || sz == 4 ? sz : 0;
}

/* whether bytes [lo, hi) of t hold a member's (clang's
   BitsContainNoUserData, not) */
static int pn_data_in(CType *t, int lo, int hi)
{
    int al, sz = type_size(t, &al);
    if (lo >= hi || lo >= sz || hi <= 0)
        return 0;
    if (t->t & VT_ARRAY) {
        CType *et = pointed_type(t);
        int es = type_size(et, &al), k;
        for (k = 0; es > 0 && k * es < sz; k++)
            if (pn_data_in(et, lo - k * es, hi - k * es))
                return 1;
        return 0;
    }
    if ((t->t & VT_BTYPE) == VT_STRUCT) {
        Sym *s;
        for (s = t->ref->next; s; s = s->next)
            if (pn_data_in(&s->type, lo - s->c, hi - s->c))
                return 1;
        return 0;
    }
    return 1;
}

/* whether eightbyte k of argument type t is i8 or i16 in LLVM's terms */
static int pn_small(CType *t, int k)
{
    int al, sz = type_size(t, &al), off = 8 * k, n;
    if ((t->t & VT_BTYPE) != VT_STRUCT)
        return sz <= 2;
    n = pn_int_at(t, off);
    if (n && !pn_data_in(t, off + n, off + 8))
        return n <= 2;
    return (sz - off < 8 ? sz - off : 8) <= 2;
}

/* where the next argument, of type t, goes: 1 in registers (r[0], r[1]
   its general ones, -1 none; its xmm ones counted in st->nsse), 0 on
   the stack */
static int pn_assign(PNState *st, CType *t, int *r)
{
    static const uint8_t c_regs[6] = { TREG_RDI, TREG_RSI, TREG_RDX, TREG_RCX, TREG_R8, TREG_R9 };
    int size, align, reg_count, nint, nsse, k, q, agg = (t->t & VT_BTYPE) == VT_STRUCT;
    X86_64_Mode mode = classify_x86_64_arg(t, NULL, &size, &align, &reg_count);

    r[0] = r[1] = -1;
    if (size == 0)
        pecc_error("preserve_none: an argument of no size");
    if (mode == x86_64_mode_memory || mode == x86_64_mode_x87) {
        if (agg)
            pecc_error("preserve_none: a struct argument of the memory class (clang passes it as a "
                       "pointer in a register; pecc does not)");
        return 0; /* (long double) */
    }
    nint = mode == x86_64_mode_integer ? reg_count : X86_64_MIXED(mode) ? 1 : 0;
    nsse = mode == x86_64_mode_sse ? reg_count : X86_64_MIXED(mode) ? 1 : 0;
    if (st->fe_int >= nint && st->fe_sse >= nsse)
        st->fe_int -= nint, st->fe_sse -= nsse;
    else if (agg)
        pecc_error("preserve_none: a struct argument past the psABI's six general or eight xmm "
                   "registers (clang passes it as a pointer in a register; pecc does not)");
    if (nsse) {
        if (st->nsse + nsse > 8) {
            if (nint)
                pecc_error("preserve_none: a struct argument without its xmm register");
            return 0;
        }
        st->nsse += nsse;
    }
    for (k = 0; k < nint; k++) {
        int small = pn_small(t, mode == x86_64_mode_sse_int ? 1 : k);
        const uint8_t *list = small ? c_regs : pn_regs;
        int n = small ? 6 : PN_REGN;
        for (q = 0; q < n && (st->used >> list[q] & 1); q++)
            ;
        if (q == n) {
            if (k || nsse)
                pecc_error("preserve_none: an argument split between a register and the stack");
            return 0;
        }
        r[k] = list[q];
        st->used |= 1u << list[q];
    }
    return 1;
}
/* pecc: -fstack-protector and musttail: each jump's check of the
   canary (ssp_tail_site), code [lo, hi) with its jne's offset at jne;
   force: the function gets a canary though it needs none (the check
   reads the guard through the GOT, a relocation no nop can take back) */
static struct ssp_site { int lo, hi, jne; } *ssp_sites;
static int ssp_ntail, ssp_asites, ssp_force;

static int arg_prepare_reg(int idx) {
  if (idx == 2 || idx == 3)
      /* idx=2: r10, idx=3: r11 */
      return idx + 8;
  else
      return idx >= 0 && idx < REGN ? arg_regs[idx] : 0;
}

/* Generate function call. The function address is pushed first, then
   all the parameters in call order. This functions pops all the
   parameters and the function address. */
void gfunc_call(int nb_args)
{
    X86_64_Mode mode;
    CType type;
    int size, align, r, args_size, stack_adjust, i, reg_count, k;
    int nb_reg_args = 0;
    int nb_sse_args = 0;
    int sse_reg, gen_reg;
    int *onstack;
    int nb_kept;
    unsigned char kept[REGN]; /* the registers of the kept arguments */
    /* pecc: a musttail call (a jump, gfunc_tail) and a call of a
       preserve_none function: its integer arguments each to a slot of its
       own as they come, into their registers at the end (r12-r15 are no
       expression's registers, a register variable may be in one) */
    int tail = gfunc_tail, pn, nregs, pn_n = 0, pn_dst[PN_REGN], pn_slot[PN_REGN], direct;
    PNState pst;
    int (*pn_r)[2] = NULL, npnl = 0, nb_args_all = nb_args;
    unsigned pn_mask = 0;
    /* pecc: the named arguments' count (the rest of a variadic
       call's: a vector of 32 bytes goes on the stack, as gcc passes it);
       the stack arguments' greatest alignment (above 16: rsp aligned to
       it, its value before kept in rsp_slot); the xmm registers whose
       arguments are in ymm ones (no vzeroupper before the call) */
    int named = 0x7fffffff, salign = 16, rsp_slot = 0, ymm_arg = 0;
    gfunc_tail = 0;
    if (vtop[-nb_args].type.ref->f.func_type == FUNC_ELLIPSIS) {
        Sym *p = vtop[-nb_args].type.ref;
        named = classify_x86_64_arg(&p->type, NULL, &size, &align, &reg_count) == x86_64_mode_memory
                && (p->type.t & VT_BTYPE) != VT_VOID; /* (the result's address) */
        while ((p = p->next))
            named++;
    }
    pn = vtop[-nb_args].type.ref->f.func_call == FUNC_PRESERVE_NONE;
    nregs = pn ? PN_REGN : REGN;
    if (pn && vtop[-nb_args].type.ref->f.func_type != FUNC_NEW)
        pecc_error("a preserve_none function variadic or unprototyped");
    if (pn && classify_x86_64_arg(&vtop[-nb_args].type.ref->type, NULL, &size, &align, &reg_count)
              == x86_64_mode_memory)
        pecc_error("a preserve_none function with a result returned in memory");
    onstack = pecc_malloc((nb_args + 1) * sizeof *onstack);

#ifdef PECC_REGVARS
    rv_call(); /* pecc: no leaf (OPTI_LEAFREGS) */
#endif

    opt_args_unshare(nb_args); /* pecc, OPTI_ADDR */
    save_regs(nb_args);
    opt_mem_write(); /* pecc: the callee may write memory (OPTI_ADDR) */

    /* calculate the number of integer/float register arguments, remember
       arguments to be passed via stack (in onstack[]), and also remember
       if we have to align the stack pointer to 16 (onstack[i] == 2).  Needs
       to be done in a left-to-right pass over arguments.  */
    stack_adjust = 0;
    if (pn) {
        pn_r = pecc_malloc((nb_args + 1) * sizeof *pn_r);
        pst.used = 0, pst.fe_int = 6, pst.fe_sse = 8, pst.nsse = 0;
    }
    for (i = nb_args - 1; i >= 0; i--) {
        mode = classify_x86_64_arg(&vtop[-i].type, NULL, &size, &align, &reg_count);
        if (pn && pn_assign(&pst, &vtop[-i].type, pn_r[i])) {
            /* pecc: preserve_none's registers */
            nb_reg_args += (pn_r[i][0] >= 0) + (pn_r[i][1] >= 0);
            nb_sse_args = pst.nsse;
            for (k = 0; k < 2; k++)
                if (pn_r[i][k] >= 0)
                    pn_mask |= 1u << pn_r[i][k];
            onstack[i] = 0;
            continue;
        }
        if (pn)
            goto stack;
        if (size == 0) continue;
        if (mode == x86_64_mode_sse && size > 16 && nb_args - 1 - i >= named)
            goto stack;
        if (mode == x86_64_mode_sse && nb_sse_args + reg_count <= 8) {
            nb_sse_args += reg_count;
            onstack[i] = 0;
        } else if (mode == x86_64_mode_integer && nb_reg_args + reg_count <= nregs) {
            nb_reg_args += reg_count;
            onstack[i] = 0;
        } else if (X86_64_MIXED(mode) && nb_reg_args < nregs && nb_sse_args < 8) {
            /* pecc: one of each, or all of it on the stack */
            nb_reg_args++, nb_sse_args++;
            onstack[i] = 0;
        } else if (mode == x86_64_mode_none) {
            onstack[i] = 0;
        } else {
        stack:
            /* pecc: at its alignment (gcc's), the bytes below it
               that get it there in onstack[i] (1 + eightbytes) */
            k = -stack_adjust & (align - 1);
            onstack[i] = 1 + k / 8;
            stack_adjust += k + size;
            if (align > salign)
                salign = align;
        }
    }

    if (nb_sse_args && pecc_state->nosse)
      pecc_error("SSE disabled but floating point arguments passed");
    if (tail)
        for (i = 0; i < nb_args; i++)
            if (onstack[i])
                pecc_error("'musttail': an argument passed on the stack (pecc makes such a call only "
                           "with every argument in a register)");

    /* for struct arguments, we need to call memcpy and the function
       call breaks register passing arguments we are preparing.
       So, we process arguments which will be passed by stack first. */
    gen_reg = nb_reg_args;
    sse_reg = nb_sse_args;
    args_size = 0;
    /* pecc: the bytes above the last argument that make the
       area a multiple of its alignment; above 16, rsp aligned to it, its
       value before into a slot of the frame (back from there after the
       call) */
    stack_adjust = -stack_adjust & (salign - 1);
    if (salign > 16) {
        loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8);
        rsp_slot = loc;
        gen_modrm64(0x89, TREG_RSP, VT_LOCAL, NULL, rsp_slot); /* mov %rsp, slot */
        if (salign <= 128)
            o(0xe48348), g(-salign); /* and $-salign, %rsp */
        else
            oad(0xe48148, -salign);
    }
    for (i = k = 0; i < nb_args;) {
        mode = classify_x86_64_arg(&vtop[-i].type, NULL, &size, &align, &reg_count);
        if (size) {
            if (!onstack[i + k]) {
                ++i;
                continue;
            }
            /* Possibly adjust stack to align SSE boundary.  We're processing
               args from right to left while allocating happens left to right
               (stack grows down), so the adjustment needs to happen _after_
               an argument that requires it (pecc: stack_adjust bytes,
               up to its alignment's less 8).  */
            for (; stack_adjust > 0; stack_adjust -= 8) {
                o(0x50); /* push %rax; aka sub $8,%rsp */
                args_size += 8;
            }
            stack_adjust = (onstack[i + k] - 1) * 8;
        }

        vrotb(i+1);

        switch (vtop->type.t & VT_BTYPE) {
            case VT_VECTOR: /* pecc: x86_64-vgen.c */
            case VT_STRUCT:
                /* allocate the necessary size on stack */
                o(0x48);
                oad(0xec81, size); /* sub $xxx, %rsp */
                /* generate structure store */
                r = get_reg(RC_INT);
                orex(1, r, 0, 0x89); /* mov %rsp, r */
                o(0xe0 + REG_VALUE(r));
                vset(&vtop->type, r | VT_LVAL, 0);
                vswap();
                if (pecc_opt_on(pecc_state, OPTI_IR)) {
                    /* pecc: the copy is movs (gen_struct_copy,
                       PECC_TARGET_NATIVE_STRUCT_COPY), no call: rsp
                       moves only by the constant above, so the IR's
                       lifter takes the function (PECC-IR.md IR.17) */
                    vstore();
                    break;
                }
                /* keep stack aligned for the memmove call */
                o(0x10ec8348); /* sub $16,%rsp */
                o(0xf0e48348); /* and $-16,%rsp */
                orex(0,r,0,0x50 + REG_VALUE(r)); /* push r (last %rsp) */
                o(0x08ec8348); /* sub $8,%rsp */
                vstore();
                o(0x08c48348); /* add $8,%rsp */
                o(0x5c);       /* pop %rsp */
                break;

            case VT_LDOUBLE:
                gv(RC_ST0);
                oad(0xec8148, size); /* sub $xxx, %rsp */
                o(0x7cdb); /* fstpt 0(%rsp) */
                g(0x24);
                g(0x00);
                break;

            case VT_FLOAT:
            case VT_DOUBLE:
                assert(mode == x86_64_mode_sse);
                r = gv(RC_FLOAT);
                o(0x50); /* push $rax */
                /* movq %xmmN, (%rsp) */
                orex(0, VT_CONST, REG_VALUE(r), 0xd60f66);
                o(0x04 + REG_VALUE(r)*8);
                o(0x24);
                break;

            case VT_QLONG:
                /* __int128: the high word, then the low one below it */
                r = gv(RC_INT);
                orex(0, vtop->r2, 0, 0x50 + REG_VALUE(vtop->r2)); /* push r2 */
                orex(0, r, 0, 0x50 + REG_VALUE(r));               /* push r */
                break;

            default:
                assert(mode == x86_64_mode_integer);
                /* simple type */
                /* XXX: implicit cast ? */
                r = gv(RC_INT);
                orex(0,r,0,0x50 + REG_VALUE(r)); /* push r */
                break;
        }
        args_size += size;

        vpop();
        --nb_args;
        k++;
    }

    if (pn) {
        /* (the register arguments' registers, from the last: the order
           they are loaded in below) */
        for (i = 0; i < nb_args_all; i++)
            if (!onstack[i])
                pn_r[npnl][0] = pn_r[i][0], pn_r[npnl++][1] = pn_r[i][1];
    }
    pecc_free(onstack);

    /* then, we prepare register passing arguments.
       Note that we cannot set RDX and RCX in this loop because gv()
       may break these temporary registers. Let's use R10 and R11
       instead of them */
    assert(gen_reg <= nregs);
    assert(sse_reg <= 8);
    nb_kept = 0;
    for (i = 0; i < nb_args; i++) {
        mode = classify_x86_64_arg(&vtop->type, &type, &size, &align, &reg_count);
        if (size == 0) continue;
        if (X86_64_MIXED(mode)) {
            /* pecc: a struct in a general and an xmm register:
               the first eightbyte from a copy of its lvalue, then the
               second from it (gfunc_return's order); the xmm part goes to
               its register and leaves the value stack, the general one
               goes on as an integer argument below */
            CType st = vtop->type, pt;
            int lo_sse = mode == x86_64_mode_sse_int;
            vdup();
            x86_64_part(&st, mode, 0, &pt);
            vtop->type = pt;
            gv(lo_sse ? RC_XMM0 << (sse_reg - 1) : RC_INT);
            vswap();
            incr_offset(8);
            x86_64_part(&st, mode, 1, &pt);
            vtop->type = pt;
            gv(lo_sse ? RC_INT : RC_XMM0 << (sse_reg - 1));
            if (lo_sse)
                vswap();
            vtop--;
            --sse_reg;
            mode = x86_64_mode_integer;
            reg_count = 1;
        } else
        /* Alter stack entry type so that gv() knows how to treat it
           (pecc: a volatile lvalue stays volatile, which load()
           notes for the IR) */
        {
            int vq = vtop->type.t & VT_VOLATILE;
            vtop->type = type;
            if (vtop->r & VT_LVAL)
                vtop->type.t |= vq;
        }
        if (mode == x86_64_mode_sse) {
            if (reg_count == 2) {
                sse_reg -= 2;
                gv(RC_FRET); /* Use pair load into xmm0 & xmm1 */
                if (sse_reg) { /* avoid redundant movaps %xmm0, %xmm0 */
                    /* movaps %xmm1, %xmmN */
                    orex(0, 1, sse_reg + 1, 0x280f);
                    o(0xc1 + ((sse_reg+1) << 3));
                    /* movaps %xmm0, %xmmN */
                    orex(0, 0, sse_reg, 0x280f);
                    o(0xc0 + (sse_reg << 3));
                }
            } else {
                assert(reg_count == 1);
                --sse_reg;
                if (size > 16)
                    ymm_arg |= 1 << sse_reg; /* (a ymm register: ir_call_ymm) */
                if (size > 32)
                    ymm_arg |= 0x10000 << sse_reg; /* (a zmm one) */
                /* Load directly to register */
                gv(RC_XMM0 << sse_reg);
            }
        } else if (mode == x86_64_mode_integer) {
            /* simple type */
            /* XXX: implicit cast ? */
            int d;
            gen_reg -= reg_count;
            if (pn) {
                /* pecc: preserve_none: to a slot of its own (each
                   eightbyte), into its register at the end */
                for (k = 0; k < reg_count; k++) {
                    loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8);
                    ir_frame_scalar(loc, NULL);
                    r = k ? vtop->r2 : gv(RC_INT);
                    gen_modrm64(0x89, r, VT_LOCAL, NULL, loc); /* mov r, slot */
                    pn_dst[pn_n] = pn_r[i][k], pn_slot[pn_n++] = loc;
                }
                vtop--;
                continue;
            }
            if (x86_wide) {
                /* pecc, OPTI_REGS: the argument registers are
                   expression registers too, so each argument goes to its
                   own (rdx and rcx too, no r10 and r11 in between) and
                   stays on the value stack in it until the call, below the
                   arguments still to come (gfunc_arg_keep, x86_64-opt.c) */
                d = arg_regs[gen_reg];
                r = gv(reg_count == 2 ? RC_INT : reg_classes[d] & ~RC_INT);
                nb_kept += gfunc_arg_keep(r, d, reg_count == 2
                    ? arg_regs[gen_reg + 1] : -1, nb_args - 1 - i,
                    kept + nb_kept);
                continue;
            }
            r = gv(RC_INT);
            d = arg_prepare_reg(gen_reg);
            orex(1,d,r,0x89); /* mov */
            o(0xc0 + REG_VALUE(r) * 8 + REG_VALUE(d));
            if (reg_count == 2) {
                d = arg_prepare_reg(gen_reg+1);
                orex(1,d,vtop->r2,0x89); /* mov */
                o(0xc0 + REG_VALUE(vtop->r2) * 8 + REG_VALUE(d));
            }
        }
        vtop--;
    }
    assert(gen_reg == 0);
    assert(sse_reg == 0);
    if (nb_kept)
        gfunc_arg_kept(kept, nb_kept);

    /* Copy R10 and R11 into RDX and RCX, respectively */
    if (nb_reg_args > 2 && !x86_wide && !pn) {
        o(0xd2894c); /* mov %r10, %rdx */
        if (nb_reg_args > 3) {
            o(0xd9894c); /* mov %r11, %rcx */
        }
    }

    if (vtop->type.ref->f.func_type != FUNC_NEW) /* implies FUNC_OLD or FUNC_ELLIPSIS */
        oad(0xb8, nb_sse_args < 8 ? nb_sse_args : 8); /* mov nb_sse_args, %eax */
    direct = (vtop->r & (VT_VALMASK | VT_LVAL)) == VT_CONST && (vtop->r & VT_SYM)
        && (vtop->c.i - 4) == (int)(vtop->c.i - 4);
    if (tail) {
        /* pecc: musttail: the canary checked, the callee into
           r11 (preserve_none: r10, r11 may be an argument's), the
           arguments into their registers, the saved registers back, the
           frame gone, a jump */
        int fr = pn ? TREG_R10 : TREG_R11;
        ssp_tail_site();
        if (!direct)
            load(fr, vtop);
        for (k = 0; k < pn_n; k++)
            gen_modrm64(0x8b, pn_dst[k], VT_LOCAL, NULL, pn_slot[k]); /* mov slot, reg */
#ifdef PECC_REGVARS
        if (!gfunc_pn)
            rv_epilog();
#endif
        if (vec_ymm && !ymm_arg)
            o(0x77f8c5); /* vzeroupper */
        o(0xc9); /* leave */
        if (direct) {
            greloca(cur_text_section, vtop->sym, ind + 1, R_X86_64_PLT32, (int)(vtop->c.i - 4));
            oad(0xe9, 0); /* jmp f */
        } else {
            o(0x41), o(0xff), o(0xe0 + REG_VALUE(fr)); /* jmp *fr */
        }
        ir_call_note(ind, nb_reg_args, nb_sse_args, 0, gfunc_retmask(&vtop->type.ref->type),
                     direct ? vtop->sym->c : 0);
        ir_call_conv(ind, IR_CONV_TAIL | (pn ? IR_CONV_PN : 0), pn_mask);
        ir_call_ymm(ind, ymm_arg | gfunc_ret_vbits(&vtop->type.ref->type));
        vtop--;
        pecc_free(pn_r);
        return;
    }
    if (pn) {
        /* pecc: preserve_none: the register variables in rbx and
           r12-r15 to slots (the callee keeps no register), the callee
           into r10, then the arguments into their registers */
#ifdef PECC_REGVARS
        rv_pn_save(1);
#endif
        if (!direct)
            load(TREG_R10, vtop);
        for (k = 0; k < pn_n; k++)
            gen_modrm64(0x8b, pn_dst[k], VT_LOCAL, NULL, pn_slot[k]); /* mov slot, reg */
    }
    /* (not when an argument is in a ymm register: the upper halves are
       the callee's, as gcc has it) */
    if (vec_ymm && !ymm_arg)
        o(0x77f8c5); /* vzeroupper (pecc: after 256-bit code, x86_64-vgen.c) */
#ifdef PECC_REGVARS
    rv_fsave(1); /* pecc: xmm8-xmm15 kept across the call (OPTI_FPREGS) */
#endif
    if (pn && !direct)
        o(0x41), o(0xff), o(0xd2); /* call *%r10 */
    else
        gcall_or_jmp(0);
    /* OPTI_IR: the argument registers this call reads, and its target
       (the symbol of its relocation, 0 for a call through a register:
       -fopt-check holds the lifter's call to it) */
    ir_call_note(ind, nb_reg_args, nb_sse_args, vtop->type.ref->f.func_type != FUNC_NEW,
                 /* (a prototype's: a helper is called as int f(), its
                    result read where it is, __floatundidf's in xmm0) */
                 vtop->type.ref->f.func_type == FUNC_OLD ? 15 : gfunc_retmask(&vtop->type.ref->type),
                 direct ? vtop->sym->c : 0);
    if (pn)
        ir_call_conv(ind, IR_CONV_PN, pn_mask);
    ir_call_ymm(ind, ymm_arg | gfunc_ret_vbits(&vtop->type.ref->type));
#ifdef PECC_REGVARS
    rv_fsave(0);
    if (pn)
        rv_pn_save(0);
#endif
    if (rsp_slot)
        gen_modrm64(0x8b, TREG_RSP, VT_LOCAL, NULL, rsp_slot); /* mov slot, %rsp */
    else if (args_size)
        gadd_sp(args_size);
    vtop--;
    pecc_free(pn_r);
}

#define FUNC_PROLOG_SIZE 11

/* pecc: where a stack parameter of the given alignment is, from
   addr on (offsets from rbp): the area begins at rbp + 16, which the
   caller aligned to the greatest of them (gfunc_call) */
#define STACK_ARG_AT(addr, align) ((((addr) - 16 + (align) - 1) & -(align)) + 16)

static void push_arg_reg(int i) {
    loc = (ir_frame_note(loc - (8), loc), loc - (8));
    gen_modrm64(0x89, arg_regs[i], VT_LOCAL, NULL, loc);
}

/* pecc: the xmm registers the current function's parameters arrive
   in (the IR's lifter: xl_entry_undef); of them, those whose parameters
   are ymm registers (a mask) */
static int gfunc_nsse, gfunc_ymm;

/* generate function prolog of type 't' */
void gfunc_prolog(Sym *func_sym)
{
    CType *func_type = &func_sym->type;
    X86_64_Mode mode, ret_mode;
    int i, addr, align, size, reg_count, pc_def;
    PNState pst = { 0, 6, 8, 0 };
    int param_addr = 0, reg_param_index, sse_param_index;
    int pin = 0, pr[2] = { -1, -1 };
    Sym *sym;
    CType *type;

    sym = func_type->ref;
    addr = PTR_SIZE * 2;
    loc = 0;
    ind += FUNC_PROLOG_SIZE;
    func_sub_sp_offset = ind;
    /* pecc: -fstack-protector: whether the function gets a canary
       is known at its end; until then 5 bytes are kept for a jump to the
       canary's store, made after the epilogue (ssp_tail) */
    ssp_func = func_sym, ssp_slot = 0, ssp_has = 0;
    if (pecc_state->ssp && !func_sym->type.ref->f.func_nossp
        && (pecc_state->ssp != SSP_EXPLICIT || func_sym->type.ref->f.func_ssp)) {
        ssp_jmp = ind;
        ssp_slot = 1; /* allocated below */
        ind += 5;
    }
    func_ret_sub = 0;
    ret_mode = classify_x86_64_arg(&func_vt, NULL, &size, &align, &reg_count);
    /* pecc: preserve_none: its parameters in pn_regs, no register
       saved (rv_prolog, the IR's lowering) */
    gfunc_pn = func_type->ref->f.func_call == FUNC_PRESERVE_NONE;
    gfunc_pn_mask = 0;
    ssp_ntail = 0, ssp_force = 0;
    if (gfunc_pn && (func_var || func_type->ref->f.func_type == FUNC_OLD))
        pecc_error("a preserve_none function variadic or unprototyped");
    if (gfunc_pn && ret_mode == x86_64_mode_memory)
        pecc_error("a preserve_none function with a result returned in memory");
    opt_regs_begin(); /* pecc: this function's registers */
#ifdef PECC_REGVARS
    rv_arrive(0, -1); /* pecc: no parameter yet (OPTI_LEAFREGS) */
#endif
    opt_inplace_begin(); /* pecc: nothing noted yet */

    if (func_var) {
        int seen_reg_num, seen_sse_num, seen_stack_size;
        seen_reg_num = ret_mode == x86_64_mode_memory;
        seen_sse_num = 0;
        /* frame pointer and return address */
        seen_stack_size = PTR_SIZE * 2;
        /* count the number of seen parameters */
        sym = func_type->ref;
        while ((sym = sym->next) != NULL) {
            type = &sym->type;
            mode = classify_x86_64_arg(type, NULL, &size, &align, &reg_count);
            switch (mode) {
            default:
            stack_arg:
                seen_stack_size = STACK_ARG_AT(seen_stack_size, align) + size;
                break;

            case x86_64_mode_integer:
                if (seen_reg_num + reg_count > REGN)
                    goto stack_arg;
                seen_reg_num += reg_count;
                break;

            case x86_64_mode_sse:
                if (seen_sse_num + reg_count > 8)
                    goto stack_arg;
                seen_sse_num += reg_count;
                break;

            case x86_64_mode_int_sse:
            case x86_64_mode_sse_int:
                if (seen_reg_num >= REGN || seen_sse_num >= 8)
                    goto stack_arg;
                seen_reg_num++, seen_sse_num++;
                break;
            }
        }

        loc = (ir_frame_note(loc - (24), loc), loc - (24));
        /* movl $0x????????, -0x18(%rbp) */
        o(0xe845c7);
        gen_le32(seen_reg_num * 8);
        /* movl $0x????????, -0x14(%rbp) */
        o(0xec45c7);
        gen_le32(seen_sse_num * 16 + 48);
        /* leaq $0x????????, %r11 */
        o(0x9d8d4c);
        gen_le32(seen_stack_size);
        /* movq %r11, -0x10(%rbp) */
        o(0xf05d894c);
        /* leaq $-200(%rbp), %r11 */
        o(0x9d8d4c);
        gen_le32(-176 - 24);
        /* movq %r11, -0x8(%rbp) */
        o(0xf85d894c);

        /* save all register passing arguments (pecc: each xmm
           register whole, as gcc does: a vector of 16 bytes, or a struct
           of one, is read from one slot by va_arg) */
        for (i = 0; i < 8; i++) {
            loc = (ir_frame_note(loc - (16), loc), loc - (16));
            if (!pecc_state->nosse) {
                /* movups */
                gen_modrm32(0x110f, 7 - i, VT_LOCAL, NULL, loc);
            } else {
                /* movq $0, loc+8(%rbp) */
                o(0x85c748);
                gen_le32(loc + 8);
                gen_le32(0);
            }
        }
        for (i = 0; i < REGN; i++) {
            push_arg_reg(REGN-1-i);
        }
    }

    sym = func_type->ref;
    reg_param_index = 0;
    /* (OPTI_IRBORROW: a function of Personal C, its definition's lines a
       .pc's or .ph's, not a C header's whose restrict is only a promise) */
    memset(ir_pc_borrow, 0, sizeof ir_pc_borrow);
    {
        const char *fn = file ? file->filename : "";
        size_t fl = strlen(fn);
        pc_def = fl > 3 && (!strcmp(fn + fl - 3, ".pc") || !strcmp(fn + fl - 3, ".ph"));
    }
    sse_param_index = 0;
    gfunc_ymm = 0;

    /* if the function returns a structure, then add an
       implicit pointer parameter */
    if (ret_mode == x86_64_mode_memory) {
        push_arg_reg(reg_param_index);
        func_vc = loc;
        reg_param_index++;
    }
    /* define parameters */
    while ((sym = sym->next) != NULL) {
        CType rt;
        type = &sym->type;
        mode = classify_x86_64_arg(type, &rt, &size, &align, &reg_count);
        if (gfunc_pn) {
            /* pecc: preserve_none's registers (pn_assign) */
            pin = pn_assign(&pst, type, pr);
            for (i = 0; i < 2; i++)
                if (pr[i] >= 0)
                    gfunc_pn_mask |= 1u << pr[i];
        }
        switch (mode) {
        case x86_64_mode_sse:
            if (pecc_state->nosse)
                pecc_error("SSE disabled but floating point arguments used");
            if ((rt.t & VT_BTYPE) == VT_VECTOR && sse_param_index < 8) {
                /* pecc: a vector in one xmm register (x86_64-vgen.c),
                   or a struct of one */
                SValue sv;
                loc = (ir_frame_note((loc - size) & -(align > 16 ? 16 : align), loc), (loc - size) & -(align > 16 ? 16 : align));
                param_addr = loc;
                sv.type = rt, sv.r = VT_LOCAL | VT_LVAL, sv.c.i = loc, sv.sym = NULL;
                store(TREG_XMM0 + sse_param_index, &sv);
                if (size > 16)
                    gfunc_ymm |= (size > 32 ? 0x10001 : 1) << sse_param_index;
                ++sse_param_index;
            } else if (sse_param_index + reg_count <= 8) {
                /* save arguments passed by register */
                loc = (ir_frame_note(loc - (reg_count * 8), loc), loc - (reg_count * 8)); ir_frame_scalar(loc, type);
                param_addr = loc;
#ifdef PECC_REGVARS
                if (reg_count == 1) /* pecc: where it arrives (OPTI_FPREGS) */
                    rv_arrive(param_addr, TREG_XMM0 + sse_param_index);
#endif
                for (i = 0; i < reg_count; ++i) {
                    gen_modrm32(0xd60f66, sse_param_index, VT_LOCAL, NULL, param_addr + i*8);
                    ++sse_param_index;
                }
            } else {
                addr = STACK_ARG_AT(addr, align);
                param_addr = addr;
                addr += size;
            }
            break;

        case x86_64_mode_memory:
        case x86_64_mode_x87:
            addr = STACK_ARG_AT(addr, align);
            param_addr = addr;
            addr += size;
            break;

        case x86_64_mode_integer: {
            if (gfunc_pn ? pin : reg_param_index + reg_count <= REGN) {
                /* save arguments passed by register */
                loc = (ir_frame_note(loc - (reg_count * 8), loc), loc - (reg_count * 8)); ir_frame_scalar(loc, type);
                param_addr = loc;
#ifdef PECC_REGVARS
                if (reg_count == 1) /* pecc: where it arrives (OPTI_LEAFREGS) */
                    rv_arrive(param_addr, gfunc_pn ? pr[0] : arg_regs[reg_param_index]);
#endif
                if (pc_def && reg_count == 1 && !gfunc_pn && (type->t & VT_BTYPE) == VT_PTR
                    && arg_regs[reg_param_index] < 16)
                    ir_pc_borrow[arg_regs[reg_param_index]] = !(type->t & VT_RESTRICT) ? 3
                        : (pointed_type(type)->t & VT_CONSTANT) ? 1 : 2;
                for (i = 0; i < reg_count; ++i) {
                    gen_modrm64(0x89, gfunc_pn ? pr[i] : arg_regs[reg_param_index], VT_LOCAL, NULL, param_addr + i*8);
                    ++reg_param_index;
                }
            } else {
                addr = STACK_ARG_AT(addr, align);
                param_addr = addr;
                addr += size;
            }
            break;
        }

        case x86_64_mode_int_sse:
        case x86_64_mode_sse_int:
            /* pecc: a struct in a general and an xmm register, both
               or none: each eightbyte into its half of the slot */
            if (gfunc_pn ? pin : reg_param_index < REGN && sse_param_index < 8) {
                int lo_sse = mode == x86_64_mode_sse_int;
                loc = (ir_frame_note(loc - 16, loc), loc - 16);
                param_addr = loc;
                gen_modrm64(0x89, gfunc_pn ? pr[0] : arg_regs[reg_param_index], VT_LOCAL, NULL, param_addr + (lo_sse ? 8 : 0));
                reg_param_index++;
                gen_modrm32(0xd60f66, sse_param_index++, VT_LOCAL, NULL, param_addr + (lo_sse ? 0 : 8));
            } else {
                addr = STACK_ARG_AT(addr, align);
                param_addr = addr;
                addr += size;
            }
            break;
        default: break; /* nothing to be done for x86_64_mode_none */
        }
        gfunc_set_param(sym, param_addr, 0);
    }
    gfunc_nsse = sse_param_index;
    /* pecc: the canary's slot, above every local of the body (an
       overflow of one reaches it before the saved rbp and the return
       address) */
    if (ssp_slot) {
        loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8);
        ssp_slot = loc;
    }

#ifdef PECC_REGVARS
    rv_prolog_end = ind; /* pecc: OPTI_LEAFREGS (rv_prolog) */
#endif
}

/* pecc: -fstack-protector. mov guard, r: the canary from %fs:0x28
   (the thread's TCB: -mstack-protector-guard=tls, gcc's place) or from
   __stack_chk_guard (=global), through the GOT as pecc reaches every
   extern object */
static void ssp_guard_load(int r)
{
    if (pecc_state->ssp_global) {
        orex(1, 0, r, 0x8b);
        o(0x05 + REG_VALUE(r) * 8); /* mov xx@GOTPCREL(%rip), r */
        gen_gotpcrel(r, external_helper_sym(TOK___stack_chk_guard), 0);
        orex(1, r, r, 0x8b);
        g(REG_VALUE(r) * 9); /* mov (r), r */
    } else {
        o(0x64); /* fs */
        orex(1, 0, r, 0x8b);
        o(0x04 + REG_VALUE(r) * 8); /* mov 0x28, r */
        o(0x25);
        gen_le32(0x28);
    }
}

/* pecc: musttail (gfunc_call): before the jump, as before the
   epilogue, the slot compared with the guard (r11: no argument of a
   function with the psABI's convention; preserve_none's are loaded after
   it), jne to ssp_tail's call; where the function gets no canary
   (known at its end: ssp_check) its bytes become nops */
static void ssp_tail_site(void)
{
    struct ssp_site *s;
    int at;

    if (!ssp_slot || nocode_wanted)
        return;
    if (ssp_ntail >= ssp_asites) {
        ssp_asites = ssp_asites ? 2 * ssp_asites : 8;
        ssp_sites = pecc_realloc(ssp_sites, ssp_asites * sizeof *ssp_sites);
    }
    s = &ssp_sites[ssp_ntail++];
    s->lo = ind;
    ssp_guard_load(TREG_R11);
    at = ind;
    gen_modrm64(0x33, TREG_R11, VT_LOCAL, NULL, ssp_slot); /* xor slot(%rbp), %r11 */
    ir_vol_note(at, ind);
    o(0x850f); /* jne fail */
    s->jne = ind;
    gen_le32(0);
    s->hi = ind;
    if (pecc_state->ssp_global)
        ssp_force = 1; /* (the GOT's relocation stays: the canary) */
}

/* ssp_check() of a function without a canary: each musttail jump's check
   nops (the IR's lifter skips them), its volatile note dropped */
static void ssp_tail_nops(void)
{
    static const unsigned char nop[8][8] = {
        { 0x90 }, { 0x66, 0x90 }, { 0x0f, 0x1f, 0x00 }, { 0x0f, 0x1f, 0x40, 0x00 },
        { 0x0f, 0x1f, 0x44, 0x00, 0x00 }, { 0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00 },
        { 0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00 },
        { 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 } };
    int i, k, p, n;

    for (i = 0; i < ssp_ntail; i++) {
        struct ssp_site *s = &ssp_sites[i];
        for (p = s->lo; p < s->hi; p += n) {
            n = s->hi - p < 8 ? s->hi - p : 8;
            memcpy(cur_text_section->data + p, nop[n - 1], n);
        }
        for (k = 0; k < ir_nvols; k++)
            if (ir_vols[k].sec == cur_text_section && ir_vols[k].lo >= s->lo && ir_vols[k].hi <= s->hi)
                ir_vols[k].sec = NULL;
    }
}

/* gfunc_epilog(), before the registers come back and leave: compare the
   slot with the guard (in r11: rax and rdx hold the return value), jump to
   ssp_tail()'s call of __stack_chk_fail when they differ. Returns where
   that jump's offset goes; 0 for a function without a canary, whose 5
   bytes after the prologue become a nop (through g(), as the prologue is
   written: the section may not hold them yet) */
static int ssp_check(void)
{
    int fail, saved_ind;

    if (!ssp_slot)
        return 0;
    if (!ssp_protect(ssp_func) && !ssp_force) {
        saved_ind = ind;
        ind = ssp_jmp;
        o(0x441f0f), g(0), g(0); /* nopl 0(%rax,%rax) */
        ind = saved_ind;
        ssp_tail_nops();
        return 0;
    }
    ssp_guard_load(TREG_R11);
    {
        /* (OPTI_IR: the slot stays memory, read here as written: what an
           overflow reaches) */
        int at = ind;
        gen_modrm64(0x33, TREG_R11, VT_LOCAL, NULL, ssp_slot); /* xor slot(%rbp), %r11 */
        ir_vol_note(at, ind);
    }
    o(0x850f); /* jne */
    fail = ind;
    gen_le32(0);
    return fail;
}

/* gfunc_epilog(), after ret: the call of __stack_chk_fail (which does not
   return; on the frame's own stack), then the canary's store, which the
   prologue's 5 bytes jump to and which jumps back: the guard into the
   slot, rax cleared */
static void ssp_tail(int fail)
{
    int store, saved_ind, i, gr;

    write32le(cur_text_section->data + fail, ind - fail - 4);
    for (i = 0; i < ssp_ntail; i++) /* (and each musttail jump's check) */
        write32le(cur_text_section->data + ssp_sites[i].jne, ind - ssp_sites[i].jne - 4);
    /* rsp from rbp, which nothing in memory gave back yet (a VLA's
       overflow may have reached the slot rsp was restored from) */
    o(0xec8948); /* mov %rbp, %rsp */
    oad(0xe8, 0); /* call __stack_chk_fail */
    greloca(cur_text_section, external_helper_sym(TOK___stack_chk_fail),
            ind - 4, R_X86_64_PLT32, -4);
    {
        /* OPTI_IR: it takes no argument, gives no result and does not
           return. Without the note the IR's call read every argument
           register, so whatever those held at each return (parameters
           not used, values of the body) lived to here in registers and
           slots of their own, and it went on into the store below, which
           jumps back to the body: the whole function was a loop, its
           uses all counted as a loop's (the allocator's XA_LOOPU) */
        int n = ir_ncalls;
        ir_call_note(ind, 0, 0, 0, 0, external_helper_sym(TOK___stack_chk_fail)->c);
        if (ir_ncalls > n)
            ir_calls[n].noret = 1;
    }
    store = ind;
    /* (preserve_none: through r10, rax may hold a parameter) */
    gr = gfunc_pn ? TREG_R10 : TREG_RAX;
    ssp_guard_load(gr);
    {
        int at = ind;
        gen_modrm64(0x89, gr, VT_LOCAL, NULL, ssp_slot); /* mov %rax (r10), slot(%rbp) */
        ir_vol_note(at, ind); /* (OPTI_IR: as ssp_check's read) */
    }
    if (gfunc_pn)
        o(0xd2314d); /* xor %r10, %r10 */
    else
        o(0xc031); /* xor %eax, %eax */
    gjmp_addr(ssp_jmp + 5);
    saved_ind = ind;
    ind = ssp_jmp;
    oad(0xe9, store - ssp_jmp - 5); /* jmp store */
    ind = saved_ind;
}

/* generate function epilog */
void gfunc_epilog(void)
{
    int v, saved_ind, ssp_fail;

    ssp_fail = ssp_check(); /* pecc: -fstack-protector */
#ifdef PECC_REGVARS
    rv_epilog(); /* pecc: the registers saved (OPTI_REGVARS) */
#endif
    /* (not when the result is in ymm0) */
    if (vec_ymm && !gfunc_ret_ymm(&func_vt))
        o(0x77f8c5); /* vzeroupper (pecc: after 256-bit code, x86_64-vgen.c) */
    o(0xc9); /* leave */
    if (func_ret_sub == 0) {
        o(0xc3); /* ret */
    } else {
        o(0xc2); /* ret n */
        g(func_ret_sub);
        g(func_ret_sub >> 8);
    }
    if (ssp_fail)
        ssp_tail(ssp_fail);
    opt_regs_end();
    /* align local size to word & save local variables */
    v = (-loc + 15) & -16;
    saved_ind = ind;
    ind = func_sub_sp_offset - FUNC_PROLOG_SIZE;
    o(0xe5894855);  /* push %rbp, mov %rsp, %rbp */
    o(0xec8148);  /* sub rsp, stacksize */
    gen_le32(v);
    ind = saved_ind;
}

ST_FUNC void gen_fill_nops(int bytes)
{
    while (bytes--)
      g(0x90);
}

/* generate a jump to a label */
int gjmp(int t)
{
    return gjmp2(0xe9, t);
}

/* generate a jump to a fixed address */
void gjmp_addr(int a)
{
    int r;
    r = a - ind - 2;
    if (r == (signed char)r) {
        g(0xeb);
        g(r);
    } else {
        oad(0xe9, a - ind - 5);
    }
}

ST_FUNC int gjmp_append(int n, int t)
{
    void *p;
    /* insert vtop->c jump list in t */
    if (n) {
        uint32_t n1 = n, n2;
        while ((n2 = read32le(p = cur_text_section->data + n1)))
            n1 = n2;
        write32le(p, t);
        t = n;
    }
    return t;
}

ST_FUNC int gjmp_cond(int op, int t)
{
        if (op & 0x100)
          {
            /* This was a float compare.  If the parity flag is set
               the result was unordered.  For anything except != this
               means false and we don't jump (anding both conditions).
               For != this means true (oring both).
               Take care about inverting the test.  We need to jump
               to our target if the result was unordered and test wasn't NE,
               otherwise if unordered we don't want to jump.  */
            int v = vtop->cmp_r;
            op &= ~0x100;
            if (op ^ v ^ (v != TOK_NE))
              o(0x067a);  /* jp +6 */
            else
              {
                g(0x0f);
                t = gjmp2(0x8a, t); /* jp t */
              }
          }
        g(0x0f);
        t = gjmp2(op - 16, t);
        return t;
}

/* generate an integer binary operation */
void gen_opi(int op)
{
    int r, fr, opc, c;
    int ll, uu, cc;
    int s; /* pecc: where the operation begins (opt_op_note) */

    ll = is64_type(vtop[-1].type.t);
    uu = (vtop[-1].type.t & VT_UNSIGNED) != 0;
    cc = (vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;

    /* pecc: (x >> c) | (x << (w - c)) as a rotate (OPTI_ROTATE) */
    if ((op == '|' || op == '^' || op == '+') && opt_rotate(ll))
        return;

    switch (op) {
    case '+':
    case TOK_ADDC1: /* add with carry generation */
        opc = 0;
    gen_op8:
        if (cc && (!ll || (int)vtop->c.i == vtop->c.i)) {
            /* constant case */
            vswap();
            r = gv(RC_INT);
            vswap();
            c = vtop->c.i;
            s = ind;
            if (opc == 7 && c == 0 && opt_test_zero(ll, r)) {
                /* test r, r (pecc, OPTI_REGS) */
            } else if (c == (signed char)c) {
                /* XXX: generate inc and dec for smaller code ? */
                orex(ll, r, 0, 0x83);
                o(0xc0 | (opc << 3) | REG_VALUE(r));
                g(c);
            } else {
                orex(ll, r, 0, 0x81);
                oad(0xc0 | (opc << 3) | REG_VALUE(r), c);
            }
            if (op == '+' || op == '-' || op == '&' || op == '^' || op == '|')
                opt_op_note(s, r, ll, OPK_ALU_IMM, opc, -1, c); /* pecc */
            else if (op >= TOK_ULT && op <= TOK_GT)
                opt_cmp_note(s, r, ll, op, vtop->c.i); /* pecc, OPTI_CHECKS */
        } else {
#ifdef PECC_REGVARS
            if ((fr = rv_operand(ll)) >= 0) {
                /* pecc: a register variable as the operand */
                vswap();
                r = gv(RC_INT);
                vswap();
            } else if ((op == '+' || op == '-' || op == '&' || op == '^' || op == '|')
                       && opt_inplace_order(ll, &r, &fr)) {
                /* pecc: a register variable loaded last (OPTI_INPLACE) */
            } else
#endif
            {
            gv2(RC_INT, RC_INT);
            r = vtop[-1].r;
            fr = vtop[0].r;
            }
            s = ind;
            orex(ll, r, fr, (opc << 3) | 0x01);
            o(0xc0 + REG_VALUE(r) + REG_VALUE(fr) * 8);
            if (op == '+' || op == '-' || op == '&' || op == '^' || op == '|')
                opt_op_note(s, r, ll, OPK_ALU_REG, opc, fr, 0); /* pecc */
        }
        vtop--;
        if (op >= TOK_ULT && op <= TOK_GT)
            vset_VT_CMP(op);
        break;
    case '-':
    case TOK_SUBC1: /* sub with carry generation */
        opc = 5;
        goto gen_op8;
    case TOK_ADDC2: /* add with carry use */
        opc = 2;
        goto gen_op8;
    case TOK_SUBC2: /* sub with carry use */
        opc = 3;
        goto gen_op8;
    case '&':
        opc = 4;
        goto gen_op8;
    case '^':
        opc = 6;
        goto gen_op8;
    case '|':
        opc = 1;
        goto gen_op8;
    case '*':
#ifdef PECC_REGVARS
        if ((fr = rv_operand(ll)) >= 0) {
            /* pecc: a register variable as the operand */
            vswap();
            r = gv(RC_INT);
            vswap();
        } else if (opt_inplace_order(ll, &r, &fr)) {
            /* pecc: a register variable loaded last (OPTI_INPLACE) */
        } else
#endif
        {
        gv2(RC_INT, RC_INT);
        r = vtop[-1].r;
        fr = vtop[0].r;
        }
        s = ind;
        orex(ll, fr, r, 0xaf0f); /* imul fr, r */
        o(0xc0 + REG_VALUE(fr) + REG_VALUE(r) * 8);
        opt_op_note(s, r, ll, OPK_IMUL, 0, fr, 0); /* pecc */
        vtop--;
        break;
    case TOK_SHL:
        opc = 4;
        goto gen_shift;
    case TOK_SHR:
        opc = 5;
        goto gen_shift;
    case TOK_SAR:
        opc = 7;
    gen_shift:
        opc = 0xc0 | (opc << 3);
        if (cc) {
            /* constant case */
            vswap();
            r = gv(RC_INT);
            vswap();
            s = ind;
            orex(ll, r, 0, 0xc1); /* shl/shr/sar $xxx, r */
            o(opc | REG_VALUE(r));
            g(vtop->c.i & (ll ? 63 : 31));
            /* pecc: the count as given (OPTI_ROTATE, OPTI_INPLACE) */
            opt_op_note(s, r, ll, OPK_SHIFT_IMM, (opc >> 3) & 7, -1, vtop->c.i);
        } else {
            /* we generate the shift in ecx */
            gv2(RC_INT, RC_RCX);
            r = vtop[-1].r;
            s = ind;
            orex(ll, r, 0, 0xd3); /* shl/shr/sar %cl, r */
            o(opc | REG_VALUE(r));
            opt_op_note(s, r, ll, OPK_SHIFT_CL, (opc >> 3) & 7, TREG_RCX, 0); /* pecc */
        }
        vtop--;
        break;
    case TOK_UMULL:
        /* __int128 (peccgen.c's gen_opq): unsigned 64 x 64 -> 128, mul:
           the pair rax (low), rdx (high) */
        gv2(RC_RAX, RC_RCX);
        /* (another value in rax, a copy's original: kept, mul writes it) */
        save_reg_upstack(TREG_RAX, 2);
        fr = vtop[0].r;
        vtop--;
        save_reg(TREG_RDX);
        orex(1, fr, 0, 0xf7);
        o(0xe0 + REG_VALUE(fr));            /* mul fr */
        vtop->r = TREG_RAX;
        vtop->r2 = TREG_RDX;
        vtop->type.t = VT_QLONG | VT_UNSIGNED;
        break;
    case TOK_UDIV:
    case TOK_UMOD:
        uu = 1;
        goto divmod;
    case '/':
    case '%':
    case TOK_PDIV:
        uu = 0;
    divmod:
        /* first operand must be in eax */
        /* XXX: need better constraint for second operand */
        gv2(RC_RAX, RC_RCX);
        r = vtop[-1].r;
        fr = vtop[0].r;
        vtop--;
        save_reg(TREG_RDX);
        orex(ll, 0, 0, uu ? 0xd231 : 0x99); /* xor %edx,%edx : cqto */
        orex(ll, fr, 0, 0xf7); /* div fr, %eax */
        o((uu ? 0xf0 : 0xf8) + REG_VALUE(fr));
        if (op == '%' || op == TOK_UMOD)
            r = TREG_RDX;
        else
            r = TREG_RAX;
        vtop->r = r;
        break;
    default:
        opc = 7;
        goto gen_op8;
    }
}

void gen_opl(int op)
{
    gen_opi(op);
}

/* generate a floating point operation 'v = t1 op t2' instruction. The
   two operands are guaranteed to have the same floating point type */
/* XXX: need to use ST1 too */
/* gen_opf(): the second operand (vtop) as gen_modrm32's r: its own, or a
   float register variable's xmm(8 + k) as a register operand (8 + k sets
   REX.B as r8-r15 would; OPTI_FPREGS) */
static int opf_rm(int *fc)
{
#ifdef PECC_REGVARS
    int reg;
    if (rv_regmask >> RV_FP0 && (reg = rv_reg_of(vtop)) >= RV_FP0) {
        *fc = 0;
        return 8 + reg - RV_FP0;
    }
#endif
    return vtop->r;
}

/* pecc: C library math and bit functions as instructions
   (peccgen.c's math_call; the results are libc's and pecc's runtime's):
   sqrt sqrtsd; fabs the sign bit cleared in an integer register; floor,
   ceil, trunc, rint, nearbyint roundsd (SSE4.1); round roundsd's
   truncation of x + copysign(0.49999999999999994, x) (exact: below 0.5
   the sum stays below 1, from 0.5 on it rounds up to the next whole
   number at a tie); copysign the bits in integer registers; fmin and fmax
   minsd/maxsd (y when x is NaN or they are equal), x where y is NaN
   (cmpordsd's mask); fma vfmadd231 (FMA3); lrint cvtsd2si (MXCSR's
   rounding); popcount and parity popcnt; clz lzcnt, else bsr; ctz
   tzcnt, else bsf; ffs tzcnt or bsf + 1, 0 for 0. long double stays a call. */
ST_FUNC int gen_mathf_has(int op, int bt)
{
    int fp = bt == VT_FLOAT || bt == VT_DOUBLE, in = bt == VT_INT || bt == VT_LLONG;
    if (fp && pecc_state->nosse)
        return 0;
    switch (op) {
    case MATHF_SQRT: case MATHF_FABS: case MATHF_COPYSIGN: case MATHF_FMIN: case MATHF_FMAX:
    case MATHF_LRINT:
        return fp;
    case MATHF_FLOOR: case MATHF_CEIL: case MATHF_TRUNC: case MATHF_ROUND: case MATHF_RINT:
    case MATHF_NEARBYINT:
        return fp && (vec_isa & ISA_SSE41);
    case MATHF_FMA:
        return fp && (vec_isa & ISA_FMA);
    case MATHF_POPCOUNT: case MATHF_PARITY:
        return in && (vec_isa & ISA_POPCNT);
    case MATHF_CLZ: case MATHF_CTZ: case MATHF_FFS:
        return in;
    case MATHF_BSWAP:
        return in || bt == VT_SHORT;
    case MATHF_CRC32:
        return in && (vec_isa & ISA_CRC32);
    case MATHF_TZCNT: case MATHF_LZCNT: case MATHF_ANDN: case MATHF_BLSR: case MATHF_BLSMSK:
    case MATHF_BLSI: case MATHF_BEXTR: case MATHF_BZHI: case MATHF_PDEP: case MATHF_PEXT:
        return in;
    case MATHF_MULX:
        return bt == VT_LLONG;
    case MATHF_ROL: case MATHF_ROR:
        return in || bt == VT_SHORT || bt == VT_BYTE;
    case MATHF_RDTSC: case MATHF_RDTSCP: case MATHF_RDPMC: case MATHF_PAUSE: case MATHF_XGETBV:
    case MATHF_XSETBV: case MATHF_XSAVE: case MATHF_XRSTOR: case MATHF_XSAVE64: case MATHF_XRSTOR64:
    case MATHF_FXSAVE: case MATHF_FXRSTOR: case MATHF_FXSAVE64: case MATHF_FXRSTOR64:
    case MATHF_RDFLAGS: case MATHF_WRFLAGS: case MATHF_PREFETCH:
        return 1;
    }
    return 0;
}

static void mf_rr(int ll, int b, int reg, int rm);

/* a VEX instruction on general registers (BMI's): c4, RXB and the map
   (2 0f38, 3 0f3a), W, vvvv and pp (0, 1 66, 2 f3, 3 f2), the opcode,
   ModRM of reg and rm (registers) */
static void mf_vex(int pp, int map, int w, int opc, int reg, int vvvv, int rm)
{
    g(0xc4);
    g((REX_BASE(reg) ^ 1) << 7 | 1 << 6 | (REX_BASE(rm) ^ 1) << 5 | map);
    g(w << 7 | ((vvvv & 15) ^ 15) << 3 | pp);
    g(opc);
    g(0xc0 | REG_VALUE(reg) << 3 | REG_VALUE(rm));
}

/* edx:eax (rdtsc's, rdpmc's, xgetbv's) as one 64-bit value in rax:
   shl $32, %rdx; or %rdx, %rax */
static void mf_edx_eax(void)
{
    o(0x20e2c148);
    o(0xd00948);
}

/* rdx the high half of rax (xsetbv's, xsave's mask): mov %rax, %rdx; shr $32, %rdx */
static void mf_rax_edx(void)
{
    o(0xc28948);
    o(0x20eac148);
}

/* the general-register intrinsics (x86gprintrin.h, peccgen.c's math_call):
   their instructions on the operands at vtop, the result in the first's
   place (a new value for those of none) */
static void gen_mathf_gpr(int op)
{
    int bt = vtop->type.t & VT_BTYPE, ll = bt == VT_LLONG, r, r2, i;

    switch (op) {
    case MATHF_TZCNT: case MATHF_LZCNT:
        gv(RC_INT);
        r = vtop->r;
        mf_rr(ll, op == MATHF_TZCNT ? 0xbc0ff3 : 0xbd0ff3, r, r);   /* tzcnt / lzcnt r, r */
        return;
    case MATHF_BLSR: case MATHF_BLSMSK: case MATHF_BLSI:
        gv(RC_INT);
        r = vtop->r;
        /* blsr / blsmsk / blsi r, r: VEX.0f38 f3 /1, /2, /3, vvvv the result */
        mf_vex(0, 2, ll, 0xf3, op == MATHF_BLSR ? 1 : op == MATHF_BLSMSK ? 2 : 3, r, r);
        return;
    case MATHF_ANDN: case MATHF_BEXTR: case MATHF_BZHI: case MATHF_PDEP: case MATHF_PEXT:
        gv2(RC_INT, RC_INT);
        r = vtop[-1].r, r2 = vtop->r;
        if (op == MATHF_ANDN)
            mf_vex(0, 2, ll, 0xf2, r, r, r2);           /* andn r2, r, r: ~r & r2 */
        else if (op == MATHF_BEXTR || op == MATHF_BZHI)
            mf_vex(0, 2, ll, op == MATHF_BEXTR ? 0xf7 : 0xf5, r, r2, r); /* bextr / bzhi r2, r, r */
        else
            mf_vex(op == MATHF_PDEP ? 3 : 2, 2, ll, 0xf5, r, r, r2);     /* pdep / pext r2, r, r */
        vpop();
        return;
    case MATHF_ROL: case MATHF_ROR:
        /* rol / ror: by a constant (its value as the instruction takes it:
           modulo 32, 64; then the width's rotation) or by %cl */
        bt = vtop[-1].type.t & VT_BTYPE, ll = bt == VT_LLONG;
        i = op == MATHF_ROR;
        if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
            int c = (int)(vtop->c.i & (ll ? 63 : 31));
            vpop();
            r = gv(RC_INT);
            orex1(ll, r, 0, bt == VT_BYTE ? 0xc0 : bt == VT_SHORT ? 0xc166 : 0xc1, bt == VT_BYTE);
            o(0xc0 | i << 3 | REG_VALUE(r));
            g(c);
            return;
        }
        gv2(RC_INT, RC_RCX);
        r = vtop[-1].r;
        orex1(ll, r, 0, bt == VT_BYTE ? 0xd2 : bt == VT_SHORT ? 0xd366 : 0xd3, bt == VT_BYTE);
        o(0xc0 | i << 3 | REG_VALUE(r));
        vpop();
        return;
    case MATHF_MULX:
        /* a in rdx, b in rax, p in rcx: mulx %rax, %rax, %rdx (the high
           half over a), mov %rdx, (%rcx); the low half the result */
        for (i = 0; i < 4; i++) {
            vrotb(3);
            gv(RC_RDX);
            vrott(3);
            gv2(RC_RAX, RC_RCX);
            if (vtop[-2].r == TREG_RDX && vtop[-1].r == TREG_RAX && vtop->r == TREG_RCX)
                break;
        }
        if (i == 4)
            pecc_internal_error("mulx: three registers");
        mf_vex(3, 2, 1, 0xf6, TREG_RDX, TREG_RAX, TREG_RAX);
        o(0x118948);                                    /* mov %rdx, (%rcx) */
        vpop();
        vpop();
        vtop->r = TREG_RAX;
        return;
    case MATHF_RDTSC: case MATHF_RDFLAGS:
        save_reg(TREG_RAX);
        if (op == MATHF_RDTSC) {
            save_reg(TREG_RDX);
            o(0x310f);                                  /* rdtsc */
            mf_edx_eax();
        } else
            o(0x589c);                                  /* pushf; pop %rax */
        vpushi(0);
        vtop->r = TREG_RAX;
        return;
    case MATHF_RDTSCP:
        /* rdtscp: the counter in edx:eax, the aux value in ecx, stored
           through the pointer after (the pointer kept elsewhere) */
        save_reg(TREG_RAX);
        save_reg(TREG_RCX);
        save_reg(TREG_RDX);
        o(0xf9010f);                                    /* rdtscp */
        mf_edx_eax();
        vpushi(0);
        vtop->type.t = VT_LLONG | VT_UNSIGNED;
        vtop->r = TREG_RAX;
        vpushi(0);
        vtop->type.t = VT_INT | VT_UNSIGNED;
        vtop->r = TREG_RCX;
        vrotb(3);
        indir();
        vswap();
        vstore();
        vpop();
        return;
    case MATHF_RDPMC: case MATHF_XGETBV:
        gv(RC_RCX);
        save_reg(TREG_RAX);
        save_reg(TREG_RDX);
        o(op == MATHF_RDPMC ? 0x330f : 0xd0010f);       /* rdpmc / xgetbv */
        mf_edx_eax();
        vtop->r = TREG_RAX;
        return;
    case MATHF_PAUSE:
        o(0x90f3);
        vpushi(0);
        return;
    case MATHF_XSETBV:
        gv2(RC_RCX, RC_RAX);
        save_reg(TREG_RDX);
        mf_rax_edx();
        o(0xd1010f);                                    /* xsetbv */
        vpop();
        return;
    case MATHF_XSAVE: case MATHF_XRSTOR: case MATHF_XSAVE64: case MATHF_XRSTOR64:
        gv2(RC_RCX, RC_RAX);
        save_reg(TREG_RDX);
        mf_rax_edx();
        if (op == MATHF_XSAVE64 || op == MATHF_XRSTOR64)
            g(0x48);
        o(op == MATHF_XSAVE || op == MATHF_XSAVE64 ? 0x21ae0f : 0x29ae0f); /* xsave / xrstor (%rcx) */
        vpop();
        return;
    case MATHF_FXSAVE: case MATHF_FXRSTOR: case MATHF_FXSAVE64: case MATHF_FXRSTOR64:
        gv(RC_RCX);
        if (op == MATHF_FXSAVE64 || op == MATHF_FXRSTOR64)
            g(0x48);
        o(op == MATHF_FXSAVE || op == MATHF_FXSAVE64 ? 0x01ae0f : 0x09ae0f); /* fxsave / fxrstor (%rcx) */
        return;
    case MATHF_PREFETCH:
        /* prefetchnta, t2, t1, t0 by the locality 0 to 3 (gcc's; the
           write hint the same, as gcc's without PRFCHW): 0f 18 /0, /3, /2,
           /1 of the address in a register */
        for (i = 0; i < 2; i++) {
            if ((vtop[-i].r & (VT_VALMASK | VT_LVAL | VT_SYM)) != VT_CONST)
                pecc_error("__builtin_prefetch: the %s argument must be a constant", i ? "second" : "third");
            if (vtop[-i].c.i < 0 || vtop[-i].c.i > (i ? 1 : 3))
                pecc_error("__builtin_prefetch: the %s argument must be 0 to %d", i ? "second" : "third", i ? 1 : 3);
        }
        i = (int)vtop->c.i;
        vpop();
        vpop();
        r = gv(RC_INT);                             /* (rax, rcx or rdx) */
        o(0x180f);
        g((i == 0 ? 0 : 4 - i) << 3 | REG_VALUE(r));
        return;
    case MATHF_WRFLAGS:
        r = gv(RC_INT);
        o(0x50 + REG_VALUE(r));                         /* push r; popf */
        g(0x9d);
        return;
    }
}

/* a free register of class rc that is not busy (a temporary no SValue
   holds yet) */
static int get_reg_but(int rc, int busy)
{
    int r;
    vpushi(0);
    vtop->r = busy;
    r = get_reg(rc);
    vtop--; /* (no vpop: nothing to undo) */
    return r;
}

/* op r(reg), rm on registers: [pfx] [REX] opcode ModRM; b as orex's */
static void mf_rr(int ll, int b, int reg, int rm)
{
    orex(ll, rm, reg, b);
    o(0xc0 | REG_VALUE(reg) << 3 | REG_VALUE(rm));
}

/* the three values at vtop in registers of class rc (vg_regs3's way) */
/* a VEX instruction of three registers (three-byte prefix, 128 bits, W 0):
   pp 1 for 66, 2 for F3, 3 for F2; map 1 for 0F, 2 for 0F38, 3 for 0F3A */
static void mf_vex3(int pp, int map, int opc, int reg, int vvvv, int rm)
{
    g(0xc4);
    g((REX_BASE(reg) ^ 1) << 7 | 1 << 6 | (REX_BASE(rm) ^ 1) << 5 | map);
    g(((REG_VALUE(vvvv) | REX_BASE(vvvv) << 3) ^ 15) << 3 | pp);
    g(opc);
    g(0xc0 | REG_VALUE(reg) << 3 | REG_VALUE(rm));
}

static void mf_regs3(int rc)
{
    int i;
    for (i = 0; i < 4; i++) {
        vrotb(3);
        gv(rc);
        vrott(3);
        gv2(rc, rc);
        if ((vtop[-2].r & (VT_VALMASK | VT_LVAL)) < VT_CONST
            && (vtop[-1].r & (VT_VALMASK | VT_LVAL)) < VT_CONST
            && (vtop->r & (VT_VALMASK | VT_LVAL)) < VT_CONST)
            return;
    }
    pecc_internal_error("fma: three registers");
}

ST_FUNC void gen_mathf(int op)
{
    int bt = vtop->type.t & VT_BTYPE, r, ri, r2, t, ll, sd;

    if (op >= MATHF_TZCNT) {
        gen_mathf_gpr(op);
        return;
    }
    if (op == MATHF_CRC32) {
        /* crc32 value, crc: f2 [66] [REX] 0f 38 f0 (a byte's) or f1 /r, reg
           the crc (32 bits; with a 64-bit value the 64-bit register, its
           upper half zero after), rm the value in a register. A byte's
           with a REX prefix always (%sil, %dil) */
        gv2(RC_INT, RC_INT);
        r = vtop[-1].r, r2 = vtop->r;
        if (bt == VT_SHORT)
            g(0x66);
        g(0xf2);
        orex1(bt == VT_LLONG, r2, r, bt == VT_BYTE ? 0xf0380f : 0xf1380f, bt == VT_BYTE);
        o(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(r2));
        vpop();
        return;
    }
    if (bt == VT_INT || bt == VT_LLONG || bt == VT_SHORT) {
        ll = bt == VT_LLONG;
        gv(RC_INT);
        r = vtop->r;
        switch (op) {
        case MATHF_BSWAP:
            orex(ll, r, 0, 0xc80f + (REG_VALUE(r) << 8)); /* bswap r */
            if (bt == VT_SHORT) {
                orex(0, r, 0, 0xc1);                /* shr $16, r32: the two low */
                o(0xe8 | REG_VALUE(r));             /* bytes swapped, zero above */
                g(16);
            }
            break;
        case MATHF_POPCOUNT:
        case MATHF_PARITY:
            mf_rr(ll, 0xb80ff3, r, r);              /* popcnt r, r */
            if (op == MATHF_PARITY) {
                orex(0, r, 0, 0x83);                /* and $1, r32 */
                o(0xe0 | REG_VALUE(r));
                g(1);
            }
            break;
        case MATHF_CLZ:
            if (vec_isa & ISA_LZCNT) {
                mf_rr(ll, 0xbd0ff3, r, r);          /* lzcnt r, r */
            } else {
                mf_rr(ll, 0xbd0f, r, r);            /* bsr r, r */
                orex(0, r, 0, 0x83);                /* xor $31 (63), r32 */
                o(0xf0 | REG_VALUE(r));
                g(ll ? 63 : 31);
            }
            break;
        case MATHF_CTZ:
            mf_rr(ll, (vec_isa & ISA_BMI1) ? 0xbc0ff3 : 0xbc0f, r, r); /* tzcnt / bsf */
            break;
        case MATHF_FFS:
            ri = get_reg(RC_INT);
            /* (tzcnt where the level has it: the zero case is the cmov's either
               way, and the -O2 IR takes tzcnt, not bsf) */
            mf_rr(ll, (vec_isa & ISA_BMI1) ? 0xbc0ff3 : 0xbc0f, ri, r); /* tzcnt / bsf r, ri */
            orex(0, ri, 0, 0x83);                   /* add $1, ri32 */
            o(0xc0 | REG_VALUE(ri));
            g(1);
            mf_rr(ll, 0x85, r, r);                  /* test r, r */
            mf_rr(0, 0x440f, ri, r);                /* cmovz r32, ri32 (r is 0) */
            vtop->r = ri;
            break;
        }
        return;
    }

    ll = bt == VT_DOUBLE;
    sd = ll ? 0xf2 : 0xf3;                          /* the scalar's prefix */
    switch (op) {
    case MATHF_COPYSIGN:                            /* x at vtop[-1], y at vtop */
        gv2(RC_FLOAT, RC_FLOAT);
        ri = get_reg(RC_INT);
        gen_bit_move(ri, vtop->r, ll);              /* y's sign: >> and << */
        orex(ll, ri, 0, 0xc1);
        o(0xe8 | REG_VALUE(ri));
        g(ll ? 63 : 31);
        orex(ll, ri, 0, 0xc1);
        o(0xe0 | REG_VALUE(ri));
        g(ll ? 63 : 31);
        r2 = get_reg_but(RC_INT, ri);
        r = vtop[-1].r;
        gen_bit_move(r2, r, ll);                    /* x without its sign */
        orex(ll, r2, 0, 0xba0f);                    /* btr $bit, r2 */
        o(0xf0 | REG_VALUE(r2));
        g(ll ? 63 : 31);
        mf_rr(ll, 0x09, ri, r2);                    /* or ri, r2 */
        gen_bit_move(r, r2, ll);
        vpop();
        return;
    case MATHF_FMIN:
    case MATHF_FMAX:
        gv2(RC_FLOAT, RC_FLOAT);
        r = vtop[-1].r, r2 = vtop->r;
        t = get_reg(RC_FLOAT);
        if (vec_isa & ISA_AVX) {
            /* three instructions with VEX's separate result and SSE4.1's
               blend by a mask: the minimum or maximum, y's NaN test, x
               where it is one */
            ri = get_reg_but(RC_FLOAT, t);
            mf_vex3(ll ? 3 : 2, 1, op == MATHF_FMIN ? 0x5d : 0x5f, ri, r, r2); /* vminsd/vmaxsd y, x, ri */
            mf_vex3(ll ? 3 : 2, 1, 0xc2, t, r2, r2);    /* vcmpunordsd y, y, t */
            g(3);
            mf_vex3(1, 3, ll ? 0x4b : 0x4a, r, ri, r);  /* vblendvpd t, x, ri, x */
            g((REG_VALUE(t) | REX_BASE(t) << 3) << 4);
            vpop();
            return;
        }
        mf_rr(0, 0x280f, t, r2);                    /* movaps y, t */
        mf_rr(0, 0xc20f00 | sd, t, t);              /* cmpordsd t, t: y not NaN */
        g(7);
        ri = get_reg_but(RC_FLOAT, t);
        mf_rr(0, 0x280f, ri, r);                    /* movaps x, ri */
        mf_rr(0, (op == MATHF_FMIN ? 0x5d0f00 : 0x5f0f00) | sd, ri, r2); /* minsd/maxsd y, ri */
        mf_rr(0, 0x540f, ri, t);                    /* andps t, ri */
        mf_rr(0, 0x550f, t, r);                     /* andnps x, t: x where y is NaN */
        mf_rr(0, 0x560f, t, ri);                    /* orps ri, t */
        mf_rr(0, 0x280f, r, t);                     /* movaps t, x */
        vpop();
        return;
    case MATHF_FMA:                                 /* x * y + z: z's register */
        mf_regs3(RC_FLOAT);
        r = vtop[-2].r, r2 = vtop[-1].r, t = vtop->r;
        /* vfmadd231sd/ss y, x, z: VEX.LIG.66.0F38.W1/W0 B9 */
        g(0xc4);
        g((REX_BASE(t) ^ 1) << 7 | 1 << 6 | (REX_BASE(r2) ^ 1) << 5 | 0x02);
        g(ll << 7 | ((REG_VALUE(r) | REX_BASE(r) << 3) ^ 15) << 3 | 0x01);
        g(0xb9);
        g(0xc0 | REG_VALUE(t) << 3 | REG_VALUE(r2));
        vpop();
        vpop();
        vtop->r = t;
        return;
    case MATHF_LRINT:
        gv(RC_FLOAT);
        r = vtop->r;
        ri = get_reg(RC_INT);
        mf_rr(1, 0x2d0f00 | sd, ri, r);             /* cvtsd2si r, ri (64 bits) */
        vtop->r = ri;
        return;
    }

    gv(RC_FLOAT);
    r = vtop->r;
    switch (op) {
    case MATHF_SQRT:
        mf_rr(0, 0x510f00 | sd, r, r);
        break;
    case MATHF_FABS:
        ri = get_reg(RC_INT);
        gen_bit_move(ri, r, ll);
        orex(ll, ri, 0, 0xba0f);                    /* btr $bit, ri */
        o(0xf0 | REG_VALUE(ri));
        g(ll ? 63 : 31);
        gen_bit_move(r, ri, ll);
        break;
    case MATHF_ROUND:
        ri = get_reg(RC_INT);
        gen_bit_move(ri, r, ll);                    /* x's sign: >> and << */
        orex(ll, ri, 0, 0xc1);
        o(0xe8 | REG_VALUE(ri));
        g(ll ? 63 : 31);
        orex(ll, ri, 0, 0xc1);
        o(0xe0 | REG_VALUE(ri));
        g(ll ? 63 : 31);
        if (ll) {                                   /* | 0.49999999999999994 */
            r2 = get_reg_but(RC_INT, ri);
            orex(1, r2, 0, 0xb8 + REG_VALUE(r2));   /* movabs */
            gen_le64(0x3fdfffffffffffffll);
            mf_rr(1, 0x09, r2, ri);                 /* or r2, ri */
        } else {                                    /* | 0.49999997f */
            orex(0, ri, 0, 0x81);
            o(0xc8 | REG_VALUE(ri));
            gen_le32(0x3effffff);
        }
        t = get_reg(RC_FLOAT);
        gen_bit_move(t, ri, ll);
        mf_rr(0, 0x580f00 | sd, r, t);              /* addsd t, r */
        /* fall through: truncated */
    case MATHF_FLOOR: case MATHF_CEIL: case MATHF_TRUNC: case MATHF_RINT: case MATHF_NEARBYINT:
        mf_rr(0, ll ? 0x0b3a0f66 : 0x0a3a0f66, r, r); /* roundsd/roundss $imm, r, r */
        g(op == MATHF_FLOOR ? 9 : op == MATHF_CEIL ? 10 : op == MATHF_RINT ? 4
          : op == MATHF_NEARBYINT ? 12 : 11);
        break;
    }
}

/* pecc: __builtin_bit_cast across register classes (peccgen.c's
   gen_bit_cast): movq or movd (ll: 8 bytes) between integer register and
   xmm register, either way */
ST_FUNC void gen_bit_move(int rd, int rs, int ll)
{
    if (rs >= TREG_XMM0) {
        orex(ll, rd, 0, 0x7e0f66); /* movq xmm, r/m: the xmm in reg */
        o(0xc0 | REG_VALUE(rs) << 3 | REG_VALUE(rd));
    } else {
        orex(ll, rs, 0, 0x6e0f66); /* movq r/m, xmm */
        o(0xc0 | REG_VALUE(rd) << 3 | REG_VALUE(rs));
    }
}

/* pecc: the overflow builtins (peccgen.c's gen_overflow) where a, b
   (vtop[-1], vtop) and the result are of one type of 32 or 64 bits: a op b
   by the instruction whose flags say whether the exact value fits: add
   and sub (OF signed, CF unsigned), mul of unsigned 64-bit ones (CF: the
   high half in rdx not 0). The result in vtop (a's entry), the flags'
   condition (setcc's second byte, 0x90 o, 0x92 b) returned */
ST_FUNC int gen_ovf(int op, int uns)
{
    int ll = (vtop->type.t & VT_BTYPE) == VT_LLONG, r, fr;
    if (op == '*') {
        save_reg(TREG_RDX);
        vswap();
        gv(RC_RAX);
        vswap();
        fr = gv(RC_INT);
        orex(1, fr, 0, 0xf7);
        o(0xe0 | REG_VALUE(fr));                    /* mul fr: rdx:rax */
        vtop--;
        return 0x92;
    }
    gv2(RC_INT, RC_INT);
    r = vtop[-1].r, fr = vtop->r;
    orex(ll, r, fr, op == '+' ? 0x01 : 0x29);       /* add / sub fr, r */
    o(0xc0 + REG_VALUE(r) + REG_VALUE(fr) * 8);
    vtop--;
    return uns ? 0x92 : 0x90;
}

void gen_opf(int op)
{
    int a, ft, fc, swapped, r, opc;
    int bt = vtop->type.t & VT_BTYPE;
    int float_type = bt == VT_LDOUBLE ? RC_ST0 : RC_FLOAT;
    /* pecc: x == x and x != x of one value (one register, or one
       lvalue that is not volatile): ordered and unordered, the parity flag
       alone (isnan's x != x one jp, not jp and jne) */
    int same = (op == TOK_EQ || op == TOK_NE) && bt != VT_LDOUBLE
        && vtop[-1].r == vtop->r && vtop[-1].r2 == vtop->r2 && vtop[-1].c.i == vtop->c.i
        && vtop[-1].sym == vtop->sym && (vtop[-1].type.t & VT_BTYPE) == bt
        && !((vtop->type.t | vtop[-1].type.t) & VT_VOLATILE)
        && (vtop->r & VT_VALMASK) != VT_CMP && (vtop->r & VT_VALMASK) != VT_JMP
        && (vtop->r & VT_VALMASK) != VT_JMPI;

#ifdef VT_ADDRX
    /* pecc: memory operands below are base register + offset */
    addrx_flatten(vtop);
    if (op != TOK_NEG)
        addrx_flatten(vtop - 1);
#endif
#ifdef PECC_REGVARS
    /* pecc: a float register variable (OPTI_FPREGS) has no memory
       to be an operand: into an expression register first (a move) */
    /* to be the result, the first operand goes into one; the second is
       read in place, its register as the operand (opf_rm) */
    if (rv_regmask >> RV_FP0 && op != TOK_NEG && rv_reg_of(vtop - 1) >= RV_FP0) {
        vswap();
        gv(float_type);
        vswap();
    }
#endif
    if (op == TOK_NEG) { /* unary minus */
        gv(float_type);
        if (float_type == RC_ST0) {
            o(0xe0d9); /* fchs */
        } else if (!nocode_wanted) {
            /* pecc: xorps / xorpd of the sign bit, 16 bytes of
               .rodata (aligned: the legacy form's memory operand), VEX's
               vxorps / vxorpd where sse_vex_on (a byte flipped in the
               value's slot and the value loaded again was 22 instructions
               at -O2: the store's byte not forwarded to the load) */
            Section *sec = merge_section(pecc_state, 16, 0); /* OPTI_MERGE */
            unsigned long off = section_add(sec, 16, 16);
            CType t;
            Sym *sym;
            save_reg_upstack(vtop->r, 1); /* (another entry with this register keeps its value) */
            memset(sec->data + off, 0, 16);
            sec->data[off + (bt == VT_DOUBLE ? 7 : 3)] = 0x80;
            t.t = VT_INT, t.ref = NULL;
            sym = get_sym_ref(&t, sec, off, 16);
            ir_data_final(sym->c); /* (OPTI_IR: its bytes known, ir_fold_rodata) */
            gen_modrm_impl(bt == VT_DOUBLE ? 0x570f66 : 0x570f, 0, vtop->r, VT_CONST | VT_SYM, sym, 0);
        }
        return;
    }

    /* convert constants to memory references */
    if ((vtop[-1].r & (VT_VALMASK | VT_LVAL)) == VT_CONST) {
        vswap();
        gv(float_type);
        vswap();
    }
    if ((vtop[0].r & (VT_VALMASK | VT_LVAL)) == VT_CONST)
        gv(float_type);

    /* must put at least one value in the floating point register */
    if ((vtop[-1].r & VT_LVAL) &&
        (vtop[0].r & VT_LVAL)) {
        vswap();
        gv(float_type);
        vswap();
    }
    swapped = 0;
    /* swap the stack if needed so that t1 is the register and t2 is
       the memory reference */
    if (vtop[-1].r & VT_LVAL) {
        vswap();
        swapped = 1;
    }
    if ((vtop->type.t & VT_BTYPE) == VT_LDOUBLE) {
        if (op >= TOK_ULT && op <= TOK_GT) {
            /* load on stack second operand */
            load(TREG_ST0, vtop);
            save_reg(TREG_RAX); /* eax is used by FP comparison code */
            if (op == TOK_GE || op == TOK_GT)
                swapped = !swapped;
            else if (op == TOK_EQ || op == TOK_NE)
                swapped = 0;
            if (swapped)
                o(0xc9d9); /* fxch %st(1) */
            if (op == TOK_EQ || op == TOK_NE)
                o(0xe9da); /* fucompp */
            else
                o(0xd9de); /* fcompp */
            o(0xe0df); /* fnstsw %ax */
            if (op == TOK_EQ) {
                o(0x45e480); /* and $0x45, %ah */
                o(0x40fC80); /* cmp $0x40, %ah */
            } else if (op == TOK_NE) {
                o(0x45e480); /* and $0x45, %ah */
                o(0x40f480); /* xor $0x40, %ah */
                op = TOK_NE;
            } else if (op == TOK_GE || op == TOK_LE) {
                o(0x05c4f6); /* test $0x05, %ah */
                op = TOK_EQ;
            } else {
                o(0x45c4f6); /* test $0x45, %ah */
                op = TOK_EQ;
            }
            vtop--;
            vset_VT_CMP(op);
        } else {
            /* no memory reference possible for long double operations */
            load(TREG_ST0, vtop);
            swapped = !swapped;

            switch (op) {
            default:
            case '+':
                a = 0;
                break;
            case '-':
                a = 4;
                if (swapped)
                    a++;
                break;
            case '*':
                a = 1;
                break;
            case '/':
                a = 6;
                if (swapped)
                    a++;
                break;
            }
            ft = vtop->type.t;
            fc = vtop->c.i;
            o(0xde); /* fxxxp %st, %st(1) */
            o(0xc1 + (a << 3));
            vtop--;
        }
    } else {
        if (op >= TOK_ULT && op <= TOK_GT) {
            /* if saved lvalue, then we must reload it */
            r = vtop->r;
            fc = vtop->c.i;
            if ((r & VT_VALMASK) == VT_LLOCAL) {
                SValue v1;
                r = get_reg(RC_INT);
                v1.type.t = VT_PTR;
                v1.r = VT_LOCAL | VT_LVAL;
                v1.c.i = fc;
                v1.sym = NULL;
                load(r, &v1);
                fc = 0;
                vtop->r = r = r | VT_LVAL;
            }

            if (op == TOK_EQ || op == TOK_NE) {
                swapped = 0;
            } else {
                if (op == TOK_LE || op == TOK_LT)
                    swapped = !swapped;
                if (op == TOK_LE || op == TOK_GE) {
                    op = 0x93; /* setae */
                } else {
                    op = 0x97; /* seta */
                }
            }

            if (swapped) {
                gv(RC_FLOAT);
                vswap();
            }
            assert(!(vtop[-1].r & VT_LVAL));

            if (op == TOK_EQ || op == TOK_NE)
                opc = 0x2e0f; /* ucomisd */
            else
                opc = 0x2f0f; /* comisd */
            if ((vtop->type.t & VT_BTYPE) == VT_DOUBLE)
                opc = opc << 8 | 0x66;

            gen_modrm32(opc, vtop[-1].r, opf_rm(&fc), vtop->sym, fc);
            vtop--;
            if (same) {
                vset_VT_CMP(op == TOK_NE ? 0x9a : 0x9b); /* setp / setnp */
            } else {
                vset_VT_CMP(op | 0x100);
                vtop->cmp_r = op;
            }
        } else {
            assert((vtop->type.t & VT_BTYPE) != VT_LDOUBLE);
            switch (op) {
            default:
            case '+':
                a = 0;
                break;
            case '-':
                a = 4;
                break;
            case '*':
                a = 1;
                break;
            case '/':
                a = 6;
                break;
            }
            ft = vtop->type.t;
            fc = vtop->c.i;
            assert((ft & VT_BTYPE) != VT_LDOUBLE);

            /* if saved lvalue, then we must reload it */
            if ((vtop->r & VT_VALMASK) == VT_LLOCAL) {
                SValue v1;
                r = get_reg(RC_INT);
                v1.type.t = VT_PTR;
                v1.r = VT_LOCAL | VT_LVAL;
                v1.c.i = fc;
                v1.sym = NULL;
                load(r, &v1);
                fc = 0;
                vtop->r = r | VT_LVAL;
            }

            assert(!(vtop[-1].r & VT_LVAL));
            if (swapped) {
                assert(vtop->r & VT_LVAL);
                gv(RC_FLOAT);
                vswap();
                fc = vtop->c.i;
            }

            /* pecc: the prefix and 0f in the opcode, so that a REX
               prefix (a base in r8-r10, OPTI_REGS) goes after the f2/f3 */
            opc = (0x58 + a) << 16 | 0x0f << 8
                | ((ft & VT_BTYPE) == VT_DOUBLE ? 0xf2 : 0xf3);

            gen_modrm32(opc, vtop[-1].r, opf_rm(&fc), vtop->sym, fc);
            vtop--;
        }
    }
}

/* convert integers to fp 't' type. Must handle 'int', 'unsigned int'
   and 'long long' cases. */
void gen_cvt_itof(int t)
{
    if ((t & VT_BTYPE) == VT_LDOUBLE) {
        save_reg(TREG_ST0);
        gv(RC_INT);
        if ((vtop->type.t & VT_BTYPE) == VT_LLONG) {
            /* signed long long to float/double/long double (unsigned case
               is handled generically) */
            orex(0, vtop->r, 0, 0x50 + REG_VALUE(vtop->r)); /* push r */
            o(0x242cdf); /* fildll (%rsp) */
            o(0x08c48348); /* add $8, %rsp */
        } else if ((vtop->type.t & (VT_BTYPE | VT_UNSIGNED)) ==
                   (VT_INT | VT_UNSIGNED)) {
            /* unsigned int to float/double/long double */
            o(0x6a); /* push $0 */
            g(0x00);
            orex(0, vtop->r, 0, 0x50 + REG_VALUE(vtop->r)); /* push r */
            o(0x242cdf); /* fildll (%rsp) */
            o(0x10c48348); /* add $16, %rsp */
        } else {
            /* int to float/double/long double */
            orex(0, vtop->r, 0, 0x50 + REG_VALUE(vtop->r)); /* push r */
            o(0x2404db); /* fildl (%rsp) */
            o(0x08c48348); /* add $8, %rsp */
        }
        vtop->r = TREG_ST0;
    } else {
        int r = get_reg(RC_FLOAT);
        gv(RC_INT);
        /* REX.W, and REX.B for r8-r10 (pecc, OPTI_REGS) */
        orex((vtop->type.t & (VT_BTYPE | VT_UNSIGNED)) ==
            (VT_INT | VT_UNSIGNED) ||
            (vtop->type.t & VT_BTYPE) == VT_LLONG, vtop->r, REG_VALUE(r),
            0x2a0f00 | (0xf2 + ((t & VT_BTYPE) == VT_FLOAT?1:0)));
        o(0xc0 + REG_VALUE(vtop->r) + REG_VALUE(r)*8); /* cvtsi2sd */
        vtop->r = r;
    }
}

/* convert from one floating point type to another */
void gen_cvt_ftof(int t)
{
    int ft, bt, tbt;

    ft = vtop->type.t;
    bt = ft & VT_BTYPE;
    tbt = t & VT_BTYPE;

    if (bt == VT_FLOAT) {
        gv(RC_FLOAT);
        if (tbt == VT_DOUBLE) {
            if (sse_vex_on()) {
                /* pecc: vcvtss2sd r, r, r (its VEX form merges with
                   r itself: no dependency on what the register held) */
                orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x5a0ff3);
                o(0xc0 + REG_VALUE(vtop->r)*9);
            } else {
            orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x140f); /* unpcklps */
            o(0xc0 + REG_VALUE(vtop->r)*9);
            orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x5a0f); /* cvtps2pd */
            o(0xc0 + REG_VALUE(vtop->r)*9);
            }
        } else if (tbt == VT_LDOUBLE) {
            save_reg(RC_ST0);
            /* movss %xmm0,-0x10(%rsp) */
            orex(0, VT_CONST, REG_VALUE(vtop->r), 0x110ff3);
            o(0x44 + REG_VALUE(vtop->r)*8);
            o(0xf024);
            o(0xf02444d9); /* flds -0x10(%rsp) */
            vtop->r = TREG_ST0;
        }
    } else if (bt == VT_DOUBLE) {
        gv(RC_FLOAT);
        if (tbt == VT_FLOAT) {
            if (sse_vex_on()) {
                /* pecc: vcvtsd2ss r, r, r */
                orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x5a0ff2);
                o(0xc0 + REG_VALUE(vtop->r)*9);
            } else {
            orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x140f66); /* unpcklpd */
            o(0xc0 + REG_VALUE(vtop->r)*9);
            orex(0, REG_VALUE(vtop->r), REG_VALUE(vtop->r), 0x5a0f66); /* cvtpd2ps */
            o(0xc0 + REG_VALUE(vtop->r)*9);
            }
        } else if (tbt == VT_LDOUBLE) {
            save_reg(RC_ST0);
            /* movsd %xmm0,-0x10(%rsp) */
            orex(0, VT_CONST, REG_VALUE(vtop->r), 0x110ff2);
            o(0x44 + REG_VALUE(vtop->r)*8);
            o(0xf024);
            o(0xf02444dd); /* fldl -0x10(%rsp) */
            vtop->r = TREG_ST0;
        }
    } else {
        int r;
        gv(RC_ST0);
        r = get_reg(RC_FLOAT);
        if (tbt == VT_DOUBLE) {
            o(0xf0245cdd); /* fstpl -0x10(%rsp) */
            /* movsd -0x10(%rsp),%xmm0 */
            orex(0, VT_CONST, REG_VALUE(r), 0x100ff2);
            o(0x44 + REG_VALUE(r)*8);
            o(0xf024);
            vtop->r = r;
        } else if (tbt == VT_FLOAT) {
            o(0xf0245cd9); /* fstps -0x10(%rsp) */
            /* movss -0x10(%rsp),%xmm0 */
            orex(0, VT_CONST, REG_VALUE(r), 0x100ff3);
            o(0x44 + REG_VALUE(r)*8);
            o(0xf024);
            vtop->r = r;
        }
    }
}

/* convert fp to int 't' type */
void gen_cvt_ftoi(int t)
{
    int ft, bt, size, r;
    ft = vtop->type.t;
    bt = ft & VT_BTYPE;
    if (bt == VT_LDOUBLE && (vec_isa & ISA_SSE3)) {
        /* pecc: SSE3's fisttp, x87's store truncated whatever the
           rounding mode (fisttpl to int, fisttpll to long long and to
           unsigned int), into a slot and loaded: no helper call */
        int l, r2;
        SValue sv;
        int i32 = (t & (VT_BTYPE | VT_UNSIGNED)) == VT_INT;
        gv(RC_ST0);
        r = get_reg(RC_INT);    /* (before the slot: a register saved takes one) */
        temp_kind = i32 ? VT_INT : VT_LLONG;
        l = get_temp_local_var(8, 8, &r2);
        gen_modrm32(i32 ? 0xdb : 0xdd, 1, VT_LOCAL, NULL, l);   /* fisttpl / fisttpll l(%rbp) */
        memset(&sv, 0, sizeof sv);
        sv.type.t = i32 ? VT_INT : VT_LLONG;
        sv.r = VT_LOCAL | VT_LVAL;
        sv.c.i = l;
        load(r, &sv);
        vtop->r = r;
        vtop->r2 = VT_CONST;
        return;
    }
    if (bt == VT_LDOUBLE) {
        /* also to int: through double, 304.9999999999999999L would
           round to 305.0 before the truncation */
        vpush_helper_func(TOK___fixxfdi);
        vswap();
        gfunc_call(1);
        vpushi(0);
        vtop->r = REG_IRET;
        vtop->r2 = REG_IRE2;
        return;
    }

    gv(RC_FLOAT);
    if (t != VT_INT)
        size = 8;
    else
        size = 4;

    r = get_reg(RC_INT);
    assert(bt == VT_FLOAT || bt == VT_DOUBLE);
    /* cvttss2si or cvttsd2si (r: REX.R) */
    orex(size == 8, REG_VALUE(vtop->r), r, 0x2c0f00 | (bt == VT_FLOAT ? 0xf3 : 0xf2));
    o(0xc0 + REG_VALUE(vtop->r) + REG_VALUE(r)*8);
    vtop->r = r;
}

// Generate sign extension from 32 to 64 bits:
ST_FUNC void gen_cvt_sxtw(void)
{
    int r;
#ifdef PECC_REGVARS
    int s = rv_operand(0);
    if (s >= 0) {
        /* pecc: an int register variable, extended straight from
           its register (movslq %ebx, r) */
        r = get_reg(RC_INT);
        orex(1, s, r, 0x63);
        o(0xc0 + (REG_VALUE(r) << 3) + REG_VALUE(s));
        vtop->r = r;
        vtop->r2 = VT_CONST;
        return;
    }
#endif
    r = gv(RC_INT);
    /* x86_64 specific: movslq */
    orex(1, r, r, 0x63);
    o(0xc0 + (REG_VALUE(r) << 3) + REG_VALUE(r));
}

/* char/short to int conversion */
ST_FUNC void gen_cvt_csti(int t)
{
    int r, sz, xl, ll;
    r = gv(RC_INT);
    sz = !(t & VT_UNSIGNED);
    xl = (t & VT_BTYPE) == VT_SHORT;
    ll = (vtop->type.t & VT_BTYPE) == VT_LLONG;
    /* both fields are r: REX.R and REX.B; %sil, %dil need a REX
       (pecc, OPTI_REGS) */
    orex1(ll, r, r, 0xc0b60f /* mov[sz] %a[xl], %eax */
        | (sz << 3 | xl) << 8
        | (REG_VALUE(r) << 3 | REG_VALUE(r)) << 16
        , !xl && opt_byte_rex(r));
}

/* computed goto support */
ST_FUNC void ggoto(void)
{
    gcall_or_jmp(1);
    vtop--;
}

/* Save the stack pointer onto the stack and return the location of its address */
ST_FUNC void gen_vla_sp_save(int addr) {
    /* mov %rsp,addr(%rbp)*/
    gen_modrm64(0x89, TREG_RSP, VT_LOCAL, NULL, addr);
}

/* Restore the SP from a location on the stack */
ST_FUNC void gen_vla_sp_restore(int addr) {
    gen_modrm64(0x8b, TREG_RSP, VT_LOCAL, NULL, addr);
}

/* Subtract from the stack pointer, and push the resulting value onto the stack */
ST_FUNC void gen_vla_alloc(CType *type, int align) {
    int use_call = 0;

    if (use_call)
    {
        vpush_helper_func(TOK_alloca);
        vswap(); /* Move alloca ref past allocation size */
        gfunc_call(1);
    } else {
        int r;
        r = gv(RC_INT); /* allocation size */
        /* sub r,%rsp */
        orex(1, r, 0, 0x2b);
        o(0xe0 | REG_VALUE(r));
        /* We align to 16 bytes rather than align */
        /* and ~15, %rsp */
        o(0xf0e48348);
        vpop();
    }
}

/*
 * Assmuing the top part of the stack looks like below,
 *  src dest src
 */
ST_FUNC void gen_struct_copy(int size)
{
    int n = size / PTR_SIZE;
    opt_mem_write(); /* pecc: memory changes (OPTI_ADDR) */
#ifdef PECC_REGVARS
    rv_call(); /* pecc: rep movs writes rsi, rdi, rcx (OPTI_LEAFREGS) */
#endif
    gv2(RC_RDI, RC_RSI);
    if (x86_wide) {
        /* pecc, OPTI_REGS: rsi and rdi are expression registers,
           copies of them further down the stack must not see movs move
           them (rcx: gv() below saves its users) */
        save_reg_upstack(TREG_RDI, 2);
        save_reg_upstack(TREG_RSI, 2);
    }
    if (n <= 4) {
        while (n)
            o(0xa548), --n;
    } else {
        vpushi(n);
        gv(RC_RCX);
        o(0xa548f3);
        vpop();
    }
    if (size & 0x04)
        o(0xa5);
    if (size & 0x02)
        o(0xa566);
    if (size & 0x01)
        o(0xa4);
    vpop();
    vpop();
}

/* pecc, phase TO: the optimizations */
#include "x86_64-opt.c"
/* the IR (PECC-IR.md): its core, the lifter and the lowering */
#include "peccir.c"
#include "x86_64-evex.c" /* AVX-512: the EVEX encoding, for the two after it */
#include "x86_64-ir.c"
/* pecc, track pecc/vec: vectors */
#include "x86_64-vgen.c"

/* end of x86-64 code generator */
/*************************************************************/
#endif /* ! TARGET_DEFS_ONLY */
/******************************************************/
