/* x86_64: the IR's lifter and lowering (PECC-IR.md, peccir.c).
   Included at the end of x86_64-gen.c.

   ir_function() takes the code pecc generated for a function, from
   func_ind to ind, decodes it, builds the IR (the general registers and
   xmm0-xmm15 are the variables; flags become explicit comparisons where
   they are read), and writes the function again from the IR. Anything the
   decoder does not know, or a use the lifter cannot model exactly, leaves
   the function as it was: the IR never makes code it cannot show to mean
   what the old code meant.

   The lifted code's frame stays: rbp-relative memory is memory, the frame
   keeps its size and every local its offset (so DWARF's locations of
   locals stay right), and the lowering puts what it adds below it.

   Lowering (IR.1, plain): every value has an 8-byte slot below the old
   frame; each instruction loads its operands into rax, rcx, rdx (r10,
   r11 for addresses) or xmm0, xmm1, computes, and stores its result. The
   registers the function was entered with that it reads are stored at its
   start. Callee-saved registers are never written by this code, so they
   keep the caller's values without a save. */

/* variables: the general registers by number, the xmm registers from 16 */
#define XV_X 16
/* a computed goto's target, set by each indirect jump, read by the
   dispatch chain (xl_dispatch) */
#include "x86_64-vec.h"

#define XV_IBR 32
#define XV_K 33               /* k0-k7 */
#define XV_N 41
#define XR_RSP 4
#define XR_RBP 5

/* a call's argument registers (variables) by the index of its value in
   IR_CALL's aux: the psABI's six general registers, al, eight xmm ones;
   a preserve_none callee's (IR_CONV_PN, x86_64-gen.c's pn_regs) twelve
   general ones and the eight xmm ones */
#define XC_NAUX 15
#define XC_PN_NAUX 20
static const signed char xc_args[XC_NAUX] = {
    7, 6, 2, 1, 8, 9, 0, XV_X + 0, XV_X + 1, XV_X + 2, XV_X + 3, XV_X + 4, XV_X + 5, XV_X + 6, XV_X + 7 };
static const signed char xc_pn_args[XC_PN_NAUX] = {
    12, 13, 14, 15, 7, 6, 2, 1, 8, 9, 11, 0,
    XV_X + 0, XV_X + 1, XV_X + 2, XV_X + 3, XV_X + 4, XV_X + 5, XV_X + 6, XV_X + 7 };

/* the register aux[k] of call in goes in */
static int xc_reg(IRIns *in, int k)
{
    return (in->conv & IR_CONV_PN) ? xc_pn_args[k] : xc_args[k];
}
/* a relocation type for a place in the function's own section before it,
   which pecc reaches without a relocation: addend is its offset */
#define IR_REL_SECT (-1)

/* the decoded instruction's kind */
enum {
    XI_BAD, XI_NOP, XI_MOV, XI_MOVZX, XI_MOVSX, XI_LEA, XI_ALU, XI_TEST,
    XI_NOT, XI_NEG, XI_MUL1, XI_DIV, XI_IDIV, XI_IMUL, XI_SHIFT, XI_CDQ, XI_CWDE,
    XI_PUSH, XI_POP, XI_CALL, XI_JMP, XI_JCC, XI_RET, XI_LEAVE, XI_SETCC,
    XI_CMOV, XI_MOVS, XI_STOS, XI_BSWAP, XI_POPCNT, XI_LZCNT, XI_TZCNT, XI_CRC32, XI_BTX,
    /* SSE scalar */
    XI_MOVD_TO, XI_MOVD_FROM, XI_MOVQ_X, XI_MOVQ_XST, XI_MOVSF, XI_MOVSF_ST,
    XI_MOVAP, XI_FARITH, XI_CVTFF, XI_CVTSI2F, XI_CVTF2SI, XI_UCOMI,
    XI_FLOGIC, XI_FROUND, XI_UNPCK, XI_CVTP,
    XI_XCHG, XI_VEX,
    XI_GPRV,        /* BMI's VEX instructions of general registers (xd_vex) */
    XI_EVEX,        /* EVEX, and VEX's instructions of mask registers (xd_form) */
    XI_PREFETCH     /* prefetchnta, t0, t1, t2 (0f 18 /0-/3, memory): sub the /digit */
};

/* operand kinds */
enum { XO_NONE, XO_REG, XO_XMM, XO_MEM, XO_IMM };

typedef struct XOp {
    unsigned char kind, reg;
    /* XO_MEM */
    signed char base, index;    /* -1: none */
    unsigned char scale, rip, fs;
    int64_t disp;
    int disp_at;                /* the displacement's offset (relocations) */
    /* XO_IMM */
    int64_t imm;
    int imm_at, imm_size;
} XOp;

typedef struct XIns {
    int at, len;
    int kind, sub;              /* XI_, and an operation within it */
    int size;                   /* operand bytes: 1, 2, 4, 8 */
    int ssize;                  /* source size (movzx, movsx, cvt) */
    int cc;
    XOp d, s, s2;               /* destination, source(s), Intel order */
    int target;                 /* jumps: the target's offset */
    /* IR.15, XI_VEX: map (1 0F, 2 0F38, 3 0F3A), pp (0, 1 66, 2 F3, 3 F2), L,
       W, vvvv, the opcode, its class (XV_), the reg field, imm8 (vimm < 0: none) */
    unsigned char vmap, vpp, vL, vW, vvvv, vopc, vcls, vreg;
    int vimm;
    /* XI_EVEX: the row of x86_64-vec.h (vL 2: 512 bits), the mask register, {z}, the
       b bit, its rounding mode (registers: vL then the operation's) */
    short vrow;
    unsigned char vk, vz, vb, vrc;
    int rel_at;                 /* call/jmp rel32's offset */
    int rep;
    int tail;                   /* a musttail jump, lifted as a call (ir_calls' conv) */
} XIns;

/* ALU operations (sub) */
enum { XA_ADD, XA_OR, XA_ADC, XA_SBB, XA_AND, XA_SUB, XA_XOR, XA_CMP };
/* shift operations (sub), as the /r field */
enum { XS_ROL, XS_ROR, XS_RCL, XS_RCR, XS_SHL, XS_SHR, XS_SAL, XS_SAR };
/* SSE arithmetic (sub) */
enum { XF_ADD, XF_MUL, XF_SUB, XF_DIV, XF_MIN, XF_MAX, XF_SQRT };
/* SSE logic (sub) */
enum { XL_AND, XL_ANDN, XL_OR, XL_XOR };

typedef struct XDec {
    const unsigned char *p;     /* the function's code (a copy) */
    int base, end;              /* section offsets of p[0] and the end */
    int pos;
} XDec;

static int xd_byte(XDec *d, int *ok)
{
    if (d->pos >= d->end - d->base) {
        *ok = 0;
        return 0;
    }
    return d->p[d->pos++];
}

static int64_t xd_imm(XDec *d, int n, int *ok)
{
    int64_t v = 0;
    int i;
    for (i = 0; i < n; i++)
        v = (int64_t)((uint64_t)v | (uint64_t)xd_byte(d, ok) << (8 * i));
    /* sign-extend from n bytes */
    if (n < 8)
        v = (int64_t)((uint64_t)v << (64 - 8 * n)) >> (64 - 8 * n);
    return v;
}

/* a ModRM operand: rm into o (register or memory); the reg field */
static int xd_modrm(XDec *d, XIns *x, XOp *o, int rex, int *ok, int xmm_rm)
{
    int m = xd_byte(d, ok), mod = m >> 6, reg = (m >> 3) & 7, rm = m & 7;
    reg |= (rex & 4) << 1;
    memset(o, 0, sizeof *o);
    if (mod == 3) {
        o->kind = xmm_rm ? XO_XMM : XO_REG;
        o->reg = rm | ((rex & 1) << 3);
        return reg;
    }
    o->kind = XO_MEM;
    o->base = -1, o->index = -1, o->scale = 1;
    if (rm == 4) {
        int sib = xd_byte(d, ok), ss = sib >> 6, idx = (sib >> 3) & 7, b = sib & 7;
        idx |= (rex & 2) << 2;
        if (idx != 4)
            o->index = idx, o->scale = 1 << ss;
        if (b == 5 && mod == 0) {
            o->base = -1;
            o->disp_at = d->base + d->pos;
            o->disp = xd_imm(d, 4, ok);
            return reg;
        }
        o->base = b | ((rex & 1) << 3);
    } else if (rm == 5 && mod == 0) {
        o->rip = 1;
        o->disp_at = d->base + d->pos;
        o->disp = xd_imm(d, 4, ok);
        return reg;
    } else
        o->base = rm | ((rex & 1) << 3);
    o->disp_at = d->base + d->pos;
    if (mod == 1)
        o->disp = xd_imm(d, 1, ok);
    else if (mod == 2)
        o->disp = xd_imm(d, 4, ok);
    (void)x;
    return reg;
}

static void xd_reg(XOp *o, int kind, int r)
{
    memset(o, 0, sizeof *o);
    o->kind = kind;
    o->reg = r;
}

static void xd_immop(XDec *d, XOp *o, int n, int *ok)
{
    memset(o, 0, sizeof *o);
    o->kind = XO_IMM;
    o->imm_at = d->base + d->pos;
    o->imm_size = n;
    o->imm = xd_imm(d, n, ok);
}

/* IR.15: the VEX instructions the lifter takes, by class: where the
   result and the operands are in the encoding (x86_64-ir.c's xv_vop makes
   the instruction again with the values' registers) */
enum {
    XW_BIN = 1,     /* reg = vvvv op rm */
    XW_UN,          /* reg = op rm (vvvv 1111) */
    XW_SHI,         /* vvvv = rm shifted by imm (reg: /digit) */
    XW_LD,          /* reg = rm: a load, or a copy (vmovdqu/a, vmovups/aps/upd/apd) */
    XW_ST,          /* rm = reg: a store */
    XW_TOGPR,       /* reg (general) = op rm (xmm): vpmovmskb, vmovmskps/pd, vpextrw */
    XW_EXTR,        /* rm (general) = op reg (xmm), imm: vpextrb/w/d/q, vextractps */
    XW_INS,         /* reg = vvvv with rm (general) put in, imm: vpinsrb/w/d/q */
    XW_EXTR128,     /* rm (xmm) = reg's 128-bit half imm: vextracti128/f128 */
    XW_MOVD_TO,     /* vmovd/vmovq xmm, r/m */
    XW_MOVD_FROM,   /* vmovd/vmovq r/m, xmm */
    XW_MOVQ_X,      /* vmovq xmm, xmm/m64 (f3 0f 7e) */
    XW_MOVQ_ST,     /* vmovq xmm/m64, xmm (66 0f d6) */
    XW_VZU,         /* vzeroupper */
    XW_ZERO,        /* a register cleared (vpxor, vxorps, vpsub of one register with itself): no operand */
    XW_ONES,        /* every bit set (vpcmpeqb/w/d of one register with itself): no operand */
    XW_FMA,         /* reg = reg, vvvv, rm fused (vfmadd...: reg read too) */
    XW_BLENDV,      /* reg = vvvv, rm blended by the register in imm8's high 4 bits */
    XW_BC128,       /* reg (ymm) = m128 twice (vbroadcastf128, vbroadcasti128: memory only).
                       Not in the IR: lifted as the load and vinsertf128 / vinserti128 $1
                       of it into itself */
    XW_PTEST        /* the flags of reg tested with rm (vptest, vtestps, vtestpd): no register
                       written. In the IR one value a flag read: 1 when ZF (the /digit
                       field 0) or when CF (1) would be set */,
    XW_MASK,        /* a masked load or store (vmaskmovps/pd, vpmaskmovd/q: memory rm, the
                       mask vvvv) or maskmovdqu (reg's bytes stored at rdi under rm's): one
                       IR_VMASK */
    XW_E            /* an instruction by its row of x86_64-vec.h (xl_evex, xv_evop): EVEX, or
                       VEX's of mask registers; XE_ bits above imm's low 32 */
};
/* map, opcode, the pp it takes (bit pp), class, an imm8 */
static const struct xvx { unsigned char map, opc, pps, cls, imm; } xvx_tab[] = {
    /* 0F, packed integer (66) */
    {1,0x60,2,XW_BIN,0},{1,0x61,2,XW_BIN,0},{1,0x62,2,XW_BIN,0},{1,0x63,2,XW_BIN,0},{1,0x64,2,XW_BIN,0},
    {1,0x65,2,XW_BIN,0},{1,0x66,2,XW_BIN,0},{1,0x67,2,XW_BIN,0},{1,0x68,2,XW_BIN,0},{1,0x69,2,XW_BIN,0},
    {1,0x6a,2,XW_BIN,0},{1,0x6b,2,XW_BIN,0},{1,0x6c,2,XW_BIN,0},{1,0x6d,2,XW_BIN,0},
    {1,0x74,2,XW_BIN,0},{1,0x75,2,XW_BIN,0},{1,0x76,2,XW_BIN,0},
    {1,0xd1,2,XW_BIN,0},{1,0xd2,2,XW_BIN,0},{1,0xd3,2,XW_BIN,0},{1,0xd4,2,XW_BIN,0},{1,0xd5,2,XW_BIN,0},
    {1,0xd8,2,XW_BIN,0},{1,0xd9,2,XW_BIN,0},{1,0xda,2,XW_BIN,0},{1,0xdb,2,XW_BIN,0},{1,0xdc,2,XW_BIN,0},
    {1,0xdd,2,XW_BIN,0},{1,0xde,2,XW_BIN,0},{1,0xdf,2,XW_BIN,0},
    {1,0xe0,2,XW_BIN,0},{1,0xe1,2,XW_BIN,0},{1,0xe2,2,XW_BIN,0},{1,0xe3,2,XW_BIN,0},{1,0xe4,2,XW_BIN,0},
    {1,0xe5,2,XW_BIN,0},{1,0xe8,2,XW_BIN,0},{1,0xe9,2,XW_BIN,0},{1,0xea,2,XW_BIN,0},{1,0xeb,2,XW_BIN,0},
    {1,0xec,2,XW_BIN,0},{1,0xed,2,XW_BIN,0},{1,0xee,2,XW_BIN,0},{1,0xef,2,XW_BIN,0},
    {1,0xf1,2,XW_BIN,0},{1,0xf2,2,XW_BIN,0},{1,0xf3,2,XW_BIN,0},{1,0xf4,2,XW_BIN,0},{1,0xf5,2,XW_BIN,0},
    {1,0xf6,2,XW_BIN,0},{1,0xf8,2,XW_BIN,0},{1,0xf9,2,XW_BIN,0},{1,0xfa,2,XW_BIN,0},{1,0xfb,2,XW_BIN,0},
    {1,0xfc,2,XW_BIN,0},{1,0xfd,2,XW_BIN,0},{1,0xfe,2,XW_BIN,0},
    {1,0x70,14,XW_UN,1},                            /* pshufd, pshufhw, pshuflw */
    {1,0x71,2,XW_SHI,1},{1,0x72,2,XW_SHI,1},{1,0x73,2,XW_SHI,1},
    {1,0xd7,2,XW_TOGPR,0},{1,0x50,3,XW_TOGPR,0},{1,0xc5,2,XW_TOGPR,1},
    {1,0xc4,2,XW_INS,1},
    /* 0F, packed floating (none, 66); scalar (F3, F2) where noted */
    {1,0x14,3,XW_BIN,0},{1,0x15,3,XW_BIN,0},
    {1,0x54,3,XW_BIN,0},{1,0x55,3,XW_BIN,0},{1,0x56,3,XW_BIN,0},{1,0x57,3,XW_BIN,0},
    {1,0x58,3,XW_BIN,0},{1,0x59,3,XW_BIN,0},{1,0x5c,3,XW_BIN,0},{1,0x5d,3,XW_BIN,0},{1,0x5e,3,XW_BIN,0},
    {1,0x7c,10,XW_BIN,0},{1,0x7d,10,XW_BIN,0},
    {1,0x5f,3,XW_BIN,0},{1,0x51,3,XW_UN,0},{1,0x5b,7,XW_UN,0},{1,0xc6,3,XW_BIN,1},{1,0xc2,3,XW_BIN,1},
    {1,0x52,1,XW_UN,0},{1,0x53,1,XW_UN,0},          /* vrsqrtps, vrcpps */
    /* vcmpss, vcmpsd (the code generator's fmin and fmax test a NaN with
       them): the low element compared, the rest vvvv's (xv_scalarform) */
    {1,0xc2,12,XW_BIN,1},{1,0x5d,12,XW_BIN,0},{1,0x5f,12,XW_BIN,0},
    /* vmovhlps, vmovlhps: between registers only (with memory the opcodes
       are vmovlps and vmovhps, which read 8 bytes: xv_regonly) */
    {1,0x12,1,XW_BIN,0},{1,0x16,1,XW_BIN,0},
    /* moves */
    {1,0x6f,6,XW_LD,0},{1,0x7f,6,XW_ST,0},{1,0x10,3,XW_LD,0},{1,0x11,3,XW_ST,0},
    {1,0x28,3,XW_LD,0},{1,0x29,3,XW_ST,0},
    {1,0x6e,2,XW_MOVD_TO,0},{1,0x7e,2,XW_MOVD_FROM,0},{1,0x7e,4,XW_MOVQ_X,0},{1,0xd6,2,XW_MOVQ_ST,0},
    {1,0x77,1,XW_VZU,0},
    /* 0F38 (66) */
    {2,0x00,2,XW_BIN,0},{2,0x01,2,XW_BIN,0},{2,0x02,2,XW_BIN,0},{2,0x03,2,XW_BIN,0},{2,0x04,2,XW_BIN,0},
    {2,0x05,2,XW_BIN,0},{2,0x06,2,XW_BIN,0},{2,0x07,2,XW_BIN,0},{2,0x08,2,XW_BIN,0},{2,0x09,2,XW_BIN,0},
    {2,0x0a,2,XW_BIN,0},{2,0x0b,2,XW_BIN,0},{2,0x16,2,XW_BIN,0},{2,0x28,2,XW_BIN,0},{2,0x29,2,XW_BIN,0},
    {2,0x2b,2,XW_BIN,0},{2,0x36,2,XW_BIN,0},{2,0x37,2,XW_BIN,0},{2,0x38,2,XW_BIN,0},{2,0x39,2,XW_BIN,0},
    {2,0x3a,2,XW_BIN,0},{2,0x3b,2,XW_BIN,0},{2,0x3c,2,XW_BIN,0},{2,0x3d,2,XW_BIN,0},{2,0x3e,2,XW_BIN,0},
    {2,0x3f,2,XW_BIN,0},{2,0x40,2,XW_BIN,0},{2,0x45,2,XW_BIN,0},{2,0x46,2,XW_BIN,0},{2,0x47,2,XW_BIN,0},
    {2,0x1c,2,XW_UN,0},{2,0x1d,2,XW_UN,0},{2,0x1e,2,XW_UN,0},
    {2,0x20,2,XW_UN,0},{2,0x21,2,XW_UN,0},{2,0x22,2,XW_UN,0},{2,0x23,2,XW_UN,0},{2,0x24,2,XW_UN,0},
    {2,0x25,2,XW_UN,0},{2,0x30,2,XW_UN,0},{2,0x31,2,XW_UN,0},{2,0x32,2,XW_UN,0},{2,0x33,2,XW_UN,0},
    {2,0x34,2,XW_UN,0},{2,0x35,2,XW_UN,0},
    {2,0x58,2,XW_UN,0},{2,0x59,2,XW_UN,0},{2,0x78,2,XW_UN,0},{2,0x79,2,XW_UN,0},{2,0x18,2,XW_UN,0},
    {2,0x19,2,XW_UN,0},
    /* FMA (66 0F38) */
    {2,0x96,2,XW_FMA,0},{2,0x97,2,XW_FMA,0},{2,0x98,2,XW_FMA,0},{2,0x99,2,XW_FMA,0},{2,0x9a,2,XW_FMA,0},{2,0x9b,2,XW_FMA,0},{2,0x9c,2,XW_FMA,0},{2,0x9d,2,XW_FMA,0},{2,0x9e,2,XW_FMA,0},{2,0x9f,2,XW_FMA,0},{2,0xa6,2,XW_FMA,0},{2,0xa7,2,XW_FMA,0},{2,0xa8,2,XW_FMA,0},{2,0xa9,2,XW_FMA,0},{2,0xaa,2,XW_FMA,0},{2,0xab,2,XW_FMA,0},{2,0xac,2,XW_FMA,0},{2,0xad,2,XW_FMA,0},{2,0xae,2,XW_FMA,0},{2,0xaf,2,XW_FMA,0},{2,0xb6,2,XW_FMA,0},{2,0xb7,2,XW_FMA,0},{2,0xb8,2,XW_FMA,0},{2,0xb9,2,XW_FMA,0},{2,0xba,2,XW_FMA,0},{2,0xbb,2,XW_FMA,0},{2,0xbc,2,XW_FMA,0},{2,0xbd,2,XW_FMA,0},{2,0xbe,2,XW_FMA,0},{2,0xbf,2,XW_FMA,0},
    {1,0x5a,3,XW_UN,0},
    /* vcvtph2ps (F16C) */
    {2,0x13,2,XW_UN,0},
    /* vpermilps, vpermilpd by a vector */
    {2,0x0c,2,XW_BIN,0},{2,0x0d,2,XW_BIN,0},
    /* vtestps, vtestpd, vptest */
    {2,0x0e,2,XW_PTEST,0},{2,0x0f,2,XW_PTEST,0},{2,0x17,2,XW_PTEST,0},
    {2,0x1a,2,XW_BC128,0},{2,0x5a,2,XW_BC128,0},
    {3,0x4a,2,XW_BLENDV,1},{3,0x4b,2,XW_BLENDV,1},{3,0x4c,2,XW_BLENDV,1},
    /* 0F3A (66) */
    {3,0x00,2,XW_UN,1},{3,0x01,2,XW_UN,1},{3,0x04,2,XW_UN,1},{3,0x05,2,XW_UN,1},{3,0x08,2,XW_UN,1},
    {3,0x09,2,XW_UN,1},
    {3,0x02,2,XW_BIN,1},{3,0x06,2,XW_BIN,1},{3,0x0c,2,XW_BIN,1},{3,0x0d,2,XW_BIN,1},{3,0x0e,2,XW_BIN,1},
    {3,0x0f,2,XW_BIN,1},{3,0x18,2,XW_BIN,1},{3,0x38,2,XW_BIN,1},{3,0x42,2,XW_BIN,1},{3,0x46,2,XW_BIN,1},
    {3,0x44,2,XW_BIN,1},                            /* vpclmulqdq */
    {3,0x14,2,XW_EXTR,1},{3,0x15,2,XW_EXTR,1},{3,0x16,2,XW_EXTR,1},{3,0x17,2,XW_EXTR,1},
    {3,0x20,2,XW_INS,1},{3,0x22,2,XW_INS,1},
    {3,0x19,2,XW_EXTR128,1},{3,0x39,2,XW_EXTR128,1},
    /* vcvtps2ph (F16C: rm the result, of reg) */
    {3,0x1d,2,XW_EXTR128,1},
    /* masked loads (2c, 2d, 8c) and stores (2e, 2f, 8e); maskmovdqu */
    {2,0x2c,2,XW_MASK,0},{2,0x2d,2,XW_MASK,0},{2,0x2e,2,XW_MASK,0},{2,0x2f,2,XW_MASK,0},
    {2,0x8c,2,XW_MASK,0},{2,0x8e,2,XW_MASK,0},{1,0xf7,2,XW_MASK,0},
};

/* whether the opcode's second operand must be a register: with memory
   there it is another instruction (vmovhlps -> vmovlps, vmovlhps ->
   vmovhps) */
/* the bits a broadcast of one element reads (32 or 64: vbroadcastss,
   vbroadcastsd, vpbroadcastd, vpbroadcastq), 0 for another instruction */
static int xv_bcast1(int map, int opc, int pp)
{
    if (map != 2 || pp != 1)
        return 0;
    return opc == 0x18 || opc == 0x58 ? 32 : opc == 0x19 || opc == 0x59 ? 64 : 0;
}

static int xv_regonly(int map, int opc, int pp)
{
    return map == 1 && pp == 0 && (opc == 0x12 || opc == 0x16);
}

/* the table's row for a VEX instruction, or NULL */
static const struct xvx *xv_find(int map, int opc, int pp)
{
    int i;
    for (i = 0; i < (int)(sizeof xvx_tab / sizeof xvx_tab[0]); i++)
        if (xvx_tab[i].map == map && xvx_tab[i].opc == opc && (xvx_tab[i].pps >> pp & 1))
            return &xvx_tab[i];
    return NULL;
}

/* IR.15: a VEX instruction (c4, c5): x->kind XI_VEX with its fields and
   operands (d: the reg field's register, s: rm, s2: vvvv's), XI_BAD when
   the table has no row for it */
static void xd_form(XDec *d, XIns *x, int evex, int rex, int r2, int v2);
static void xd_vex(XDec *d, XIns *x, int c4)
{
    int ok = 1, b1 = xd_byte(d, &ok), b2, rex = 0, reg;
    const struct xvx *t;
    if (c4) {
        b2 = xd_byte(d, &ok);
        x->vmap = b1 & 31;
        rex = (!(b1 & 0x80) ? 4 : 0) | (!(b1 & 0x40) ? 2 : 0) | (!(b1 & 0x20) ? 1 : 0) | (b2 & 0x80 ? 8 : 0);
    } else {
        b2 = b1;
        x->vmap = 1;
        rex = !(b1 & 0x80) ? 4 : 0;
    }
    x->vW = c4 ? (b2 >> 7) & 1 : 0;   /* (c5's bit 7 is R's, its W 0: vmovd, not vmovq) */
    x->vvvv = (~b2 >> 3) & 15;
    x->vL = (b2 >> 2) & 1;
    x->vpp = b2 & 3;
    x->vopc = xd_byte(d, &ok);
    if (!ok || x->vmap < 1 || x->vmap > 3)
        return;
    if (x->vmap == 2 && !x->vL && (x->vopc == 0xf2 || x->vopc == 0xf3 || x->vopc == 0xf5
                                    || x->vopc == 0xf6 || x->vopc == 0xf7)) {
        /* BMI's and BMI2's of general registers (andn; blsr, blsmsk,
           blsi; bzhi, pdep, pext; mulx; bextr): XI_GPRV, d the reg
           field's register (vreg its number, f3's /digit), s rm, s2 vvvv's */
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        x->vreg = reg;
        xd_reg(&x->d, XO_REG, reg);
        xd_reg(&x->s2, XO_REG, x->vvvv);
        if (!ok)
            return;
        x->size = x->vW ? 8 : 4;
        x->kind = XI_GPRV;
        x->len = d->base + d->pos - x->at;
        return;
    }
    if ((x->vmap == 1 && ((x->vopc >= 0x41 && x->vopc <= 0x4b) || (x->vopc >= 0x90 && x->vopc <= 0x93)
                          || x->vopc == 0x98 || x->vopc == 0x99))
        || (x->vmap == 3 && x->vopc >= 0x30 && x->vopc <= 0x33)) {
        xd_form(d, x, 0, rex, 0, 0);
        return;
    }
    t = xv_find(x->vmap, x->vopc, x->vpp);
    if (!t)
        return;
    x->vcls = t->cls;
    if (t->cls == XW_VZU) {
        if (x->vL || x->vvvv)
            return;    /* (vzeroall) */
        x->kind = XI_VEX;
        x->len = d->base + d->pos - x->at;
        return;
    }
    /* (rm is an xmm register for XW_TOGPR too: vpmovmskb's source; taken
       as a general one, every movemask kept its function out of the IR) */
    reg = xd_modrm(d, x, &x->s, rex, &ok, t->cls != XW_EXTR && t->cls != XW_INS
                                          && t->cls != XW_MOVD_TO && t->cls != XW_MOVD_FROM);
    x->vreg = reg;
    xd_reg(&x->d, t->cls == XW_TOGPR ? XO_REG : XO_XMM, reg);
    xd_reg(&x->s2, XO_XMM, x->vvvv);
    x->vimm = -1;
    if (t->imm)
        x->vimm = (int)xd_imm(d, 1, &ok) & 255;
    if (!ok)
        return;
    x->size = x->vW ? 8 : 4;
    x->kind = XI_VEX;
    x->len = d->base + d->pos - x->at;
}

/* ---- EVEX (x86-64-v4), and the instructions of mask registers ----

   An instruction is a row of the assembler's table (x86_64-vec.h), its
   operands' roles and kinds read from the row's spec (XForm); in the IR
   an IR_VOP of class XW_E, or an IR_VMASK, imm the encoding as a VEX
   instruction's and above it: */
#define XE_L2 ((int64_t)1 << 33)        /* 512 bits (bit 12 then clear) */
#define XE_Z ((int64_t)1 << 34)
#define XE_B ((int64_t)1 << 35)         /* of registers: {sae} or a rounding; of memory: {1toN} */
#define XE_RC(e) ((int)((e) >> 36 & 3)) /* the rounding mode (evex_prefix's L with XE_B) */
#define XE_BC ((int64_t)1 << 38)        /* an IR_VOP with XE_B: b the element {1toN} repeats (a load, fused) */
#define XE_SC(e) (1 << ((e) >> 38 & 3)) /* an IR_VMASK's: a VSIB's scale */
#define XE_ROW(e) ((int)((e) >> 40 & 0xfff))
#define XE_LEN(e) ((int)((e) >> 12 & 1) | ((e) & XE_L2 ? 2 : 0))
#define XE_CLS(e) ((int)((e) >> 14 & 31))

typedef struct XForm {
    VecForm v;
    char R, V, M;           /* the operands' kinds in ModRM.reg, vvvv and rm (x86_64-vec.h), 0 none */
    char mr;                /* rm's role: M register or memory, m memory, r register, X VSIB */
    char dst;               /* which is written: R, V, M; 0: flags */
    unsigned char imm, rd;  /* an imm8; the destination is an operand too */
} XForm;

/* whether the instruction reads its destination (without a mask) */
static int xf_rdst(int map, int pp, int opc)
{
    if (map == 3)
        return pp == 1 && (opc == 0x25 || opc == 0x54 || opc == 0x55);
    if (map != 2)
        return 0;
    if (opc == 0x52 && pp == 2)
        return 1;                                   /* vdpbf16ps */
    return pp == 1 && ((opc >= 0x96 && opc <= 0xbf && (opc & 15) >= 6) || opc == 0xb4 || opc == 0xb5
                       || (opc >= 0x50 && opc <= 0x53) || (opc >= 0x70 && opc <= 0x73)
                       || (opc >= 0x75 && opc <= 0x77) || (opc >= 0x7d && opc <= 0x7f));
}

static int xf_get(XForm *o, int row)
{
    const char *p;
    char last = 0;
    memset(o, 0, sizeof *o);
    if (!vec_form(row, &o->v))
        return 0;
    for (p = o->v.spec; *p; p++) {
        char role = *p;
        if (role == ',')
            continue;
        if (role == 'I') {
            o->imm = 1;
            continue;
        }
        p++;
        last = role;
        if (role == 'R')
            o->R = *p;
        else if (role == 'V')
            o->V = *p;
        else if (role == 'M' || role == 'm' || role == 'r' || role == 'X')
            o->M = *p, o->mr = role, last = 'M';
        else
            return 0;
    }
    o->dst = last;
    {
        int map = (int)(o->v.flags >> 2 & 3);
        if (map == 1 && (o->v.opc == 0x98 || o->v.opc == 0x99 || o->v.opc == 0x2e || o->v.opc == 0x2f))
            o->dst = 0;
        o->rd = xf_rdst(map, (int)(o->v.flags & 3), o->v.opc);
    }
    return 1;
}

/* the bytes a memory operand has, disp8's unit (Intel SDM vol. 2, 2.7.5) */
static int xf_unit(const VecForm *v, int L, int W, int b)
{
    switch (v->tup) {
    case T_FV: return b ? v->esz : 16 << L;
    case T_HV: return b ? v->esz : 8 << L;
    case T_FVM: return 16 << L;
    case T_HVM: return 8 << L;
    case T_QVM: return 4 << L;
    case T_OVM: return 2 << L;
    case T_FIX: return v->esz;
    case T_FIXG: return W ? 8 : 4;
    case T_DUP: return L ? 16 << L : 8;
    }
    return 1;
}

static int xf_isv(int kind)
{
    return kind == 'v' || kind == 'h' || kind == 'x' || kind == 'y' || kind == 'z';
}

/* the operands after the opcode: x->d ModRM.reg, x->s rm, x->s2 vvvv; r2,
   v2: EVEX's R' and V' */
static void xd_form(XDec *d, XIns *x, int evex, int rex, int r2, int v2)
{
    int ok = 1, m = d->pos < d->end - d->base ? d->p[d->pos] : 0, mem = m >> 6 != 3, reg, sib = 0;
    XForm o;
    x->vrow = vec_form_find(evex, x->vmap, x->vpp, x->vW, x->vopc, m >> 3 & 7, mem);
    if (x->vrow < 0 || !xf_get(&o, x->vrow))
        return;
    if (mem && (m & 7) == 4 && d->pos + 1 < d->end - d->base)
        sib = d->p[d->pos + 1];
    reg = xd_modrm(d, x, &x->s, rex, &ok, xf_isv(o.M));
    if (!mem) {
        if (evex && xf_isv(o.M) && (rex & 2))
            x->s.reg |= 16;
        if (evex && x->vb) {
            x->vrc = x->vL;
            x->vL = o.v.flags & VF_LMASK ? 2 : 0;
        }
    } else {
        if (evex && m >> 6 == 1)
            x->s.disp *= xf_unit(&o.v, x->vL, x->vW, x->vb);
        if (o.mr == 'X') {
            if ((m & 7) != 4)
                return;
            x->s.index = (sib >> 3 & 7) | (rex & 2) << 2 | v2 << 4;
            x->s.scale = 1 << (sib >> 6);
            v2 = 0;
        }
    }
    if (r2)
        reg |= 16;
    x->vreg = reg;
    xd_reg(&x->d, XO_REG, reg);
    xd_reg(&x->s2, XO_REG, x->vvvv | v2 << 4);
    x->vimm = -1;
    if (o.imm)
        x->vimm = (int)xd_imm(d, 1, &ok) & 255;
    if (!ok || (!o.V && (x->vvvv || v2)) || (x->vL == 3))
        return;
    x->vcls = XW_E;
    x->size = x->vW ? 8 : 4;
    x->kind = XI_EVEX;
    x->len = d->base + d->pos - x->at;
}

/* after the byte 62 */
static void xd_evex(XDec *d, XIns *x)
{
    int ok = 1, p0 = xd_byte(d, &ok), p1 = xd_byte(d, &ok), p2 = xd_byte(d, &ok);
    x->vopc = xd_byte(d, &ok);
    if (!ok || (p0 & 15) < 1 || (p0 & 15) > 3 || !(p1 & 4))
        return;
    x->vmap = p0 & 3, x->vpp = p1 & 3, x->vW = p1 >> 7;
    x->vvvv = (~p1 >> 3) & 15;
    x->vz = p2 >> 7, x->vL = p2 >> 5 & 3, x->vb = p2 >> 4 & 1, x->vk = p2 & 7;
    xd_form(d, x, 1, (~p0 >> 5 & 7) | (x->vW ? 8 : 0), !(p0 & 16), !(p2 & 8));
}

/* The VEX forms of the SSE scalar instructions (the code generator's
   and the lowering's with -fopt-irvex at a level with AVX: x86_64-gen.c's
   sse_vex, xs_sse_rr) are lifted as the legacy ones: VEX's fields become
   the legacy prefix and REX, the rest is decoded as theirs (xd_insn's
   "two"), and vvvv must then be what makes the VEX form the legacy one
   (xd_vex_ok). Those whose opcode is also a vector instruction of xvx_tab
   (movaps, unpcklps, cvtps2pd, andps ... of 128 bits, movq between xmm
   registers) only while xd_vlegacy: ir_function1 decodes them so in a
   function without vector instructions, where they are scalar code (in one
   with vector code they stay vector instructions, as before). At d->pos,
   after a c4 or c5 byte: 0 for none (nothing read); else the VEX prefix
   read, its fields in rex, pp and *vvvv, and 1 (map 0f: the opcode byte is
   next) or 3 (map 0f3a) */
static int xd_vlegacy;

/* IR.20, -fopt-irmemv: this function's decision (ir_function1): copies and
   memsets of a constant size in xmm and ymm moves (ir_memv, xs_memv) */
static int xa_irmemv;
/* IR.23, -fopt-irstr: memcmp, bcmp and strlen of constants inline (ir_small_memcmp) */
static int xa_irstr;
static int xs_memv_on(IRFunc *f, IRIns *in);
static int64_t ir_mem_size(IRFunc *f, IRIns *in);
#define XS_MEMV_MAX 256     /* (ir_memv) */
#define XS_MEMV_MIN 16
static void xv_rm(int L, int pp, int map, int W, int opc, int reg, int base, int idx, int scale, int disp);

static int xd_vex_scalar(XDec *d, int c4, int *rex, int *pp, int *vvvv)
{
    int at = d->pos, ok = 1, b1, b2, map, R, X = 0, B = 0, W = 0, L, opc, scal = 0;
    b1 = xd_byte(d, &ok);
    if (c4) {
        b2 = xd_byte(d, &ok);
        map = b1 & 31;
        X = !(b1 & 0x40), B = !(b1 & 0x20), W = (b2 >> 7) & 1;
    } else
        b2 = b1, map = 1;
    R = !(b1 & 0x80);
    L = (b2 >> 2) & 1;
    *pp = b2 & 3;
    *vvvv = (~b2 >> 3) & 15;
    opc = xd_byte(d, &ok);
    d->pos--;
    if (ok && !L && map == 1 && *pp >= 2)
        switch (opc) {
        case 0x10: case 0x11: case 0x2a: case 0x2c: case 0x2d: case 0x51: case 0x58: case 0x59:
        case 0x5a: case 0x5c: case 0x5e:
            scal = 1;
            break;
        case 0x5d: case 0x5f:   /* vminss ...: vector ones beside a vcmpss (xvx_tab; fmin and fmax) */
            scal = xd_vlegacy;
            break;
        case 0x7e:      /* movq xmm/m64 -> xmm (xvx_tab's XW_MOVQ_X) */
            scal = *pp == 2 && xd_vlegacy;
            break;
        }
    else if (ok && !L && map == 1)
        switch (opc) {
        case 0x2e: case 0x2f:
            scal = 1;
            break;
        case 0x14: case 0x28: case 0x29: case 0x54: case 0x55: case 0x56: case 0x57: case 0x5a:
            scal = xd_vlegacy;
            break;
        case 0xd6: case 0xef:
            scal = *pp == 1 && xd_vlegacy;
            break;
        }
    else if (ok && !L && map == 3 && *pp == 1 && (opc == 0x0a || opc == 0x0b))
        scal = 1;
    if (!scal) {
        d->pos = at;
        return 0;
    }
    *rex = R << 2 | X << 1 | B | W << 3;
    return map;
}

/* whether vvvv (VEX's) makes the VEX form of x, decoded as the legacy one
   (xd_vex_scalar), what the legacy one is: the register a merging
   instruction keeps the rest of (its result's), else none (0, 1111b) */
static int xd_vex_ok(XIns *x, int vvvv)
{
    switch (x->kind) {
    case XI_FARITH: case XI_CVTFF: case XI_CVTSI2F: case XI_FROUND: case XI_FLOGIC: case XI_UNPCK:
        return x->d.kind == XO_XMM && vvvv == x->d.reg;
    case XI_MOVSF: case XI_MOVSF_ST:
        if (x->s.kind == XO_XMM && x->d.kind == XO_XMM)
            return vvvv == x->d.reg;
        return vvvv == 0;
    default:
        return vvvv == 0;
    }
}

/* decode the instruction at d->pos; x->kind XI_BAD when it is not one the
   lifter knows */
static void xd_insn(XDec *d, XIns *x)
{
    int ok = 1, rex = 0, p66 = 0, pf2 = 0, pf3 = 0, fs = 0, b, reg, w, osz, vex = -1;
    memset(x, 0, sizeof *x);
    x->at = d->base + d->pos;
    x->kind = XI_BAD;
    for (;;) {
        b = xd_byte(d, &ok);
        if (b == 0x66) p66 = 1;
        else if (b == 0xf2) pf2 = 1;
        else if (b == 0xf3) pf3 = 1;
        else if (b == 0x64) fs = 1;
        else break;
        if (!ok)
            return;
    }
    if ((b == 0xc4 || b == 0xc5) && !p66 && !pf2 && !pf3) {
        int pp, map = xd_vex_scalar(d, b == 0xc4, &rex, &pp, &vex);
        if (map) {
            p66 = pp == 1, pf3 = pp == 2, pf2 = pp == 3;
            w = (rex & 8) != 0;
            osz = w ? 8 : p66 ? 2 : 4;
            x->size = osz;
            if (map == 1)
                goto two;
            b = 0x3a;   /* (its case reads the opcode byte) */
            goto two_b;
        }
        if (fs)
            return;
        xd_vex(d, x, b == 0xc4);
        return;
    }
    if (b == 0x62 && !p66 && !pf2 && !pf3 && !fs) {
        xd_evex(d, x);
        return;
    }
    if ((b & 0xf0) == 0x40) {
        rex = b;
        b = xd_byte(d, &ok);
    }
    w = (rex & 8) != 0;
    osz = w ? 8 : p66 ? 2 : 4;
    x->size = osz;

#define DONE(k) do { x->kind = (k); goto done; } while (0)
    if (b <= 0x3f && (b & 7) <= 5) {
        /* add or adc sbb and sub xor cmp, the six forms */
        x->sub = b >> 3;
        switch (b & 7) {
        case 0: case 1:   /* r/m, r */
            x->size = (b & 1) ? osz : 1;
            reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
            xd_reg(&x->s, XO_REG, reg);
            break;
        case 2: case 3:   /* r, r/m */
            x->size = (b & 1) ? osz : 1;
            reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
            xd_reg(&x->d, XO_REG, reg);
            break;
        case 4:           /* al, imm8 */
            x->size = 1;
            xd_reg(&x->d, XO_REG, 0);
            xd_immop(d, &x->s, 1, &ok);
            break;
        case 5:           /* eax, imm32 */
            xd_reg(&x->d, XO_REG, 0);
            xd_immop(d, &x->s, osz == 2 ? 2 : 4, &ok);
            break;
        }
        if (!ok)
            return;
        DONE(XI_ALU);
    }
    switch (b) {
    case 0x80: case 0x81: case 0x83:
        x->size = b == 0x80 ? 1 : osz;
        x->sub = xd_modrm(d, x, &x->d, rex, &ok, 0) & 7;
        xd_immop(d, &x->s, b == 0x81 ? (osz == 2 ? 2 : 4) : 1, &ok);
        DONE(XI_ALU);
    case 0x84: case 0x85:
        x->size = b == 0x84 ? 1 : osz;
        reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
        xd_reg(&x->s, XO_REG, reg);
        DONE(XI_TEST);
    case 0xa8: case 0xa9:
        x->size = b == 0xa8 ? 1 : osz;
        xd_reg(&x->d, XO_REG, 0);
        xd_immop(d, &x->s, b == 0xa8 ? 1 : osz == 2 ? 2 : 4, &ok);
        DONE(XI_TEST);
    case 0x88: case 0x89:
        x->size = b == 0x88 ? 1 : osz;
        reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
        xd_reg(&x->s, XO_REG, reg);
        DONE(XI_MOV);
    case 0x8a: case 0x8b:
        x->size = b == 0x8a ? 1 : osz;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_MOV);
    case 0xc6: case 0xc7:
        x->size = b == 0xc6 ? 1 : osz;
        if (xd_modrm(d, x, &x->d, rex, &ok, 0) & 7)
            return;
        xd_immop(d, &x->s, b == 0xc6 ? 1 : osz == 2 ? 2 : 4, &ok);
        DONE(XI_MOV);
    case 0x87:
        /* xchg of two registers (x86_64-opt.c's gfunc_arg_keep); with
           memory it is locked: not taken */
        reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
        if (x->d.kind != XO_REG || osz < 4)
            return;
        xd_reg(&x->s, XO_REG, reg);
        DONE(XI_XCHG);
    case 0x8d:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        if (x->s.kind != XO_MEM)
            return;
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_LEA);
    case 0x63:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        x->ssize = 4;
        DONE(w ? XI_MOVSX : XI_MOV);
    case 0x98:
        DONE(XI_CWDE);
    case 0x99:
        DONE(XI_CDQ);
    case 0x90:
        if (rex)
            return; /* xchg r8 */
        DONE(XI_NOP);
    case 0xc3:
        DONE(XI_RET);
    case 0xc9:
        DONE(XI_LEAVE);
    case 0xe8:
        x->rel_at = d->base + d->pos;
        x->target = x->at + 5 + (int)xd_imm(d, 4, &ok);
        x->sub = 0;
        DONE(XI_CALL);
    case 0xe9:
        x->rel_at = d->base + d->pos;
        x->target = (int)xd_imm(d, 4, &ok);
        x->target += d->base + d->pos;
        DONE(XI_JMP);
    case 0xeb:
        x->target = (int)xd_imm(d, 1, &ok);
        x->target += d->base + d->pos;
        DONE(XI_JMP);
    case 0x68:
        x->size = 8;
        xd_immop(d, &x->s, 4, &ok);
        DONE(XI_PUSH);
    case 0x6a:
        x->size = 8;
        xd_immop(d, &x->s, 1, &ok);
        DONE(XI_PUSH);
    case 0x69: case 0x6b:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        xd_immop(d, &x->s2, b == 0x69 ? (osz == 2 ? 2 : 4) : 1, &ok);
        DONE(XI_IMUL);
    case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3:
        x->size = (b & 1) ? osz : 1;
        x->sub = xd_modrm(d, x, &x->d, rex, &ok, 0) & 7;
        if (x->sub == XS_RCL || x->sub == XS_RCR || x->sub == 6)
            return;
        if (x->sub == XS_SAL)
            x->sub = XS_SHL;
        if (b <= 0xc1)
            xd_immop(d, &x->s, 1, &ok);
        else if (b <= 0xd1) {
            memset(&x->s, 0, sizeof x->s);
            x->s.kind = XO_IMM, x->s.imm = 1;
        } else
            xd_reg(&x->s, XO_REG, 1); /* %cl */
        DONE(XI_SHIFT);
    case 0xf6: case 0xf7:
        x->size = b == 0xf6 ? 1 : osz;
        reg = xd_modrm(d, x, &x->d, rex, &ok, 0) & 7;
        switch (reg) {
        case 0:
            xd_immop(d, &x->s, b == 0xf6 ? 1 : osz == 2 ? 2 : 4, &ok);
            DONE(XI_TEST);
        case 2: DONE(XI_NOT);
        case 3: DONE(XI_NEG);
        case 4:
            if (b == 0xf7)
                DONE(XI_MUL1); /* mul r/m: rdx:rax = rax * r/m */
            return;
        case 6: DONE(XI_DIV);
        case 7: DONE(XI_IDIV);
        }
        return;
    case 0xff:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0) & 7;
        if (reg == 2) {
            x->sub = 1; /* indirect */
            DONE(XI_CALL);
        }
        if (reg == 4) {
            x->sub = 1; /* indirect: a computed goto (xl_dispatch) */
            x->size = 8;
            DONE(XI_JMP);
        }
        if (reg == 6) {
            x->size = 8;
            DONE(XI_PUSH);
        }
        return;
    case 0xa4: case 0xa5:
        /* rep movs, or one movs (pecc's copy of a small struct) */
        x->rep = pf3;
        x->size = b == 0xa4 ? 1 : osz;
        DONE(XI_MOVS);
    case 0xaa: case 0xab:
        if (!pf3)
            return;
        x->size = b == 0xaa ? 1 : osz;
        DONE(XI_STOS);
    case 0x0f:
        goto two;
    }
    if (b >= 0x50 && b <= 0x57) {
        x->size = 8;
        xd_reg(&x->s, XO_REG, (b - 0x50) | ((rex & 1) << 3));
        DONE(XI_PUSH);
    }
    if (b >= 0x58 && b <= 0x5f) {
        x->size = 8;
        xd_reg(&x->d, XO_REG, (b - 0x58) | ((rex & 1) << 3));
        DONE(XI_POP);
    }
    if (b >= 0x70 && b <= 0x7f) {
        x->cc = b - 0x70;
        x->target = (int)xd_imm(d, 1, &ok);
        x->target += d->base + d->pos;
        DONE(XI_JCC);
    }
    if (b >= 0xb0 && b <= 0xb7) {
        x->size = 1;
        xd_reg(&x->d, XO_REG, (b - 0xb0) | ((rex & 1) << 3));
        xd_immop(d, &x->s, 1, &ok);
        DONE(XI_MOV);
    }
    if (b >= 0xb8 && b <= 0xbf) {
        xd_reg(&x->d, XO_REG, (b - 0xb8) | ((rex & 1) << 3));
        xd_immop(d, &x->s, w ? 8 : osz == 2 ? 2 : 4, &ok);
        if (!w && osz == 4)
            x->s.imm = (uint32_t)x->s.imm;
        DONE(XI_MOV);
    }
    return;

two:
    b = xd_byte(d, &ok);
two_b:
    if (!ok)
        return;
    if (b >= 0x80 && b <= 0x8f) {
        x->cc = b - 0x80;
        x->rel_at = d->base + d->pos;
        x->target = (int)xd_imm(d, 4, &ok);
        x->target += d->base + d->pos;
        DONE(XI_JCC);
    }
    if (b >= 0x90 && b <= 0x9f) {
        x->cc = b - 0x90;
        x->size = 1;
        xd_modrm(d, x, &x->d, rex, &ok, 0);
        DONE(XI_SETCC);
    }
    if (b >= 0x40 && b <= 0x4f) {
        x->cc = b - 0x40;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_CMOV);
    }
    if (b >= 0xc8 && b <= 0xcf) {
        xd_reg(&x->d, XO_REG, (b - 0xc8) | ((rex & 1) << 3));
        DONE(XI_BSWAP);
    }
    switch (b) {
    case 0x1f:
        xd_modrm(d, x, &x->d, rex, &ok, 0);
        DONE(XI_NOP);
    case 0x18:
        x->sub = xd_modrm(d, x, &x->s, rex, &ok, 0) & 7;
        if (x->s.kind != XO_MEM || x->sub > 3 || (rex & 4))
            return;
        DONE(XI_PREFETCH);
    case 0xba:
        /* bt, bts, btr, btc with an immediate (sub: /4 to /7) */
        reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
        xd_immop(d, &x->s, 1, &ok);
        x->sub = reg & 7;
        if (x->sub < 4)
            return;
        DONE(XI_BTX);
    case 0xb6: case 0xb7: case 0xbe: case 0xbf:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        x->ssize = (b & 1) ? 2 : 1;
        DONE(b < 0xbe ? XI_MOVZX : XI_MOVSX);
    case 0xaf:
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_IMUL);
    case 0xb8:
        if (!pf3)
            return;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_POPCNT);
    case 0xbc: case 0xbd:
        if (!pf3)
            return; /* bsf, bsr */
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        DONE(b == 0xbc ? XI_TZCNT : XI_LZCNT);
    case 0x6e: /* movd/movq r/m -> xmm */
        if (!p66)
            return;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_XMM, reg);
        x->size = w ? 8 : 4;
        DONE(XI_MOVD_TO);
    case 0x7e:
        if (p66) { /* movd/movq xmm -> r/m */
            reg = xd_modrm(d, x, &x->d, rex, &ok, 0);
            xd_reg(&x->s, XO_XMM, reg);
            x->size = w ? 8 : 4;
            DONE(XI_MOVD_FROM);
        }
        if (pf3) { /* movq xmm/m64 -> xmm */
            reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
            xd_reg(&x->d, XO_XMM, reg);
            x->size = 8;
            DONE(XI_MOVQ_X);
        }
        return;
    case 0xd6:
        if (!p66)
            return;
        reg = xd_modrm(d, x, &x->d, rex, &ok, 1);
        xd_reg(&x->s, XO_XMM, reg);
        x->size = 8;
        DONE(XI_MOVQ_XST);
    case 0x10: case 0x11:
        if (!pf2 && !pf3)
            return; /* movups */
        x->size = pf2 ? 8 : 4;
        if (b == 0x10) {
            reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
            xd_reg(&x->d, XO_XMM, reg);
            DONE(XI_MOVSF);
        }
        reg = xd_modrm(d, x, &x->d, rex, &ok, 1);
        xd_reg(&x->s, XO_XMM, reg);
        DONE(XI_MOVSF_ST);
    case 0x28: case 0x29:
        if (pf2 || pf3)
            return;
        if (b == 0x28) {
            reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
            xd_reg(&x->d, XO_XMM, reg);
        } else {
            reg = xd_modrm(d, x, &x->d, rex, &ok, 1);
            xd_reg(&x->s, XO_XMM, reg);
        }
        /* only register to register: a 16-byte move to memory is vector code */
        if (x->s.kind != XO_XMM || x->d.kind != XO_XMM)
            return;
        DONE(XI_MOVAP);
    case 0x58: case 0x59: case 0x5c: case 0x5e: case 0x5d: case 0x5f: case 0x51:
        if (!pf2 && !pf3)
            return;
        x->size = pf2 ? 8 : 4;
        x->sub = b == 0x58 ? XF_ADD : b == 0x59 ? XF_MUL : b == 0x5c ? XF_SUB
               : b == 0x5e ? XF_DIV : b == 0x5d ? XF_MIN : b == 0x5f ? XF_MAX : XF_SQRT;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        DONE(XI_FARITH);
    case 0x14:
        /* unpcklps / unpcklpd of a register with itself: half of pecc's
           float to double (and back) conversion, with the cvtps2pd or
           cvtpd2ps after it (the lifter checks the pair) */
        if (pf2 || pf3)
            return;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        if (x->s.kind != XO_XMM || x->s.reg != reg)
            return;
        x->sub = p66;
        DONE(XI_UNPCK);
    case 0x5a:
        if (!pf2 && !pf3) {
            /* cvtps2pd, (66) cvtpd2ps of a register with itself */
            reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
            xd_reg(&x->d, XO_XMM, reg);
            if (x->s.kind != XO_XMM || x->s.reg != reg)
                return;
            x->sub = p66;
            DONE(XI_CVTP);
        }
        x->size = pf2 ? 4 : 8;      /* the result's size */
        x->ssize = pf2 ? 8 : 4;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        DONE(XI_CVTFF);
    case 0x2a:
        if (!pf2 && !pf3)
            return;
        x->size = pf2 ? 8 : 4;
        x->ssize = w ? 8 : 4;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_XMM, reg);
        DONE(XI_CVTSI2F);
    case 0x2c: case 0x2d:
        if (!pf2 && !pf3)
            return;
        x->ssize = pf2 ? 8 : 4;
        x->size = w ? 8 : 4;
        x->sub = b == 0x2d;     /* rounded by the current mode, not truncated */
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_REG, reg);
        DONE(XI_CVTF2SI);
    case 0x2e: case 0x2f:
        if (pf2 || pf3)
            return;
        x->size = p66 ? 8 : 4;
        x->sub = b == 0x2f; /* comis */
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        DONE(XI_UCOMI);
    case 0x54: case 0x55: case 0x56: case 0x57: case 0xef:
        if (pf2 || pf3 || (b == 0xef && !p66))
            return;
        x->sub = b == 0x54 ? XL_AND : b == 0x55 ? XL_ANDN : b == 0x56 ? XL_OR : XL_XOR;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        DONE(XI_FLOGIC);
    case 0x38:
        /* crc32 (f2 0f 38 f0, f1): the reg field's 32 bits (64 under REX.W)
           take on rm's 1, 2, 4 or 8 bytes (ssize) */
        b = xd_byte(d, &ok);
        if (!pf2 || (b != 0xf0 && b != 0xf1))
            return;
        x->ssize = b == 0xf0 ? 1 : osz;
        x->size = w ? 8 : 4;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 0);
        xd_reg(&x->d, XO_REG, reg);
        if (x->ssize == 1 && !rex && x->s.kind == XO_REG && x->s.reg >= 4 && x->s.reg < 8)
            return; /* (%ah ... %bh) */
        DONE(XI_CRC32);
    case 0x3a:
        b = xd_byte(d, &ok);
        if (!p66 || (b != 0x0a && b != 0x0b))
            return;
        x->size = b == 0x0b ? 8 : 4;
        reg = xd_modrm(d, x, &x->s, rex, &ok, 1);
        xd_reg(&x->d, XO_XMM, reg);
        xd_immop(d, &x->s2, 1, &ok);
        DONE(XI_FROUND);
    }
    return;
done:
#undef DONE
    if (!ok) {
        x->kind = XI_BAD;
        return;
    }
    /* %ah, %ch, %dh, %bh: byte registers 4-7 without a REX prefix */
    if (x->size == 1 && !rex
        && ((x->d.kind == XO_REG && x->d.reg >= 4 && x->d.reg < 8)
            || (x->s.kind == XO_REG && x->s.reg >= 4 && x->s.reg < 8)))
        x->kind = XI_BAD;
    if (fs) {
        /* only %fs:disp32 with no base or index */
        XOp *m = x->s.kind == XO_MEM ? &x->s : x->d.kind == XO_MEM ? &x->d : NULL;
        if (!m || m->base >= 0 || m->index >= 0 || m->rip)
            x->kind = XI_BAD;
        else
            m->fs = 1;
    }
    if (pf2 && x->kind < XI_MOVD_TO && x->kind != XI_CRC32)
        x->kind = XI_BAD;
    if (pf3 && x->kind < XI_MOVD_TO && x->kind != XI_MOVS && x->kind != XI_STOS
        && x->kind != XI_POPCNT && x->kind != XI_LZCNT && x->kind != XI_TZCNT)
        x->kind = XI_BAD;
    if (vex >= 0 && (x->kind < XI_MOVD_TO || x->kind > XI_CVTP || !xd_vex_ok(x, vex)))
        x->kind = XI_BAD;   /* (a VEX form lifted as the legacy one: xd_vex_scalar) */
    x->len = d->base + d->pos - x->at;
}

/* ------------------------------------------------------------------ */
/* the function's relocations (those added since it began) */

typedef struct XRel {
    int off, type, sym;
    int64_t addend;
} XRel;

typedef struct XLift {
    IRFunc *f;
    int base, end;              /* the old code's offsets */
    const unsigned char *code;
    XRel *rel;
    int nrel;
    int nins;
    XIns *ins;
    int *blk_of;                /* old offset - base: block starting there, or -1 */
    int frame;                  /* the old frame's size (sub $frame, %rsp) */
    /* state while a block is lifted */
    int bi;
    int sp;                     /* bytes pushed in the block so far */
    int spv;                    /* rsp's value as last set (IR_SPSET), while sp is 0 */
    struct xl_flags { int kind, a, b, w, r, sig; const char *lost; int64_t venc; } fl; /* the flags: what set them
                                                  (sig: comis, not ucomis) */
    unsigned kset;              /* the mask registers written in the block so far */
    int rdx_sx;                 /* rdx holds rax's sign (w bytes), or 0 */
    int rdx_zero;               /* rdx is 0 (for div) */
    int unpck;                  /* the instruction before: unpckl of xmm
                                   (unpck - 1) & 15, pd when >= 32 */
    int orig;
} XLift;

enum { XF_NONE, XF_SUBF, XF_LOGIC, XF_ADDF, XF_FP, XF_MULF, XF_VTEST };

static XRel *xl_rel_at(XLift *L, int off)
{
    int i;
    for (i = 0; i < L->nrel; i++)
        if (L->rel[i].off == off)
            return &L->rel[i];
    return NULL;
}

static int xl_emit(XLift *L, IRIns *in)
{
    in->orig = L->orig;
    return ir_emit(L->f, L->bi, in);
}

static int xl_op(XLift *L, int op, int w, int t, int a, int b, int c)
{
    IRIns in = { 0 };
    in.op = op, in.w = w, in.t = t, in.a = a, in.b = b, in.c = c;
    return xl_emit(L, &in);
}

static int xl_const(XLift *L, int64_t v)
{
    IRIns in = { 0 };
    in.op = IR_CONST, in.t = IRT_I64, in.imm = v;
    return xl_emit(L, &in);
}

/* IR.22: the scope what the front noted in scope s lives in: s, or the
   nearest of its ancestors that ended ok (pecc.h: one that did not is its
   parent's) */
static int xl_scope_eff(int s)
{
    while (s > 0 && !ir_scope_ok[s])
        s = ir_scope_up[s];
    return s;
}

/* whether scope a is scope b or one of its ancestors (a parent's number is
   below its child's) */
static int xl_scope_in(int a, int b)
{
    while (b > a)
        b = ir_scope_up[b];
    return b == a;
}

/* whether objects of scopes a and b never live at once: neither scope is
   in the other (-1: the whole function's) */
static int xl_scope_apart(int a, int b)
{
    return a >= 0 && b >= 0 && !xl_scope_in(a, b) && !xl_scope_in(b, a);
}

/* a new scope, its parent up (ended ok: IR.18's copies); its number */
static int xl_scope_new(int up)
{
    if (ir_nscopes >= ir_ascopes) {
        ir_ascopes = ir_ascopes ? 2 * ir_ascopes : 64;
        ir_scope_up = pecc_realloc(ir_scope_up, ir_ascopes * sizeof *ir_scope_up);
        ir_scope_ok = pecc_realloc(ir_scope_ok, ir_ascopes);
    }
    ir_scope_up[ir_nscopes] = up;
    ir_scope_ok[ir_nscopes] = 1;
    return ir_nscopes++;
}

static int xl_rd(XLift *L, int var)
{
    return ir_read_var(L->f, L->bi, var);
}

static void xl_wr(XLift *L, int var, int v)
{
    ir_write_var(L->f, L->bi, var, v);
    if (var == 0 || var == 2)
        L->rdx_sx = L->rdx_zero = 0;
}

/* movsd between two registers: the low 64 bits of v. In a function with
   vector code the register keeps its upper half, which v's register may
   not have: v's low bits through general ones, so that a vector
   instruction reading the result finds no known register (xv_known) and
   the function stays as it was; where v is a scalar the pair folds away */
static int xl_movsd_rr(XLift *L, int v)
{
    if (!L->f->vmode)
        return v;
    return xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, IR_BITCAST, 64, IRT_I64, v, 0, 0), 0, 0);
}

/* an immediate operand as a value (with its relocation) */
static int xl_imm(XLift *L, XOp *o)
{
    IRIns in = { 0 };
    XRel *r = o->imm_size ? xl_rel_at(L, o->imm_at) : NULL;
    in.op = IR_CONST, in.t = IRT_I64, in.imm = o->imm;
    if (r) {
        if (o->imm_size != 4 && o->imm_size != 8) {
            ir_fail(L->f, "relocation on a short immediate");
            return 0;
        }
        in.rel.type = r->type, in.rel.sym = r->sym, in.rel.addend = r->addend;
        in.imm = o->imm_size; /* the field's size for the lowering */
        in.w = o->imm_size * 8;
    }
    return xl_emit(L, &in);
}

/* a memory operand as an address */
static int xl_addr(XLift *L, XIns *x, XOp *o, IRAddr *m)
{
    memset(m, 0, sizeof *m);
    m->scale = o->scale;
    m->disp = o->disp;
    if (o->fs) {
        m->kind = IRA_TLS;
        {
            /* local-exec TLS: %fs:sym@tpoff */
            XRel *r = xl_rel_at(L, o->disp_at);
            if (r) {
                if (r->type != R_X86_64_TPOFF32) {
                    ir_fail(L->f, "relocation on %fs: displacement");
                    return 0;
                }
                m->rel.type = r->type, m->rel.sym = r->sym, m->rel.addend = r->addend;
            }
        }
        return 1;
    }
    if (o->rip) {
        XRel *r = xl_rel_at(L, o->disp_at);
        m->kind = IRA_SYM;
        if (!r) {
            /* code or data of this section before the function, which
               pecc reaches without a relocation: the section offset */
            int t = x->at + x->len + (int)o->disp;
            if (t >= L->base && t < L->end) {
                ir_fail(L->f, "rip-relative into the function itself");
                return 0;
            }
            m->rel.type = IR_REL_SECT, m->rel.sym = 0, m->rel.addend = t;
            m->disp = 0;
            return 1;
        }
        m->rel.type = r->type, m->rel.sym = r->sym;
        /* the place referred to, from the symbol: what the instruction's
           end plus disp reaches (addend + bytes from the field to the end) */
        m->rel.addend = r->addend + (x->at + x->len - o->disp_at);
        m->disp = 0;
        return 1;
    }
    if (xl_rel_at(L, o->disp_at) && o->base != -1) {
        ir_fail(L->f, "relocation on a displacement");
        return 0;
    }
    if (o->base == -1) {
        ir_fail(L->f, "absolute address");
        return 0;
    }
    if (o->index == XR_RSP || o->index == XR_RBP) {
        ir_fail(L->f, "rsp or rbp as an index");
        return 0;
    }
    if (o->base == XR_RBP)
        m->kind = IRA_FP;
    else if (o->base == XR_RSP) {
        m->kind = IRA_SP;
    } else {
        m->kind = IRA_VAL;
        m->base = xl_rd(L, o->base);
    }
    if (o->index >= 0)
        m->index = xl_rd(L, o->index);
    return 1;
}

/* whether the code at off makes a volatile access (ir_vol_note) */
static int xl_vol(int off)
{
    int i;
    for (i = 0; i < ir_nvols; i++)
        if (ir_vols[i].sec == cur_text_section && off >= ir_vols[i].lo && off < ir_vols[i].hi)
            return 1;
    return 0;
}

/* the object a load at off lies in (ir_obj_load), as bytes from its
   address: [*lo, *hi); 0 when the front noted none */
static int xl_obj(int off, int w, int *lo, int *hi)
{
    int i;
    for (i = 0; i < ir_nobjs; i++)
        if (ir_objs[i].sec == cur_text_section && off >= ir_objs[i].lo && off < ir_objs[i].hi) {
            if (ir_objs[i].off + w / 8 > ir_objs[i].size)
                return 0;
            *lo = -ir_objs[i].off, *hi = ir_objs[i].size - ir_objs[i].off;
            return 1;
        }
    return 0;
}

static int xl_load(XLift *L, XIns *x, XOp *o, int w, int t)
{
    IRIns in = { 0 };
    if (!xl_addr(L, x, o, &in.m))
        return 0;
    in.op = IR_LOAD, in.w = w, in.t = t, in.vol = xl_vol(x->at);
    if (!in.vol && !xl_obj(x->at, w, &in.objlo, &in.objhi))
        in.objlo = in.objhi = 0;
    return xl_emit(L, &in);
}

static void xl_store(XLift *L, XIns *x, XOp *o, int w, int v)
{
    IRIns in = { 0 };
    if (!xl_addr(L, x, o, &in.m))
        return;
    in.op = IR_STORE, in.w = w, in.a = v, in.vol = xl_vol(x->at);
    xl_emit(L, &in);
}

/* rsp's value: the one it was set to (a VLA's place, not the frame's:
   ir_frame_addr), else the stack pointer itself */
static int xl_sp(XLift *L)
{
    IRIns in = { 0 };
    if (L->spv && L->sp == 0)
        return L->spv;
    in.op = IR_ADDR, in.t = IRT_I64, in.m.kind = IRA_SP;
    return xl_emit(L, &in);
}

/* rsp becomes v (IR_SPSET: a VLA's room, the scope's end giving it back,
   an over-aligned call's arguments); the pushes counted from here */
static void xl_spset(XLift *L, int v)
{
    IRIns in = { 0 };
    IRBlock *b = &L->f->b[L->bi];
    int j;
    /* (one before it with only arithmetic between, sub %r, %rsp before
       and $-16, %rsp: rsp is this one's, that one goes) */
    for (j = b->nins - 1; j >= 0; j--) {
        IRIns *p = &b->ins[j];
        if (p->op == IR_SPSET) {
            p->op = IR_NOP, p->a = 0;
            break;
        }
        if (p->m.kind != IRA_NONE || !(p->op == IR_NOP || p->op == IR_CONST || p->op == IR_ADD
                                       || p->op == IR_SUB || p->op == IR_AND))
            break;
    }
    in.op = IR_SPSET, in.a = v;
    xl_emit(L, &in);
    L->sp = 0, L->spv = v;
}

/* an integer operand's value (its low size bytes count) */
static int xl_src(XLift *L, XIns *x, XOp *o, int size)
{
    switch (o->kind) {
    case XO_REG:
        if (o->reg == XR_RSP && size == 8)
            return xl_sp(L);
        if (o->reg == XR_RSP || o->reg == XR_RBP) {
            ir_fail(L->f, "rsp or rbp as an operand");
            return 0;
        }
        return xl_rd(L, o->reg);
    case XO_IMM:
        return xl_imm(L, o);
    case XO_MEM:
        return xl_load(L, x, o, size * 8, IRT_I64);
    }
    ir_fail(L->f, "operand");
    return 0;
}

/* write an integer result v (size bytes valid) to operand o */
static void xl_dst(XLift *L, XIns *x, XOp *o, int size, int v)
{
    if (o->kind == XO_MEM) {
        xl_store(L, x, o, size * 8, v);
        return;
    }
    if (o->kind != XO_REG || o->reg == XR_RSP || o->reg == XR_RBP) {
        ir_fail(L->f, "destination");
        return;
    }
    if (size == 8)
        xl_wr(L, o->reg, v);
    else if (size == 4)
        xl_wr(L, o->reg, xl_op(L, IR_ZEXT, 32, IRT_I64, v, 0, 0));
    else
        xl_wr(L, o->reg, xl_op(L, IR_INSERT, size * 8, IRT_I64, xl_rd(L, o->reg), v, 0));
}

static void xl_flags(XLift *L, int kind, int a, int b, int w, int r)
{
    L->fl.kind = kind, L->fl.a = a, L->fl.b = b, L->fl.w = w, L->fl.r = r;
}

/* the carry flag as a 1/0 value of w bits: after an add, the sum below an
   operand; after a sub or cmp, the first operand below the second; after
   a logic operation 0; 0 (no value) when not modelled */
static int xl_carry(XLift *L, int w)
{
    IRIns in = { 0 };
    in.t = IRT_I64, in.w = L->fl.w, in.op = IR_ICMP, in.cc = IRC_ULT;
    if (L->fl.w != w)
        return 0;
    switch (L->fl.kind) {
    case XF_ADDF:
        in.a = L->fl.r, in.b = L->fl.a;
        return xl_emit(L, &in);
    case XF_SUBF:
        in.a = L->fl.a, in.b = L->fl.b;
        return xl_emit(L, &in);
    case XF_LOGIC:
        return xl_const(L, 0);
    }
    return 0;
}

/* the condition cc (x86's numbering) of the flags as a 1/0 value */
/* A computed goto (GNU C's goto *p) goes to one of the function's labels
   whose address is taken (ir_lbls; any other target is undefined). Each
   indirect jump is a branch to one dispatch block, which with the chain
   after it compares the target with each label's address in turn and
   branches to that label's landing block, right before the label's code,
   where its address goes (xs_dispatch: the lowering makes the chain one
   indirect jump, and each branch to the dispatch block one of its own).
   So every pass sees each edge a computed goto may take. The comparison of
   chain block k: the target (XV_IBR) with label k's address */
static int xl_dispatch(XLift *L, int k)
{
    IRIns in = { 0 };
    int a;
    in.op = IR_ADDR, in.t = IRT_I64, in.m.kind = IRA_SYM, in.m.scale = 1;
    in.m.rel.type = R_X86_64_PC32, in.m.rel.sym = ir_lbls[k]->c, in.m.rel.addend = 0;
    a = xl_emit(L, &in);
    memset(&in, 0, sizeof in);
    in.op = IR_ICMP, in.w = 64, in.t = IRT_I64, in.cc = IRC_EQ;
    in.a = xl_rd(L, XV_IBR), in.b = a;
    return xl_emit(L, &in);
}

static int xl_cond(XLift *L, int cc)
{
    static const signed char sub_cc[16] = {
        -1, -1, IRC_ULT, IRC_UGE, IRC_EQ, IRC_NE, IRC_ULE, IRC_UGT,
        -2, -3, -1, -1, IRC_SLT, IRC_SGE, IRC_SLE, IRC_SGT };
    static const signed char fp_cc[16] = {
        -1, -1, IRF_ULT, IRF_OGE, IRF_UEQ, IRF_ONE, IRF_ULE, IRF_OGT,
        -1, -1, IRF_UNO, IRF_ORD, -1, -1, -1, -1 };
    IRIns in = { 0 };
    int w = L->fl.w, zero;
    in.t = IRT_I64, in.w = w;
    switch (L->fl.kind) {
    case XF_SUBF:
        if (sub_cc[cc] >= 0) {
            in.op = IR_ICMP, in.cc = sub_cc[cc], in.a = L->fl.a, in.b = L->fl.b;
            return xl_emit(L, &in);
        }
        if (sub_cc[cc] == -2 || sub_cc[cc] == -3) {
            /* s, ns: the sign of the difference */
            zero = xl_const(L, 0);
            in.op = IR_ICMP, in.cc = sub_cc[cc] == -2 ? IRC_SLT : IRC_SGE;
            in.a = xl_op(L, IR_SUB, w, IRT_I64, L->fl.a, L->fl.b, 0), in.b = zero;
            return xl_emit(L, &in);
        }
        if (cc == 0 || cc == 1) {
            /* o, no: s = a - b overflowed, ((a ^ b) & (a ^ s)) <s 0 (the
               overflow builtins; xs_ovf's shape) */
            int s = L->fl.r ? L->fl.r : xl_op(L, IR_SUB, w, IRT_I64, L->fl.a, L->fl.b, 0);
            int t1 = xl_op(L, IR_XOR, w, IRT_I64, L->fl.a, L->fl.b, 0);
            int t2 = xl_op(L, IR_XOR, w, IRT_I64, L->fl.a, s, 0);
            in.op = IR_ICMP, in.cc = cc ? IRC_SGE : IRC_SLT;
            in.a = xl_op(L, IR_AND, w, IRT_I64, t1, t2, 0), in.b = xl_const(L, 0);
            return xl_emit(L, &in);
        }
        break;
    case XF_MULF:
        /* mul's CF and OF: the high half not 0 */
        if (cc <= 3) {
            in.op = IR_ICMP, in.cc = cc & 1 ? IRC_EQ : IRC_NE, in.a = L->fl.r, in.b = xl_const(L, 0);
            return xl_emit(L, &in);
        }
        break;
    case XF_LOGIC: case XF_ADDF: {
        /* flags of a result r; for logic CF = OF = 0 */
        int c = -1;
        if (L->fl.kind == XF_ADDF && (cc == 2 || cc == 3)) {
            /* b, ae: the carry, the sum below an operand */
            in.op = IR_ICMP, in.cc = cc == 2 ? IRC_ULT : IRC_UGE, in.a = L->fl.r, in.b = L->fl.a;
            return xl_emit(L, &in);
        }
        if (L->fl.kind == XF_ADDF && (cc == 0 || cc == 1)) {
            /* o, no: s = a + b overflowed, ((s ^ a) & (s ^ b)) <s 0 */
            int t1 = xl_op(L, IR_XOR, w, IRT_I64, L->fl.r, L->fl.a, 0);
            int t2 = xl_op(L, IR_XOR, w, IRT_I64, L->fl.r, L->fl.b, 0);
            in.op = IR_ICMP, in.cc = cc ? IRC_SGE : IRC_SLT;
            in.a = xl_op(L, IR_AND, w, IRT_I64, t1, t2, 0), in.b = xl_const(L, 0);
            return xl_emit(L, &in);
        }
        switch (cc) {
        case 4: c = IRC_EQ; break;
        case 5: c = IRC_NE; break;
        case 8: c = IRC_SLT; break;
        case 9: c = IRC_SGE; break;
        }
        if (L->fl.kind == XF_LOGIC)
            switch (cc) {
            case 0x2: return xl_const(L, 0);    /* b: CF */
            case 0x3: return xl_const(L, 1);    /* ae */
            case 0x6: c = IRC_EQ; break;        /* be: CF or ZF */
            case 0x7: c = IRC_NE; break;        /* a */
            case 0xc: c = IRC_SLT; break;       /* l: SF != OF */
            case 0xd: c = IRC_SGE; break;
            case 0xe: c = IRC_SLE; break;       /* le: ZF or SF != OF */
            case 0xf: c = IRC_SGT; break;
            }
        if (c < 0)
            break;
        in.op = IR_ICMP, in.cc = c, in.a = L->fl.r, in.b = xl_const(L, 0);
        return xl_emit(L, &in);
    }
    case XF_VTEST: {
        /* e/ne: ZF; b/ae: CF; be/a: either / neither (the other flags are
           cleared: s, o, p's conditions are constants nobody writes) */
        int z = 0, c = 0, v;
        if (cc < 2 || cc > 7)
            break;
        in.op = IR_VOP, in.t = IRT_I64, in.w = 32, in.a = L->fl.a, in.b = L->fl.b;
        if (cc == 4 || cc == 5 || cc == 6 || cc == 7) {
            in.imm = L->fl.venc;
            z = xl_emit(L, &in);
        }
        if (cc == 2 || cc == 3 || cc == 6 || cc == 7) {
            in.imm = L->fl.venc | (int64_t)1 << 19;
            c = xl_emit(L, &in);
        }
        v = z && c ? xl_op(L, IR_OR, 32, IRT_I64, z, c, 0) : z ? z : c;
        memset(&in, 0, sizeof in);
        in.t = IRT_I64, in.w = 32;
        in.op = IR_ICMP, in.cc = (cc & 1) ? IRC_EQ : IRC_NE, in.a = v, in.b = xl_const(L, 0);
        return xl_emit(L, &in);
    }
    case XF_FP:
        if (fp_cc[cc] >= 0) {
            in.op = IR_FCMP, in.cc = fp_cc[cc], in.a = L->fl.a, in.b = L->fl.b;
            in.imm = L->fl.sig;
            return xl_emit(L, &in);
        }
        break;
    }
    {
        /* (which: the flags' maker, XF_ kind, and x86's condition number) */
        static const char *const kinds[] = { "none", "sub", "logic", "add", "fp", "mul", "a vector test" };
        static char why[96]; /* (ir_fail keeps the pointer: the function's one reason) */
        snprintf(why, sizeof why, "flags read that the lifter does not model (%s%s%s, cc %#x, %d bits)",
                 L->fl.kind >= 0 && L->fl.kind <= XF_VTEST ? kinds[L->fl.kind] : "?",
                 L->fl.kind == XF_NONE && L->fl.lost ? " after " : "",
                 L->fl.kind == XF_NONE && L->fl.lost ? L->fl.lost : "", cc, w);
        ir_fail(L->f, why);
    }
    return 0;
}

/* an xmm operand's container value (64 bits; memory: w bits loaded) */
static int xl_xsrc(XLift *L, XIns *x, XOp *o, int w)
{
    if (o->kind == XO_XMM)
        return xl_rd(L, XV_X + o->reg);
    if (o->kind == XO_MEM)
        return xl_load(L, x, o, w, IRT_F64);
    ir_fail(L->f, "xmm operand");
    return 0;
}

static int xl_imm_val(XOp *o)
{
    return (int)o->imm;
}

/* one instruction into block L->bi */
/* ---- IR.15: VEX instructions lifted ----

   A vector instruction is one IR_VOP: its encoding in imm (xv_enc's
   fields), its vector operands values of type IRT_V (an xmm register's
   value read whole), its result one too (or an integer one); the
   lowering (xv_vop) makes the same instruction with the values'
   registers. A memory operand is a load of the vector's width before it
   (where the instruction reads less than that, as vpmovzx or a
   broadcast, the function stays as it was). The general registers'
   moves to and from xmm (vmovd, vmovq) are the scalar ones (XI_MOVD_TO,
   ...). vzeroupper is not an instruction of the IR: the lowering puts one
   before each call and return (IRFunc's vzu). */
#define XV_ENC(x, cls) ((int64_t)(x)->vopc | (int64_t)(x)->vmap << 8 | (int64_t)(x)->vpp << 10 \
    | (int64_t)(x)->vL << 12 | (int64_t)(x)->vW << 13 | (int64_t)(cls) << 14 | (int64_t)((x)->vreg & 7) << 19 \
    | (int64_t)((x)->vimm >= 0) << 22 | (int64_t)((x)->vimm & 255) << 24)

static int xl_vop(XLift *L, XIns *x, int cls, int t, int w, int a, int b)
{
    IRIns in = { 0 };
    in.op = IR_VOP, in.w = w, in.t = t, in.a = a, in.b = b, in.imm = XV_ENC(x, cls);
    return xl_emit(L, &in);
}

static void xl_insn(XLift *L, XIns *x);

static void xl_vex(XLift *L, XIns *x)
{
    IRFunc *f = L->f;
    int vw = x->vL ? 256 : 128, a, b, v;
    XOp t;
    switch (x->vcls) {
    case XW_BIN:
        if (x->s.kind == XO_XMM && x->s.reg == x->vvvv && x->vmap == 1 && x->vpp <= 1
            && (x->vopc == 0xef || x->vopc == 0x57 || (x->vopc >= 0xf8 && x->vopc <= 0xfb))) {
            /* zero, whatever the register held: no operand read */
            xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, XW_ZERO, IRT_V, vw, 0, 0));
            return;
        }
        if (x->s.kind == XO_XMM && x->s.reg == x->vvvv && x->vmap == 1 && x->vpp == 1
            && x->vopc >= 0x74 && x->vopc <= 0x76) {
            xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, XW_ONES, IRT_V, vw, 0, 0));
            return;
        }
        if (x->s.kind == XO_MEM && ((x->vmap == 3 && (x->vopc == 0x18 || x->vopc == 0x38))
                                    || xv_regonly(x->vmap, x->vopc, x->vpp))) {
            ir_fail(f, "a VEX instruction reading less memory than its width");
            return;
        }
        a = xl_rd(L, XV_X + x->vvvv);
        if (x->s.kind == XO_MEM && x->vmap == 1 && x->vpp >= 2)
            /* a scalar form (vminss, vmaxss, vcmpss ...): the one element, a floating load */
            b = xl_load(L, x, &x->s, x->vpp == 2 ? 32 : 64, IRT_F64);
        else
            b = x->s.kind == XO_MEM ? xl_load(L, x, &x->s, vw, IRT_V) : xl_rd(L, XV_X + x->s.reg);
        xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, XW_BIN, IRT_V, vw, a, b));
        return;
    case XW_FMA: case XW_BLENDV: {
        /* (scalar FMA forms read less memory: 99, 9b, 9d, 9f, a9, ..., bf) */
        if (x->s.kind == XO_MEM && x->vcls == XW_FMA && (x->vopc & 1) && (x->vopc & 15) >= 9) {
            ir_fail(f, "a VEX instruction reading less memory than its width");
            return;
        }
        a = xl_rd(L, XV_X + x->vvvv);
        b = x->s.kind == XO_MEM ? xl_load(L, x, &x->s, vw, IRT_V) : xl_rd(L, XV_X + x->s.reg);
        {
            IRIns in = { 0 };
            in.op = IR_VOP, in.w = vw, in.t = IRT_V, in.a = a, in.b = b;
            in.c = xl_rd(L, XV_X + (x->vcls == XW_FMA ? x->d.reg : (x->vimm >> 4) & 15));
            in.imm = XV_ENC(x, x->vcls);
            v = xl_emit(L, &in);
        }
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    case XW_UN: case XW_SHI:
        if (x->s.kind == XO_MEM && x->vmap == 1 && x->vopc == 0x5a && x->vpp == 0) {
            ir_fail(f, "a VEX instruction reading less memory than its width");
            return;
        }
        if (x->s.kind == XO_MEM && xv_bcast1(x->vmap, x->vopc, x->vpp)) {
            /* a broadcast of one element in memory (vbroadcastss, vbroadcastsd,
               vpbroadcastd, vpbroadcastq): the element a floating load, the
               instruction's memory operand again in the lowering (vfuse) */
            b = xl_load(L, x, &x->s, xv_bcast1(x->vmap, x->vopc, x->vpp), IRT_F64);
            xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, x->vcls, IRT_V, vw, 0, b));
            return;
        }
        if (x->s.kind == XO_MEM && x->vmap == 2 && x->vopc != 0x1c && x->vopc != 0x1d && x->vopc != 0x1e) {
            ir_fail(f, "a VEX instruction reading less memory than its width");
            return;
        }
        b = x->s.kind == XO_MEM ? xl_load(L, x, &x->s, vw, IRT_V) : xl_rd(L, XV_X + x->s.reg);
        v = xl_vop(L, x, x->vcls, IRT_V, vw, 0, b);
        xl_wr(L, XV_X + (x->vcls == XW_SHI ? x->vvvv : x->d.reg), v);
        return;
    case XW_BC128:
        if (x->s.kind != XO_MEM || !x->vL) {
            ir_fail(f, "a 128-bit broadcast not from memory");
            return;
        }
        b = xl_load(L, x, &x->s, 128, IRT_V);
        x->vopc = x->vopc == 0x1a ? 0x18 : 0x38, x->vmap = 3, x->vpp = 1, x->vW = 0, x->vimm = 1;
        xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, XW_BIN, IRT_V, 256, b, b));
        return;
    case XW_PTEST:
        /* the flags are read by what follows in the block (xl_cond): the
           operands and the encoding kept until then */
        a = xl_rd(L, XV_X + x->d.reg);
        b = x->s.kind == XO_MEM ? xl_load(L, x, &x->s, vw, IRT_V) : xl_rd(L, XV_X + x->s.reg);
        xl_flags(L, XF_VTEST, a, b, 32, 0);
        L->fl.venc = XV_ENC(x, XW_PTEST) & ~((int64_t)7 << 19);
        return;
    case XW_LD:
        if (x->s.kind == XO_MEM)
            v = xl_load(L, x, &x->s, vw, IRT_V);
        else
            v = xl_vop(L, x, XW_UN, IRT_V, vw, 0, xl_rd(L, XV_X + x->s.reg));
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XW_ST:
        if (x->s.kind != XO_MEM) {
            ir_fail(f, "a VEX store between registers");
            return;
        }
        xl_store(L, x, &x->s, vw, xl_rd(L, XV_X + x->d.reg));
        return;
    case XW_TOGPR:
        if (x->s.kind != XO_XMM) {
            ir_fail(f, "a VEX instruction to a general register from memory");
            return;
        }
        v = xl_vop(L, x, XW_TOGPR, IRT_I64, 32, 0, xl_rd(L, XV_X + x->s.reg));
        xl_wr(L, x->d.reg, v);
        return;
    case XW_EXTR:
        if (x->s.kind != XO_REG || x->s.reg == XR_RSP || x->s.reg == XR_RBP) {
            ir_fail(f, "a VEX extract to memory");
            return;
        }
        v = xl_vop(L, x, XW_EXTR, IRT_I64, x->vopc == 0x16 && x->vW ? 64 : 32, 0, xl_rd(L, XV_X + x->d.reg));
        xl_wr(L, x->s.reg, v);
        return;
    case XW_INS:
        if (x->s.kind != XO_REG || x->s.reg == XR_RSP || x->s.reg == XR_RBP) {
            ir_fail(f, "a VEX insert from memory");
            return;
        }
        v = xl_vop(L, x, XW_INS, IRT_V, 128, xl_rd(L, XV_X + x->vvvv), xl_rd(L, x->s.reg));
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XW_EXTR128:
        if (x->s.kind != XO_XMM) {
            ir_fail(f, "vextracti128 to memory");
            return;
        }
        v = xl_vop(L, x, XW_EXTR128, IRT_V, 128, 0, xl_rd(L, XV_X + x->d.reg));
        xl_wr(L, XV_X + x->s.reg, v);
        return;
    case XW_MOVD_TO:
        x->kind = XI_MOVD_TO;
        xl_insn(L, x);
        return;
    case XW_MOVD_FROM:
        t = x->d, x->d = x->s, x->s = t;
        x->kind = XI_MOVD_FROM;
        xl_insn(L, x);
        return;
    case XW_MOVQ_X:
        if (x->s.kind == XO_MEM) {
            x->kind = XI_MOVQ_X, x->size = 8;
            xl_insn(L, x);
        } else
            xl_wr(L, XV_X + x->d.reg, xl_vop(L, x, XW_UN, IRT_V, 128, 0, xl_rd(L, XV_X + x->s.reg)));
        return;
    case XW_MOVQ_ST:
        if (x->s.kind != XO_MEM) {
            ir_fail(f, "vmovq between registers (d6)");
            return;
        }
        t = x->d, x->d = x->s, x->s = t;
        x->kind = XI_MOVQ_XST, x->size = 8;
        xl_insn(L, x);
        return;
    case XW_VZU:
        f->vzu = 1;
        return;
    case XW_MASK: {
        /* one IR_VMASK, its address a value (an IR_ADDR of the operand,
           rdi for maskmovdqu): the frame object it points into is reached
           as through any address, and the passes take IR_VMASK as reading
           and writing any memory */
        IRIns in = { 0 };
        int st = x->vmap == 1 || (x->vopc & 2);
        if (x->vmap == 1) {
            if (x->s.kind != XO_XMM || x->vL) {
                ir_fail(f, "maskmovdqu of memory");
                return;
            }
            in.a = xl_rd(L, XV_X + x->s.reg), in.b = xl_rd(L, XV_X + x->d.reg), in.c = xl_rd(L, 7);
        } else {
            IRIns ad = { 0 };
            if (x->s.kind != XO_MEM || x->s.fs) {
                ir_fail(f, "a masked move not of memory");
                return;
            }
            if (!xl_addr(L, x, &x->s, &ad.m))
                return;
            if (ad.m.kind == IRA_SP) {
                ir_fail(f, "a masked move at the stack pointer");
                return;
            }
            ad.op = IR_ADDR, ad.t = IRT_I64;
            in.a = xl_rd(L, XV_X + x->vvvv);
            in.b = st ? xl_rd(L, XV_X + x->d.reg) : 0;
            /* (a register's address alone: its value) */
            in.c = ad.m.kind == IRA_VAL && !ad.m.index && !ad.m.disp ? ad.m.base : xl_emit(L, &ad);
        }
        in.op = IR_VMASK, in.w = vw, in.t = st ? IRT_VOID : IRT_V, in.imm = XV_ENC(x, XW_MASK);
        v = xl_emit(L, &in);
        if (!st)
            xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    }
    ir_fail(f, "a VEX instruction of no class");
}

/* mask register k's value: set in this block (the code generator's masks
   live from the kmov or the compare to the instruction after it) */
static int xl_rdk(XLift *L, int k)
{
    if (!(L->kset >> k & 1)) {
        ir_fail(L->f, "a mask register set in another block");
        return 0;
    }
    return xl_rd(L, XV_K + k);
}

static int64_t xe_imm(XIns *x, XForm *o, int cls)
{
    int64_t e = (int64_t)x->vopc | (int64_t)x->vmap << 8 | (int64_t)x->vpp << 10 | (int64_t)(x->vL & 1) << 12
        | (int64_t)x->vW << 13 | (int64_t)cls << 14;
    if (!o->R)
        e |= (int64_t)(x->vreg & 7) << 19;
    if (o->imm)
        e |= (int64_t)1 << 22 | (int64_t)(x->vimm & 255) << 24;
    if (x->vL == 2)
        e |= XE_L2;
    if (x->vz)
        e |= XE_Z;
    if (x->vb)
        e |= XE_B | (int64_t)x->vrc << 36;
    return e | (int64_t)x->vrow << 40;
}

/* whether it is an expansion or a compression (vpexpandd ...): with memory
   its size is not disp8's unit */
static int xe_pack(int map, int opc)
{
    return map == 2 && (opc == 0x62 || opc == 0x63 || (opc >= 0x88 && opc <= 0x8b));
}

/* the bits of operand kind k at length L */
static int xf_bits(int k, int L)
{
    return k == 'v' ? 128 << L : k == 'h' ? (L ? 64 << L : 128) : k == 'y' ? 256 : k == 'z' ? 512 : 128;
}

/* An EVEX instruction or one of mask registers (xd_form). An operand in
   memory is a load of what the instruction reads there before it; what
   writes memory a store after it; with a mask, one IR_VMASK (gathers,
   scatters, masked moves, expanding loads, compressing stores: only the
   elements the mask selects are read or written). The destination's old
   value, where the mask leaves elements as they were or the instruction
   reads it anyway (FMA, vpternlog, vpermt2 ...), is operand c. */
static void xl_evex(XLift *L, XIns *x)
{
    IRFunc *f = L->f;
    IRIns in = { 0 };
    XForm o;
    int map = x->vmap, opc = x->vopc, pp = x->vpp, vl = 128 << x->vL, mem = x->s.kind == XO_MEM, n, v, dk, dr, src;
    int move, full, nt;
    xf_get(&o, x->vrow);
    n = xf_unit(&o.v, x->vL, x->vW, x->vb);
    if ((xf_isv(o.R) && x->d.reg >= 16) || (xf_isv(o.V) && x->s2.reg >= 16) || (xf_isv(o.M) && !mem && x->s.reg >= 16)) {
        ir_fail(f, "a register of xmm16-31 in the one-pass code");
        return;
    }
    if (map == 1 && pp >= 2 && (opc == 0x7b || opc == 0x78) && x->vW && !x->vk && !x->vb && !mem && (opc == 0x78 || x->vL)) {
        /* vcvtusi2ss, vcvtusi2sd (gen_cvt_u64's: a builtin's keep the
           upper lanes of a value), vcvttss2usi, vcvttsd2usi: of 64 bits */
        if (opc == 0x7b) {
            in.op = IR_SITOF, in.t = IRT_F64, in.w = 64, in.imm = pp == 3 ? 64 : 32, in.cc = 1;
            in.a = xl_rd(L, x->s.reg);
            xl_wr(L, XV_X + x->d.reg, xl_emit(L, &in));
        } else {
            in.op = IR_FTOSI, in.t = IRT_I64, in.w = pp == 3 ? 64 : 32, in.imm = 64, in.cc = 2;
            in.a = xl_rd(L, XV_X + x->s.reg);
            xl_wr(L, x->d.reg, xl_emit(L, &in));
        }
        return;
    }
    /* a move of vectors: loads and stores by dst, whole when no element is
       left out */
    move = map == 1 && (opc == 0x6f || opc == 0x7f || ((opc == 0x10 || opc == 0x11 || opc == 0x28 || opc == 0x29) && pp <= 1));
    full = move && !x->vk;
    if (full && !mem) {
        int from = o.dst == 'R' ? x->s.reg : x->d.reg, to = o.dst == 'R' ? x->d.reg : x->s.reg;
        v = xl_rd(L, XV_X + from);
        if (x->vL < 2) {
            /* (the register's rest cleared: vmovdqa) */
            in.op = IR_VOP, in.t = IRT_V, in.w = vl, in.b = v;
            in.imm = 0x6f | 1 << 8 | 1 << 10 | (int64_t)x->vL << 12 | (int64_t)XW_UN << 14;
            v = xl_emit(L, &in);
        }
        xl_wr(L, XV_X + to, v);
        return;
    }
    if (full && o.dst == 'R') {
        xl_wr(L, XV_X + x->d.reg, xl_load(L, x, &x->s, vl, IRT_V));
        return;
    }
    if (full) {
        xl_store(L, x, &x->s, vl, xl_rd(L, XV_X + x->d.reg));
        return;
    }
    /* non-temporal moves (vmovntps, vmovntdq, vmovntdqa): themselves again */
    nt = (map == 1 && (opc == 0x2b || opc == 0xe7)) || (map == 2 && opc == 0x2a) || xe_pack(map, opc);
    if (mem && !x->vk && map == 1 && pp >= 2 && (opc == 0x10 || opc == 0x11)) {
        /* vmovss, vmovsd */
        if (opc == 0x10)
            xl_wr(L, XV_X + x->d.reg, xl_load(L, x, &x->s, 8 * n, IRT_F64));
        else
            xl_store(L, x, &x->s, 8 * n, xl_rd(L, XV_X + x->d.reg));
        return;
    }
    if (mem && !x->vk && !x->vb && map == 2 && (opc == 0x1a || opc == 0x1b || opc == 0x5a || opc == 0x5b)) {
        /* 16 or 32 bytes in memory to every such part: the load, and a
           shuffle of its parts (vshuff32x4 and the others) */
        in.a = in.b = xl_load(L, x, &x->s, 8 * n, IRT_V);
        x->vrow = vec_form_find(1, 3, 1, x->vW, opc & 0x40 ? 0x43 : 0x23, 0, 0);
        x->vmap = 3, x->vopc = opc & 0x40 ? 0x43 : 0x23, x->vimm = n == 32 ? 0x44 : 0;
        if (x->vrow < 0 || !xf_get(&o, x->vrow)) {
            ir_fail(f, "no shuffle of 128-bit parts");
            return;
        }
        in.op = IR_VOP, in.t = IRT_V, in.w = vl, in.imm = xe_imm(x, &o, XW_E);
        xl_wr(L, XV_X + x->d.reg, xl_emit(L, &in));
        return;
    }
    if (mem && (x->vk || o.mr == 'X' || nt)) {
        /* one IR_VMASK */
        IRIns ad = { 0 };
        XOp ao = x->s;
        if (o.V || x->vb || x->s.fs || !xf_isv(o.R)) {
            ir_fail(f, "a masked instruction with an operand in memory");
            return;
        }
        if (o.mr == 'X')
            ao.index = -1, ao.scale = 1;
        if (!xl_addr(L, x, &ao, &ad.m))
            return;
        if (ad.m.kind == IRA_SP) {
            ir_fail(f, "a masked move at the stack pointer");
            return;
        }
        ad.op = IR_ADDR, ad.t = IRT_I64;
        in.op = IR_VMASK, in.imm = xe_imm(x, &o, XW_E);
        in.c = ad.m.kind == IRA_VAL && !ad.m.index && !ad.m.disp ? ad.m.base : xl_emit(L, &ad);
        if (x->vk)
            in.k = xl_rdk(L, x->vk);
        if (o.mr == 'X') {
            if (x->s.index >= 16) {
                ir_fail(f, "a register of xmm16-31 in the one-pass code");
                return;
            }
            in.a = xl_rd(L, XV_X + x->s.index);
            in.imm |= (int64_t)(x->s.scale == 8 ? 3 : x->s.scale == 4 ? 2 : x->s.scale == 2) << 38;
        }
        if (o.dst == 'M') {
            in.t = IRT_VOID, in.w = vl, in.b = xl_rd(L, XV_X + x->d.reg);
            xl_emit(L, &in);
        } else {
            in.t = IRT_V, in.w = xf_bits(o.R, x->vL);
            if (!x->vz && x->vk)
                in.b = xl_rd(L, XV_X + x->d.reg);
            v = xl_emit(L, &in);
            xl_wr(L, XV_X + x->d.reg, v);
            if (o.mr == 'X')
                L->kset &= ~(1u << x->vk);  /* (a gather clears its mask) */
        }
        return;
    }
    in.op = IR_VOP, in.imm = xe_imm(x, &o, XW_E);
    if (o.R && o.V && map == 1 && pp <= 1 && !x->vk && !x->vb && !mem && x->s.reg == x->s2.reg && xf_isv(o.R)
        && (opc == 0xef || opc == 0x57 || (opc >= 0xf8 && opc <= 0xfb))) {
        /* zero, whatever the register held: a VEX vpxor of 128 bits */
        in.t = IRT_V, in.w = vl;
        in.imm = 0xef | 1 << 8 | 1 << 10 | (int64_t)XW_ZERO << 14;
        xl_wr(L, XV_X + x->d.reg, xl_emit(L, &in));
        return;
    }
    /* the operands */
    if (o.V && o.dst != 'V')
        in.a = xf_isv(o.V) ? xl_rd(L, XV_X + x->s2.reg) : xl_rdk(L, x->s2.reg);
    dk = o.dst == 'R' ? o.R : o.dst == 'V' ? o.V : o.dst == 'M' ? o.M : 0;
    dr = o.dst == 'R' ? x->d.reg : o.dst == 'V' ? x->s2.reg : x->s.reg;
    src = o.dst == 'M' ? 'R' : 'M';
    if (!o.dst)
        in.a = xl_rdk(L, x->d.reg);
    if (src == 'R')
        in.b = xf_isv(o.R) ? xl_rd(L, XV_X + x->d.reg) : o.R == 'k' ? xl_rdk(L, x->d.reg) : 0;
    else if (mem) {
        if (x->vb || !xf_isv(o.M)) {
            ir_fail(f, "an EVEX instruction's operand in memory");
            return;
        }
        if (n >= 16)
            in.b = xl_load(L, x, &x->s, 8 * n, IRT_V);
        else if (n >= 4)
            in.b = xl_load(L, x, &x->s, 8 * n, IRT_F64);
        else
            ir_fail(f, "an EVEX instruction's operand of 8 or 16 bits in memory");
    } else if (xf_isv(o.M))
        in.b = xl_rd(L, XV_X + x->s.reg);
    else if (o.M == 'k')
        in.b = xl_rdk(L, x->s.reg);
    else {
        if (x->s.reg == XR_RSP || x->s.reg == XR_RBP) {
            ir_fail(f, "rsp or rbp as an operand");
            return;
        }
        in.b = xl_rd(L, x->s.reg);
    }
    if (x->vk)
        in.k = xl_rdk(L, x->vk);
    if (o.rd || (x->vk && !x->vz && xf_isv(dk)))
        in.c = xl_rd(L, XV_X + dr);
    if (f->fail)
        return;
    if (!o.dst) {
        /* kortest, ktest: the flags read by what follows (xl_cond) */
        xl_flags(L, XF_VTEST, in.a, in.b, 32, 0);
        L->fl.venc = in.imm & ~((int64_t)7 << 19);
        return;
    }
    if (dk == 'k') {
        /* w: the bits that may be set */
        in.t = IRT_K;
        if (o.R == 'k' && o.M == 'k')
            in.w = opc == 0x4b ? (x->vW ? 64 : pp ? 16 : 32) : map == 3 ? (opc & 1 ? (x->vW ? 64 : 32) : (x->vW ? 16 : 8))
                : x->vW ? (pp ? 32 : 64) : pp ? 8 : 16;
        else if (map == 1 && opc == 0x92)
            in.w = pp == 3 ? (x->vW ? 64 : 32) : pp ? 8 : 16;
        else {
            /* one an element (a scalar's: one) */
            int es = o.v.esz ? o.v.esz : x->vW ? 2 : 1;
            if (map == 2 && (opc == 0x38 || opc == 0x39))
                es = x->vW ? 8 : 4;
            in.w = o.v.flags & VF_LMASK ? vl / 8 / es : 1;
        }
        v = xl_emit(L, &in);
        xl_wr(L, XV_K + dr, v);
        L->kset |= 1u << dr;
        return;
    }
    if (!xf_isv(dk)) {
        in.t = IRT_I64, in.w = x->vW && !(map == 1 && opc == 0x93 && pp == 1) ? 64 : 32;
        if (dr == XR_RSP || dr == XR_RBP) {
            ir_fail(f, "rsp or rbp as an operand");
            return;
        }
        xl_wr(L, dr, xl_emit(L, &in));
        return;
    }
    in.t = IRT_V;
    if (o.dst == 'M' && mem) {
        /* (vpmovdb, vextracti32x4 ... to memory: made, then stored) */
        in.w = n >= 16 ? 8 * n : 128;
        if (n < 4) {
            ir_fail(f, "an EVEX instruction's store of 8 or 16 bits");
            return;
        }
        v = xl_emit(L, &in);
        xl_store(L, x, &x->s, 8 * n, v);
        return;
    }
    in.w = xf_bits(dk, x->vL);
    if (o.dst == 'M' && dk != 'h' && dk != 'v')
        in.w = xf_bits(dk, 0);
    xl_wr(L, XV_X + dr, xl_emit(L, &in));
}

/* whether vector instruction in (IR_VOP) is a move of its operand
   (vmovaps, vmovups, vmovdqa, vmovdqu between registers) or a bitwise one
   lane by lane (vandps, vandnps, vorps, vxorps, vpand, vpandn, vpor, vpxor):
   each bit of its result is made of its operands' bits in the same place.
   Then a scalar operation's value may be its operand (the code generator's
   moves, fabs and the sign's xor, VEX's at x86-64-v3, in a function with
   vector code): what it makes above the low 64 bits is unknown as they are,
   and only a vector instruction reading that (xv_known) has to fail */
static int xv_lanewise(IRIns *in)
{
    int opc = (int)(in->imm & 255), map = (int)(in->imm >> 8 & 3), pp = (int)(in->imm >> 10 & 3);
    int cls = (int)(in->imm >> 14 & 31);
    if (cls == XW_E)
        return !in->k && ((map == 1 && ((opc >= 0x54 && opc <= 0x57 && pp <= 1)
                                        || (pp == 1 && (opc == 0xdb || opc == 0xdf || opc == 0xeb || opc == 0xef))))
                          || (map == 3 && opc == 0x25));
    if (cls == XW_BLENDV)
        return 1;   /* (each element of the two by the mask's own: fmin and fmax's) */
    if (map != 1)
        return 0;
    if (cls == XW_UN)
        return ((opc == 0x28 || opc == 0x10) && pp <= 1) || (opc == 0x6f && (pp == 1 || pp == 2));
    if (cls == XW_BIN)
        return (opc >= 0x54 && opc <= 0x57 && pp <= 1)
            || (pp == 1 && (opc == 0xdb || opc == 0xdf || opc == 0xeb || opc == 0xef));
    return 0;
}

/* whether vector value v is one whose register's every bit the IR knows:
   a vector, or a floating value a load or a move from a general register
   made (zero above it); through block parameters, every argument so, and
   through xv_lanewise's instructions, every operand so */
/* whether vector instruction in is a scalar form (vaddss, vsubss, vmulss,
   vdivss, vcmpss and their sd ones): the low element made of its two
   operands' low elements, the rest of the result its first operand's. Its
   value is known as far as that operand's is, like a lane-wise one's
   (xv_known), and nothing above the second operand's low element is read */
static int xv_scalarform(IRIns *in)
{
    int opc = (int)(in->imm & 255), map = (int)(in->imm >> 8 & 3), pp = (int)(in->imm >> 10 & 3);
    int cls = (int)(in->imm >> 14 & 31);
    if (in->op == IR_VOP && cls == XW_E) {
        /* (a mask's own rule: xe_scalar) */
        XForm o;
        return !in->k && xf_get(&o, XE_ROW(in->imm)) && !(o.v.flags & VF_LMASK) && o.dst == 'R' && o.V && !o.rd
            && xf_isv(o.R) && xf_isv(o.M);
    }
    return in->op == IR_VOP && cls == XW_BIN && map == 1 && pp >= 2
        && (opc == 0x58 || opc == 0x59 || opc == 0x5c || opc == 0x5d || opc == 0x5e || opc == 0x5f || opc == 0xc2);
}

static int xv_unk, xv_unkv; /* the value xv_known last refused, and its operation (the reason; xv_whole) */
static int xv_known(IRFunc *f, int v, unsigned char *seen)
{
    IRIns *d;
    int i, e, k;
    v = ir_res(f, v);
    if (!v || seen[v])
        return 1;
    seen[v] = 1;
    if (f->v[v].kind == 1) {
        IRBlock *pb = &f->b[f->v[v].block];
        for (k = 0; k < pb->nparam && pb->param[k] != v; k++)
            ;
        if (k == pb->nparam)
            return 0;
        for (i = 0; i < pb->npred; i++) {
            IRBlock *q = &f->b[pb->pred[i]];
            for (e = 0; e < (q->term == IRT_CBR ? 2 : q->term == IRT_BR ? 1 : 0); e++)
                if (q->succ[e].to == f->v[v].block && k < q->succ[e].nargs
                    && !xv_known(f, q->succ[e].args[k], seen))
                    return 0;
        }
        return 1;
    }
    d = ir_def(f, v);
    if (!d)
        return 1;  /* (an entry value: the caller's register, as it was) */
    if (d->op == IR_VOP && xv_lanewise(d))
        return (!d->a || xv_known(f, d->a, seen)) && (!d->b || xv_known(f, d->b, seen))
            && (!d->c || xv_known(f, d->c, seen));
    if (xv_scalarform(d))
        return !d->a || xv_known(f, d->a, seen);
    if (d->t == IRT_V || d->op == IR_ENTRY || d->op == IR_UNDEF)
        return 1;
    if (d->op == IR_LOAD)
        return 1;
    if (d->op == IR_BITCAST && f->v[ir_res(f, d->a)].t == IRT_I64) {
        /* a move from a general register; not movss or movsd between two
           registers (XI_MOVSF: the low 32 bits put into the other's, or
           the low 64 taken through general bits, xl_movsd_rr): its
           register keeps the rest of what it had */
        IRIns *e = ir_def(f, ir_res(f, d->a));
        if (!(e && (e->op == IR_BITCAST || (e->op == IR_INSERT && e->w == 32))))
            return 1;
    }
    xv_unk = d->op, xv_unkv = v;
    return 0;
}

/* in a function with vector code but no value wider than 128 bits, a
   move of 128 bits between registers (vmovaps, vmovapd, vmovdqa ...: the
   code generator's moves of floating values, VEX's at x86-64-v3) its
   operand's value: what it makes is all its operand is (with 256-bit
   values the move would clear the upper half: kept) */
static void xv_moves(IRFunc *f)
{
    int i, j;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++)
            if (f->b[i].ins[j].w > 128 || f->b[i].ins[j].op == IR_VLOOP)
                return;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            if (in->op == IR_VOP && in->dst && in->b && !in->a && !(in->imm >> 12 & 1)
                && (int)(in->imm >> 14 & 31) == XW_UN && xv_lanewise(in))
                ir_alias(f, in, ir_res(f, in->b));
        }
}

/* whether vector instruction in reads only the low element of its second
   operand: a broadcast of a register's (vbroadcastss, vbroadcastsd,
   vpbroadcastb/w/d/q) or a scalar form. A scalar operation's value may be
   there: what its register holds above is not read */
static int xv_lowonly(IRIns *in)
{
    int opc = (int)(in->imm & 255), map = (int)(in->imm >> 8 & 3), pp = (int)(in->imm >> 10 & 3);
    int cls = (int)(in->imm >> 14 & 31);
    if (cls == XW_E) {
        /* (the element's kind x where the result is a vector of the
           length: a broadcast, vpmovzx) or a scalar's */
        XForm o;
        return xf_get(&o, XE_ROW(in->imm)) && o.dst == 'R' && ((o.M == 'x' && !o.V && o.v.tup != T_NONE && o.v.esz <= 8 && o.v.esz)
                                                                || (!(o.v.flags & VF_LMASK) && xf_isv(o.M)));
    }
    if (cls == XW_UN && map == 2 && pp == 1)
        return opc == 0x18 || opc == 0x19 || opc == 0x58 || opc == 0x59 || opc == 0x78 || opc == 0x79;
    return xv_scalarform(in);
}

/* A scalar sum, difference, product or quotient whose register a vector
   instruction reads whole (_mm_add_ss and the like: the low element
   computed, the rest the first operand's): when the first operand is a
   vector the IR knows, the operation becomes the vector instruction it was
   (vaddss ..., an IR_VOP no pass reorders), its value a vector. Right after
   the lifting, so a and b are still the instruction's own operands. 1
   when value v is one now */
static int xv_whole(IRFunc *f, int v, unsigned char *seen)
{
    IRIns *d = ir_def(f, ir_res(f, v));
    int opc;
    if (!d || !f->vmode || d->t != IRT_F64 || (d->w != 32 && d->w != 64) || !d->a || !d->b || d->c)
        return 0;
    switch (d->op) {
    case IR_FADD: opc = 0x58; break;
    case IR_FMUL: opc = 0x59; break;
    case IR_FSUB: opc = 0x5c; break;
    case IR_FDIV: opc = 0x5e; break;
    default: return 0;
    }
    memset(seen, 0, f->nvals + 1);
    if (!xv_known(f, d->a, seen))
        return 0;
    d->imm = (int64_t)opc | (int64_t)1 << 8 | (int64_t)(d->w == 32 ? 2 : 3) << 10 | (int64_t)XW_BIN << 14;
    d->op = IR_VOP, d->t = IRT_V, d->w = 128;
    f->v[d->dst].t = IRT_V;
    return 1;
}

/* (the reason names the reader: a store, or the instruction's map, prefix
   and opcode) */
static void xv_check_fail(IRFunc *f, IRIns *in)
{
    static char why[128];
    const char *o = xv_unk >= 0 && xv_unk < IR_OPCOUNT ? ir_opname[xv_unk] : "?";
    if (in->op == IR_VOP)
        snprintf(why, sizeof why, "a vector instruction reads a register a scalar operation wrote (%s; map %d pp %d opcode %02x)",
                 o, (int)(in->imm >> 8 & 3), (int)(in->imm >> 10 & 3), (int)(in->imm & 255));
    else
        snprintf(why, sizeof why, "a vector instruction reads a register a scalar operation wrote (%s; a store of %d bits)", o, in->w);
    ir_fail(f, why);
}

/* IR.15: after the lifting, each vector instruction's operands and each
   vector store's value are such values; else the function stays as it was */
static void xv_check(IRFunc *f)
{
    unsigned char *seen = pecc_malloc(f->nvals + 1);
    int i, j;
    for (i = 0; i < f->nblocks && !f->fail; i++)
        for (j = 0; j < f->b[i].nins && !f->fail; j++) {
            IRIns *in = &f->b[i].ins[j];
            int ops[2], k, n;
            ops[0] = ops[1] = 0;
            if (in->op == IR_VOP && (xv_lanewise(in) || xv_scalarform(in)))
                continue;   /* (its readers: xv_known) */
            if (in->op == IR_VOP) {
                int cls = (int)(in->imm >> 14 & 31);
                ops[0] = in->a;
                if (cls != XW_INS && !xv_lowonly(in) && f->v[ir_res(f, in->b)].t != IRT_K)
                    ops[1] = in->b;
                if (in->c) {
                    memset(seen, 0, f->nvals + 1);
                    if (f->v[ir_res(f, in->c)].t != IRT_I64 && !xv_known(f, in->c, seen))
                        xv_check_fail(f, in);
                }
            } else if (in->op == IR_STORE && in->w > 64)
                ops[0] = in->a;
            else if (in->op == IR_VMASK && XE_CLS(in->imm) == XW_E) {
                XForm o;    /* (a scalar's store: the low element only) */
                ops[0] = in->a;
                if (xf_get(&o, XE_ROW(in->imm)) && (o.v.flags & VF_LMASK))
                    ops[1] = in->b;
            } else if (in->op == IR_VMASK)
                ops[0] = in->a, ops[1] = in->b;
            for (k = 0; k < 2; k++) {
                int v = ir_res(f, ops[k]);
                if (!v || f->v[v].t == IRT_I64 || f->v[v].t == IRT_K)
                    continue;
                /* (each scalar operation found under it made whole, while
                   there is one: the count bounds the tries) */
                for (n = 0; n < 64; n++) {
                    memset(seen, 0, f->nvals + 1);
                    if (xv_known(f, v, seen))
                        break;
                    if (!xv_whole(f, xv_unkv, seen)) {
                        n = 64;
                        break;
                    }
                }
                if (n >= 64)
                    xv_check_fail(f, in);
            }
        }
    pecc_free(seen);
}

static void xl_insn(XLift *L, XIns *x)
{
    IRFunc *f = L->f;
    int a, b, v, w = x->size * 8, op, unpck = L->unpck;
    L->orig = x->at;
    L->unpck = 0;
    if (unpck && x->kind != XI_CVTP) {
        ir_fail(f, "unpckl without its conversion");
        return;
    }
    switch (x->kind) {
    case XI_NOP:
        return;
    case XI_UNPCK:
        /* nothing yet: the conversion after it does the pair's work */
        L->unpck = 1 + x->d.reg + (x->sub ? 32 : 0);
        return;
    case XI_CVTP:
        if (unpck != 1 + x->d.reg + (x->sub ? 32 : 0)) {
            ir_fail(f, "cvtps2pd or cvtpd2ps alone");
            return;
        }
        a = xl_rd(L, XV_X + x->d.reg);
        if (!x->sub) {
            /* unpcklps x, x; cvtps2pd x, x: the low 64 bits are the
               double of the low float, as cvtss2sd's */
            v = xl_op(L, IR_FCVT, 32, IRT_F64, a, 0, 0);
        } else {
            /* unpcklpd x, x; cvtpd2ps x, x: the float of the low double,
               twice, in the low 64 bits */
            int fl = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_op(L, IR_FCVT, 64, IRT_F64, a, 0, 0), 0, 0);
            int lo = xl_op(L, IR_ZEXT, 32, IRT_I64, fl, 0, 0);
            int hi = xl_op(L, IR_SHL, 64, IRT_I64, lo, xl_const(L, 32), 0);
            v = xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, IR_OR, 64, IRT_I64, lo, hi, 0), 0, 0);
        }
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_MOV:
        if (x->d.kind == XO_REG && x->s.kind == XO_REG && x->d.reg == XR_RSP && x->s.reg == XR_RBP
            && x->size == 8 && x->at + 3 < ind && cur_text_section->data[x->at + 3] == 0xe8)
            /* the stack protector's failure (x86_64-gen.c's ssp_tail: mov
               %rbp, %rsp; call __stack_chk_fail, which does not return):
               here rsp is the frame's, a constant below rbp, so the call
               needs no move */
            return;
        if (x->d.kind == XO_REG && x->s.kind == XO_REG
            && (x->s.reg == XR_RSP) && x->size == 8 && x->d.reg != XR_RBP && x->d.reg != XR_RSP) {
            xl_wr(L, x->d.reg, xl_sp(L));
            return;
        }
        if (x->d.kind == XO_REG && x->d.reg == XR_RSP && x->size == 8
            && !(x->s.kind == XO_REG && (x->s.reg == XR_RSP || x->s.reg == XR_RBP))) {
            /* mov v, %rsp: the stack pointer saved before a VLA (or an
               over-aligned call) back */
            xl_spset(L, xl_src(L, x, &x->s, 8));
            return;
        }
        v = xl_src(L, x, &x->s, x->size);
        if (x->d.kind == XO_REG && x->size >= 4 && x->s.kind == XO_IMM && x->s.imm == 0
            && x->d.reg == 2)
            ; /* below: rdx_zero */
        xl_dst(L, x, &x->d, x->size, v);
        if (x->d.kind == XO_REG && x->d.reg == 2 && x->s.kind == XO_IMM && x->s.imm == 0
            && !xl_rel_at(L, x->s.imm_at) && x->size >= 4)
            L->rdx_zero = 1;
        return;
    case XI_MOVZX:
        v = xl_src(L, x, &x->s, x->ssize);
        v = xl_op(L, IR_ZEXT, x->ssize * 8, IRT_I64, v, 0, 0);
        xl_dst(L, x, &x->d, x->size, v);
        return;
    case XI_MOVSX:
        v = xl_src(L, x, &x->s, x->ssize);
        v = xl_op(L, IR_SEXT, x->ssize * 8, IRT_I64, v, 0, 0);
        xl_dst(L, x, &x->d, x->size, v);
        return;
    case XI_LEA: {
        IRIns in = { 0 };
        if (x->d.reg == XR_RSP || x->d.reg == XR_RBP) {
            ir_fail(f, "lea into rsp or rbp");
            return;
        }
        if (x->s.fs) {
            ir_fail(f, "lea of %fs:");
            return;
        }
        if (!xl_addr(L, x, &x->s, &in.m))
            return;
        in.op = IR_ADDR, in.t = IRT_I64;
        if (in.m.kind == IRA_FP && !in.m.index && in.m.disp < 0) {
            /* a local object's own address (the front's ir_lstart_note):
               objlo and objhi its displacement (ir_promote) */
            int k;
            for (k = 0; k < ir_nlstarts; k++)
                if (ir_lstarts[k].sec == cur_text_section && ir_lstarts[k].at == x->at
                    && ir_lstarts[k].disp == in.m.disp)
                    in.objlo = in.objhi = (int)in.m.disp;
        }
        v = xl_emit(L, &in);
        xl_dst(L, x, &x->d, x->size, v);
        return;
    }
    case XI_ALU:
        if (x->d.kind == XO_REG && x->d.reg == XR_RSP && x->size == 8
            && (x->s.kind != XO_IMM || x->sub == XA_AND)
            && (x->sub == XA_ADD || x->sub == XA_SUB || x->sub == XA_AND)
            && !(x->s.kind == XO_REG && (x->s.reg == XR_RSP || x->s.reg == XR_RBP))) {
            /* the stack moves by a run-time amount (a VLA: sub %r, %rsp)
               or is aligned (and $-16, %rsp): rsp a value, IR_SPSET */
            a = xl_sp(L);
            b = xl_src(L, x, &x->s, 8);
            v = xl_op(L, x->sub == XA_ADD ? IR_ADD : x->sub == XA_SUB ? IR_SUB : IR_AND, 64, IRT_I64, a, b, 0);
            xl_spset(L, v);
            L->fl.kind = XF_NONE, L->fl.lost = "rsp moved";
            return;
        }
        if (x->d.kind == XO_REG && x->d.reg == XR_RSP) {
            /* the stack moves: add or sub of a constant */
            IRIns in = { 0 };
            if (x->size != 8 || x->s.kind != XO_IMM || xl_rel_at(L, x->s.imm_at)
                || (x->sub != XA_ADD && x->sub != XA_SUB)) {
                ir_fail(f, "rsp changed other than by a constant");
                return;
            }
            in.op = IR_SPADJ;
            in.imm = x->sub == XA_ADD ? x->s.imm : -x->s.imm;
            L->sp -= in.imm;
            xl_emit(L, &in);
            L->fl.kind = XF_NONE, L->fl.lost = "rsp moved";
            return;
        }
        if (x->sub == XA_XOR && x->d.kind == XO_REG && x->s.kind == XO_REG
            && x->d.reg == x->s.reg) {
            /* the zero idiom */
            v = xl_const(L, 0);
            xl_dst(L, x, &x->d, x->size, v);
            xl_flags(L, XF_LOGIC, 0, 0, w, v);
            if (x->d.reg == 2)
                L->rdx_zero = 1;
            return;
        }
        a = xl_src(L, x, &x->d, x->size);
        b = xl_src(L, x, &x->s, x->size);
        if (x->sub == XA_CMP) {
            xl_flags(L, XF_SUBF, a, b, w, 0);
            return;
        }
        if (x->sub == XA_ADC || x->sub == XA_SBB) {
            /* with the carry of the add or sub before (the halves of
               __int128); the flags after it not modelled */
            int c = xl_carry(L, w);
            if (!c) {
                ir_fail(f, "adc or sbb after a carry not modelled");
                return;
            }
            v = xl_op(L, x->sub == XA_ADC ? IR_ADD : IR_SUB, w, IRT_I64, a, b, 0);
            v = xl_op(L, x->sub == XA_ADC ? IR_ADD : IR_SUB, w, IRT_I64, v, c, 0);
            xl_dst(L, x, &x->d, x->size, v);
            L->fl.kind = XF_NONE, L->fl.lost = "adc/sbb";
            return;
        }
        op = x->sub == XA_ADD ? IR_ADD : x->sub == XA_OR ? IR_OR : x->sub == XA_AND ? IR_AND
           : x->sub == XA_SUB ? IR_SUB : IR_XOR;
        v = xl_op(L, op, w, IRT_I64, a, b, 0);
        xl_dst(L, x, &x->d, x->size, v);
        if (op == IR_SUB)
            xl_flags(L, XF_SUBF, a, b, w, v);
        else if (op == IR_ADD)
            xl_flags(L, XF_ADDF, a, b, w, v);
        else
            xl_flags(L, XF_LOGIC, a, b, w, v);
        return;
    case XI_TEST:
        a = xl_src(L, x, &x->d, x->size);
        b = xl_src(L, x, &x->s, x->size);
        v = a == b ? a : xl_op(L, IR_AND, w, IRT_I64, a, b, 0);
        xl_flags(L, XF_LOGIC, a, b, w, v);
        return;
    case XI_NOT: case XI_NEG:
        a = xl_src(L, x, &x->d, x->size);
        v = xl_op(L, x->kind == XI_NOT ? IR_NOT : IR_NEG, w, IRT_I64, a, 0, 0);
        xl_dst(L, x, &x->d, x->size, v);
        L->fl.kind = XF_NONE, L->fl.lost = "not/neg"; /* neg's CF is not modelled */
        return;
    case XI_IMUL:
        if (x->s2.kind == XO_IMM) {
            a = xl_src(L, x, &x->s, x->size);
            b = xl_src(L, x, &x->s2, x->size);
        } else {
            a = xl_src(L, x, &x->d, x->size);
            b = xl_src(L, x, &x->s, x->size);
        }
        v = xl_op(L, IR_MUL, w, IRT_I64, a, b, 0);
        xl_dst(L, x, &x->d, x->size, v);
        L->fl.kind = XF_NONE, L->fl.lost = "imul";
        return;
    case XI_MUL1: {
        /* mul r/m (64 bits): rax the low half of rax * r/m, rdx the high */
        int lo, hi;
        if (x->size != 8) {
            ir_fail(f, "mul of fewer than 64 bits");
            return;
        }
        a = xl_rd(L, 0);
        b = xl_src(L, x, &x->d, x->size);
        lo = xl_op(L, IR_MUL, 64, IRT_I64, a, b, 0);
        hi = xl_op(L, IR_UMULH, 64, IRT_I64, a, b, 0);
        xl_wr(L, 0, lo);
        xl_wr(L, 2, hi);
        L->rdx_sx = L->rdx_zero = 0;
        /* CF and OF: the high half is not 0 (the overflow builtins' mul) */
        xl_flags(L, XF_MULF, a, b, 64, hi);
        return;
    }
    case XI_DIV: case XI_IDIV: {
        int q, r;
        if (x->size < 4) {
            ir_fail(f, "byte or word division");
            return;
        }
        if (x->kind == XI_IDIV ? L->rdx_sx != x->size : !L->rdx_zero) {
            ir_fail(f, "division of a dividend wider than rax");
            return;
        }
        a = xl_rd(L, 0);
        b = xl_src(L, x, &x->d, x->size);
        q = xl_op(L, x->kind == XI_IDIV ? IR_SDIV : IR_UDIV, w, IRT_I64, a, b, 0);
        r = xl_op(L, x->kind == XI_IDIV ? IR_SREM : IR_UREM, w, IRT_I64, a, b, 0);
        xl_wr(L, 0, q);
        xl_wr(L, 2, r);
        L->fl.kind = XF_NONE, L->fl.lost = "div";
        return;
    }
    case XI_SHIFT: {
        static const int sop[8] = { IR_ROL, IR_ROR, 0, 0, IR_SHL, IR_LSHR, IR_SHL, IR_ASHR };
        if (x->s.kind == XO_REG && x->s.reg != 1) {
            ir_fail(f, "shift count");
            return;
        }
        a = xl_src(L, x, &x->d, x->size);
        b = x->s.kind == XO_REG ? xl_rd(L, 1) : xl_const(L, x->s.imm);
        v = xl_op(L, sop[x->sub], w, IRT_I64, a, b, 0);
        xl_dst(L, x, &x->d, x->size, v);
        L->fl.kind = XF_NONE, L->fl.lost = "a shift"; /* a shift by 0 leaves the flags */
        return;
    }
    case XI_CDQ:
        /* cltd / cqto: rdx = the sign of eax / rax (cwtd: not modelled) */
        if (x->size < 4) {
            ir_fail(f, "cwtd");
            return;
        }
        a = xl_rd(L, 0);
        v = xl_op(L, IR_ASHR, w, IRT_I64, a, xl_const(L, w - 1), 0);
        xl_wr(L, 2, v);
        L->rdx_sx = x->size;
        return;
    case XI_CWDE:
        /* cwtl / cltq: eax = sign-extended ax / rax = eax (cbtw: no) */
        if (x->size < 4) {
            ir_fail(f, "cbtw");
            return;
        }
        a = xl_rd(L, 0);
        v = xl_op(L, IR_SEXT, w / 2, IRT_I64, a, 0, 0);
        if (w == 32)
            v = xl_op(L, IR_ZEXT, 32, IRT_I64, v, 0, 0);
        xl_wr(L, 0, v);
        return;
    case XI_PUSH: {
        IRIns in = { 0 };
        XOp m = { 0 };
        if (x->s.kind == XO_REG && (x->s.reg == XR_RSP || x->s.reg == XR_RBP)) {
            ir_fail(f, "push of rsp or rbp");
            return;
        }
        v = xl_src(L, x, &x->s, 8);
        in.op = IR_SPADJ, in.imm = -8;
        xl_emit(L, &in);
        L->sp += 8;
        m.kind = XO_MEM, m.base = XR_RSP, m.index = -1, m.scale = 1;
        xl_store(L, x, &m, 64, v);
        return;
    }
    case XI_POP: {
        IRIns in = { 0 };
        XOp m = { 0 };
        if (x->d.reg == XR_RSP || x->d.reg == XR_RBP) {
            ir_fail(f, "pop into rsp or rbp");
            return;
        }
        m.kind = XO_MEM, m.base = XR_RSP, m.index = -1, m.scale = 1;
        v = xl_load(L, x, &m, 64, IRT_I64);
        in.op = IR_SPADJ, in.imm = 8;
        xl_emit(L, &in);
        L->sp -= 8;
        xl_wr(L, x->d.reg, v);
        return;
    }
    case XI_CALL: {
        /* (a preserve_none callee writes rbx and r12-r15 too) */
        static const signed char clob[] = { 1, 6, 7, 8, 9, 10, 11, 3, 12, 13, 14, 15 };
        IRIns in = { 0 };
        int k, call, ret = 15, nclob = 7;
        unsigned ymm;
        if (x->sub) {
            if (x->s.kind == XO_REG && (x->s.reg == XR_RSP || x->s.reg == XR_RBP)) {
                ir_fail(f, "call through rsp or rbp");
                return;
            }
            in.c = xl_src(L, x, &x->s, 8);
        } else {
            XRel *r = xl_rel_at(L, x->rel_at);
            if (!r) {
                /* a function of this section before this one */
                if (x->target >= L->base && x->target < L->end) {
                    ir_fail(f, "a call into the function itself");
                    return;
                }
                in.rel.type = IR_REL_SECT, in.rel.addend = x->target;
            } else {
                in.rel.type = r->type, in.rel.sym = r->sym;
                in.rel.addend = r->addend + 4; /* the target from the symbol */
            }
        }
        in.op = IR_CALL, in.t = IRT_I64;
        {
            /* the registers the call reads: those gfunc_call filled
               (ir_call_note), else every argument register */
            int nint = 6, nsse = 8, al = 1, c;
            unsigned imask = 0;
            ymm = 0;
            for (c = 0; c < ir_ncalls; c++)
                if (ir_calls[c].sec == cur_text_section && ir_calls[c].end == x->at + x->len) {
                    nint = ir_calls[c].nint, nsse = ir_calls[c].nsse, al = ir_calls[c].al;
                    ret = ir_calls[c].ret;
                    in.scope = 1 + xl_scope_eff(ir_calls[c].scope);
                    in.conv = ir_calls[c].conv;
                    imask = ir_calls[c].imask;
                    ymm = ir_calls[c].ymm;
                    break;
                }
            if (x->tail != !!(in.conv & IR_CONV_TAIL)) {
                ir_fail(f, "a musttail jump without its note");
                return;
            }
            if (pecc_state->nosse)
                nsse = 0, ret &= 3; /* -mgeneral-regs-only: no xmm register is an argument or a result */
            if (in.conv & IR_CONV_PN) {
                /* preserve_none: twelve general registers (those noted), no al */
                in.naux = XC_PN_NAUX;
                in.aux = pecc_malloc(XC_PN_NAUX * sizeof *in.aux);
                for (k = 0; k < XC_PN_NAUX; k++)
                    in.aux[k] = (k < 12 ? imask >> xc_pn_args[k] & 1 : k - 12 < nsse) ? xl_rd(L, xc_pn_args[k]) : 0;
                nclob = (int)(sizeof clob / sizeof *clob);
            } else {
                in.naux = XC_NAUX;
                in.aux = pecc_malloc(XC_NAUX * sizeof *in.aux);
                for (k = 0; k < XC_NAUX; k++)
                    in.aux[k] = (k < 6 ? k < nint : k == 6 ? al : k - 7 < nsse) ? xl_rd(L, xc_args[k]) : 0;
            }
            /* vectors of 32 bytes in ymm registers (ir_call_ymm): the call is
               of 256 bits (the lowering keeps whole registers, makes no
               vzeroupper before it); a vector result is a vector value of
               its width (xv_known's, spilled and moved whole) */
            if ((ymm & 511) && !f->vmode) {
                ir_fail(f, "a ymm argument or result without vector code");
                return;
            }
            if (ymm & 255)
                in.w = ymm >> 16 ? 512 : 256;
        }
        call = xl_emit(L, &in);
        if (x->tail)
            return; /* (a jump: nothing after it, IRT_STOP) */
        /* its results right after it (the lowering takes the CALLRES
           values that follow the call), then the registers the call's
           type returns nothing in (or -mgeneral-regs-only: no result in
           xmm0 or xmm1): a value of one after the call is no C value's */
        for (k = 0; k < 4; k++) {
            IRIns res = { 0 };
            if (!(ret >> k & 1))
                continue;
            res.op = IR_CALLRES, res.t = k < 2 ? IRT_I64 : IRT_F64, res.a = call, res.imm = k;
            if (k == 2 && (ymm >> 8 & 1))
                res.t = IRT_V, res.w = ymm >> 10 & 1 ? 512 : 256;
            else if (k == 2 && (ymm >> 9 & 1) && f->vmode)
                res.t = IRT_V, res.w = 128; /* (a vector of 16 bytes: the whole register) */
            v = xl_emit(L, &res);
            xl_wr(L, k == 0 ? 0 : k == 1 ? 2 : XV_X + k - 2, v);
        }
        for (k = 0; k < 4; k++) {
            IRIns res = { 0 };
            if (ret >> k & 1)
                continue;
            res.op = IR_UNDEF, res.t = k < 2 ? IRT_I64 : IRT_F64;
            xl_wr(L, k == 0 ? 0 : k == 1 ? 2 : XV_X + k - 2, xl_emit(L, &res));
        }
        for (k = 0; k < nclob; k++) {
            IRIns u = { 0 };
            u.op = IR_UNDEF, u.t = IRT_I64;
            xl_wr(L, clob[k], xl_emit(L, &u));
        }
        for (k = 2; k < 16; k++) {
            IRIns u = { 0 };
            u.op = IR_UNDEF, u.t = IRT_F64;
            xl_wr(L, XV_X + k, xl_emit(L, &u));
        }
        L->fl.kind = XF_NONE, L->fl.lost = "a call";
        return;
    }
    case XI_SETCC:
        v = xl_cond(L, x->cc);
        xl_dst(L, x, &x->d, 1, v);
        return;
    case XI_CMOV:
        if (x->size < 4) {
            ir_fail(f, "cmov of a word");
            return;
        }
        a = xl_cond(L, x->cc);
        b = xl_src(L, x, &x->s, x->size);
        v = xl_op(L, IR_SELECT, w, IRT_I64, a, b, xl_rd(L, x->d.reg));
        xl_dst(L, x, &x->d, x->size, v);
        return;
    case XI_MOVS: case XI_STOS: {
        int dst = xl_rd(L, 7), cnt, n, sz = x->size;
        if (x->kind == XI_MOVS && !x->rep && xa_irmemv) {
            /* IR.20 (irmemv): one movs a copy of one element, which
               ir_memv joins with the next ones of a struct's copy */
            int src = xl_rd(L, 6);
            xl_op(L, IR_MEMCPY, 0, IRT_VOID, dst, src, xl_const(L, 1));
            f->b[L->bi].ins[f->b[L->bi].nins - 1].imm = sz;
            xl_wr(L, 7, xl_op(L, IR_ADD, 64, IRT_I64, dst, xl_const(L, sz), 0));
            xl_wr(L, 6, xl_op(L, IR_ADD, 64, IRT_I64, src, xl_const(L, sz), 0));
            return;
        }
        if (x->kind == XI_MOVS && !x->rep) {
            /* one movs: one element from (%rsi) to (%rdi), both moved on */
            IRIns ld = { 0 }, st = { 0 };
            int src = xl_rd(L, 6);
            ld.op = IR_LOAD, ld.w = sz * 8, ld.t = IRT_I64;
            ld.m.kind = IRA_VAL, ld.m.base = src, ld.m.scale = 1;
            v = xl_emit(L, &ld);
            st.op = IR_STORE, st.w = sz * 8, st.a = v;
            st.m.kind = IRA_VAL, st.m.base = dst, st.m.scale = 1;
            xl_emit(L, &st);
            xl_wr(L, 7, xl_op(L, IR_ADD, 64, IRT_I64, dst, xl_const(L, sz), 0));
            xl_wr(L, 6, xl_op(L, IR_ADD, 64, IRT_I64, src, xl_const(L, sz), 0));
            return;
        }
        cnt = xl_rd(L, 1);
        if (x->kind == XI_MOVS)
            xl_op(L, IR_MEMCPY, 0, IRT_VOID, dst, xl_rd(L, 6), cnt);
        else
            xl_op(L, IR_MEMSET, w, IRT_VOID, dst, xl_rd(L, 0), cnt);
        f->b[L->bi].ins[f->b[L->bi].nins - 1].imm = sz;
        n = xl_op(L, IR_SHL, 64, IRT_I64, cnt, xl_const(L, sz == 8 ? 3 : sz == 4 ? 2 : sz == 2 ? 1 : 0), 0);
        xl_wr(L, 7, xl_op(L, IR_ADD, 64, IRT_I64, dst, n, 0));
        if (x->kind == XI_MOVS)
            xl_wr(L, 6, xl_op(L, IR_ADD, 64, IRT_I64, xl_rd(L, 6), n, 0));
        xl_wr(L, 1, xl_const(L, 0));
        return;
    }
    case XI_XCHG: {
        int v2;
        if (x->d.reg == XR_RSP || x->d.reg == XR_RBP || x->s.reg == XR_RSP || x->s.reg == XR_RBP) {
            ir_fail(f, "xchg of rsp or rbp");
            return;
        }
        v = xl_src(L, x, &x->d, x->size);
        v2 = xl_src(L, x, &x->s, x->size);
        xl_dst(L, x, &x->d, x->size, v2);
        xl_dst(L, x, &x->s, x->size, v);
        return;
    }
    case XI_BSWAP:
        if (x->size < 4) {
            ir_fail(f, "bswap of a word");
            return;
        }
        v = xl_op(L, IR_BSWAP, w, IRT_I64, xl_rd(L, x->d.reg), 0, 0);
        xl_dst(L, x, &x->d, x->size, v);
        return;
    case XI_BTX: {
        /* a bit set, cleared or flipped: or, and, xor with a constant
           (pecc's fabs: btr $63); bt changes only the flags, which
           nothing may read (CF is not modelled) */
        int k, wb = x->size * 8;
        int64_t m;
        if (x->size < 4) {
            ir_fail(f, "bit test of a word");
            return;
        }
        k = (int)(x->s.imm & (wb - 1));
        m = (int64_t)((uint64_t)1 << k);
        if (x->sub != 4) {
            a = xl_src(L, x, &x->d, x->size);
            v = xl_op(L, x->sub == 5 ? IR_OR : x->sub == 6 ? IR_AND : IR_XOR, w, IRT_I64, a,
                      xl_const(L, x->sub == 6 ? (wb == 64 ? ~m : (int64_t)(uint32_t)~m) : m), 0);
            xl_dst(L, x, &x->d, x->size, v);
        }
        L->fl.kind = XF_NONE, L->fl.lost = "a bit set/reset";
        return;
    }
    case XI_POPCNT: case XI_LZCNT: case XI_TZCNT:
        if (x->size < 4) {
            ir_fail(f, "bit count of a word");
            return;
        }
        a = xl_src(L, x, &x->s, x->size);
        v = xl_op(L, x->kind == XI_POPCNT ? IR_POPCNT : x->kind == XI_LZCNT ? IR_LZCNT : IR_TZCNT,
                  w, IRT_I64, a, 0, 0);
        xl_dst(L, x, &x->d, x->size, v);
        L->fl.kind = XF_NONE, L->fl.lost = "popcnt/lzcnt/tzcnt";
        return;
    case XI_PREFETCH: {
        /* the address (an IR_ADDR) and IR_PREFETCH of it, the hint in imm */
        IRIns in = { 0 };
        if (x->s.fs) {
            ir_fail(f, "prefetch of %fs:");
            return;
        }
        if (!xl_addr(L, x, &x->s, &in.m))
            return;
        in.op = IR_ADDR, in.t = IRT_I64;
        v = xl_emit(L, &in);
        memset(&in, 0, sizeof in);
        in.op = IR_PREFETCH, in.w = 64, in.t = IRT_VOID, in.a = v, in.imm = x->sub;
        xl_emit(L, &in);
        return;
    }
    case XI_GPRV: {
        /* (BMI's): andn ~s2 & s; blsr, blsmsk, blsi of s into s2; bzhi,
           bextr of s by s2; pdep, pext of s2 by the mask s; mulx: rdx * s,
           the low half into s2, the high into d (written last: d's when
           they are one register). The flags lost */
        int pp = x->vpp, opc = x->vopc, sz = x->size, wb = sz * 8, s, s2;
        L->fl.kind = XF_NONE, L->fl.lost = "a BMI instruction";
        s = xl_src(L, x, &x->s, sz);
        if (opc == 0xf3) {
            int k = x->vreg;
            if (pp || k < 1 || k > 3) {
                ir_fail(f, "a VEX f3 instruction");
                return;
            }
            v = k == 3 ? xl_op(L, IR_AND, wb, IRT_I64, s, xl_op(L, IR_NEG, wb, IRT_I64, s, 0, 0), 0)
              : xl_op(L, k == 1 ? IR_AND : IR_XOR, wb, IRT_I64, s,
                      xl_op(L, IR_SUB, wb, IRT_I64, s, xl_const(L, 1), 0), 0);
            xl_dst(L, x, &x->s2, sz, v);
            return;
        }
        s2 = xl_src(L, x, &x->s2, sz);
        if (opc == 0xf2 && !pp)
            v = xl_op(L, IR_AND, wb, IRT_I64, xl_op(L, IR_NOT, wb, IRT_I64, s2, 0, 0), s, 0);
        else if (opc == 0xf5 && !pp)
            v = xl_op(L, IR_BZHI, wb, IRT_I64, s, s2, 0);
        else if (opc == 0xf7 && !pp)
            v = xl_op(L, IR_BEXTR, wb, IRT_I64, s, s2, 0);
        else if (opc == 0xf5 && pp >= 2)
            v = xl_op(L, pp == 3 ? IR_PDEP : IR_PEXT, wb, IRT_I64, s2, s, 0);
        else if (opc == 0xf6 && pp == 3 && sz == 8) {
            int a = xl_rd(L, 2);
            xl_dst(L, x, &x->s2, 8, xl_op(L, IR_MUL, 64, IRT_I64, a, s, 0));
            v = xl_op(L, IR_UMULH, 64, IRT_I64, a, s, 0);
        } else {
            ir_fail(f, "a BMI instruction");
            return;
        }
        xl_dst(L, x, &x->d, sz, v);
        return;
    }
    case XI_CRC32: {
        /* (no flag changes) */
        IRIns in = { 0 };
        in.op = IR_CRC32, in.w = x->size * 8, in.t = IRT_I64, in.imm = x->ssize * 8;
        in.a = xl_src(L, x, &x->d, 4);
        in.b = xl_src(L, x, &x->s, x->ssize);
        xl_dst(L, x, &x->d, 8, xl_emit(L, &in));
        return;
    }
    /* ---- SSE scalar: an xmm register is a 64-bit container ---- */
    case XI_MOVD_TO:
        if (x->s.kind == XO_MEM)
            v = xl_load(L, x, &x->s, w, IRT_F64); /* (zero-extended: as movd's) */
        else {
            a = xl_src(L, x, &x->s, x->size);
            v = xl_op(L, IR_BITCAST, w, IRT_F64, a, 0, 0);
        }
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_MOVD_FROM:
        a = xl_rd(L, XV_X + x->s.reg);
        v = xl_op(L, IR_BITCAST, w, IRT_I64, a, 0, 0);
        if (x->d.kind == XO_MEM)
            xl_store(L, x, &x->d, w, a); /* the container's low bits */
        else
            xl_dst(L, x, &x->d, x->size, v);
        return;
    case XI_VEX:
        xl_vex(L, x);
        return;
    case XI_EVEX:
        xl_evex(L, x);
        return;
    case XI_MOVQ_X:
        v = xl_xsrc(L, x, &x->s, 64);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_MOVQ_XST:
        v = xl_rd(L, XV_X + x->s.reg);
        if (x->d.kind == XO_MEM)
            xl_store(L, x, &x->d, 64, v);
        else
            xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_MOVSF:
        if (x->s.kind == XO_MEM) {
            /* a load zeroes the rest */
            v = xl_load(L, x, &x->s, w, IRT_F64);
        } else if (w == 64) {
            v = xl_movsd_rr(L, xl_rd(L, XV_X + x->s.reg));
        } else {
            /* movss reg, reg: the low 32 bits, the rest kept */
            a = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_rd(L, XV_X + x->d.reg), 0, 0);
            b = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_rd(L, XV_X + x->s.reg), 0, 0);
            v = xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, IR_INSERT, 32, IRT_I64, a, b, 0), 0, 0);
        }
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_MOVSF_ST:
        v = xl_rd(L, XV_X + x->s.reg);
        if (x->d.kind == XO_MEM)
            xl_store(L, x, &x->d, w, v);
        else if (w == 64)
            xl_wr(L, XV_X + x->d.reg, xl_movsd_rr(L, v));
        else {
            a = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_rd(L, XV_X + x->d.reg), 0, 0);
            b = xl_op(L, IR_BITCAST, 64, IRT_I64, v, 0, 0);
            xl_wr(L, XV_X + x->d.reg,
                  xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, IR_INSERT, 32, IRT_I64, a, b, 0), 0, 0));
        }
        return;
    case XI_MOVAP:
        xl_wr(L, XV_X + x->d.reg, xl_rd(L, XV_X + x->s.reg));
        return;
    case XI_FARITH: {
        static const int fop[7] = { IR_FADD, IR_FMUL, IR_FSUB, IR_FDIV, 0, 0, IR_FSQRT };
        a = xl_rd(L, XV_X + x->d.reg);
        b = xl_xsrc(L, x, &x->s, w);
        if (x->sub == XF_MIN || x->sub == XF_MAX) {
            /* minsd: a < b ? a : b, maxsd: a > b ? a : b (NaN or equal: b),
               in the low w bits, the rest of a's */
            IRIns c = { 0 };
            c.op = IR_FCMP, c.t = IRT_I64, c.w = w, c.cc = x->sub == XF_MIN ? IRF_OLT : IRF_OGT;
            c.imm = 1; /* min and max signal on a quiet NaN, as comis does */
            c.a = a, c.b = b;
            int cv = xl_emit(L, &c);
            if (w == 64)
                v = xl_op(L, IR_SELECT, 64, IRT_F64, cv, a, b);
            else {
                int ai = xl_op(L, IR_BITCAST, 64, IRT_I64, a, 0, 0);
                int bi = xl_op(L, IR_BITCAST, 64, IRT_I64, b, 0, 0);
                int s = xl_op(L, IR_SELECT, 64, IRT_I64, cv, ai, bi);
                v = xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, IR_INSERT, 32, IRT_I64, ai, s, 0), 0, 0);
            }
        } else if (x->sub == XF_SQRT) {
            /* sqrt: of b, into the low w bits of a */
            v = xl_op(L, IR_FSQRT, w, IRT_F64, b, 0, a);
        } else
            v = xl_op(L, fop[x->sub], w, IRT_F64, a, b, 0);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    case XI_CVTFF:
        /* cvtss2sd: the whole container; cvtsd2ss: the low 32 bits, the rest kept */
        a = xl_rd(L, XV_X + x->d.reg);
        b = xl_xsrc(L, x, &x->s, x->ssize * 8);
        v = xl_op(L, IR_FCVT, x->ssize * 8, IRT_F64, b, 0, x->size == 4 ? a : 0);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    case XI_CVTSI2F: {
        IRIns in = { 0 };
        a = xl_rd(L, XV_X + x->d.reg);
        b = xl_src(L, x, &x->s, x->ssize);
        in.op = IR_SITOF, in.w = x->ssize * 8, in.t = IRT_F64, in.a = b;
        in.imm = w; /* the floating width */
        in.c = w == 32 ? a : 0;
        v = xl_emit(L, &in);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    case XI_CVTF2SI: {
        IRIns in = { 0 };
        b = xl_xsrc(L, x, &x->s, x->ssize * 8);
        in.op = IR_FTOSI, in.w = x->ssize * 8, in.t = IRT_I64, in.a = b;
        in.imm = w, in.cc = x->sub;
        v = xl_emit(L, &in);
        xl_dst(L, x, &x->d, x->size, v);
        return;
    }
    case XI_UCOMI:
        a = xl_rd(L, XV_X + x->d.reg);
        b = xl_xsrc(L, x, &x->s, w);
        xl_flags(L, XF_FP, a, b, w, 0);
        L->fl.sig = x->sub;
        return;
    case XI_FLOGIC: {
        static const int lop[4] = { IR_AND, 0, IR_OR, IR_XOR };
        if (x->s.kind == XO_XMM && x->s.reg == x->d.reg && (x->sub == XL_XOR || x->sub == XL_ANDN)) {
            v = xl_op(L, IR_BITCAST, 64, IRT_F64, xl_const(L, 0), 0, 0);
            xl_wr(L, XV_X + x->d.reg, v);
            return;
        }
        if (x->sub == XL_ANDN) {
            ir_fail(f, "andnps");
            return;
        }
        a = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_rd(L, XV_X + x->d.reg), 0, 0);
        if (x->s.kind == XO_MEM)
            b = xl_load(L, x, &x->s, 64, IRT_I64); /* the low 8 of the 16 bytes */
        else
            b = xl_op(L, IR_BITCAST, 64, IRT_I64, xl_rd(L, XV_X + x->s.reg), 0, 0);
        v = xl_op(L, IR_BITCAST, 64, IRT_F64, xl_op(L, lop[x->sub], 64, IRT_I64, a, b, 0), 0, 0);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    case XI_FROUND: {
        IRIns in = { 0 };
        a = xl_rd(L, XV_X + x->d.reg);
        b = xl_xsrc(L, x, &x->s, w);
        in.op = IR_FROUND, in.w = w, in.t = IRT_F64, in.a = b, in.c = w == 32 ? a : 0;
        in.imm = xl_imm_val(&x->s2);
        v = xl_emit(L, &in);
        xl_wr(L, XV_X + x->d.reg, v);
        return;
    }
    }
    ir_fail(f, "instruction the lifter does not know");
}

/* ------------------------------------------------------------------ */
/* lowering: IR.1's plain form */

/* ---- register allocation (IR.2): linear scan over one interval a value ----

   Positions: each block's parameters at its start, each instruction and
   the terminator two apart. A value's interval runs from its definition
   (or the start of a block it is live into) to its last use (or the end
   of a block it is live out of): one interval, holes filled. A value whose
   interval contains a call (or rep movs / stos, which use rdi, rsi, rcx)
   strictly inside it keeps a callee-saved register or a slot.

   Locations: a general register (0-15), a vector register (from XL_X: 32 of
   them, 16-31 only with AVX-512), a mask register (from XL_K), or a slot
   (from XL_SLOT: slot k at rbp - vbase - 8 * k). Never allocated: rax, rcx,
   rdx (the instructions' operands), rsp, rbp, xmm0, xmm1 (operands);
   r10 and r11 (addresses, moves) only where the lowering does not need
   them (blk, from ir_function's check of xs_scr's marks), and so xmm15
   (moves) under irregs, else never; so too rax, rcx, rdx, and xmm0 and
   xmm1 (the arguments, results and the lowering's temporaries: a
   parameter used where it arrives, a call's argument made in its
   register, a result used and made in xmm0) */

#define XL_X 16                 /* xmm0 */
#define XL_NX 32                /* the vector registers: xmm0-xmm31 */
#define XL_X15 (XL_X + 15)
#define XL_K 48                 /* k0 */
#define XL_NREG 56              /* the registers' locations end */
#define XL_SLOT 64
#define XL_IMM 0x40000000      /* + v: constant v, made where it is needed */
#define XL_ISX(l) ((l) >= XL_X && (l) < XL_X + XL_NX)
#define XL_ISK(l) ((l) >= XL_K && (l) < XL_K + 8)
#define XL_ISREG(l) ((l) >= 0 && (l) < XL_NREG)

/* an address made where it is needed, as a constant (XL_IMM): one lea of
   the frame or of a symbol, no value read; kept in a register or a slot
   across a function, a frame object's address or a string's costs more
   than the lea (the dispatch block of an interpreter: dozens of them
   saved at the entry, loaded where read) */
/* IR.12 and IR.3's rest, -fopt-irsel: this function's decision (ir_function1) */
static int xa_irsel;
/* IR.14, -fopt-irvex: this function's decision (ir_function1) */
static int xa_irvex;
/* IR.6, -fopt-irloops: this function's decision (ir_function1) */
static int xa_irloops;
/* IR.8, -fopt-irrange: this function's decision (ir_function1) */
static int xa_irrange;
/* IR.8, -fopt-irjoin: this function's decision (ir_function1) */
static int xa_irjoin;
/* IR.3, -fopt-irjtab: this function's decision (ir_function1) */
static int xa_irjtab;

/* whether v is a constant whose low w bits are k's */
static int xs_cis(IRFunc *f, int v, int w, int64_t k)
{
    int64_t c;
    uint64_t m = w >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << w) - 1;
    return ir_constv(f, v, &c) && ((uint64_t)c & m) == ((uint64_t)k & m);
}

/* IR.3 (irsel, BMI2): n when in, an and of 32 or 64 bits, is x & ((1 << n)
   - 1) of its width (*m: the mask's value), else 0. The allocator keeps n
   live to the and, which reads it there (bzhi, xs_bmi) */
static int xs_bzhi_n(IRFunc *f, IRIns *in, int *m)
{
    int k, w = in->w;
    int64_t c;
    if (!xa_irsel || !(vec_isa & ISA_BMI2) || in->op != IR_AND || !in->dst || in->t != IRT_I64
        || (w != 32 && w != 64))
        return 0;
    for (k = 0; k < 2; k++) {
        int q = ir_res(f, k ? in->a : in->b), sv;
        IRIns *d = q ? ir_def(f, q) : NULL, *sh;
        if (!d || d->w != w || d->t != IRT_I64
            || !((d->op == IR_SUB && xs_cis(f, d->b, w, 1)) || (d->op == IR_ADD && xs_cis(f, d->b, w, -1))))
            continue;
        sv = ir_res(f, d->a);
        sh = sv ? ir_def(f, sv) : NULL;
        if (!sh || sh->op != IR_SHL || sh->w != w || !xs_cis(f, sh->a, w, 1) || !ir_res(f, sh->b)
            || ir_constv(f, sh->b, &c) || ir_res(f, k ? in->b : in->a) == q)
            continue;
        if (m)
            *m = q;
        return ir_res(f, sh->b);
    }
    return 0;
}

/* IR.3 (irsel): an and or xor of 32 or 64 bits that BMI makes one
   instruction from x alone: blsr x & (x - 1), blsmsk x ^ (x - 1), blsi
   x & -x (BMI1), bzhi x & ((1 << n) - 1) (BMI2, xs_bzhi_n). The other
   operand is read there only and nothing makes it (its sub, add or neg,
   and bzhi's shl and the sub of its mask, have no code: *t and *s, else
   0). bzhi takes the count's low 8 bits where the shl takes it modulo the
   width: a count of the width or more is C's undefined behaviour, and
   Personal C's shifts by a variable mask it. The kind (XB_), x and n */
enum { XB_NONE, XB_BLSR, XB_BLSMSK, XB_BLSI, XB_BZHI, XB_MULX, XB_ADDF, XB_ADC, XB_FMIN, XB_FMAX, XB_DIVREM, XB_FBIT, XB_SUBF, XB_ADC2, XB_OVF, XB_MOVBE16 };
static int xs_bmi(IRFunc *f, IRIns *in, const int *uses, int *x, int *n, int *t, int *s)
{
    int w = in->w, k, m = 0;
    if (!xa_irsel || !(vec_isa & ISA_BMI1) || !in->dst || in->t != IRT_I64 || (w != 32 && w != 64)
        || (in->op != IR_AND && in->op != IR_XOR))
        return XB_NONE;
    if ((*n = xs_bzhi_n(f, in, &m))) {
        int sv = ir_res(f, ir_def(f, m)->a);
        if (uses[m] == 1 && uses[sv] == 1) {
            *x = ir_res(f, ir_res(f, in->a) == m ? in->b : in->a), *t = m, *s = sv;
            return XB_BZHI;
        }
    }
    for (k = 0; k < 2; k++) {
        int p = ir_res(f, k ? in->b : in->a), q = ir_res(f, k ? in->a : in->b);
        IRIns *d = q ? ir_def(f, q) : NULL;
        if (!p || !d || p == q || uses[q] != 1 || d->t != IRT_I64 || d->w < w)
            continue;
        *x = p, *n = 0, *t = q, *s = 0;
        /* x - 1, x + -1 (the sub's width at least the and's: the same low bits) */
        if ((d->op == IR_SUB && ir_res(f, d->a) == p && xs_cis(f, d->b, d->w, 1))
            || (d->op == IR_ADD && ((ir_res(f, d->a) == p && xs_cis(f, d->b, d->w, -1))
                                    || (ir_res(f, d->b) == p && xs_cis(f, d->a, d->w, -1)))))
            return in->op == IR_AND ? XB_BLSR : XB_BLSMSK;
        /* 0 - x, -x */
        if (in->op == IR_AND && ((d->op == IR_SUB && ir_res(f, d->b) == p && xs_cis(f, d->a, d->w, 0))
                                 || (d->op == IR_NEG && ir_res(f, d->a) == p)))
            return XB_BLSI;
    }
    return XB_NONE;
}

static int xs_remat(IRIns *d)
{
    return (d->op == IR_ADDR && !d->m.index && (d->m.kind == IRA_FP || d->m.kind == IRA_SYM))
        /* IR.14 (irsel): a load of read-only data at a fixed place (a
           floating constant of .rodata), loaded where it is read: the
           operation reads it there (mulss c(%rip), %x), nothing spilled */
        || (xa_irsel && d->op == IR_LOAD && d->ro && !d->vol && d->m.kind == IRA_SYM && !d->m.index);
}
/* IR.13, -fopt-irregs: this function's decision (ir_function1) */
static int xa_irregs;
static const signed char xa_gpr[] = { 6, 7, 8, 9, 3, 12, 13, 14, 15 };  /* rsi rdi r8 r9 caller; rbx r12-r15 */
/* with r10 and r11 (the lowering's where an operand is in a slot: blocked
   there, xs_scr) */
static const signed char xa_gpr_scr[] = { 6, 7, 8, 9, 10, 11, 0, 1, 2, 3, 12, 13, 14, 15 };
/* the registers the lowering may also take (xs_scr), in the order of its
   marks: r10, r11, rax, rcx, rdx, xmm15, xmm0, xmm1 (8: need's bits) */
#define XS_NSCR 8
static const signed char xs_scr_reg[XS_NSCR] = { 10, 11, 0, 1, 2, XL_X15, XL_X, XL_X + 1 };
#define XA_GPR_CALLER 4
#define XA_GPR_CALLER_SCR 9
#define XP(n) (XL_X + (n))
static const signed char xa_xmm[] = { XP(2), XP(3), XP(4), XP(5), XP(6), XP(7), XP(8), XP(9), XP(10), XP(11), XP(12),
    XP(13), XP(14) }; /* xmm2-xmm14 */
/* with xmm15 last (irregs: the lowering's for a cycle of moves and an
   operand neither in a register nor in memory, blocked where it is so,
   xs_scr; taken by a value only when the 13 others are not free) */
/* and xmm0 and xmm1 before xmm15 (taken where xs_scr marks no use of
   them: a value that wants one, an argument's, a result's, first) */
/* (then xmm16-31, for values every instruction of which has an EVEX form: xa_low) */
/* the mask registers for values: k0 and k7 are the lowering's (k0 no
   write mask) */
static const signed char xa_k[] = { XL_K + 1, XL_K + 2, XL_K + 3, XL_K + 4, XL_K + 5, XL_K + 6 };
static const signed char xa_xmm01[] = { XP(2), XP(3), XP(4), XP(5), XP(6), XP(7), XP(8), XP(9), XP(10), XP(11), XP(12),
    XP(13), XP(14), XP(0), XP(1), XP(15),
    XP(16), XP(17), XP(18), XP(19), XP(20), XP(21), XP(22), XP(23), XP(24), XP(25), XP(26), XP(27),
    XP(28), XP(29), XP(30), XP(31) };

/* IR.13 (irregs): values in a caller-saved register across the one call
   they cross (made in no loop, so at most once a time the function runs:
   never dearer than a callee-saved register's save and restore): the
   call (block b, instruction j), the register, its slot */
static struct xa_split { int b, j, r, slot; } *xa_spl;
static int xa_nspl, xa_aspl;

/* JI: whether block c reaches itself again by a path that does not pass
   through a block where value v (or a member of its group: gnext, v the
   root) is made (a call in c then runs at most once each time the value
   is made: saved around the call no more often than it is made). An
   interpreter's handler: its call goes back to it only through the
   dispatch and the handler's start. seen: nb bytes of scratch, stack:
   nb + 1 ints */
static int xa_cycle_avoiding(IRFunc *f, int c, int v, const int *gnext, char *seen, int *stack)
{
    int nb = f->nblocks, sp = 0, k, x;
    memset(seen, 0, nb);
    for (x = v; x; x = gnext[x]) {
        int d = f->v[x].block;
        if (d < 0 || d >= nb)
            return 1;   /* (not known: as in a loop) */
        if (d == c)
            return 0;
        seen[d] = 1;
    }
    stack[sp++] = c;
    while (sp) {
        IRBlock *b = &f->b[stack[--sp]];
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int s = b->succ[k].to;
            if (s == c)
                return 1;
            if (s >= 0 && s < nb && !seen[s])
                seen[s] = 1, stack[sp++] = s;
        }
    }
    return 0;
}

/* the blocks in some loop: how many loops each is in (nonzero: in one; 3 at
   most), to free */
static char *xa_loop_blocks(IRFunc *f)
{
    int nb = f->nblocks, h, k, nrpo, sp;
    char *in = pecc_mallocz(nb + 1);
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order), *stack = pecc_malloc((nb + 1) * sizeof *stack);
    char *seen = pecc_malloc(nb + 1);
    if (!ir_doms(f, idom, rpo, &nrpo, order) || nb > 4000) {
        memset(in, 1, nb);      /* (not known: every block counts as in one) */
        goto out;
    }
    for (h = 0; h < nb; h++) {
        if (order[h] < 0)
            continue;
        sp = 0;
        for (k = 0; k < f->b[h].npred; k++) {
            int p = f->b[h].pred[k];
            if (order[p] >= 0 && ir_dominates(idom, h, p))
                stack[sp++] = p;
        }
        if (!sp)
            continue;
        memset(seen, 0, nb);
        seen[h] = 1, in[h] += in[h] < 3;
        for (k = 0; k < sp; k++)
            seen[stack[k]] = 1;
        while (sp) {
            int b = stack[--sp];
            in[b] += b != h && in[b] < 3; /* (h once: a loop of one block) */
            for (k = 0; k < f->b[b].npred; k++) {
                int p = f->b[b].pred[k];
                if (!seen[p] && order[p] >= 0)
                    seen[p] = 1, stack[sp++] = p;
            }
        }
    }
out:
    pecc_free(idom), pecc_free(rpo), pecc_free(order), pecc_free(stack), pecc_free(seen);
    return in;
}

/* IR.13: the most calls a value in a caller-saved register crosses (3, an
   interpreter's handler XA_SPLIT_CALLS: its slow paths, JI) */
#define XA_SPLIT_CALLS 8
typedef struct XAInt {
    int v, start, end, cross;
    int scall, sc[XA_SPLIT_CALLS];           /* IR.13: the calls it crosses (scall of them, sc[] their numbers), each made in
                                   no loop (scall -1: none, or more, or one in a loop) */
    int orig;                   /* IR.13: a member of a group taken apart: its own ranges (rg0) */
    int evict;                  /* 1: taken out of its register by a heavier value (this entry no longer counts), 2: placed
                                   again after that (never taken out twice) */
    long long weight;           /* uses for each half-position it lives */
} XAInt;

/* the heaviest first (most uses for the time it lives), then by start */
static int xa_cmp(const void *a, const void *b)
{
    const XAInt *x = a, *y = b;
    if (x->weight != y->weight)
        return x->weight > y->weight ? -1 : 1;
    return x->start != y->start ? x->start - y->start : x->v - y->v;
}

/* a range of a value's life: half-positions s to e, both in */
typedef struct XRg {
    int v, s, e;
} XRg;

static int xa_cmp_rg(const void *a, const void *b)
{
    const XRg *x = a, *y = b;
    return x->v != y->v ? x->v - y->v : x->s - y->s;
}

/* whether bits s..e of occ are all clear */
static int xa_free(const uint64_t *occ, int s, int e)
{
    int i;
    for (i = s; i <= e;) {
        if ((i & 63) == 0 && i + 63 <= e) {
            if (occ[i >> 6])
                return 0;
            i += 64;
        } else {
            if (occ[i >> 6] >> (i & 63) & 1)
                return 0;
            i++;
        }
    }
    return 1;
}

static void xa_take(uint64_t *occ, int s, int e)
{
    int i;
    for (i = s; i <= e;) {
        if ((i & 63) == 0 && i + 63 <= e) {
            occ[i >> 6] = ~(uint64_t)0;
            i += 64;
        } else {
            occ[i >> 6] |= (uint64_t)1 << (i & 63);
            i++;
        }
    }
}

static void xa_release(uint64_t *occ, int s, int e)
{
    int i;
    for (i = s; i <= e; i++)
        occ[i >> 6] &= ~((uint64_t)1 << (i & 63));
}

/* whether ranges R[a0..a1) and R[b0..b1) meet */
static int xa_meet(const XRg *R, int a0, int a1, int b0, int b1)
{
    int p, q;
    for (p = a0; p < a1; p++)
        for (q = b0; q < b1; q++)
            if (R[p].s <= R[q].e && R[q].s <= R[p].e)
                return 1;
    return 0;
}

/* IR.22: the slots' occupancy, as the registers' (the half-positions each
   slot holds a value at): a value without a register takes the first
   slot free over all its ranges, so values whose lives do not meet share
   one (each had its own: QuickJS-ng's JS_CallInternal 192 slots) */
typedef struct XASlots {
    uint64_t *occ;      /* slot k's bits at occ + k * wpr */
    int n, a, wpr;
} XASlots;

/* the slot for the ranges R[q0..q1), taken over them; its number from 0
   (*nslots: one more than the highest) */
static int xa_slot(XASlots *S, int *nslots, const XRg *R, int q0, int q1)
{
    int k, q;
    for (k = 0; k < S->n; k++) {
        const uint64_t *o = S->occ + (size_t)k * S->wpr;
        int free = 1;
        for (q = q0; q < q1 && free; q++)
            free = xa_free(o, R[q].s, R[q].e);
        if (free)
            break;
    }
    if (k == S->n) {
        if (S->n == S->a) {
            S->a = S->a ? 2 * S->a : 16;
            S->occ = pecc_realloc(S->occ, (size_t)S->a * S->wpr * sizeof *S->occ);
        }
        memset(S->occ + (size_t)k * S->wpr, 0, (size_t)S->wpr * sizeof *S->occ);
        S->n++;
    }
    for (q = q0; q < q1; q++)
        xa_take(S->occ + (size_t)k * S->wpr, R[q].s, R[q].e);
    if (k + 1 > *nslots)
        *nslots = k + 1;
    return k;
}

/* whether block bi's lowering emits any code (a block reached by nothing
   whose instructions moved elsewhere emits none: a jump over it to the
   block after falls through) */
static int xs_emits(IRFunc *f, int bi)
{
    IRBlock *b = &f->b[bi];
    int j;
    if (b->ibr == IRB_CHAIN)
        return 0; /* (xs_dispatch: the dispatch block's jump is all of it) */
    if (b->term != IRT_STOP)
        return 1;
    for (j = 0; j < b->nins; j++)
        switch (b->ins[j].op) {
        case IR_NOP: case IR_ENTRY: case IR_CONST: case IR_UNDEF: case IR_CALLRES:
            break;
        default:
            return 1;
        }
    return 0;
}

/* IR.3 (irsel): whether icmp in is the overflow of an add or sub, as the
   lifter writes a jo's or seto's condition (xl_cond): s = a + b with
   ((s ^ a) & (s ^ b)) <s 0, or s = a - b with ((a ^ b) & (a ^ s)) <s 0
   (>=s: no overflow); 32 or 64 bits. s, and the and's and xors' values
   in v[0..2]; 0 when it is not one */
static int xs_ovf_shape(IRFunc *f, IRIns *in, int *s, int *v)
{
    IRIns *n, *x1, *x2, *sd;
    int64_t z;
    int k, w = in->w;
    if (in->op != IR_ICMP || (in->cc != IRC_SLT && in->cc != IRC_SGE) || (w != 32 && w != 64)
        || !in->b || !ir_constv(f, in->b, &z) || z != 0)
        return 0;
    n = ir_def(f, ir_res(f, in->a));
    if (!n || n->op != IR_AND || n->w != w || n->t != IRT_I64 || !n->dst)
        return 0;
    x1 = ir_def(f, ir_res(f, n->a)), x2 = ir_def(f, ir_res(f, n->b));
    if (!x1 || !x2 || x1->op != IR_XOR || x2->op != IR_XOR || x1->w != w || x2->w != w || !x1->dst || !x2->dst)
        return 0;
    for (k = 0; k < 4; k++) {
        /* (each xor's operands either way, the xors either way) */
        IRIns *p = k & 2 ? x2 : x1, *q = k & 2 ? x1 : x2;
        int pa = ir_res(f, k & 1 ? p->b : p->a), pb = ir_res(f, k & 1 ? p->a : p->b);
        int qa = ir_res(f, q->a), qb = ir_res(f, q->b);
        sd = ir_def(f, pa);
        if (sd && sd->dst && sd->op == IR_ADD && sd->w == w && sd->t == IRT_I64) {
            /* p = s ^ a, q = s ^ b (or b ^ s) */
            int a = ir_res(f, sd->a), b = ir_res(f, sd->b), o = qa == pa ? qb : qb == pa ? qa : -1;
            if ((pb == a && o == b) || (pb == b && o == a))
                goto found;
        }
        sd = ir_def(f, pb);
        if (sd && sd->dst && sd->op == IR_SUB && sd->w == w && sd->t == IRT_I64) {
            /* p = a ^ s, q = a ^ b (or b ^ a) */
            int a = ir_res(f, sd->a), b = ir_res(f, sd->b);
            if (pa == a && ((qa == a && qb == b) || (qa == b && qb == a)))
                goto found;
        }
    }
    return 0;
found:
    *s = sd->dst, v[0] = n->dst, v[1] = x1->dst, v[2] = x2->dst;
    return 1;
}

/* a select whose condition is an integer comparison (32 or 64 bits): the
   comparison, which the select makes again itself (cmp, then cmov: its
   operands live to the select); else NULL. Not an overflow's (xs_ovf_shape:
   its flags are the add's, made once; the select tests its 0 or 1) */
static IRIns *xs_sel_icmp(IRFunc *f, IRIns *in)
{
    IRIns *d;
    int s, v[3];
    if (in->op != IR_SELECT || in->w < 32 || !in->a)
        return NULL;
    d = ir_def(f, ir_res(f, in->a));
    return d && d->op == IR_ICMP && d->w >= 32 && !(xa_irsel && xs_ovf_shape(f, d, &s, v)) ? d : NULL;
}

/* IR.13: values a and p as one group (union-find: grp, the members' list
   gnext) when no member's range of one meets one of the other's and both
   are values of one type with a place (not a constant, an undefined value
   or an address made where needed); 1 when joined. A group too large to
   compare cheaply is left alone */
static int xa_union(IRFunc *f, int a, int p, int *grp, int *gnext, const XRg *rg, const int *rfirst)
{
    int ra, rp, x, y, work = 0;
    IRIns *da = ir_def(f, a), *dp = ir_def(f, p);
    if (!a || !p || a == p || f->v[a].t != f->v[p].t)
        return 0;
    if ((da && (da->op == IR_CONST || da->op == IR_UNDEF || xs_remat(da)))
        || (dp && (dp->op == IR_CONST || dp->op == IR_UNDEF || xs_remat(dp))))
        return 0;
    for (ra = a; grp[ra] != ra; ra = grp[ra])
        ;
    for (rp = p; grp[rp] != rp; rp = grp[rp])
        ;
    if (ra == rp)
        return 0;
    for (x = ra; x; x = gnext[x]) {
        int q1, q2;
        for (y = rp; y; y = gnext[y])
            for (q1 = rfirst[x]; q1 < rfirst[x + 1]; q1++)
                for (q2 = rfirst[y]; q2 < rfirst[y + 1]; q2++) {
                    if (rg[q1].s <= rg[q2].e && rg[q2].s <= rg[q1].e)
                        return 0;
                    if (++work > 50000)
                        return 0;
                }
    }
    grp[rp] = ra;
    for (x = ra; gnext[x]; x = gnext[x])
        ;
    gnext[x] = rp;
    return 1;
}

/* A value in a slot that is also in a general register from its
   definition to its last use in a stretch of code entered only through
   its definition (xa_alt[v] the register, valid from half-position
   xa_alt_s[v] to xa_alt_e[v]; -1: none): its reads there read the
   register, the slot keeps it for the rest (the definition stores both;
   an entry value both at the start). An interpreter's state (its context,
   its function object, its bytecode, the frame) lives through the
   dispatch loop, where no register is free for it all: in a slot, every
   read on the way in, before the loop, was a load (QuickJS-ng's
   JS_CallInternal: mov -0x4f8(%rbp),%r11 before each use of func_obj). */
/* a read in a loop counts this many times (xa_alt_regions) */
#define XA_LOOPW 4
static int *xa_alt, *xa_alt_s, *xa_alt_e, *xa_alt_lu; /* (lu: its last read there) */
static unsigned char *xa_alt_nost;    /* its slot never read: not stored */
static int xa_nalt;

/* the bits of b set from s to e */
static int xa_count(const uint64_t *b, int s, int e)
{
    int n = 0;
    for (; s <= e; s++)
        n += b[s >> 6] >> (s & 63) & 1;
    return n;
}

/* the dispatch of a computed goto and its chain: no code of their own
   (one indirect jump, xs_dispatch). A label's landing is a block as any
   other, its predecessors the chain's blocks, after all the others */
static int xa_alt_stop(IRBlock *b)
{
    return b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN;
}

static void xa_alt_regions(IRFunc *f, int *loc, const int *grp, const int *gnext, const int *bstart,
                           const int *bend, const int *calls, int ncalls, uint64_t *occ, int wpr,
                           unsigned *saved, int scr)
{
    int nv = f->nvals, nb = f->nblocks, i, j, k, e, n = 0;
    int *ucnt, *ufirst, *upos;
    uint64_t *cbits;
    unsigned char *isarg;
    uint64_t *cloopbits;
    char *inloop;
    /* (in the order tried: the callee-saved ones the function saves
       anyway, the caller-saved ones, then callee-saved ones it would save
       for this) */
    static const signed char cs[] = { 3, 12, 13, 14, 15 }, cl[] = { 6, 7, 8, 9, 10, 11, 0, 1, 2 };
    pecc_free(xa_alt), pecc_free(xa_alt_s), pecc_free(xa_alt_e), pecc_free(xa_alt_lu), pecc_free(xa_alt_nost);
    xa_alt = pecc_malloc(nv * sizeof *xa_alt);
    xa_alt_s = pecc_malloc(nv * sizeof *xa_alt_s);
    xa_alt_e = pecc_malloc(nv * sizeof *xa_alt_e);
    xa_alt_lu = pecc_malloc(nv * sizeof *xa_alt_lu);
    xa_alt_nost = pecc_mallocz(nv);
    xa_nalt = 0;
    for (i = 0; i < nv; i++)
        xa_alt[i] = -1;
    if (!xa_irregs || f->vmode || nb > 20000)
        return;
    /* where calls (and rep movs / stos) write the caller-saved registers */
    cbits = pecc_mallocz((size_t)wpr * sizeof *cbits);
    for (k = 0; k < ncalls; k++)
        xa_take(cbits, 2 * calls[k] + 1, 2 * calls[k] + 1);
    /* (those in loops: XA_LOOPW times the loads after them) */
    inloop = xa_loop_blocks(f);
    cloopbits = pecc_mallocz((size_t)wpr * sizeof *cloopbits);
    for (k = 0; k < ncalls; k++) {
        int lo = 0, hi = nb - 1;
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            if (bstart[mid] <= calls[k])
                lo = mid;
            else
                hi = mid - 1;
        }
        if (inloop[lo])
            xa_take(cloopbits, 2 * calls[k] + 1, 2 * calls[k] + 1);
    }
    /* the reads of each value in a slot, by half-position */
    isarg = pecc_mallocz(nv + 1);
    for (i = 0; i < nb; i++)
        for (e = 0; e < (f->b[i].term == IRT_CBR ? 2 : f->b[i].term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < f->b[i].succ[e].nargs; k++)
                isarg[ir_res(f, f->b[i].succ[e].args[k])] = 1;
    ucnt = pecc_mallocz((nv + 1) * sizeof *ucnt);
    ufirst = pecc_malloc((nv + 1) * sizeof *ufirst);
#define XALT_LOC(x_) (loc[(x_)] >= 0 ? loc[(x_)] : loc[grp[(x_)]])
#define XALT_CAND(x_) ((x_) > 0 && XALT_LOC(x_) >= XL_SLOT && XALT_LOC(x_) < XL_IMM)
#define XALT_USES(DO) \
    for (i = 0; i < nb; i++) { \
        IRBlock *b_ = &f->b[i]; \
        int p_ = bstart[i] + 2; \
        for (j = 0; j < b_->nins; j++, p_ += 2) { \
            IRIns *in_ = &b_->ins[j]; \
            IRIns *sc_; \
            if (in_->op == IR_NOP) \
                continue; \
            DO(in_->a, p_); DO(in_->b, p_); DO(in_->c, p_); DO(in_->k, p_); \
            if ((sc_ = xs_sel_icmp(f, in_))) { DO(sc_->a, p_); DO(sc_->b, p_); } \
            { int bz_ = xs_bzhi_n(f, in_, NULL); if (bz_) DO(bz_, p_); } \
            if (in_->m.kind == IRA_VAL) DO(in_->m.base, p_); \
            DO(in_->m.index, p_); \
            for (k = 0; k < in_->naux; k++) DO(in_->aux[k], p_); \
        } \
        if (b_->term == IRT_CBR) DO(b_->cond, bend[i]); \
        for (k = 0; k < b_->nret; k++) DO(b_->ret[k], bend[i]); \
        for (e = 0; e < (b_->term == IRT_CBR ? 2 : b_->term == IRT_BR ? 1 : 0); e++) \
            for (k = 0; k < b_->succ[e].nargs; k++) DO(b_->succ[e].args[k], bend[i]); \
    }
#define XALT_COUNT(x_, p_) do { int r_ = ir_res(f, (x_)); if (XALT_CAND(r_)) ucnt[r_]++; } while (0)
#define XALT_PUT(x_, p_) do { int r_ = ir_res(f, (x_)); if (XALT_CAND(r_)) upos[ufirst[r_] + ucnt[r_]++] = 2 * (p_); } while (0)
    XALT_USES(XALT_COUNT)
    for (i = 0; i <= nv; i++)
        ufirst[i] = n, n += i < nv ? ucnt[i] : 0;
    upos = pecc_malloc((n + 1) * sizeof *upos);
    memset(ucnt, 0, (nv + 1) * sizeof *ucnt);
    XALT_USES(XALT_PUT)
#undef XALT_USES
#undef XALT_COUNT
#undef XALT_PUT
    /* (positions grow with the blocks and instructions: each value's reads
       in order already) */
    for (i = 1; i < nv; i++) {
        IRValue *val = &f->v[i];
        IRIns *d;
        int D, s, best = -1, bestn = 0, beste = 0, bestlu = 0, bestall = 0, bestc = 0, ri, nr;
        signed char order[20];
        if (!XALT_CAND(i) || val->replaced || val->kind > 1
            || val->t == IRT_F64 || val->t == IRT_F32 || val->t == IRT_V || val->t == IRT_K || !ucnt[i])
            continue;
        D = val->block;
        if (D < 0 || D >= nb || xa_alt_stop(&f->b[D]))
            continue;
        if (val->kind == 1) {
            /* a block's parameter: loaded into its register at the
               block's start, its edges all from before (they store its
               slot) */
            int bad = 0;
            d = NULL;
            for (k = 0; k < f->b[D].npred; k++)
                if (f->b[D].pred[k] >= D)
                    bad = 1;
            if (bad || !D)
                continue;
            s = 2 * bstart[D];
        } else {
            if (val->idx < 0 || val->idx >= f->b[D].nins)
                continue;
            d = &f->b[D].ins[val->idx];
            if (d->dst != i || d->op == IR_ICMP || d->op == IR_FCMP || d->op == IR_CALLRES || d->op == IR_UNDEF)
                continue;
            /* (an entry value: in its register from the start) */
            s = d->op == IR_ENTRY ? 0 : 2 * (bstart[D] + 2 + 2 * val->idx);
        }
        nr = 0;
        if (d && d->op == IR_ENTRY && d->imm < 16)
            order[nr++] = (signed char)d->imm;
        for (k = 0; k < 5; k++)
            if (*saved >> cs[k] & 1)
                order[nr++] = cs[k];
        for (k = 0; k < (scr ? 9 : 4); k++)
            order[nr++] = cl[k];
        for (k = 0; k < 5; k++)
            if (!(*saved >> cs[k] & 1))
                order[nr++] = cs[k];
        for (ri = 0; ri < nr; ri++) {
            int r = order[ri], caller = r != 3 && r < 12, B, need = D, u = ufirst[i], cnt = 0, ccnt = 0, ce = -1;
            int want, q, lu = 0, clu = 0, back, wcnt = 0, cw = 0;
            if (r == 4 || r == 5 || (!scr && (r == 0 || r == 1 || r == 2 || r == 10 || r == 11)))
                continue;
            for (q = 0; q < ri; q++)
                if (order[q] == r)
                    break;
            if (q < ri)
                continue;
            /* (on past the last read while a block of the stretch comes
               from a later one: a loop's latch) */
            for (B = D; B < nb && B - D < 400 && (u < ufirst[i] + ucnt[i] || (cnt > ccnt && need >= B)); B++) {
                IRBlock *bb = &f->b[B];
                int seg_s = B == D ? s : 2 * bstart[B], seg_e = 2 * bend[B] + 1, bad = 0, wb = inloop[B] ? XA_LOOPW : 1;
                if (B > D) {
                    if (xa_alt_stop(bb))
                        break;
                    for (k = 0; k < bb->npred && !bad; k++) {
                        if (bb->pred[k] < D)
                            bad = 1;
                        else if (bb->pred[k] > need)
                            need = bb->pred[k];
                    }
                    if (bad)
                        break;
                }
                /* (B's end is needed only when a block of the stretch
                   after D comes from it) */
                back = 0;
                for (e = 0; e < (bb->term == IRT_CBR ? 2 : bb->term == IRT_BR ? 1 : 0); e++)
                    if (bb->succ[e].to > D && bb->succ[e].to <= B)
                        back = 1;
                if (!xa_free(occ + (size_t)r * wpr, seg_s, seg_e)) {
                    /* the stretch ends in B: its reads there while the
                       register is free */
                    if (need <= B && !back) {
                        int c2 = cnt, w2 = wcnt, l2 = lu;
                        while (u < ufirst[i] + ucnt[i] && upos[u] <= seg_e
                               && (upos[u] < seg_s || xa_free(occ + (size_t)r * wpr, seg_s, upos[u]))) {
                            if (upos[u] >= seg_s)
                                c2++, w2 += wb, l2 = upos[u];
                            u++;
                        }
                        if (c2 > ccnt)
                            ccnt = c2, cw = w2, ce = l2, clu = l2;
                    }
                    break;
                }
                while (u < ufirst[i] + ucnt[i] && upos[u] <= seg_e) {
                    if (upos[u] >= seg_s)
                        cnt++, wcnt += wb, lu = upos[u];
                    u++;
                }
                if (need <= B && cnt > ccnt)
                    ccnt = cnt, cw = wcnt, ce = back ? seg_e : lu, clu = lu;
            }
            /* worth it: a load saved for each read (a read in a loop
               counts XA_LOOPW times); an entry value not in the register
               it came in costs a move, a block's parameter a load, a
               callee-saved register not saved yet its save and restore, a
               caller-saved one a load after each call in the stretch */
            want = 0;
            if (!d || (d->op == IR_ENTRY && r != d->imm))
                want += !d && inloop[D] ? XA_LOOPW : 1;
            if (!caller && !(*saved >> r & 1))
                want += 2;
            if (caller && ccnt)
                want += xa_count(cbits, s + 1, ce - 1) + (XA_LOOPW - 1) * xa_count(cloopbits, s + 1, ce - 1);
            if (ccnt && cw > want && (cw - want > bestn || (cw - want == bestn && ccnt > bestc))) {
                best = r, bestn = cw - want, bestc = ccnt, beste = ce, bestlu = clu, bestall = ccnt == ucnt[i] && !(caller && xa_count(cbits, s + 1, ce - 1));
                if (ccnt == ucnt[i] && !want)
                    break;
            }
        }
        if (best < 0)
            continue;
        xa_take(occ + (size_t)best * wpr, s, beste);
        if (best == 3 || best >= 12)
            *saved |= 1u << best;
        xa_alt[i] = best, xa_alt_s[i] = s, xa_alt_e[i] = beste, xa_alt_lu[i] = bestlu;
        /* (every read there, no call to load it again after, no edge passing it on: its slot is never read) */
        xa_alt_nost[i] = bestall && !isarg[i] && d && d->op != IR_ENTRY;
        xa_nalt++;
    }
#undef XALT_CAND
#undef XALT_LOC
    pecc_free(ucnt), pecc_free(ufirst), pecc_free(upos), pecc_free(cbits), pecc_free(isarg), pecc_free(cloopbits), pecc_free(inloop);
}

/* every value's location in loc[]; the slots used in *nslots; the
   callee-saved registers used as a mask */
/* each value's reads as ir_count_uses counts them, a read in a block in d
   loops (depth: xa_loop_blocks) counting XA_LOOPU^d: the weight a value
   read in a loop has against one read as often in straight code, which
   runs once (a loop's own invariants, the values each round reads, before
   the temporaries outside it) */
#define XA_LOOPU 8
/* XA_EVICT: the most values a function has for a value to take a register
   from others */
#define XA_EVICT_MAX 4000
static void xa_count_wuses(IRFunc *f, long long *w, const char *depth)
{
    int i, j, k;
    memset(w, 0, f->nvals * sizeof *w);
#define WU(x_) do { int r_ = ir_res(f, (x_)); if (r_) w[r_] += m; } while (0)
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        long long m = 1;
        if (depth[i])
            m = XA_LOOPU; /* (once however deep: an inner loop is as often on a rare path, @scope's in a selector match, as in the hot one) */
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            WU(in->a);
            WU(in->b);
            WU(in->c);
            WU(in->k);
            if (in->m.kind == IRA_VAL)
                WU(in->m.base);
            WU(in->m.index);
            for (k = 0; k < in->naux; k++)
                WU(in->aux[k]);
        }
        if (b->term == IRT_CBR)
            WU(b->cond);
        for (k = 0; k < b->nret; k++)
            WU(b->ret[k]);
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int a;
            for (a = 0; a < b->succ[k].nargs; a++)
                WU(b->succ[k].args[a]);
        }
    }
#undef WU
}

typedef struct XEForm XEForm;
static const XEForm *xe_find(int map, int opc, int pp);
/* the function's values may live in xmm16-31 (ir_function1): AVX512F, and
   VL for 128 and 256 bits */
static int xa_x32;

/* bits of low[v]: value v is an operand or the result of an instruction
   without an EVEX form (xe_find): it stays in xmm0-15 */
static void xa_low(IRFunc *f, unsigned char *low)
{
    int i, j;
    memset(low, 0, f->nvals);
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int cls = (int)(in->imm >> 14 & 31);
            if (in->op == IR_VOP) {
                if (cls == XW_ZERO || cls == XW_ONES || cls == XW_E)
                    continue;
                if (cls != XW_BLENDV && cls != XW_PTEST
                    && xe_find((int)(in->imm >> 8 & 3), (int)(in->imm & 255), (int)(in->imm >> 10 & 3)))
                    continue;
            } else if (in->op != IR_VMASK || cls == XW_E)
                continue;
            low[ir_res(f, in->a)] = low[ir_res(f, in->b)] = low[ir_res(f, in->c)] = 1;
            if (in->dst)
                low[in->dst] = 1;
        }
}

static int *xa_alloc(IRFunc *f, int *nslots, unsigned *saved, const uint64_t *blk, uint64_t **occ_scr,
                     int *nhalf)
{
    int nv = f->nvals, nb = f->nblocks, words;
    unsigned *live, *tmp;
    /* the live sets hold only the values live into some block: block
       parameters and values read outside their own block (gidx: their
       numbers there, gval back), so a block's set is not nvals bits */
    int *gidx = pecc_malloc(nv * sizeof *gidx), *gval = pecc_malloc((nv + 1) * sizeof *gval), ng = 0;
    int *bstart = pecc_malloc(nb * sizeof *bstart), *bend = pecc_malloc(nb * sizeof *bend);
    int *start = pecc_malloc(nv * sizeof *start), *end = pecc_malloc(nv * sizeof *end);
    int *loc = pecc_malloc(nv * sizeof *loc);
    int *calls = NULL, ncalls = 0, acalls = 0, *hint, *hintr;
    int *callb = NULL, *callj = NULL, acallb = 0, acallj = 0, ncb = 0, ncj = 0;
    char *cloop = NULL, *cyc_seen = NULL;
    int *cyc_stack = NULL;
    int i, j, k, e, pos, changed, nh, nrg = 0, arg = 0, *rfirst, *uses = pecc_malloc(nv * sizeof *uses);
    long long *wuses = pecc_malloc(nv * sizeof *wuses);
    int *grp, *gnext, disp, *ruses;
    int *ahead, naedge = 0, aaedge = 0;
    unsigned char *tmark = pecc_mallocz(nv), *x3 = NULL, *low = NULL, *low0 = NULL;
    int *gslot = pecc_malloc(nv * sizeof *gslot);
    int *tpair = pecc_mallocz(nv * sizeof *tpair), *trev = pecc_mallocz(nv * sizeof *trev);
    XRg *rg0 = NULL;
    int *rfirst0 = NULL;
    struct xaff { int v, next; } *aedge = NULL;
    XRg *rg = NULL;
    XAInt *iv;
    int niv = 0;

#define LIVE(b) (live + (size_t)(b) * words)
#define SET(s, v) ((s)[(v) >> 5] |= 1u << ((v) & 31))
#define CLR(s, v) ((s)[(v) >> 5] &= ~(1u << ((v) & 31)))
#define HAS(s, v) (((s)[(v) >> 5] >> ((v) & 31)) & 1)

    for (i = 0; i < nv; i++)
        start[i] = 0x7fffffff, end[i] = -1, loc[i] = -1, gidx[i] = -1;
    ir_count_uses(f, uses);
    cloop = xa_loop_blocks(f);
    xa_count_wuses(f, wuses, cloop);
    /* (each value's block, from the instructions as they are: defb, the
       start array lent) */
    for (i = 0; i < nb; i++)
        for (j = 0; j < f->b[i].nins; j++)
            if (f->b[i].ins[j].op != IR_NOP && f->b[i].ins[j].dst)
                start[f->b[i].ins[j].dst] = i;
#define GMARK(x_) do { int g_ = ir_res(f, (x_)); if (g_ > 0 && gidx[g_] < 0 && (f->v[g_].kind == 1 \
    || start[g_] != i)) { gidx[g_] = ng; gval[ng++] = g_; } } while (0)
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        for (k = 0; k < b->nparam; k++)
            if (gidx[b->param[k]] < 0)
                gidx[b->param[k]] = ng, gval[ng++] = b->param[k];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            GMARK(in->a);
            GMARK(in->b);
            GMARK(in->c);
            GMARK(in->k);
            {
                IRIns *sc_ = xs_sel_icmp(f, in);
                if (sc_)
                    { GMARK(sc_->a); GMARK(sc_->b); }
            }
            {
                int bz_ = xs_bzhi_n(f, in, NULL);   /* (bzhi reads its count at the and) */
                if (bz_)
                    GMARK(bz_);
            }
            if (in->m.kind == IRA_VAL)
                GMARK(in->m.base);
            GMARK(in->m.index);
            for (k = 0; k < in->naux; k++)
                GMARK(in->aux[k]);
        }
        if (b->term == IRT_CBR)
            GMARK(b->cond);
        for (k = 0; k < b->nret; k++)
            GMARK(b->ret[k]);
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < b->succ[e].nargs; k++)
                GMARK(b->succ[e].args[k]);
    }
#undef GMARK
    for (i = 0; i < nv; i++)
        start[i] = 0x7fffffff;
    words = (ng + 31) / 32 + 1;
    live = pecc_mallocz((size_t)nb * words * sizeof *live);  /* live in */
    tmp = pecc_mallocz(words * sizeof *tmp);

    xa_nspl = 0;
    /* positions */
    pos = 0;
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        bstart[i] = pos;
        pos += 2;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if ((in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VLOOP)
                && !xs_memv_on(f, in)) {
                IR_GROW(calls, ncalls, acalls);
                IR_GROW(callb, ncb, acallb);
                IR_GROW(callj, ncj, acallj);
                callb[ncb++] = in->op == IR_CALL ? i : -1, callj[ncj++] = j;
                calls[ncalls++] = pos;
            }
            pos += 2;
        }
        bend[i] = pos; /* the terminator's */
        pos += 2;
    }

    /* liveness: each block's own uses before its definitions (gen, with
       the arguments of its edges, its condition and its return) and its
       definitions (kill, with its parameters), found once; then
       live-in(b) = gen(b) + (live-out(b) - kill(b)), live-out(b) the union
       of the successors' live-ins, iterated to a fixed point on the sets
       alone */
    {
        unsigned *gen = pecc_mallocz((size_t)nb * words * sizeof *gen);
        unsigned *kill = pecc_mallocz((size_t)nb * words * sizeof *kill);
#define GEN(b) (gen + (size_t)(b) * words)
#define KILL(b) (kill + (size_t)(b) * words)
#define USE(v) do { int u_ = ir_res(f, (v)); if (u_ && gidx[u_] >= 0 && !HAS(KILL(i), gidx[u_])) SET(GEN(i), gidx[u_]); } while (0)
        for (i = 0; i < nb; i++) {
            IRBlock *b = &f->b[i];
            for (k = 0; k < b->nparam; k++)
                SET(KILL(i), gidx[b->param[k]]);
            for (j = 0; j < b->nins; j++) {
                IRIns *in = &b->ins[j];
                if (in->op == IR_NOP)
                    continue;
                if (in->a) USE(in->a);
                {
                    IRIns *sc_ = xs_sel_icmp(f, in);
                    if (sc_) {
                        USE(sc_->a);
                        USE(sc_->b);
                    }
                }
                {
                    int bz_ = xs_bzhi_n(f, in, NULL);
                    if (bz_)
                        USE(bz_);
                }
                if (in->b) USE(in->b);
                if (in->c) USE(in->c);
                if (in->k) USE(in->k);
                if (in->m.kind == IRA_VAL && in->m.base) USE(in->m.base);
                if (in->m.index) USE(in->m.index);
                for (k = 0; k < in->naux; k++)
                    if (in->aux[k])
                        USE(in->aux[k]);
                if (in->dst)
                    if (gidx[in->dst] >= 0) SET(KILL(i), gidx[in->dst]);
            }
            if (b->term == IRT_CBR)
                USE(b->cond);
            for (k = 0; k < b->nret; k++)
                if (b->ret[k])
                    USE(b->ret[k]);
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
                for (k = 0; k < b->succ[e].nargs; k++)
                    USE(b->succ[e].args[k]);
        }
#undef USE
        do {
            changed = 0;
            for (i = nb - 1; i >= 0; i--) {
                IRBlock *b = &f->b[i];
                memset(tmp, 0, words * sizeof *tmp);
                for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
                    for (k = 0; k < words; k++)
                        tmp[k] |= LIVE(b->succ[e].to)[k];
                for (k = 0; k < words; k++) {
                    unsigned v_ = GEN(i)[k] | (tmp[k] & ~KILL(i)[k]);
                    if (v_ != LIVE(i)[k]) {
                        LIVE(i)[k] = v_;
                        changed = 1;
                    }
                }
            }
        } while (changed);
#undef GEN
#undef KILL
        pecc_free(gen);
        pecc_free(kill);
    }

    /* live ranges in half-positions: 2p is instruction p reading its
       operands, 2p + 1 writing its result (an operand's register may be
       the result's: every lowering reads before it writes); a block's
       live-in values and parameters from 2 * its start, its live-out ones
       to 2 * its end + 1, past the terminator's moves */
    nh = 2 * pos + 2;
    {
        int *stamp = pecc_malloc(nv * sizeof *stamp), *from = pecc_malloc(nv * sizeof *from);
        int *to = pecc_malloc(nv * sizeof *to), *touched = pecc_malloc(nv * sizeof *touched);
        int nt, q_;
        unsigned m_;
        for (i = 0; i < nv; i++)
            stamp[i] = -1;
#define TOUCH(v, s) do { int t_ = (v); if (t_ > 0 && stamp[t_] != i) { stamp[t_] = i; \
    from[t_] = (s); to[t_] = (s); touched[nt++] = t_; } } while (0)
#define UPTO(v, h) do { int v_ = (v); if (v_ > 0) { TOUCH(v_, 2 * bstart[i]); \
    if ((h) > to[v_]) to[v_] = (h); } } while (0)
        for (i = 0; i < nb; i++) {
            IRBlock *b = &f->b[i];
            int p = bstart[i];
            nt = 0;
            for (q_ = 0; q_ < words; q_++)
                for (m_ = LIVE(i)[q_]; m_; m_ &= m_ - 1) {
                    k = gval[q_ * 32 + __builtin_ctz(m_)];
                    TOUCH(k, 2 * bstart[i]);
                }
            for (k = 0; k < b->nparam; k++)
                TOUCH(b->param[k], 2 * bstart[i]);
            p += 2;
            for (j = 0; j < b->nins; j++, p += 2) {
                IRIns *in = &b->ins[j];
                if (in->op == IR_NOP)
                    continue;
                UPTO(ir_res(f, in->a), 2 * p);
                {
                    IRIns *sc_ = xs_sel_icmp(f, in);
                    if (sc_) {
                        UPTO(ir_res(f, sc_->a), 2 * p);
                        UPTO(ir_res(f, sc_->b), 2 * p);
                    }
                }
                {
                    int bz_ = xs_bzhi_n(f, in, NULL);
                    if (bz_)
                        UPTO(bz_, 2 * p);
                }
                UPTO(ir_res(f, in->b), 2 * p);
                UPTO(ir_res(f, in->c), 2 * p);
                UPTO(ir_res(f, in->k), 2 * p);
                if (in->m.kind == IRA_VAL)
                    UPTO(ir_res(f, in->m.base), 2 * p);
                UPTO(ir_res(f, in->m.index), 2 * p);
                for (k = 0; k < in->naux; k++)
                    UPTO(ir_res(f, in->aux[k]), 2 * p);
                if (in->dst)
                    TOUCH(in->dst, 2 * p + 1);
            }
            if (b->term == IRT_CBR)
                UPTO(ir_res(f, b->cond), 2 * bend[i]);
            for (k = 0; k < b->nret; k++)
                UPTO(ir_res(f, b->ret[k]), 2 * bend[i]);
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
                IREdge *x = &b->succ[e];
                IRBlock *s = &f->b[x->to];
                for (k = 0; k < x->nargs; k++)
                    UPTO(ir_res(f, x->args[k]), 2 * bend[i]);
                /* live into a successor (its live-in has no parameter of
                   its own): past the terminator */
                (void)s;
                for (q_ = 0; q_ < words; q_++)
                    for (m_ = LIVE(x->to)[q_]; m_; m_ &= m_ - 1) {
                        k = gval[q_ * 32 + __builtin_ctz(m_)];
                        UPTO(k, 2 * bend[i] + 1);
                    }
            }
            for (k = 0; k < nt; k++) {
                int v = touched[k];
                IR_GROW(rg, nrg, arg);
                rg[nrg].v = v, rg[nrg].s = from[v], rg[nrg].e = to[v];
                nrg++;
                if (from[v] < start[v])
                    start[v] = from[v];
                if (to[v] > end[v])
                    end[v] = to[v];
            }
        }
#undef TOUCH
#undef UPTO
        pecc_free(stamp);
        pecc_free(from);
        pecc_free(to);
        pecc_free(touched);
    }
    /* each value's ranges together */
    if (nrg)
        qsort(rg, nrg, sizeof *rg, xa_cmp_rg);
    rfirst = pecc_malloc((nv + 1) * sizeof *rfirst);
    for (i = 0, k = 0; i <= nv; i++) {
        while (k < nrg && rg[k].v < i)
            k++;
        rfirst[i] = k;
    }

    /* coalescing: an edge's argument and its parameter whose lives do not
       meet become one value for the allocation (one place, no move on the
       edge); groups by union-find, each group's ranges its members' */
    grp = pecc_malloc(nv * sizeof *grp);
    gnext = pecc_malloc(nv * sizeof *gnext);
    for (i = 0; i < nv; i++)
        grp[i] = i, gnext[i] = 0;
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < b->succ[e].nargs; k++) {
                int a = ir_res(f, b->succ[e].args[k]), p = f->b[b->succ[e].to].param[k];
                int ra, rp, x, y, meet = 0;
                IRIns *da = ir_def(f, a);
                if (!a || a == p || f->v[a].t != f->v[p].t
                    || (da && (da->op == IR_CONST || da->op == IR_UNDEF || xs_remat(da))))
                    continue;
                for (ra = a; grp[ra] != ra; ra = grp[ra])
                    ;
                for (rp = p; grp[rp] != rp; rp = grp[rp])
                    ;
                if (ra == rp)
                    continue;
                /* do any of their members' ranges meet? */
                for (x = ra; x && !meet; x = gnext[x]) {
                    int q1, q2;
                    for (y = rp; y && !meet; y = gnext[y])
                        for (q1 = rfirst[x]; q1 < rfirst[x + 1] && !meet; q1++)
                            for (q2 = rfirst[y]; q2 < rfirst[y + 1]; q2++)
                                if (rg[q1].s <= rg[q2].e && rg[q2].s <= rg[q1].e) {
                                    meet = 1;
                                    break;
                                }
                }
                if (meet)
                    continue;
                /* rp's members join ra's list */
                grp[rp] = ra;
                for (x = ra; gnext[x]; x = gnext[x])
                    ;
                gnext[x] = rp;
            }
    }
    /* IR.13: a two-address operation's result and its first operand (the
       second too, of a commutative one) whose lives do not meet (the
       operand's ends there) are one value too: the lowering's mov a, d
       goes (a chain a ^= b; a = rol(a, 16) in one register) */
    if (xa_irsel && xa_irregs) {
        /* IR.3: not so a result the lowering makes in a three-operand
           form (BMI's of xs_bmi, rorx): its register as its reader wants
           it (a return's rax) */
        x3 = pecc_mallocz(nv);
        for (i = 0; i < nb; i++)
            for (j = 0; j < f->b[i].nins; j++) {
                IRIns *in = &f->b[i].ins[j];
                int q1, q2, q3, q4;
                int64_t c;
                if (in->dst && ((in->op == IR_ROL || in->op == IR_ROR) && (vec_isa & ISA_BMI2)
                                && (in->w == 32 || in->w == 64) && ir_constv(f, in->b, &c)))
                    x3[in->dst] = 1;
                else if (in->dst && xs_bmi(f, in, uses, &q1, &q2, &q3, &q4)) {
                    x3[in->dst] = 1;
                    if (q4)
                        x3[q4] = 2; /* (bzhi's shl: no count in rcx) */
                }
            }
    }
    for (i = 0; i < nb && xa_irregs; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            int cand[2], nc = 0, q;
            if (!in->dst || in->op == IR_NOP || (x3 && x3[in->dst]))
                continue;
            switch (in->op) {
            case IR_ADD: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
            case IR_FADD: case IR_FMUL:
                cand[nc++] = in->a, cand[nc++] = in->b;
                break;
            case IR_SUB: case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
            case IR_FSUB: case IR_FDIV:
            case IR_NEG: case IR_NOT: case IR_BSWAP:
                cand[nc++] = in->a;
                break;
            case IR_VOP:
                /* (an FMA's result in its accumulator's register: in place) */
                if (((int)(in->imm >> 14 & 31) == XW_FMA || (int)(in->imm >> 14 & 31) == XW_E) && in->c)
                    cand[nc++] = in->c;
                break;
            }
            for (q = 0; q < nc; q++)
                if (xa_union(f, ir_res(f, cand[q]), in->dst, grp, gnext, rg, rfirst)) {
                    tmark[in->dst] = 1;
                    tpair[in->dst] = ir_res(f, cand[q]);
                    trev[ir_res(f, cand[q])] = in->dst;
                    break;
                }
        }
    }
    /* (each value's own ranges, for a group taken apart again below) */
    if (xa_irregs) {
        rg0 = pecc_malloc((nrg + 1) * sizeof *rg0);
        if (nrg)
            memcpy(rg0, rg, nrg * sizeof *rg0);
        rfirst0 = pecc_malloc((nv + 1) * sizeof *rfirst0);
        memcpy(rfirst0, rfirst, (nv + 1) * sizeof *rfirst0);
    }
    /* each group's ranges under its root; the root carries the members'
       uses, entry hint and start */
    for (i = 1; i < nv; i++) {
        int r;
        for (r = i; grp[r] != r; r = grp[r])
            ;
        grp[i] = r;
    }
    for (i = 1; i < nv; i++)
        if (grp[i] != i) {
            int r = grp[i];
            if (tmark[i])
                tmark[r] = 1;
            uses[r] += uses[i] + 1;
            wuses[r] += wuses[i] + 1;
            if (start[i] < start[r])
                start[r] = start[i];
            if (end[i] > end[r])
                end[r] = end[i];
        }
    for (k = 0; k < nrg; k++)
        rg[k].v = grp[rg[k].v];
    if (nrg)
        qsort(rg, nrg, sizeof *rg, xa_cmp_rg);
    for (i = 0, k = 0; i <= nv; i++) {
        while (k < nrg && rg[k].v < i)
            k++;
        rfirst[i] = k;
    }

    if (xa_x32) {
        /* (a group's: any member's; low0 each one's own) */
        low0 = pecc_malloc(nv + 1), low = pecc_malloc(nv + 1);
        xa_low(f, low0);
        memcpy(low, low0, nv);
        for (i = 1; i < nv; i++)
            low[grp[i]] |= low0[i];
    }

    /* hints: an edge's argument and its parameter would share a register
       (no move on the edge); a value the function was entered with stays
       in its register */
    hint = pecc_malloc(nv * sizeof *hint);
    hintr = pecc_malloc(nv * sizeof *hintr);
    for (i = 0; i < nv; i++)
        hint[i] = 0, hintr[i] = -1;
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < b->succ[e].nargs; k++) {
                int a = ir_res(f, b->succ[e].args[k]), p = f->b[b->succ[e].to].param[k];
                if (!hint[a])
                    hint[a] = p;
                if (!hint[p])
                    hint[p] = a;
            }
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op == IR_ENTRY && b->ins[j].dst)
                hintr[b->ins[j].dst] = (int)b->ins[j].imm;
    }
    /* IR.13: the register an instruction needs a value in (a call's
       arguments and results, the returned values, a shift's count, a
       division's dividend and result), where nothing else asked for one
       (the entry's registers first): the moves before and after it go */
    for (i = 0; i < nb && xa_irregs; i++) {
        IRBlock *b = &f->b[i];
#define HINTR(v_, r_) do { int h_ = ir_res(f, (v_)); if (h_ > 0 && hintr[h_] < 0) hintr[h_] = (r_); } while (0)
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            switch (in->op) {
            case IR_CALL:
                for (k = 0; k < in->naux && k < XC_PN_NAUX; k++)
                    if (in->aux[k])
                        HINTR(in->aux[k], xc_reg(in, k));
                /* (a preserve_none or musttail call's callee: where the
                   lowering wants it) */
                if (in->c && in->conv)
                    HINTR(in->c, (in->conv & IR_CONV_PN) ? 10 : 11);
                break;
            case IR_CALLRES:
                if (in->dst)
                    HINTR(in->dst, in->imm == 0 ? 0 : in->imm == 1 ? 2 : XL_X + (int)in->imm - 2);
                break;
            case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR: {
                IRIns *bd = in->b ? ir_def(f, ir_res(f, in->b)) : NULL;
                if (in->b && !(bd && bd->op == IR_CONST) && !(x3 && in->dst && x3[in->dst] == 2))
                    HINTR(in->b, 1);
                break;
            }
            case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM:
                HINTR(in->a, 0);
                if (in->dst)
                    HINTR(in->dst, in->op == IR_SDIV || in->op == IR_UDIV ? 0 : 2);
                break;
            }
        }
        if (b->term == IRT_RET)
            for (k = 0; k < b->nret && k < 4; k++)
                if (b->ret[k])
                    HINTR(b->ret[k], k == 0 ? 0 : k == 1 ? 2 : XL_X + k - 2);
#undef HINTR
    }
    for (i = 1; i < nv; i++)
        if (grp[i] != i && hintr[i] >= 0 && hintr[grp[i]] < 0)
            hintr[grp[i]] = hintr[i];
    /* IR.13: affinities, by groups: a two-address operation's result and
       its first operand (either one of a commutative operation) take one
       register where their lives allow it (the lowering's mov a, d goes);
       the scan gives a value the register of one already placed */
    ahead = pecc_malloc(nv * sizeof *ahead);
    for (i = 0; i < nv; i++)
        ahead[i] = -1;
    for (i = 0; i < nb && xa_irregs; i++) {
        IRBlock *b = &f->b[i];
#define AFF(x_, y_) do { int u_ = ir_res(f, (x_)), w_ = ir_res(f, (y_)); \
    if (u_ > 0 && w_ > 0 && grp[u_] != grp[w_] && f->v[u_].t == f->v[w_].t) { \
        u_ = grp[u_], w_ = grp[w_]; \
        IR_GROW(aedge, naedge, aaedge); aedge[naedge].v = w_, aedge[naedge].next = ahead[u_], ahead[u_] = naedge++; \
        IR_GROW(aedge, naedge, aaedge); aedge[naedge].v = u_, aedge[naedge].next = ahead[w_], ahead[w_] = naedge++; } } while (0)
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (!in->dst || (x3 && x3[in->dst]))
                continue;
            switch (in->op) {
            case IR_ADD: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
            case IR_FADD: case IR_FMUL:
                AFF(in->dst, in->a);
                AFF(in->dst, in->b);
                break;
            case IR_SUB: case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
            case IR_FSUB: case IR_FDIV:
            case IR_NEG: case IR_NOT: case IR_BSWAP: case IR_SEXT: case IR_ZEXT:
                AFF(in->dst, in->a);
                break;
            case IR_SELECT:
                AFF(in->dst, in->b);
                AFF(in->dst, in->c);
                break;
            }
        }
#undef AFF
    }

    for (i = 0; i < nb && f->b[i].ibr != IRB_DISPATCH; i++)
        ;
    disp = i < nb ? i : -1;
    /* (a value's reads by instructions, for the dispatch's values below) */
    ruses = pecc_mallocz(nv * sizeof *ruses);
    if (disp >= 0) {
        ir_count_uses(f, ruses);
        for (i = 0; i < nb; i++)
            for (e = 0; e < (f->b[i].term == IRT_CBR ? 2 : f->b[i].term == IRT_BR ? 1 : 0); e++)
                for (k = 0; k < f->b[i].succ[e].nargs; k++)
                    ruses[ir_res(f, f->b[i].succ[e].args[k])]--;
    }
    iv = pecc_malloc(3 * nv * sizeof *iv); /* (members taken apart, values placed again: XA_EVICT) */
    for (i = 0; i < nv; i++)
        gslot[i] = -1;
    for (i = 1; i < nv; i++) {
        IRIns *d;
        if (end[i] < 0 || f->v[i].replaced || grp[i] != i)
            continue;
        d = ir_def(f, i);
        /* a constant is made again where it is needed; an undefined value
           needs no place */
        if (d && (d->op == IR_CONST || xs_remat(d))) {
            loc[i] = XL_IMM + i;
            continue;
        }
        if (d && d->op == IR_UNDEF)
            continue;
        iv[niv].v = i, iv[niv].start = start[i], iv[niv].end = end[i], iv[niv].cross = 0, iv[niv].orig = 0, iv[niv].evict = 0;
        {
            long long len = 0;
            int q;
            for (q = rfirst[i]; q < rfirst[i + 1]; q++)
                len += rg[q].e - rg[q].s + 1;
            iv[niv].weight = (wuses[i] + 1) * 1000000 / (len + 1);
        }
        /* a preserve_none function's parameter (an interpreter's handler:
           its state, passed on to the next by a musttail jump in the same
           registers) first, so it keeps the register it came in (hintr)
           before the temporaries take that */
        if (gfunc_pn && d && d->op == IR_ENTRY
            && ((d->imm < 16 && (gfunc_pn_mask >> d->imm & 1)) || (d->imm >= XV_X && d->imm < XV_X + gfunc_nsse)))
            iv[niv].weight = ((long long)1 << 59) + uses[i];
        /* a computed goto's dispatch block's parameter or a value live
           into it (xl_dispatch): an interpreter's state (its pc, its stack
           pointer, its context), read by the handlers and live through
           them all, first, by its uses (by the time it lives it would lose
           to each handler's temporaries, and no register would be free for
           all of it) */
        if (disp >= 0) {
            int x, in_d = 0;
            long long reads = 0;
            for (x = i; x; x = gnext[x]) {
                if ((f->v[x].kind == 1 && f->v[x].block == disp && !f->v[x].replaced)
                    || (gidx[x] >= 0 && HAS(LIVE(disp), gidx[x])))
                    in_d = 1;
                reads += ruses[x]; /* (its reads, not the edges passing it on) */
            }
            if (in_d)
                iv[niv].weight = ((long long)1 << 60) + reads;
        }
        /* live after a call (or rep movs / stos) made while it lives;
           IR.13: the one call it crosses when that is a call made in no
           loop (scall: a caller-saved register, saved around that call) */
        iv[niv].scall = -1;
        {
            int ncross = 0, nhot = 0, last = -1, inl = 0, live_d = iv[niv].weight >= ((long long)1 << 60);
            int lim = disp >= 0 ? XA_SPLIT_CALLS : 3;
            for (k = 0; k < ncalls && ncross <= XA_SPLIT_CALLS && nhot <= lim; k++) {
                int c = 2 * calls[k] + 1, q;
                for (q = rfirst[i]; q < rfirst[i + 1]; q++)
                    if (rg[q].s < c && rg[q].e >= c) {
                        iv[niv].cross = 1;
                        if (ncross < XA_SPLIT_CALLS)
                            iv[niv].sc[ncross] = k;
                        if (callb[k] >= 0 && (f->b[callb[k]].unlikely || ir_heat_cold(f, callb[k]))) {
                            /* (a call in a block a hint made unlikely or a
                               profile never saw run: saved around it at
                               most as often as that block runs, loop or
                               not; it counts against XA_SPLIT_CALLS only) */
                            ncross++, last = k;
                            break;
                        }
                        nhot++;
                        if (callb[k] < 0)
                            inl = 1;
                        else if (disp >= 0) {
                            /* JI: in an interpreter every handler is in the
                               dispatch's loop; a call counts as in a loop
                               only where it comes round again without the
                               value being made again (a value made in the
                               handler, a call on its slow path: saved at
                               most once each time it is made) */
                            if (!cyc_seen) {
                                cyc_seen = pecc_malloc(nb + 1);
                                cyc_stack = pecc_malloc((nb + 1) * sizeof *cyc_stack);
                            }
                            if (xa_cycle_avoiding(f, callb[k], i, gnext, cyc_seen, cyc_stack))
                                inl = 1;
                        } else {
                            if (cloop[callb[k]])
                                inl = 1;
                        }
                        ncross++, last = k;
                        break;
                    }
            }
            (void)last;
            /* (an interpreter's state, live through its dispatch, crosses
               every handler's calls: not split) */
            if (ncross >= 1 && ncross <= XA_SPLIT_CALLS && nhot <= lim && !inl && xa_irregs && grp[i] == i && (!gnext[i] || disp >= 0)
                && !(disp >= 0 && live_d) && f->v[i].t != IRT_V && f->v[i].t != IRT_K)
                iv[niv].scall = ncross;
            /* (vectors and masks at x86-64-v4, whose registers no call
               keeps: across calls in blocks that seldom run only) */
            if (ncross >= 1 && ncross <= XA_SPLIT_CALLS && !nhot && !inl && xa_irregs && grp[i] == i && xa_x32 && f->vmode && disp < 0
                && (f->v[i].t == IRT_V || f->v[i].t == IRT_K))
                iv[niv].scall = ncross;
        }
        niv++;
    }
    qsort(iv, niv, sizeof *iv, xa_cmp);

    /* the scan: each value the first register (its hint first) free over
       all its ranges, else a slot */
    {
        int r, best, wpr = (nh + 63) / 64;
        /* the values the function is entered with in xmm registers (the
           roots of their groups): a value with no register it wants takes
           another than one of theirs that it would keep from them, where
           there is one (a parameter used where it arrives) */
        int xent[16], nxent = 0;
        for (j = 0; j < f->b[0].nins; j++) {
            IRIns *in = &f->b[0].ins[j];
            int u = in->dst ? grp[in->dst] : 0;
            if (in->op == IR_ENTRY && u && in->imm >= 16 && in->imm < 32 && hintr[u] == (int)in->imm
                && nxent < 16 && loc[u] < 0)
                xent[nxent++] = u;
        }
        uint64_t *occ = pecc_mallocz((size_t)XL_NREG * wpr * sizeof *occ);
        XASlots S = { NULL, 0, 0, wpr };
        const signed char *gpool = blk ? xa_gpr_scr : xa_gpr;
        int ngpool = blk ? (int)sizeof xa_gpr_scr : (int)sizeof xa_gpr;
        int x15 = blk && xa_irregs && !pecc_state->nosse;
        const signed char *xpool = x15 ? xa_xmm01 : xa_xmm;
        int nxpool = x15 ? (int)sizeof xa_xmm01 - 16 : (int)sizeof xa_xmm;
        int nxpool32 = nxpool + (x15 && xa_x32 ? 16 : 0);
        int ncaller = blk ? XA_GPR_CALLER_SCR : XA_GPR_CALLER;
        /* XA_EVICT: not in an interpreter's dispatch function (its own order), nor where the search
           (each value that found no register looks at those placed before it) would take long */
        int evict_on = disp < 0 && niv <= XA_EVICT_MAX;
        if (blk) {
            /* r10, r11: where the lowering needs them, taken already */
            for (k = 0; k < XS_NSCR; k++)
                memcpy(occ + (size_t)xs_scr_reg[k] * wpr, blk + (size_t)k * wpr, (size_t)wpr * sizeof *occ);
        }
        *nhalf = nh;
        *nslots = 0;
        *saved = 0;
        for (i = 0; i < niv; i++) {
            XAInt *x = &iv[i];
            const XRg *R = x->orig ? rg0 : rg;
            const int *RF = x->orig ? rfirst0 : rfirst;
            int km = f->v[x->v].t == IRT_K; /* (as the xmm registers: every call writes them) */
            int fp = f->v[x->v].t == IRT_F64 || f->v[x->v].t == IRT_V || km;
            const signed char *pool = km ? xa_k : fp ? xpool : gpool;
            int npool = km ? (int)sizeof xa_k : fp ? (low && !(x->orig ? low0 : low)[x->v] ? nxpool32 : nxpool) : ngpool, round;
            int hv = hint[x->v] ? grp[hint[x->v]] : 0;
            int wants[8], nw = 0, wi, ae;
            /* the registers it would take first: the one an instruction
               needs it in, an edge's other end's, then its affinities' */
            if (hintr[x->v] >= 0)
                wants[nw++] = hintr[x->v];
            if (x->orig) {
                /* (a member taken apart: the register of the operand it
                   was joined with, or of the result joined with it) */
                if (tpair[x->v] && XL_ISREG(loc[tpair[x->v]]))
                    wants[nw++] = loc[tpair[x->v]];
                if (trev[x->v] && XL_ISREG(loc[trev[x->v]]))
                    wants[nw++] = loc[trev[x->v]];
            }
            if (hv && XL_ISREG(loc[hv]))
                wants[nw++] = loc[hv];
            for (ae = ahead[x->v]; ae >= 0 && nw < 8; ae = aedge[ae].next) {
                int u = aedge[ae].v;
                if (XL_ISREG(loc[u]))
                    wants[nw++] = loc[u];
            }
            best = -1;
            for (wi = 0; wi <= nw + (fp && nxent && !x->orig && !km) && best < 0; wi++)
                for (k = 0; k < npool && best < 0; k++) {
                    int q, free = 1;
                    r = pool[k];
                    round = wi < nw;
                    if (round && r != wants[wi])
                        continue;
                    if (wi == nw && fp && nxent && !x->orig && !km) {
                        /* (first not an entered value's register over its life) */
                        int u, kept = 0;
                        for (u = 0; u < nxent && !kept; u++)
                            kept = xent[u] != x->v && hintr[xent[u]] == r && loc[xent[u]] < 0
                                && xa_meet(rg, rfirst[x->v], rfirst[x->v + 1], rfirst[xent[u]], rfirst[xent[u] + 1]);
                        if (kept)
                            continue;
                    }
                    if (x->cross && (fp || k < ncaller) && x->scall < 0)
                        continue; /* caller-saved across a call */
                    for (q = RF[x->v]; q < RF[x->v + 1] && free; q++)
                        free = xa_free(occ + (size_t)r * wpr, R[q].s, R[q].e);
                    if (free)
                        best = r;
                }
            if (best < 0 && !x->orig && x->evict != 2 && evict_on) {
                /* XA_EVICT: no register free over all its life. The
                   register whose values in its way would cost less in a
                   slot than it would (their reads, loops counted, against
                   its own) is taken from them: they are placed again after
                   the rest, in another register free for them or a slot.
                   (Heaviest first by uses for the time lived, a value live
                   through a loop loses each callee-saved register to some
                   short value kept across one call somewhere; it is read
                   each round) */
                long long xc = wuses[x->v] + 1, bestc = xc;
                int br = -1, nin = 0, j2;
                for (k = 0; k < npool; k++) {
                    long long sum = 0;
                    int ok = 1, n2 = 0;
                    r = pool[k];
                    if (x->cross && (fp || k < ncaller) && x->scall < 0)
                        continue;
                    if (blk) {
                        int s2;
                        for (s2 = 0; s2 < XS_NSCR && xs_scr_reg[s2] != r; s2++)
                            ;
                        if (s2 < XS_NSCR)
                            continue; /* (the lowering's scratch: no value to take it from) */
                    }
                    for (j2 = 0; j2 < i && ok; j2++) {
                        XAInt *y = &iv[j2];
                        if (y->evict == 1 || loc[y->v] != r || y->orig)
                            continue;
                        if (!xa_meet(rg, rfirst[x->v], rfirst[x->v + 1], rfirst[y->v], rfirst[y->v + 1]))
                            continue;
                        if (y->evict == 2 || y->weight >= ((long long)1 << 59)
                            || (y->cross && y->scall > 0 && r != 3 && !(r >= 12 && r < 16)))
                            ok = 0;
                        sum += wuses[y->v] + 1;
                        n2++;
                        if (sum >= bestc)
                            ok = 0;
                    }
                    if (ok && sum < bestc && niv + n2 <= 3 * nv)
                        bestc = sum, br = r, nin = n2;
                }
                if (br >= 0 && nin) {
                    for (j2 = 0; j2 < i; j2++) {
                        XAInt *y = &iv[j2];
                        int q;
                        if (y->evict == 1 || loc[y->v] != br || y->orig
                            || !xa_meet(rg, rfirst[x->v], rfirst[x->v + 1], rfirst[y->v], rfirst[y->v + 1]))
                            continue;
                        for (q = rfirst[y->v]; q < rfirst[y->v + 1]; q++)
                            xa_release(occ + (size_t)br * wpr, rg[q].s, rg[q].e);
                        loc[y->v] = -1;
                        iv[niv] = *y;
                        iv[niv++].evict = 2;
                        y->evict = 1;
                    }
                    x = &iv[i];
                    best = br;
                }
            }
            if (best < 0 && !x->orig && tmark[x->v] && rg0) {
                /* IR.13: a group joined by two-address operations that
                   found no register is taken apart: each member placed on
                   its own, after the rest (a chain of short values, most
                   of them in registers, rather than all in a slot) */
                int m;
                for (m = x->v; m; m = gnext[m]) {
                    XAInt *y = &iv[niv++];
                    int q;
                    y->v = m, y->orig = 1, y->cross = 0, y->weight = 0, y->evict = 0;
                    y->scall = -1;
                    y->start = start[m], y->end = end[m];
                    for (k = 0; k < ncalls && !y->cross; k++) {
                        int c = 2 * calls[k] + 1;
                        for (q = rfirst0[m]; q < rfirst0[m + 1]; q++)
                            if (rg0[q].s < c && rg0[q].e >= c) {
                                y->cross = 1;
                                break;
                            }
                    }
                }
                continue;
            }
            if (best < 0 && x->orig) {
                /* (the group's members never meet: one slot for those of
                   them without a register, an operation on it in place) */
                int g = grp[x->v];
                if (gslot[g] < 0) {
                    /* (over every member's ranges: those placed later
                       take it without looking) */
                    XRg *u = NULL;
                    int nu = 0, au = 0, m, q;
                    for (m = g; m; m = gnext[m])
                        for (q = rfirst0[m]; q < rfirst0[m + 1]; q++) {
                            IR_GROW(u, nu, au);
                            u[nu++] = rg0[q];
                        }
                    gslot[g] = XL_SLOT + xa_slot(&S, nslots, u, 0, nu);
                    pecc_free(u);
                }
                loc[x->v] = gslot[g];
                continue;
            }
            if (best < 0) {
                loc[x->v] = XL_SLOT + xa_slot(&S, nslots, R, RF[x->v], RF[x->v + 1]);
                continue;
            }
            for (k = RF[x->v]; k < RF[x->v + 1]; k++)
                xa_take(occ + (size_t)best * wpr, R[k].s, R[k].e);
            loc[x->v] = best;
            if (best == 3 || (best >= 12 && best < 16))
                *saved |= 1u << best;
            if (x->cross && x->scall > 0 && best != 3 && !(best >= 12 && best < 16)) {
                /* a caller-saved register across its calls: its slot,
                   stored before each, loaded after (the lowering's
                   IR_CALL) */
                int sl = XL_SLOT + xa_slot(&S, nslots, R, RF[x->v], RF[x->v + 1]), q;
                for (q = 0; q < x->scall; q++) {
                    IR_GROW(xa_spl, xa_nspl, xa_aspl);
                    xa_spl[xa_nspl].b = callb[x->sc[q]], xa_spl[xa_nspl].j = callj[x->sc[q]];
                    xa_spl[xa_nspl].r = best, xa_spl[xa_nspl++].slot = sl;
                }
            }
        }
        xa_alt_regions(f, loc, grp, gnext, bstart, bend, calls, ncalls, occ, wpr, saved, blk != NULL);
        if (occ_scr) {
            /* r10's and r11's, for the lowering's check */
            *occ_scr = pecc_malloc((size_t)XS_NSCR * wpr * sizeof *occ + 1);
            for (k = 0; k < XS_NSCR; k++)
                memcpy(*occ_scr + (size_t)k * wpr, occ + (size_t)xs_scr_reg[k] * wpr, (size_t)wpr * sizeof *occ);
        }
        pecc_free(occ);
        pecc_free(S.occ);
    }
    /* a group's members are where its root is */
    for (i = 1; i < nv; i++)
        if (grp[i] != i && loc[i] < 0)
            loc[i] = loc[grp[i]];
#undef LIVE
#undef SET
#undef CLR
#undef HAS
    pecc_free(iv);
    pecc_free(ahead);
    pecc_free(tmark);
    pecc_free(x3);
    pecc_free(low), pecc_free(low0);
    pecc_free(gslot);
    pecc_free(tpair);
    pecc_free(trev);
    pecc_free(rg0);
    pecc_free(rfirst0);
    pecc_free(aedge);
    pecc_free(ruses);
    pecc_free(hint);
    pecc_free(hintr);
    pecc_free(rg);
    pecc_free(rfirst);
    pecc_free(uses);
    pecc_free(wuses);
    pecc_free(grp);
    pecc_free(gnext);
    pecc_free(callb);
    pecc_free(callj);
    pecc_free(cloop);
    pecc_free(cyc_seen);
    pecc_free(cyc_stack);
    pecc_free(calls);
    pecc_free(live);
    pecc_free(tmp);
    pecc_free(bstart);
    pecc_free(bend);
    pecc_free(start);
    pecc_free(end);
    pecc_free(gidx);
    pecc_free(gval);
    return loc;
}
typedef struct XLow {
    IRFunc *f;
    int frame;                  /* the new frame's size */
    int vbase;                  /* slot k: rbp - vbase - 8 * (k + 1) */
    int *loc;                   /* each value's location (xa_alloc) */
    int nslots;
    unsigned saved;             /* callee-saved registers the code writes */
    int save_at[16];            /* their slots (rbp-relative) */
    int pn;                     /* the function is preserve_none's: it saves none of them */
    int pnsave_at[16];          /* their slots around a preserve_none call (none: 0) */
    int *blk_at;                /* each block's new offset */
    /* a jump to a block: its field at at (rel8 when sz is 1, else rel32),
       the instruction from start, a compare it fuses with from fuse (-1:
       none), jcc's condition (-1: jmp) */
    struct xfix { int at, block, src, start, fuse; signed char jcc, sz; } *fix;
    int nfix, afix;
    /* IR.11, -fopt-irlayout (xs_layout): the k-th jump made rel8 when
       jshort[k]; pad[i] bytes of nops before block i; dead[i]: nothing
       falls into block i (the code before it ends in jmp or ret) */
    unsigned char *jshort, *pad, *dead;
    int njshort, laid, lay, lshort, lpad; /* -fopt-irshort, -fopt-irlayout for this function (one decision each); lay: either */
    int lleaf, noframe;         /* -fopt-irleaf for this function; without a frame as allocated now (xs_noframe) */
    int lret;                   /* -fopt-irret: a jump to a block that only returns, that return (xs_ret_dup) */
    int lwrap;                  /* -fopt-irwrap */
    int wrap_s, wrap_r, wrap_e; /* -fopt-irwrap: the block that sets the frame up, the return without one, the entry's test (xs_wrap; -1: none) */
    int wrap_at;                /* OPTI_IRWRAP: the return's ret without a frame (its CFI) */
    int nwdef, wdef[6], wdef_loc[6]; /* OPTI_IRWRAP: the entry's values moved into place after the frame (xs_wrap) */
    int uncond_end;             /* where the last jmp or ret made ended */
    int cur;                    /* the block being lowered */
    /* IR.11: the vector loops made (xv_lower): the top, the closing
       compare, the end of its jae; vpad[k]: padding before the k-th top */
    struct xvl { int top, cs, je; } *vl;
    int nvl, avl, nvpad;
    unsigned char *vpad;
    int fuse_at;                /* the compare the next jcc fuses with (-1: none) */
    int *new_of;                /* old offset - base: new offset, or -1 */
    int base, oldlen;
    int rel_start;              /* the reloc section's offset before */
    int *uses, *seluses;        /* reads of each value; of it as a select's comparison */
    int lastmap;                /* the line map's place so far (ir_map_cb) */
    unsigned scr;               /* bit k: xs_scr_reg[k] used by the instruction lowered now (xs_scr) */
    int *cbr_jcc;               /* IR.9: a conditional block's jcc, its offset in the function (-1: none) */
    signed char *cbr_k;         /* the successor that jcc goes to (the other: falls through or jmp) */
    int cold;                   /* IR.9: the blocks from this one on go to .text.unlikely (0: none; xs_split_cold) */
    int *sect, nsect, asect;    /* where a rel32 to this section without a relocation is (IR_REL_SECT) */
    int disp, disp_p;           /* xs_dispatch: the dispatch block (-1: none), the target it jumps to */
    int ldisp;                  /* -fopt-irdispatch: a computed goto through its table's entry (xs_ijmp_mem), a small block that ends in one copied in place of a jump to it (xs_tail_ok) */
    int disp_k;                 /* which of the dispatch block's parameters disp_p is, when the chain alone reads it (-1: else) */
    int disp_own;               /* the dispatch block makes a jump of its own: a conditional branch goes to it (with ldisp; else always) */
    /* a base in a slot loaded into r11 (xs_mem): r11v's value while r11c
       (from one instruction to the next in a block, nothing else having
       written r11); r11base: xs_mem's own load now; r11other: r11 written
       otherwise by the instruction; r11load: the base it left there */
    int r11c, r11v, r11base, r11other, r11load;
    int *land;                  /* label k's landing block */
    int hp;                     /* the half-position being lowered (xa_alt's registers: xs_loc) */
    unsigned char *vfuse;       /* IR.15: a vector load read only by the next instruction, a vector one: its memory operand */
    unsigned char *sfuse;       /* IR.3 (irsel, movbe): 1 a load the next instruction byte-swaps, 2 a byte swap the next stores */
    unsigned char *efuse;       /* (irsel) 1: a load the next instruction extends from its width (movsx, movzx from memory) */
    /* (irsel) a load, an operation on it and the store of the result where
       it was read (p->ref_count++): 1 the load, which makes the three one
       instruction (add $1, m), 2 the operation; mop: the load's operation */
    unsigned char *mfuse;
    IRIns **mop;
    /* IR.3 (irsel): an and or xor made one BMI instruction (xs_bmi's kind;
       its operand's code none: sfuse 4); zfv, zfat: the value whose
       result's ZF the flags hold and where the code ended then (a test of
       it against 0 right after needs no cmp) */
    unsigned char *bmi;
    /* IR.3 (irjtab): chains of == made one jump through a table
       (xs_jtab_find); jof[b]: 1 + k for the head of jt[k] (its jump),
       -(1 + k) for a link after it (no code) */
    struct xjt *jt;
    int njt, ajt, *jof;
    int zfv, zfat, zfw;
    int cfv, cfat;              /* the add whose carry the flags hold (xs_addf), where the code ended then */
    int ofv, ofat;              /* the add or sub whose flags they hold (xs_addf, xs_subf: its overflow, xs_ovf) */
    int cma, cmb, cmw, cmat;    /* the comparison (of values cma and cmb, cmw bits) whose flags are there
                                   where the code ended at cmat: nothing since, or only its jcc into the
                                   block that follows and that nothing else reaches (a == b, then a < b:
                                   one cmp) */
    int ccv, ccat, ccx;         /* the comparison whose condition (ccx, x86's) the flags still hold: its
                                   setcc and moves changed none (a branch on it right after tests nothing) */
    /* (irregs) xmm15 needed where a value is in it, the lowering's code
       wrong: 1 allocated again with it blocked where xs_scr marked it, 2
       blocked in the whole function (a move's destination: xs_pmove) */
    int x15;
} XLow;

/* a rel32 to the function's own section, without a relocation, at ind:
   one more place to relocate when its code moves (xs_split_cold) */
static void xs_sect_at(XLow *W)
{
    IR_GROW(W->sect, W->nsect, W->asect);
    W->sect[W->nsect++] = ind;
}

/* a slot's bytes: 8, whole ymm registers' with vector code, zmm registers'
   where some value has 512 bits (xs_zmm) */
static int xs_slot, xs_zmm;

static int xs_slotoff(XLow *W, int l)
{
    return -(W->vbase + xs_slot * (l - XL_SLOT + 1));
}

/* r10 or r11 used by the instruction being lowered (where a value may
   live in it: ir_function blocks it there and allocates again) */
static void xs_scr(XLow *W, int r)
{
    int k;
    for (k = 0; k < XS_NSCR; k++)
        if (xs_scr_reg[k] == r)
            W->scr |= 1u << k;
    if (r == 11 && !W->r11base)
        W->r11other = 1;
}

/* REX + opcode bytes + ModRM for reg and [rbp + disp32] */
static void xs_rbp(int opc_len, unsigned opc, int w, int reg, int disp)
{
    int rex = 0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0);
    /* legacy prefixes (66, f2, f3) go before REX */
    while (opc_len > 1 && ((opc & 0xff) == 0x66 || (opc & 0xff) == 0xf2 || (opc & 0xff) == 0xf3)) {
        g(opc & 0xff);
        opc >>= 8;
        opc_len--;
    }
    if (rex != 0x40)
        g(rex);
    while (opc_len--) {
        g(opc & 0xff);
        opc >>= 8;
    }
    g(0x85 | ((reg & 7) << 3)); /* mod 10, rm 101 (rbp) */
    gen_le32(disp);
}

/* an instruction on two registers: [prefix] [REX] opcode ModRM(11, reg, rm) */
static void xs_rr(int pre, unsigned opc, int opc_len, int w, int reg, int rm)
{
    int rex = 0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0) | ((rm & 8) ? 1 : 0);
    if (pre)
        g(pre);
    if (rex != 0x40)
        g(rex);
    while (opc_len--) {
        g(opc & 0xff);
        opc >>= 8;
    }
    g(0xc0 | ((reg & 7) << 3) | (rm & 7));
}

/* constant d (an IR_CONST) into general register R */
static void xs_mem(XLow *W, IRIns *in, int pre, unsigned opc, int opc_len, int w, int reg,
                   int imm_after, int force_rex);

static void xs_matconst(XLow *W, IRIns *d, int R)
{
    int rb = (R & 8) ? 1 : 0;
    if (d->op == IR_LOAD) {
        if (d->w == 64)
            xs_mem(W, d, 0, 0x8b, 1, 1, R, 0, 0);
        else if (d->w == 32)
            xs_mem(W, d, 0, 0x8b, 1, 0, R, 0, 0);
        else
            xs_mem(W, d, 0, d->w == 8 ? 0xb60f : 0xb70f, 2, 0, R, 0, 0);
        return;
    }
    if (d->op == IR_ADDR) {
        xs_mem(W, d, 0, 0x8d, 1, 1, R, 0, 0);       /* lea (xs_remat) */
        return;
    }
    if (d->rel.sym) {
        if (d->imm == 8) {
            g(0x48 | rb); g(0xb8 + (R & 7));        /* movabs $sym, %r */
            put_elf_reloca(symtab_section, cur_text_section, ind, d->rel.type,
                           d->rel.sym, d->rel.addend);
            gen_le64(0);
        } else if (d->rel.type == R_X86_64_32) {
            if (rb) g(0x41);
            g(0xb8 + (R & 7));                      /* mov $sym, %r32 (zero-extended) */
            put_elf_reloca(symtab_section, cur_text_section, ind, d->rel.type,
                           d->rel.sym, d->rel.addend);
            gen_le32(0);
        } else {
            g(0x48 | rb); g(0xc7); g(0xc0 + (R & 7)); /* mov $sym, %r (sign-extended) */
            put_elf_reloca(symtab_section, cur_text_section, ind, d->rel.type,
                           d->rel.sym, d->rel.addend);
            gen_le32(0);
        }
    } else if (d->imm == 0) {
        xs_rr(0, 0x31, 1, 0, R, R);                 /* xor %r32, %r32 */
    } else if (d->imm > 0 && d->imm <= 0xffffffffLL) {
        if (rb) g(0x41);
        g(0xb8 + (R & 7)); gen_le32((int)d->imm);   /* mov $imm, %r32 */
    } else if (d->imm == (int32_t)d->imm) {
        g(0x48 | rb); g(0xc7); g(0xc0 + (R & 7)); gen_le32((int)d->imm);
    } else {
        g(0x48 | rb); g(0xb8 + (R & 7)); gen_le64(d->imm);
    }
}

static void xv_vex(int L, int pp, int map, int W, int reg, int vvvv, int x, int b);
static void xs_vrbp(int L, int pp, int map, int Wb, int opc, int reg, int off);
static void xs_vmem(XLow *W, IRIns *in, int L, int pp, int map, int Wb, int opc, int reg, int vvvv, int imm_after);

/* ---- EVEX (x86-64-v4) ----

   What an instruction the IR has in a VEX encoding is in EVEX, where a
   register is xmm16-31 (or the vector 512 bits): the same opcode but for
   the bitwise ones, whose EVEX forms have elements (vpand -> vpandd), and
   the moves (vmovdqu -> vmovdqu32); W the elements' size where VEX
   ignores it; the unit of disp8 (Intel SDM vol. 2, 2.7.5). An
   instruction not here has no EVEX form that does the same (vblendv,
   vptest, vmovmsk, the comparisons, whose EVEX forms make a mask): its
   operands and result stay in xmm0-15 (xa_low) */
enum { XT_V, XT_V2, XT_V4, XT_V8,       /* the vector's bytes, half, a quarter, an eighth */
       XT_16, XT_W, XT_1, XT_2, XT_4, XT_8 };   /* fixed; XT_W: 4 or 8 by W */
enum { XEW_0, XEW_1, XEW_P,             /* W; XEW_P: 1 with 66 and f2 (pd, sd) */
       XEW_V };                         /* W as in the VEX form */
typedef struct XEForm {
    unsigned char map, opc, pps, w, tup, nopc;  /* nopc: EVEX's opcode, 0 the same */
    vec_isa_t isa;                      /* beyond F (and VL for 128 and 256 bits) */
} XEForm;
static const XEForm xe_tab[] = {
    {1,0x60,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x61,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x62,2,XEW_0,XT_V,0,0},
    {1,0x63,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x67,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x68,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0x69,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x6a,2,XEW_0,XT_V,0,0},{1,0x6b,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0x6c,2,XEW_1,XT_V,0,0},{1,0x6d,2,XEW_1,XT_V,0,0},
    {1,0xd1,2,XEW_0,XT_16,0,ISA_AVX512BW},{1,0xd2,2,XEW_0,XT_16,0,0},{1,0xd3,2,XEW_1,XT_16,0,0},
    {1,0xd4,2,XEW_1,XT_V,0,0},{1,0xd5,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xd8,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xd9,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xda,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xdb,2,XEW_0,XT_V,0,0},
    {1,0xdc,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xdd,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xde,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xdf,2,XEW_0,XT_V,0,0},{1,0xe0,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xe1,2,XEW_0,XT_16,0,ISA_AVX512BW},
    {1,0xe2,2,XEW_0,XT_16,0,0},{1,0xe3,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xe4,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xe5,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xe8,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xe9,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xea,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xeb,2,XEW_0,XT_V,0,0},{1,0xec,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xed,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xee,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xef,2,XEW_0,XT_V,0,0},
    {1,0xf1,2,XEW_0,XT_16,0,ISA_AVX512BW},{1,0xf2,2,XEW_0,XT_16,0,0},{1,0xf3,2,XEW_1,XT_16,0,0},
    {1,0xf4,2,XEW_1,XT_V,0,0},{1,0xf5,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xf6,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xf8,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xf9,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xfa,2,XEW_0,XT_V,0,0},
    {1,0xfb,2,XEW_1,XT_V,0,0},{1,0xfc,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0xfd,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0xfe,2,XEW_0,XT_V,0,0},
    {1,0x70,2,XEW_0,XT_V,0,0},{1,0x70,12,XEW_0,XT_V,0,ISA_AVX512BW},
    {1,0x71,2,XEW_0,XT_V,0,ISA_AVX512BW},{1,0x72,2,XEW_0,XT_V,0,0},{1,0x73,2,XEW_1,XT_V,0,ISA_AVX512BW},
    {1,0xc5,2,XEW_0,XT_2,0,ISA_AVX512BW},{1,0xc4,2,XEW_0,XT_2,0,ISA_AVX512BW},
    {1,0x14,3,XEW_P,XT_V,0,0},{1,0x15,3,XEW_P,XT_V,0,0},
    {1,0x54,3,XEW_P,XT_V,0,ISA_AVX512DQ},{1,0x55,3,XEW_P,XT_V,0,ISA_AVX512DQ},{1,0x56,3,XEW_P,XT_V,0,ISA_AVX512DQ},
    {1,0x57,3,XEW_P,XT_V,0,ISA_AVX512DQ},
    /* (without DQ the integer forms: the same bits) */
    {1,0x54,3,XEW_0,XT_V,0xdb,0},{1,0x55,3,XEW_0,XT_V,0xdf,0},{1,0x56,3,XEW_0,XT_V,0xeb,0},{1,0x57,3,XEW_0,XT_V,0xef,0},
    {1,0x58,3,XEW_P,XT_V,0,0},{1,0x59,3,XEW_P,XT_V,0,0},{1,0x5c,3,XEW_P,XT_V,0,0},{1,0x5d,3,XEW_P,XT_V,0,0},
    {1,0x5e,3,XEW_P,XT_V,0,0},{1,0x5f,3,XEW_P,XT_V,0,0},{1,0x51,3,XEW_P,XT_V,0,0},
    {1,0x58,12,XEW_P,XT_W,0,0},{1,0x59,12,XEW_P,XT_W,0,0},{1,0x5c,12,XEW_P,XT_W,0,0},{1,0x5d,12,XEW_P,XT_W,0,0},
    {1,0x5e,12,XEW_P,XT_W,0,0},{1,0x5f,12,XEW_P,XT_W,0,0},{1,0x51,12,XEW_P,XT_W,0,0},
    {1,0x5b,7,XEW_0,XT_V,0,0},{1,0xc6,3,XEW_P,XT_V,0,0},{1,0x12,1,XEW_0,XT_8,0,0},{1,0x16,1,XEW_0,XT_8,0,0},
    {1,0x6f,6,XEW_0,XT_V,0,0},{1,0x7f,6,XEW_0,XT_V,0,0},
    {1,0x10,3,XEW_P,XT_V,0,0},{1,0x11,3,XEW_P,XT_V,0,0},{1,0x28,3,XEW_P,XT_V,0,0},{1,0x29,3,XEW_P,XT_V,0,0},
    {1,0x10,12,XEW_P,XT_W,0,0},{1,0x11,12,XEW_P,XT_W,0,0},
    {1,0x6e,2,XEW_V,XT_W,0,0},{1,0x7e,2,XEW_V,XT_W,0,0},{1,0x7e,4,XEW_1,XT_8,0,0},{1,0xd6,2,XEW_1,XT_8,0,0},
    {1,0x5a,1,XEW_0,XT_V2,0,0},{1,0x5a,2,XEW_1,XT_V,0,0},{1,0x5a,12,XEW_P,XT_W,0,0},
    {1,0x2a,12,XEW_V,XT_W,0,0},{1,0x2c,4,XEW_V,XT_4,0,0},{1,0x2d,4,XEW_V,XT_4,0,0},
    {1,0x2c,8,XEW_V,XT_8,0,0},{1,0x2d,8,XEW_V,XT_8,0,0},{1,0x2e,3,XEW_P,XT_W,0,0},{1,0x2f,3,XEW_P,XT_W,0,0},
    /* 0F38 */
    {2,0x00,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x04,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x0b,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {2,0x0c,2,XEW_0,XT_V,0,0},{2,0x0d,2,XEW_1,XT_V,0,0},{2,0x13,2,XEW_0,XT_V2,0,0},
    {2,0x16,2,XEW_0,XT_V,0,0},{2,0x36,2,XEW_0,XT_V,0,0},{2,0x28,2,XEW_1,XT_V,0,0},{2,0x2b,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {2,0x38,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x39,2,XEW_0,XT_V,0,0},{2,0x3a,2,XEW_0,XT_V,0,ISA_AVX512BW},
    {2,0x3b,2,XEW_0,XT_V,0,0},{2,0x3c,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x3d,2,XEW_0,XT_V,0,0},
    {2,0x3e,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x3f,2,XEW_0,XT_V,0,0},{2,0x40,2,XEW_0,XT_V,0,0},
    {2,0x45,2,XEW_V,XT_V,0,0},{2,0x46,2,XEW_0,XT_V,0,0},{2,0x47,2,XEW_V,XT_V,0,0},
    {2,0x1c,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x1d,2,XEW_0,XT_V,0,ISA_AVX512BW},{2,0x1e,2,XEW_0,XT_V,0,0},
    {2,0x20,2,XEW_0,XT_V2,0,ISA_AVX512BW},{2,0x21,2,XEW_0,XT_V4,0,0},{2,0x22,2,XEW_0,XT_V8,0,0},
    {2,0x23,2,XEW_0,XT_V2,0,0},{2,0x24,2,XEW_0,XT_V4,0,0},{2,0x25,2,XEW_0,XT_V2,0,0},
    {2,0x30,2,XEW_0,XT_V2,0,ISA_AVX512BW},{2,0x31,2,XEW_0,XT_V4,0,0},{2,0x32,2,XEW_0,XT_V8,0,0},
    {2,0x33,2,XEW_0,XT_V2,0,0},{2,0x34,2,XEW_0,XT_V4,0,0},{2,0x35,2,XEW_0,XT_V2,0,0},
    {2,0x58,2,XEW_0,XT_4,0,0},{2,0x59,2,XEW_1,XT_8,0,0},{2,0x78,2,XEW_0,XT_1,0,ISA_AVX512BW},
    {2,0x79,2,XEW_0,XT_2,0,ISA_AVX512BW},{2,0x18,2,XEW_0,XT_4,0,0},{2,0x19,2,XEW_1,XT_8,0,0},
    /* 0F3A */
    {3,0x00,2,XEW_1,XT_V,0,0},{3,0x01,2,XEW_1,XT_V,0,0},{3,0x04,2,XEW_0,XT_V,0,0},{3,0x05,2,XEW_1,XT_V,0,0},
    {3,0x08,2,XEW_0,XT_V,0,0},{3,0x09,2,XEW_1,XT_V,0,0},{3,0x0a,2,XEW_0,XT_4,0,0},{3,0x0b,2,XEW_1,XT_8,0,0},
    {3,0x0f,2,XEW_0,XT_V,0,ISA_AVX512BW},{3,0x18,2,XEW_0,XT_16,0,0},{3,0x38,2,XEW_0,XT_16,0,0},
    {3,0x19,2,XEW_0,XT_16,0,0},{3,0x39,2,XEW_0,XT_16,0,0},{3,0x1d,2,XEW_0,XT_V2,0,0},
    {3,0x14,2,XEW_0,XT_1,0,ISA_AVX512BW},{3,0x15,2,XEW_0,XT_2,0,ISA_AVX512BW},{3,0x16,2,XEW_V,XT_W,0,ISA_AVX512DQ},
    {3,0x17,2,XEW_0,XT_4,0,0},{3,0x20,2,XEW_0,XT_1,0,ISA_AVX512BW},{3,0x22,2,XEW_V,XT_W,0,ISA_AVX512DQ},
    {3,0x44,2,XEW_0,XT_V,0,ISA_VPCLMULQDQ},
};

/* the EVEX form of a VEX instruction for the function's extensions, or
   NULL (the FMAs: W's elements, the scalar ones an element of memory) */
static const XEForm *xe_find(int map, int opc, int pp)
{
    static const XEForm fma = { 2, 0, 2, XEW_V, XT_V, 0, 0 }, fmas = { 2, 0, 2, XEW_V, XT_W, 0, 0 };
    int i;
    if (map == 2 && pp == 1 && opc >= 0x96 && opc <= 0xbf && (opc & 15) >= 6)
        return (opc & 15) >= 9 && (opc & 1) ? &fmas : &fma;
    for (i = 0; i < (int)(sizeof xe_tab / sizeof xe_tab[0]); i++)
        if (xe_tab[i].map == map && xe_tab[i].opc == opc && (xe_tab[i].pps >> pp & 1) && !(xe_tab[i].isa & ~vec_isa))
            return &xe_tab[i];
    return NULL;
}

/* an instruction written wrong: one of xmm16-31 where its VEX form has no
   EVEX one (ir_function1 fails the function: its old code stays) */
static int xe_bad;

/* set while xv_evop writes an instruction (xe_op, whoever calls it): what
   it has beyond the fields, disp8's unit, and VEX's W when with registers
   0-15 the VEX form does the same (else -1) */
static struct xe_now { const EvexDeco *d; int n, vw; } *xe_now;

/* the bytes disp8 counts for form e: L 0 128 bits, 1 256, 2 512 */
static int xe_unit(const XEForm *e, int L, int W)
{
    static const unsigned char fix[] = { 16, 0, 1, 2, 4, 8 };
    return e->tup <= XT_V8 ? 16 << L >> e->tup : e->tup == XT_W ? (W ? 8 : 4) : fix[e->tup - XT_16];
}

/* prefix and opcode of an instruction in VEX's terms (xv_vex's) on
   registers 0-31: VEX's encoding where it has one, else EVEX's. x and b:
   of memory, its index's and base's bit 3, of a register rm, x its bit 4
   and b its bit 3. The unit of the disp8 after it: 1 VEX's */
static int xe_op(int L, int pp, int map, int W, int opc, int reg, int vvvv, int x, int b, int rmreg)
{
    const XEForm *e;
    int w;
    if (xe_now) {
        if (xe_now->vw >= 0 && reg < 16 && vvvv < 16 && !(rmreg && x)) {
            xv_vex(L, pp, map, xe_now->vw, reg, vvvv, x, b);
            g(opc);
            return 1;
        }
        evex_prefix(L, pp, map, W, reg, vvvv, x, b, 0, xe_now->d);
        g(opc);
        return xe_now->n;
    }
    if (L < 2 && reg < 16 && vvvv < 16 && !(rmreg && x)) {
        xv_vex(L, pp, map, W, reg, vvvv, x, b);
        g(opc);
        return 1;
    }
    e = xe_find(map, opc, pp);
    if (!e) {
        xe_bad = 1;
        return 1;
    }
    w = e->w == XEW_P ? pp & 1 : e->w == XEW_V ? W : e->w;
    evex_prefix(L, e->nopc ? 1 : pp, map, w, reg, vvvv, x, b, 0, NULL);
    g(e->nopc ? e->nopc : opc);
    return xe_unit(e, L, w);
}

/* op reg, vvvv, rm (registers: rm a vector or a general one) */
static void xe_rr(int L, int pp, int map, int W, int opc, int reg, int vvvv, int rm)
{
    xe_op(L, pp, map, W, opc, reg, vvvv, rm >> 4 & 1, rm >> 3 & 1, 1);
    g(0xc0 | (reg & 7) << 3 | (rm & 7));
}

/* the ModRM of reg and [rbp + off] after xe_op's n */
static void xe_rbp(int n, int reg, int off)
{
    if (n > 1)
        evex_modrm(reg, XR_RBP, -1, 1, off, n);
    else {
        g(0x85 | (reg & 7) << 3);                   /* disp32(%rbp) */
        gen_le32(off);
    }
}

/* The SSE instructions of 0f's map the lowering makes on xmm registers:
   their VEX forms where -fopt-irvex is on at a level with AVX (xa_irvex),
   so the function's code has no legacy SSE instruction beside VEX code
   (on Intel's Skylake family one run while a ymm register's upper half is
   dirty waits on a merge of the whole register: gcc's -mavx code has none
   either), else the legacy ones. pre: the legacy prefix (0, 66, f3, f2),
   opc the byte after 0f, w REX.W (VEX.W); vvvv: for an instruction that
   keeps the rest of its result's register (addsd, sqrtsd, cvtsi2sd ...)
   that register, reg, as the legacy form keeps it; -1 for the others */
static int xs_pp(int pre)
{
    return pre == 0x66 ? 1 : pre == 0xf3 ? 2 : pre == 0xf2 ? 3 : 0;
}

/* op reg, rm (registers) */
static void xs_sse_rr(int pre, int opc, int w, int reg, int vvvv, int rm)
{
    if (xa_irvex)
        xe_rr(0, xs_pp(pre), 1, w, opc, reg, vvvv, rm);
    else
        xs_rr(pre, 0x0f | opc << 8, 2, w, reg, rm);
}

/* op reg, slot at off (disp32(%rbp)) */
static void xs_sse_rbp(int pre, int opc, int w, int reg, int vvvv, int off)
{
    if (xa_irvex) {
        xe_rbp(xe_op(0, xs_pp(pre), 1, w, opc, reg, vvvv, 0, 0, 0), reg, off);
    } else if (pre)
        xs_rbp(3, pre | 0x0f00 | opc << 16, w, reg, off);
    else
        xs_rbp(2, 0x0f | opc << 8, w, reg, off);
}

/* op reg, in->m */
static void xs_sse_mem(XLow *W, IRIns *in, int pre, int opc, int w, int reg, int vvvv)
{
    if (xa_irvex)
        xs_vmem(W, in, 0, xs_pp(pre), 1, w, opc, reg, vvvv, 0);
    else
        xs_mem(W, in, pre, 0x0f | opc << 8, 2, w, reg, 0, 0);
}

/* IR.15 with irvex: a function with vector code but no value wider than
   128 bits (its vector code is SSE's in VEX encodings, or scalar FMA)
   moves its xmm registers and slots 16 bytes at a time, in the floating
   domain (vmovaps, vmovups), not whole ymm registers */
static int xs_v128;
/* (vmode, whole ymm registers) the values of at most 128 bits whose upper
   half is zero or undefined: a scalar, a vector the code made in 128 bits
   (a VEX instruction's, a load's, a call's result), a parameter only such
   values reach (xs_narrow_vals). Their moves of one value (xs_pmove_n)
   take 16 bytes (vmovaps, vmovups), as xs_v128's do; xs_mvn: the move
   xs_move makes now is one */
static unsigned char *xs_vn, *xs_vnbuf;
static int xs_vn_cap, xs_mvn, xs_pm_n;
/* the function returns in ymm0 (x86_64-gen.c's gfunc_ret_ymm): no vzeroupper
   before its return, whole registers */
static int xs_ret_ymm;

/* the 64 bits of location s into location d (a general register 0-15,
   an xmm register from XL_X, a slot from XL_SLOT, a constant from XL_IMM as a
   source); slot to slot, and a constant into an xmm register or a slot,
   through r10 */
static void xs_move(XLow *W, int s, int d)
{
    if (s == d || s < 0 || d < 0)
        return;
    if (pecc_state->nosse && (XL_ISX(s) || XL_ISX(d))) {
        /* (the function keeps its code) */
        ir_fail(W->f, "lowering: an xmm register under -mgeneral-regs-only");
        return;
    }
    if ((XL_ISK(s) || XL_ISK(d)) && s < XL_IMM) {
        /* kmovq (without AVX512BW kmovw) between mask registers, a slot, a general register */
        int q = (vec_isa & ISA_AVX512BW) != 0, kr = XL_ISK(d) ? d - XL_K : s - XL_K, o = XL_ISK(d) ? s : d;
        if (XL_ISX(o))
            ir_fail(W->f, "lowering: a mask register and an xmm one");
        else if (o < 16) {
            if (XL_ISK(d))
                evex_kmov_to(kr, o, q ? 64 : 16);
            else
                evex_kmov_from(o, kr, q ? 64 : 16);
        } else {
            xv_vex(0, 0, 1, q, kr, -1, 0, 0);
            g(XL_ISK(d) ? 0x90 : 0x91);
            if (XL_ISK(o))
                g(0xc0 | kr << 3 | (o - XL_K));
            else
                xe_rbp(1, kr, xs_slotoff(W, o));
        }
        return;
    }
    if (W->f->vmode && s < XL_IMM && (XL_ISX(s) || XL_ISX(d) || (s >= XL_SLOT && d >= XL_SLOT))) {
        /* IR.15: whole ymm registers and 32-byte slots (xs_v128: their
           128 bits, vmovaps and vmovups) */
        int n = xs_v128 || xs_mvn;
        int L = n ? 0 : xs_zmm ? 2 : 1, ld = n ? 0x10 : 0x6f, st = n ? 0x11 : 0x7f, pp = n ? 0 : 2;
        if (s >= XL_SLOT && d >= XL_SLOT) {
            xs_scr(W, XL_X15);
            xs_vrbp(L, pp, 1, 0, ld, 15, xs_slotoff(W, s));       /* vmovdqu slot, %ymm15 */
            xs_vrbp(L, pp, 1, 0, st, 15, xs_slotoff(W, d));
        } else if (XL_ISX(s) && XL_ISX(d)) {
            if (n)
                xe_rr(0, 0, 1, 0, 0x28, d - XL_X, -1, s - XL_X);      /* vmovaps %xmm, %xmm */
            else
                xe_rr(L, 1, 1, 0, 0x6f, d - XL_X, -1, s - XL_X);      /* vmovdqa %ymm, %ymm */
        } else if (XL_ISX(s) && d >= XL_SLOT)
            xs_vrbp(L, pp, 1, 0, st, s - XL_X, xs_slotoff(W, d));   /* vmovdqu %ymm, slot */
        else if (s >= XL_SLOT && XL_ISX(d))
            xs_vrbp(L, pp, 1, 0, ld, d - XL_X, xs_slotoff(W, s));
        else if (s < 16)
            xe_rr(0, 1, 1, 1, 0x6e, d - XL_X, -1, s);               /* vmovq %r, %xmm */
        else
            xe_rr(0, 1, 1, 1, 0x7e, s - XL_X, -1, d);               /* vmovq %xmm, %r */
        return;
    }
    if (s >= XL_IMM) {
        IRIns *c = ir_def(W->f, s - XL_IMM);
        if (d < 16)
            xs_matconst(W, c, d);
        else if (d < XL_SLOT && c->op == IR_LOAD && (c->w == 64 || c->w == 32)) {
            if (c->w == 64)
                xs_sse_mem(W, c, 0xf3, 0x7e, 0, d - XL_X, -1);        /* movq m, %xmm */
            else
                xs_sse_mem(W, c, 0x66, 0x6e, 0, d - XL_X, -1);        /* movd m, %xmm */
        } else {
            xs_scr(W, 10);
            xs_matconst(W, c, 10);
            xs_move(W, 10, d);
        }
        return;
    }
    if (d < 16) {
        if (s < 16)
            xs_rr(0, 0x89, 1, 1, s, d);                 /* mov %s, %d */
        else if (s < XL_SLOT)
            xs_sse_rr(0x66, 0x7e, 1, s - XL_X, -1, d);    /* movq %xmm, %d */
        else
            xs_rbp(1, 0x8b, 1, d, xs_slotoff(W, s));
    } else if (d < XL_SLOT) {
        if (s < 16)
            xs_sse_rr(0x66, 0x6e, 1, d - XL_X, -1, s);    /* movq %s, %xmm */
        else if (s < XL_SLOT) {
            if (xa_irvex)
                xe_rr(0, 0, 1, 0, 0x28, d - XL_X, -1, s - XL_X); /* vmovaps (IR.14: a copy the core drops) */
            else
                xs_rr(0xf3, 0x7e0f, 2, 0, d - XL_X, s - XL_X);  /* movq %xmm, %xmm */
        } else
            xs_sse_rbp(0xf3, 0x7e, 0, d - XL_X, -1, xs_slotoff(W, s));     /* movq slot, %xmm */
    } else {
        if (s < 16)
            xs_rbp(1, 0x89, 1, s, xs_slotoff(W, d));
        else if (s < XL_SLOT)
            xs_sse_rbp(0x66, 0xd6, 0, s - XL_X, -1, xs_slotoff(W, d));     /* movq %xmm, slot */
        else {
            xs_scr(W, 10);
            xs_rbp(1, 0x8b, 1, 10, xs_slotoff(W, s));
            xs_rbp(1, 0x89, 1, 10, xs_slotoff(W, d));
        }
    }
}

/* value v's location; -1 for none, and for an undefined value (nothing
   to move) */
static int xs_loc(XLow *W, int v)
{
    IRIns *d;
    if (!v)
        return -1;
    v = ir_res(W->f, v);
    d = ir_def(W->f, v);
    if (d && d->op == IR_UNDEF)
        return -1;
    /* (in a register too here: xa_alt_regions) */
    if (xa_nalt && xa_alt[v] >= 0 && W->hp >= xa_alt_s[v] && W->hp <= xa_alt_e[v])
        return xa_alt[v];
    return W->loc[v];
}

/* value v into general register r, r into v's location */
static void xs_ld(XLow *W, int v, int r)
{
    if (xs_loc(W, v) != r)
        xs_scr(W, r); /* (r a temporary, its value overwritten) */
    xs_move(W, xs_loc(W, v), r);
}

static void xs_st(XLow *W, int r, int v)
{
    if (xs_loc(W, v) != r)
        xs_scr(W, r); /* (r held the result: a temporary) */
    xs_move(W, r, xs_loc(W, v));
}

/* the register a result is made in: its own (D), else rax as a temporary */
static int xs_tmp0(XLow *W, int D)
{
    if (D >= 0 && D < 16)
        return D;
    xs_scr(W, 0);
    return 0;
}

/* a select of 32 or 64 bits whose condition a is no comparison of those
   widths but a value in a general register or a slot: made with a test
   and a cmov in its result's place, as one with its comparison (it was
   three loads into rax, rcx and rdx) */
static int xs_sel_plain(XLow *W, IRIns *in, int a)
{
    int A;
    if (!xa_irsel || in->op != IR_SELECT || in->w < 32 || !a || W->f->v[a].t != IRT_I64 || xs_sel_icmp(W->f, in))
        return 0;
    A = xs_loc(W, a);
    return (A >= 0 && A < 16) || (A >= XL_SLOT && A < XL_IMM);
}

/* value v into xmm r, xmm r into v's location (r 0 or 1: a temporary
   where it is not v's register, xs_scr) */
static void xs_ldx(XLow *W, int v, int r)
{
    if (xs_loc(W, v) != XL_X + r)
        xs_scr(W, XL_X + r);
    xs_move(W, xs_loc(W, v), XL_X + r);
}

static void xs_stx(XLow *W, int r, int v)
{
    if (xs_loc(W, v) != XL_X + r)
        xs_scr(W, XL_X + r);
    xs_move(W, XL_X + r, xs_loc(W, v));
}

/* the xmm register (0-15) a result whose place is D is made in: its own,
   else xmm0 as a temporary */
static int xs_xres(XLow *W, int D)
{
    if (XL_ISX(D))
        return D - XL_X;
    xs_scr(W, XL_X);
    return 0;
}

/* moves made at once: every destination gets its source's old value (a
   destination that is another's source waits; a cycle with a move
   between general registers is undone by an xchg of the two, else goes
   through xmm15 where no value of the moves is in it, else is undone by
   three xors of two xmm registers; without SSE the function keeps its
   code) */
typedef struct XMov { int s, d; unsigned char n; } XMov;  /* n: xs_pmove_n's, the value narrow (xs_vn) */

/* whether move m goes through r10 (xs_move: a constant into an xmm
   register or a slot, slot to slot) */
static int xs_move_scr(XMov *m)
{
    return (m->s >= XL_IMM && m->d >= 16) || (m->s >= XL_SLOT && m->s < XL_IMM && m->d >= XL_SLOT);
}

/* whether move m goes through ymm15 (xs_move in vmode: slot to slot) */
static int xs_move_x15(XLow *W, XMov *m)
{
    return W->f->vmode && m->s >= XL_SLOT && m->s < XL_IMM && m->d >= XL_SLOT;
}

/* (irregs) a cycle of moves undone without a temporary: a move of one in
   it from a register to another of the same kind (its source another's
   destination, its destination another's source) made by an xchg of
   the two, or three xors of two xmm registers; who read the one reads the
   other. 0: none such; gpr: only general registers */
static int xs_pmove_swap(XLow *W, XMov *m, int *pn, int gpr)
{
    int n = *pn, t, j, a = 0, b = 0;
    for (t = 0; t < n; t++) {
        int sd = 0, ds = 0;
        a = m[t].s, b = m[t].d;
        if (!((a < 16 && b < 16) || (!gpr && XL_ISX(a) && XL_ISX(b))))
            continue;
        for (j = 0; j < n; j++)
            if (j != t) {
                sd |= m[j].d == a;
                ds |= m[j].s == b;
            }
        if (sd && ds)
            break;
    }
    if (t == n)
        return 0;
    if (a < 16)
        xs_rr(0, 0x87, 1, 1, a, b);                     /* xchg %a, %b */
    else {
        int x = a - XL_X, y = b - XL_X, k;
        for (k = 0; k < 3; k++) {
            int d = k == 1 ? y : x, o = k == 1 ? x : y;
            if (W->f->vmode && xs_zmm)
                xe_rr(2, 1, 1, 0, 0xef, d, d, o);       /* vpxord %zmm, %zmm, %zmm */
            else if (W->f->vmode)
                xe_rr(1, 0, 1, 0, 0x57, d, d, o);       /* vxorps %ymm, %ymm, %ymm */
            else if (xa_irvex)
                xe_rr(0, 0, 1, 0, 0x57, d, d, o);       /* vxorps %xmm, %xmm, %xmm */
            else
                xs_rr(0, 0x570f, 2, 0, d, o);           /* xorps %xmm, %xmm */
        }
    }
    m[t] = m[--n];
    for (j = 0; j < n; j++)
        if (m[j].s == b)
            m[j].s = a;
        else if (m[j].s == a)
            m[j].s = b;
    *pn = n;
    return 1;
}

static void xs_pmove(XLow *W, XMov *m, int n)
{
    int i, j, x15 = 0, used = 0;
    /* (a value of the moves in xmm15: it is no temporary here; nor xmm0
       or xmm1 where a move has them) */
    for (i = 0; i < n; i++) {
        if (m[i].s == XL_X15 || m[i].d == XL_X15)
            x15 = 1;
        if (m[i].s >= 0)
            used |= (m[i].s == XL_X || m[i].d == XL_X) | (m[i].s == XL_X + 1 || m[i].d == XL_X + 1) << 1;
    }
    for (i = 0; i < n;)
        if (m[i].s == m[i].d || m[i].s < 0 || m[i].d < 0)
            m[i] = m[--n];
        else
            i++;
    while (n > 0) {
        int done = 0;
        for (i = 0; i < n && !done; i++) {
            int blocked = 0;
            for (j = 0; j < n; j++)
                if (j != i && (m[j].s == m[i].d
                               /* (into r10 or r11 after every move through r10) */
                               || ((m[i].d == 10 || m[i].d == 11) && xs_move_scr(&m[j]))
                               /* (into xmm15 after every move through ymm15,
                                  and those after every read of it) */
                               || (m[i].d == XL_X15 && xs_move_x15(W, &m[j]))
                               || (m[j].s == XL_X15 && xs_move_x15(W, &m[i])))) {
                    blocked = 1;
                    break;
                }
            if (!blocked) {
                xs_mvn = xs_pm_n && m[i].n;
                xs_move(W, m[i].s, m[i].d);
                xs_mvn = 0;
                m[i] = m[--n];
                done = 1;
            }
        }
        if (!done) {
            /* a cycle (or a move into r10 or r11 waiting): a source into
               a temporary, one that moves through r10 first, never the
               temporary again. It is xmm15 (as without irregs), or under
               irregs, where xmm15 is a value's, xmm0 or xmm1 where no
               move has it (no value is ever in them), else no temporary:
               an xchg or xors (xs_pmove_swap) */
            int s = -1, t, tmp = XL_X15, k;
            /* (one of general registers first: an xchg, not three moves
               through xmm15, a vmovq each way) */
            if (xs_pmove_swap(W, m, &n, 1))
                continue;
            if (x15) {
                tmp = -1;
                for (k = 0; k < 2 && tmp < 0; k++)
                    if (!(used >> k & 1)) {
                        tmp = XL_X + k;
                        for (t = 0; t < n; t++)
                            if (m[t].s == tmp)
                                tmp = -1; /* (a temporary still to be read) */
                    }
                if (tmp < 0 && xs_pmove_swap(W, m, &n, 0))
                    continue;
                if (tmp < 0) {
                    /* (a value in xmm15 and no swap: allocated again
                       without xmm15; the code made here is not kept) */
                    W->x15 |= 2;
                    return;
                }
            }
            for (t = 0; t < n; t++)
                if (m[t].s == tmp) {
                    /* (xmm15 still to be read: the function keeps its code) */
                    ir_fail(W->f, "lowering: moves in two cycles");
                    return;
                }
            for (t = 0; t < n && s < 0; t++)
                if (m[t].s != tmp && xs_move_scr(&m[t]))
                    s = m[t].s;
            for (t = 0; t < n && s < 0; t++)
                if (m[t].s != tmp)
                    s = m[t].s;
            if (s < 0) {
                ir_fail(W->f, "lowering: moves in a cycle");
                return;
            }
            if (pecc_state->nosse) {
                /* -mgeneral-regs-only (the kernel), no xmm15: a move from
                   a general register to another is an xchg; who read the
                   one reads the other (its old value is there now) */
                for (t = 0; t < n; t++)
                    if (m[t].s < 16 && m[t].d < 16)
                        break;
                if (t == n) {
                    /* (the function keeps the front's code) */
                    ir_fail(W->f, "lowering: moves in a cycle without SSE");
                    return;
                }
                {
                    int a = m[t].s, b = m[t].d;
                    xs_rr(0, 0x87, 1, 1, a, b);         /* xchg %a, %b */
                    m[t] = m[--n];
                    for (j = 0; j < n; j++)
                        if (m[j].s == b)
                            m[j].s = a;
                        else if (m[j].s == a)
                            m[j].s = b;
                }
                continue;
            }
            xs_scr(W, tmp);  /* (xmm15, or xmm0 or xmm1: a value not of the moves may be there) */
            xs_mvn = xs_pm_n;
            for (t = 0; t < n; t++)
                if (m[t].s == s && !m[t].n)
                    xs_mvn = 0;
            xs_move(W, s, tmp);
            xs_mvn = 0;
            for (j = 0; j < n; j++)
                if (m[j].s == s)
                    m[j].s = tmp;
        }
    }
}

/* xs_vn for function f (NULL where xs_move's moves are not of whole ymm
   registers) */
static void xs_narrow_vals(IRFunc *f)
{
    int i, j, k, e, changed;
    xs_vn = NULL;
    if (!f->vmode || xs_v128 || !xa_irvex)
        return;
    if (f->nvals > xs_vn_cap) {
        xs_vn_cap = f->nvals + 64;
        xs_vnbuf = pecc_realloc(xs_vnbuf, xs_vn_cap);
    }
    xs_vn = xs_vnbuf;
    for (i = 0; i < f->nvals; i++) {
        IRIns *d = f->v[i].kind == 0 && !f->v[i].replaced ? ir_def(f, i) : NULL;
        xs_vn[i] = f->v[i].t == IRT_F64
            || (f->v[i].t == IRT_V && (f->v[i].kind == 1
                                       || (d && (d->op == IR_VOP || d->op == IR_LOAD || d->op == IR_CALLRES)
                                           && d->w > 0 && d->w <= 128)));
    }
    /* (a parameter: narrow where every argument for it is) */
    do {
        changed = 0;
        for (i = 0; i < f->nblocks; i++) {
            IRBlock *b = &f->b[i];
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
                for (k = 0; k < b->succ[e].nargs; k++) {
                    int p = f->b[b->succ[e].to].param[k], a = ir_res(f, b->succ[e].args[k]);
                    if (xs_vn[p] && a > 0 && !xs_vn[a] && f->v[p].t == IRT_V)
                        xs_vn[p] = 0, changed = 1;
                }
        }
    } while (changed);
    /* (one of the entry block's: the function's own parameters, no edge) */
    for (j = 0; j < f->b[0].nparam; j++)
        if (f->v[f->b[0].param[j]].t == IRT_V)
            xs_vn[f->b[0].param[j]] = 0;
}

/* xs_pmove of moves whose n is set: each of one value, n where xs_vn has it */
static void xs_pmove_n(XLow *W, XMov *m, int n)
{
    xs_pm_n = xs_vn != NULL;
    xs_pmove(W, m, n);
    xs_pm_n = 0;
}

/* value v's n for a move (xs_vn) */
static int xs_vnar(XLow *W, int v)
{
    v = ir_res(W->f, v);
    return xs_vn && v > 0 && v < W->f->nvals && xs_vn[v];
}

/* the address of in->m: base and index in r11, r10 as needed, then an
   instruction with ModRM for it: [pre] [REX] opc ModRM ... (rel: its
   relocation's place recorded). imm_after: bytes of immediate after the
   displacement (rip-relative addends) */
static void xs_mem(XLow *W, IRIns *in, int pre, unsigned opc, int opc_len, int w, int reg,
                   int imm_after, int force_rex)
{
    IRAddr *m = &in->m;
    int base = -1, index = -1, rex, mod, disp = (int)m->disp;
    if (m->kind == IRA_VAL) {
        /* a base in a general register is used where it is */
        base = xs_loc(W, m->base);
        if (base < 0 || base >= 16) {
            /* (r11 holds it still from the instruction before: not again) */
            int bv = ir_res(W->f, m->base);
            W->r11base = 1;
            xs_scr(W, 11);
            if (!(W->r11c && W->r11v == bv && !W->r11other))
                xs_ld(W, m->base, 11);
            W->r11base = 0;
            W->r11load = bv;
            base = 11;
        }
    } else if (m->kind == IRA_FP)
        base = XR_RBP;
    else if (m->kind == IRA_SP)
        base = XR_RSP;
    if (m->index) {
        index = xs_loc(W, m->index);
        if (index < 0 || index >= 16) {
            xs_scr(W, 10);
            xs_ld(W, m->index, 10);
            index = 10;
        }
    }
    if (m->kind == IRA_TLS)
        g(0x64);
    if (pre)
        g(pre);
    rex = 0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0) | (index >= 8 ? 2 : 0)
        | (base >= 8 ? 1 : 0);
    if (rex != 0x40 || force_rex)
        g(rex);
    while (opc_len--) {
        g(opc & 0xff);
        opc >>= 8;
    }
    if (m->kind == IRA_SYM) {
        g(0x05 | ((reg & 7) << 3));
        if (m->rel.type == IR_REL_SECT) {
            xs_sect_at(W);
            gen_le32((int)m->rel.addend - (ind + 4 + imm_after));
        } else {
            put_elf_reloca(symtab_section, cur_text_section, ind, m->rel.type, m->rel.sym,
                           m->rel.addend - 4 - imm_after);
            gen_le32(0);
        }
        return;
    }
    if (m->kind == IRA_TLS) {
        g(0x04 | ((reg & 7) << 3));
        g(0x25);
        if (m->rel.sym)
            put_elf_reloca(symtab_section, cur_text_section, ind, m->rel.type, m->rel.sym,
                           m->rel.addend);
        gen_le32(disp);
        return;
    }
    /* no displacement (not with rbp or r13 as the base: that form means
       none or rip), a byte, or 32 bits */
    mod = disp == 0 && (base & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    if (index >= 0 || (base & 7) == 4) {
        int ss = m->scale == 8 ? 3 : m->scale == 4 ? 2 : m->scale == 2 ? 1 : 0;
        g((mod << 6) | ((reg & 7) << 3) | 4);
        g((ss << 6) | ((index >= 0 ? index & 7 : 4) << 3) | (base & 7));
    } else
        g((mod << 6) | ((reg & 7) << 3) | (base & 7));
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

static void xs_jmp_block(XLow *W, int jcc, int block)
{
    struct xfix *fx;
    int k = W->nfix, start = ind, rel8 = W->jshort && k < W->njshort && W->jshort[k];
    if (rel8)
        g(jcc >= 0 ? 0x70 + jcc : 0xeb);
    else if (jcc >= 0) {
        g(0x0f);
        g(0x80 + jcc);
    } else
        g(0xe9);
    IR_GROW(W->fix, W->nfix, W->afix);
    fx = &W->fix[W->nfix++];
    fx->at = ind, fx->block = block, fx->src = W->cur, fx->start = start, fx->jcc = (signed char)jcc;
    fx->fuse = jcc >= 0 ? W->fuse_at : -1;
    W->fuse_at = -1;
    if (rel8)
        fx->sz = 1, g(0);
    else
        fx->sz = 4, gen_le32(0);
    if (jcc < 0)
        W->uncond_end = ind;
}

/* a jump to a block whose code is a jmp alone (its edge's moves came to
   nothing): to that jmp's target (jmp L1; L1: jmp L2), when a rel8 still
   reaches it and it stays on the same side of the cold part */
static void xs_thread_jumps(XLow *W)
{
    int i, k, n = W->f->nblocks, *to = pecc_malloc(n * sizeof *to);
    for (i = 0; i < n; i++)
        to[i] = -1;
    for (k = 0; k < W->nfix; k++)
        if (W->fix[k].jcc < 0 && W->fix[k].start == W->blk_at[W->fix[k].src]
            && W->fix[k].block != W->fix[k].src)
            to[W->fix[k].src] = W->fix[k].block;
    for (k = 0; k < W->nfix; k++) {
        struct xfix *x = &W->fix[k];
        int b = x->block, hops = 0, r;
        while (to[b] >= 0 && to[b] != x->block && hops < 8)
            b = to[b], hops++;
        if (b == x->block || (W->cold && (b >= W->cold) != (x->block >= W->cold)))
            continue;
        r = W->blk_at[b] - (x->at + x->sz);
        if (x->sz == 1 && (r < -128 || r > 127))
            continue;
        x->block = b;
    }
    pecc_free(to);
}

/* a block jump's field, d the target's offset: 0 when a rel8 does not
   reach (xs_layout's prediction failed) */
static int xs_fix_put(unsigned char *data, const struct xfix *x, int d)
{
    int r = d - (x->at + x->sz);
    if (x->sz == 1) {
        if (r < -128 || r > 127)
            return 0;
        data[x->at] = (unsigned char)r;
    } else
        write32le(data + x->at, r);
    return 1;
}

/* n bytes of nops, the longest of the forms in Intel's SDM ("NOP") first */
static void xs_nops(int n)
{
    static const unsigned char nop[9][9] = {
        { 0x90 },
        { 0x66, 0x90 },
        { 0x0f, 0x1f, 0x00 },
        { 0x0f, 0x1f, 0x40, 0x00 },
        { 0x0f, 0x1f, 0x44, 0x00, 0x00 },
        { 0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00 },
        { 0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00 },
        { 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 },
        { 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 },
    };
    while (n > 0) {
        int k = n > 9 ? 9 : n, i;
        for (i = 0; i < k; i++)
            g(nop[k - 1][i]);
        n -= k;
    }
}

/* ---- IR.11, -fopt-irlayout: short jumps and where loops fall ----

   From a lowering with every block jump rel32 and no padding (W's fix,
   blk_at, dead): which jumps are rel8 and which loop heads get padding,
   for the next lowering, which makes the same code but those (the
   lowering is the same for the same IR and allocation). A jcc rel32 is 6
   bytes and rel8 2, a jmp 5 and 2, so where every byte goes is known
   before the code is made again.

   Short jumps: every jump within the function's hot part rel8, then those
   that do not reach rel32 again, until none changes (fewer short jumps
   only make distances longer).

   Loops: a jump back to a block earlier than itself closes a loop at
   that block, its head. Intel's cores from Skylake to Comet Lake (the
   JCC erratum's microcode) do not keep in the decoded-instruction cache a
   jump, or a compare fused with the jcc after it, that crosses a 32-byte
   boundary or ends on one: the loop runs from the legacy decoders. Zen
   slows such a jump less, and the same placement suits it. Each head, in
   the order of the code, gets the padding (0 to 31 bytes where nothing
   falls into the head, as after a jmp, never run; else 0 to 15, run once
   each time the loop is entered) that leaves the fewest such jumps in its
   loop: the loop's closing jumps count 4, an enclosing loop's closing
   jumps 2, other jumps in the loop 1; the least padding of those. The
   offsets are the section's, which gets an alignment of at least 32, so
   they are the addresses' modulo 32. With padding, short jumps that no
   longer reach go rel32 and the padding is chosen again (4 times at
   most, then no padding). Returns whether the code changes. */

#define XL_PAD_DEAD 31
#define XL_PAD_RUN 15
#define XL_SWEEPS 3
#define XL_INNER_MAX 192
#define XL_ZEN_HEAD 4

typedef struct XLay {
    int n, *st, *en, *tgt, *fu;
    unsigned char *sav, *sh;
    int npad, *pad_at, *pad_n;  /* padding before pad_at (the heads, in the code's order; 0: none) */
    int *cum;                   /* cum[k]: bytes saved by short jumps among 0..k-1 */
} XLay;

/* where old offset p goes: the short jumps that end at or before p save
   their bytes, the padding before p (incl: at p too, as at a head's
   first instruction) adds */
static int xs_lay_pos(const XLay *Y, int p, int incl)
{
    int lo = 0, hi = Y->n, k, r;
    while (lo < hi) {           /* the jumps ending at or before p (en ascends) */
        int m = (lo + hi) / 2;
        if (Y->en[m] <= p)
            lo = m + 1;
        else
            hi = m;
    }
    r = p - Y->cum[lo];
    for (k = 0; k < Y->npad && (Y->pad_at[k] < p || (incl && Y->pad_at[k] == p)); k++)
        r += Y->pad_n[k];
    return r;
}

static void xs_lay_cum(XLay *Y)
{
    int k;
    Y->cum[0] = 0;
    for (k = 0; k < Y->n; k++)
        Y->cum[k + 1] = Y->cum[k] + (Y->sh[k] ? Y->sav[k] : 0);
}

/* the short jumps that no longer reach made rel32 again, until none does;
   whether any changed */
static int xs_lay_reach(XLay *Y)
{
    int k, ch, any = 0;
    do {
        ch = 0;
        xs_lay_cum(Y);
        for (k = 0; k < Y->n; k++)
            if (Y->sh[k]) {
                /* (the jump's new end counts its own saving: en <= en) */
                int d = xs_lay_pos(Y, Y->tgt[k], 1) - xs_lay_pos(Y, Y->en[k], 0);
                if (d < -128 || d > 127)
                    Y->sh[k] = 0, ch = any = 1;
            }
    } while (ch);
    return any;
}

/* whether the jump (or fused pair) from s to e (new offsets) crosses or
   ends on a 32-byte boundary */
static int xs_lay_bad(int s, int e)
{
    return (s >> 5) != ((e - 1) >> 5) || (e & 31) == 0;
}

/* a loop head: at pos (old offset), padding up to pmax, the loop to end;
   blk: its block (-1: a vector loop, vl its number) */
typedef struct XLHead { int pos, end, pmax, blk, vl; } XLHead;

static int xs_layout(XLow *W, IRFunc *f)
{
    XLay Y = { 0 };
    XLHead *H;
        int n = W->nfix, nb = f->nblocks, k, i, h, q, nh = 0, nj, coldat = 0x7fffffff, round, any = 0;
    int *cl, *rw, *rs, *re;
    if (W->cold)
        for (i = W->cold; i < nb; i++)
            if (xs_emits(f, i) && W->blk_at[i] < coldat)
                coldat = W->blk_at[i];
    Y.n = n;
    Y.st = pecc_malloc((n + 1) * sizeof *Y.st), Y.en = pecc_malloc((n + 1) * sizeof *Y.en);
    Y.tgt = pecc_malloc((n + 1) * sizeof *Y.tgt), Y.fu = pecc_malloc((n + 1) * sizeof *Y.fu);
    Y.sav = pecc_mallocz(n + 1), Y.sh = pecc_mallocz(n + 1);
    Y.cum = pecc_malloc((n + 1) * sizeof *Y.cum);
    cl = pecc_malloc((n + 1) * sizeof *cl);
    for (k = 0; k < n; k++)
        cl[k] = -1;
    for (k = 0; k < n; k++) {
        struct xfix *x = &W->fix[k];
        Y.st[k] = x->start, Y.en[k] = x->at + x->sz, Y.tgt[k] = W->blk_at[x->block];
        Y.fu[k] = x->fuse >= 0 && x->start - x->fuse <= 15 ? x->fuse : x->start;
        Y.sav[k] = x->jcc >= 0 ? 4 : 3;
        /* (rel32 jumps within the hot part only: across, a relocation) */
        Y.sh[k] = W->lshort && x->sz == 4 && x->at < coldat && Y.tgt[k] < coldat && x->block < (W->cold ? W->cold : nb);
    }
    xs_lay_reach(&Y);

    /* the heads: each natural loop's (a block u -> h edge, h dominating
       u; its blocks those reaching u without h) first block in the code,
       its closing jumps the backward ones from its blocks to that block
       (pecc's loops are rotated: the jump back goes to the body's first
       block, not to h); and the vector loops' tops. In the code's order */
    H = pecc_malloc((nb + W->nvl + 1) * sizeof *H);
    {
        int nrpo, sp, x, y, j, lo;
        int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
        int *order = pecc_malloc(nb * sizeof *order), *stack = pecc_malloc((nb + 1) * sizeof *stack);
        char *in = pecc_malloc(nb);
        int *hb = pecc_malloc((nb + 1) * sizeof *hb);
        ir_doms(f, idom, rpo, &nrpo, order);
        for (i = 0; i < nb; i++)
            hb[i] = -1;
        for (h = 0; h < nb; h++) {
            IRBlock *bh = &f->b[h];
            int end = -1;
            if (order[h] < 0)
                continue;
            memset(in, 0, nb);
            in[h] = 1, sp = 0;
            for (j = 0; j < bh->npred; j++)
                if (order[bh->pred[j]] >= 0 && ir_dominates(idom, h, bh->pred[j]) && !in[bh->pred[j]])
                    in[bh->pred[j]] = 1, stack[sp++] = bh->pred[j];
            if (!sp)
                continue;
            while (sp) {
                x = stack[--sp];
                for (j = 0; j < f->b[x].npred; j++) {
                    y = f->b[x].pred[j];
                    if (order[y] >= 0 && !in[y])
                        in[y] = 1, stack[sp++] = y;
                }
            }
            /* the loop's first block in the code, then its closing jumps */
            lo = -1;
            for (x = 0; x < nb; x++)
                if (in[x] && xs_emits(f, x) && W->blk_at[x] < coldat && (lo < 0 || W->blk_at[x] < W->blk_at[lo]))
                    lo = x;
            if (lo < 0)
                continue;
            for (k = 0; k < n; k++)
                if (W->fix[k].block == lo && in[W->fix[k].src] && W->fix[k].start >= W->blk_at[lo]
                    && W->fix[k].at < coldat && Y.en[k] > end)
                    end = Y.en[k];
            if (end < 0)
                continue;
            if (hb[lo] < 0) {
                hb[lo] = nh;
                H[nh].pos = W->blk_at[lo], H[nh].end = end, H[nh].pmax = W->dead[lo] ? XL_PAD_DEAD : XL_PAD_RUN;
                H[nh].blk = lo, H[nh++].vl = -1;
            } else if (end > H[hb[lo]].end)
                H[hb[lo]].end = end;
            for (k = 0; k < n; k++)
                if (W->fix[k].block == lo && in[W->fix[k].src] && W->fix[k].start >= W->blk_at[lo]
                    && W->fix[k].at < coldat)
                    cl[k] = hb[lo];
        }
        pecc_free(idom), pecc_free(rpo), pecc_free(order), pecc_free(stack), pecc_free(in);
        for (k = 0; k < W->nvl; k++)
            if (W->vl[k].top < coldat)
                H[nh].pos = W->vl[k].top, H[nh].end = W->vl[k].je, H[nh].pmax = XL_PAD_RUN,
                H[nh].blk = -1, H[nh++].vl = k;
        /* in the code's order (cl[] by the old numbers, renumbered) */
        for (i = 0; i < nh; i++)
            hb[i] = i;
        for (i = 1; i < nh; i++)
            for (j = i; j > 0 && H[hb[j - 1]].pos > H[hb[j]].pos; j--) {
                int t = hb[j];
                hb[j] = hb[j - 1], hb[j - 1] = t;
            }
        {
            XLHead *H2 = pecc_malloc((nh + 1) * sizeof *H2);
            int *newof = pecc_malloc((nh + 1) * sizeof *newof);
            for (i = 0; i < nh; i++)
                H2[i] = H[hb[i]], newof[hb[i]] = i;
            for (k = 0; k < n; k++)
                if (cl[k] >= 0)
                    cl[k] = newof[cl[k]];
            pecc_free(H), H = H2;
            pecc_free(newof);
        }
        pecc_free(hb);
    }
    /* the jumps that count: the block jumps, then the vector loops'
       closing ones (as old offsets; J's s and e are made new below) */
    if (!W->lpad)
        nh = 0;     /* (-fopt-irshort alone: no padding) */
    nj = n + W->nvl;
    rw = pecc_malloc((nj + 1) * sizeof *rw), rs = pecc_malloc((nj + 1) * sizeof *rs);
    re = pecc_malloc((nj + 1) * sizeof *re);
    Y.pad_at = pecc_malloc((nh + 1) * sizeof *Y.pad_at);
    Y.pad_n = pecc_mallocz((nh + 1) * sizeof *Y.pad_n);
    for (h = 0; h < nh; h++)
        Y.pad_at[h] = H[h].pos;
    Y.npad = nh;
    if (nh && cur_text_section->sh_addralign < 64)
        cur_text_section->sh_addralign = 64;

    for (round = 0; round < 4 && nh; round++) {
        int sweep, ch = 1;
        for (sweep = 0; sweep < XL_SWEEPS && ch; sweep++) {
            ch = 0;
            for (h = 0; h < nh; h++) {
                int best = 0, bestv = 0x7fffffff, p, m = 0, old = Y.pad_n[h], hs, he, inner;
                Y.pad_n[h] = 0;
                xs_lay_cum(&Y);
                /* the jumps in this loop (its own closing ones 4, others
                   1) and the closing jumps of loops around it (2), where
                   they are with every other head's padding */
                for (k = 0; k < nj; k++) {
                    int s0, e0, hk, w, t0, b0;
                    if (k < n)
                        s0 = Y.fu[k], e0 = Y.en[k], hk = cl[k];
                    else {              /* a vector loop's: its head */
                        int v = k - n;
                        s0 = W->vl[v].cs, e0 = W->vl[v].je;
                        for (hk = 0; hk < nh && !(H[hk].blk < 0 && H[hk].vl == v); hk++)
                            ;
                        if (hk == nh)
                            hk = -1;
                    }
                    /* (a jump back runs each round of some loop: 4 when
                       it stays in this one, 2 when it closes one around
                       it; a jump forward in the loop 1) */
                    t0 = k < n ? Y.tgt[k] : W->vl[k - n].top;
                    b0 = t0 <= (k < n ? Y.st[k] : s0);
                    if (s0 >= H[h].pos && e0 <= H[h].end)
                        w = b0 && t0 >= H[h].pos ? 4 : 1;
                    else if (b0 && t0 < H[h].pos && s0 >= H[h].end)
                        w = 2;
                    else
                        continue;
                    (void)hk;
                    rs[m] = xs_lay_pos(&Y, s0, 1), re[m] = xs_lay_pos(&Y, e0, 0), rw[m++] = w;
                }
                /* an innermost loop (no head inside it) of up to
                   XL_INNER_MAX bytes: then also the fewest 32-byte windows
                   and 64-byte lines it spans (the decoded-instruction
                   cache's and the fetch's), below any jump's placement */
                hs = xs_lay_pos(&Y, H[h].pos, 1), he = xs_lay_pos(&Y, H[h].end, 0);
                inner = he - hs <= XL_INNER_MAX;
                for (q = 0; q < nh && inner; q++)
                    if (H[q].pos > H[h].pos && H[q].pos < H[h].end)
                        inner = 0;
                for (p = 0; p <= H[h].pmax; p++) {
                    int v = 0;
                    for (q = 0; q < m; q++) {
                        v += 16 * rw[q] * xs_lay_bad(rs[q] + p, re[q] + p);
                        /* (Zen 5: a loop's closing compare and jump that
                           start in the first XL_ZEN_HEAD bytes of a 64-byte
                           line: be32-sum's vector loop 1.40 against 1.04
                           times gcc's, measured at every start 0-31) */
                        if (rw[q] >= 2 && ((rs[q] + p) & 63) < XL_ZEN_HEAD)
                            v += 8 * rw[q];
                    }
                    if (inner)
                        v += ((he + p - 1) >> 5) - ((hs + p) >> 5) + ((he + p - 1) >> 6) - ((hs + p) >> 6);
                    if (v < bestv)
                        bestv = v, best = p;
                }
                Y.pad_n[h] = best;
                if (best != old)
                    ch = 1;
            }
        }
        if (!xs_lay_reach(&Y))
            break;
    }
    if (round == 4)
        for (h = 0; h < nh; h++)
            Y.pad_n[h] = 0;
    xs_lay_reach(&Y);
    /* the decisions, for the next lowering */
    W->njshort = n;
    W->jshort = pecc_mallocz(n + 1);
    for (k = 0; k < n; k++)
        if (Y.sh[k])
            W->jshort[k] = 1, any = 1;
    W->pad = pecc_mallocz(nb + 1);
    W->nvpad = W->nvl;
    W->vpad = pecc_mallocz(W->nvl + 1);
    for (h = 0; h < nh; h++)
        if (Y.pad_n[h]) {
            if (H[h].blk >= 0)
                W->pad[H[h].blk] = (unsigned char)Y.pad_n[h];
            else
                W->vpad[H[h].vl] = (unsigned char)Y.pad_n[h];
            any = 1;
        }
    pecc_free(Y.st), pecc_free(Y.en), pecc_free(Y.tgt), pecc_free(Y.fu);
    pecc_free(Y.sav), pecc_free(Y.sh), pecc_free(Y.cum);
    pecc_free(Y.pad_at), pecc_free(Y.pad_n);
    pecc_free(cl), pecc_free(H);
    pecc_free(rw), pecc_free(rs), pecc_free(re);
    return any;
}

/* whether edge e moves nothing: each argument already where its parameter
   is (or nothing to move) */
static int xs_edge_none(XLow *W, IREdge *e)
{
    IRBlock *t = &W->f->b[e->to];
    int i, s, d;
    for (i = 0; i < e->nargs; i++) {
        s = xs_loc(W, e->args[i]), d = xs_loc(W, t->param[i]);
        if (s != d && s >= 0 && d >= 0)
            return 0;
    }
    return 1;
}

/* edge e's moves: its arguments into its target's parameters (m: nargs
   of them) */
static void xs_edge_list(XLow *W, IREdge *e, XMov *m)
{
    IRBlock *t = &W->f->b[e->to];
    int i;
    for (i = 0; i < e->nargs; i++) {
        m[i].s = xs_loc(W, e->args[i]);
        m[i].d = xs_loc(W, t->param[i]);
        m[i].n = xs_vnar(W, e->args[i]);
        /* (in its register too, xa_alt_regions: its slot is the
           parameter's already) */
        if (m[i].s >= 0 && m[i].s < 16 && m[i].d >= XL_SLOT && m[i].d < XL_IMM
            && W->loc[ir_res(W->f, e->args[i])] == m[i].d)
            m[i].s = m[i].d;
    }
}

/* the arguments of edge e into its target's parameters, at once */
static void xs_edge(XLow *W, IREdge *e)
{
    XMov *m;
    if (!e->nargs)
        return;
    m = pecc_malloc(e->nargs * sizeof *m);
    xs_edge_list(W, e, m);
    xs_pmove_n(W, m, e->nargs);
    pecc_free(m);
}

/* xl_dispatch's chain, as the passes left it: the dispatch block and
   each chain block only compare the one target value p with a label's
   address (computed there for that comparison alone, or anywhere else),
   each equal edge to that label's landing, no arguments on any of its
   edges; every label reached once. Then the chain is one indirect jump
   through p (only a label's address can be p) and the landings are where
   the labels' addresses go; W->disp and W->land set. Else the function
   stays as it was */
static int xs_dispatch(XLow *W, int *uses)
{
    IRFunc *f = W->f;
    int i, j, n = 0, cur = -1, p = 0;
    char *seen;
    W->disp = -1;
    for (i = 0; i < f->nblocks; i++)
        if (f->b[i].ibr == IRB_DISPATCH)
            cur = i, n++;
    if (!ir_nlbls)
        return 1;
    if (n != 1 || f->b[cur].npred == 0) {
        ir_fail(f, "lowering: no dispatch block");
        return 0;
    }
    W->disp = cur;
    pecc_free(W->land);
    W->land = pecc_malloc(ir_nlbls * sizeof *W->land);
    seen = pecc_mallocz(ir_nlbls);
    for (;;) {
        IRBlock *b = &f->b[cur];
        int k = -1, land;
        IRBlock *lb;
        if (cur != W->disp && (b->ibr != IRB_CHAIN || b->npred != 1 || b->nparam))
            break;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            if (in->op == IR_ADDR && in->m.kind == IRA_SYM && in->dst && uses[in->dst] == 1)
                continue; /* (the comparison's operand: checked there) */
            if (in->op == IR_ICMP && b->term == IRT_CBR && in->dst == ir_res(f, b->cond) && uses[in->dst] == 1
                && in->cc == IRC_EQ && in->w == 64 && k < 0) {
                IRIns *a = ir_def(f, ir_res(f, in->b));
                int q;
                if (p && ir_res(f, in->a) != p)
                    break;
                p = ir_res(f, in->a);
                if (!a || a->op != IR_ADDR || a->m.kind != IRA_SYM || a->m.index || a->m.disp
                    || a->m.rel.type != R_X86_64_PC32 || a->m.rel.addend)
                    break;
                for (q = 0; q < ir_nlbls; q++)
                    if (ir_lbls[q]->c == a->m.rel.sym)
                        k = q;
                if (k < 0)
                    break;
                continue;
            }
            break;
        }
        if (j < b->nins)
            break;
        /* the equal edge (or the last block's only one) to a landing */
        land = b->succ[0].to;
        lb = &f->b[land];
        if ((b->term != IRT_CBR && b->term != IRT_BR) || (b->term == IRT_CBR && k < 0)
            || (b->term == IRT_BR && k >= 0) || b->succ[0].nargs || lb->ibr != IRB_LANDING
            || lb->nparam || lb->npred != 1 || (k >= 0 && k != lb->lbl) || seen[lb->lbl])
            break;
        seen[lb->lbl] = 1;
        W->land[lb->lbl] = land;
        if (b->term == IRT_BR)
            break;
        /* the other edge: the next chain block, or (an empty last one
           passed by) the last landing */
        if (b->succ[1].nargs)
            break;
        cur = b->succ[1].to;
        lb = &f->b[cur];
        if (lb->ibr == IRB_LANDING) {
            if (lb->nparam || lb->npred != 1 || seen[lb->lbl])
                break;
            seen[lb->lbl] = 1;
            W->land[lb->lbl] = cur;
            break;
        }
    }
    for (i = 0; i < ir_nlbls && seen[i]; i++)
        ;
    pecc_free(seen);
    if (i < ir_nlbls || !p) {
        ir_fail(f, "lowering: the dispatch chain changed");
        return 0;
    }
    W->disp_p = p;
    /* (xs_ijmp_mem: the target a parameter of the dispatch block that the
       chain's comparisons alone read: a jump through memory leaves it
       unset) */
    W->disp_k = -1;
    if (f->v[p].kind == 1 && f->v[p].block == W->disp) {
        IRBlock *d = &f->b[W->disp];
        for (n = 0, i = 0; i < f->nblocks; i++)
            if (f->b[i].ibr == IRB_DISPATCH || f->b[i].ibr == IRB_CHAIN)
                for (j = 0; j < f->b[i].nins; j++)
                    n += f->b[i].ins[j].op == IR_ICMP && ir_res(f, f->b[i].ins[j].a) == p;
        for (i = 0; i < d->nparam && uses[p] == n; i++)
            if (d->param[i] == p)
                W->disp_k = i;
    }
    return 1;
}

static int ir_only_ret(IRFunc *f, int t);

/* block b's return: its results into rax, rdx, xmm0, xmm1 at once (one
   may live in another's register), the callee-saved registers back,
   leave, ret (via: the edge that jumps to b, whose arguments are b's
   parameters: OPTI_IRRET's copy; wrapped: OPTI_IRWRAP's return, before
   the frame is set up: only the results and the ret) */
static void xs_ret(XLow *W, IRBlock *b, IREdge *via, int wrapped)
{
    IRFunc *f = W->f;
    XMov rm[4];
    int k;
    for (k = 0; k < 4; k++) {
        int v = ir_res(f, b->ret[k]);
        /* (a parameter of b: the argument of the edge via) */
        if (via && v && f->v[v].kind == 1 && f->v[v].block == via->to && f->v[v].idx < via->nargs)
            v = ir_res(f, via->args[f->v[v].idx]);
        rm[k].s = xs_loc(W, v), rm[k].d = k == 0 ? 0 : k == 1 ? 2 : XL_X + k - 2, rm[k].n = xs_vnar(W, v);
    }
    xs_pmove_n(W, rm, 4);
    if (f->vzu && !xs_ret_ymm) { /* (none before a result in ymm0) */
        g(0xc5); g(0xf8); g(0x77);  /* vzeroupper (IR.15) */
    }
    for (k = 0; k < 16 && !wrapped; k++)
        if (W->save_at[k])
            xs_rbp(1, 0x8b, 1, k, W->save_at[k]);
    if (!W->noframe && !wrapped)
        g(0xc9);                        /* leave */
    if (wrapped)
        W->wrap_at = ind;               /* (the CFI: no frame from here to the ret) */
    g(0xc3);                            /* ret */
    W->uncond_end = ind;
}

/* OPTI_IRRET: whether a jump to block t is better its return (t only
   returns; its copy at most a load of one callee-saved register more than
   the jump: gcc's duplication of small return blocks) */
#define XS_RET_SAVES 1
static int xs_ret_dup(XLow *W, int t)
{
    int k, n = 0;
    if (!W->lret || !ir_only_ret(W->f, t))
        return 0;
    for (k = 0; k < 16; k++)
        n += W->save_at[k] != 0;
    return n <= XS_RET_SAVES;
}

/* a jump through the computed goto's target (xs_dispatch) */
static void xs_ijmp(XLow *W)
{
    int P = xs_loc(W, W->disp_p);
    if (P >= 0 && P < 16) {
        if (P & 8)
            g(0x41);
        g(0xff); g(0xe0 | (P & 7));                 /* jmp *%r */
    } else if (P >= XL_SLOT && P < XL_IMM) {
        xs_rbp(1, 0xff, 0, 4, xs_slotoff(W, P));    /* jmp *off(%rbp) */
    } else {
        xs_ld(W, W->disp_p, 11);
        g(0x41); g(0xff); g(0xe3);                  /* jmp *%r11 */
    }
    W->uncond_end = ind;
}

/* the integer operation op of width w: rax = rax op rcx */
static void xs_iop(int op, int w)
{
    int ww = w == 64, pre = w == 16 ? 0x66 : 0;
    switch (op) {
    case IR_ADD: xs_rr(pre, w == 8 ? 0x00 : 0x01, 1, ww, 1, 0); break;
    case IR_SUB: xs_rr(pre, w == 8 ? 0x28 : 0x29, 1, ww, 1, 0); break;
    case IR_AND: xs_rr(pre, w == 8 ? 0x20 : 0x21, 1, ww, 1, 0); break;
    case IR_OR:  xs_rr(pre, w == 8 ? 0x08 : 0x09, 1, ww, 1, 0); break;
    case IR_XOR: xs_rr(pre, w == 8 ? 0x30 : 0x31, 1, ww, 1, 0); break;
    case IR_MUL:
        if (w == 8) {
            /* imul of bytes: as 32 bits (the low 8 are the same) */
            xs_rr(0, 0xaf0f, 2, 0, 0, 1);
        } else
            xs_rr(pre, 0xaf0f, 2, ww, 0, 1);
        break;
    case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR: {
        int r = op == IR_SHL ? 4 : op == IR_LSHR ? 5 : op == IR_ASHR ? 7 : op == IR_ROL ? 0 : 1;
        xs_rr(pre, w == 8 ? 0xd2 : 0xd3, 1, ww, r, 0);
        break;
    }
    }
}

/* rax: its low w bits zero-extended (w 8, 16) */
static void xs_zext(int w)
{
    if (w == 8)
        xs_rr(0, 0xb60f, 2, 0, 0, 0);
    else if (w == 16)
        xs_rr(0, 0xb70f, 2, 0, 0, 0);
}

/* sete-like on al from the flags, then movzbl %al, %eax */
static void xs_setcc(int cc)
{
    g(0x0f); g(0x90 + cc); g(0xc0);
    xs_zext(8);
}

static const unsigned char xs_icc[IRC_COUNT] = {
    0x4, 0x5, 0xc, 0xe, 0xf, 0xd, 0x2, 0x6, 0x7, 0x3 };

/* v as an immediate of an operation of 64 bits (ww: a constant that fits
   a sign-extended 32-bit immediate) or of 32 bits (any constant) */
static int xs_imm32(XLow *W, int v, int ww, int64_t *imm)
{
    IRIns *d = v ? ir_def(W->f, v) : NULL;
    if (d && d->op == IR_CONST && !d->rel.sym && (d->imm == (int32_t)d->imm || !ww)) {
        /* (IR.12: a 32-bit operation reads the constant's low 32 bits:
           any constant is its immediate) */
        *imm = ww ? d->imm : (int32_t)(uint32_t)d->imm;
        return 1;
    }
    return 0;
}

/* lea disp(%a, %b), %d (b -1: none), 64 or 32 bits (32: zero-extended) */
static void xs_lea(int D, int A, int B, int disp, int ww)
{
    int mod = disp == 0 && (A & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    int rex = 0x40 | (ww ? 8 : 0) | (D >= 8 ? 4 : 0) | (B >= 8 ? 2 : 0) | (A >= 8 ? 1 : 0);
    if (rex != 0x40)
        g(rex);
    g(0x8d);
    if (B >= 0 || (A & 7) == 4) {
        g((mod << 6) | ((D & 7) << 3) | 4);
        g(((B >= 0 ? B & 7 : 4) << 3) | (A & 7));
    } else
        g((mod << 6) | ((D & 7) << 3) | (A & 7));
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

/* lea (%b,%i,1<<ss), %d: 64 or 32 bits (32: zero-extended) */
static void xs_lea_s(int D, int Bs, int I, int ss, int ww)
{
    int rex = 0x40 | (ww ? 8 : 0) | (D >= 8 ? 4 : 0) | (I >= 8 ? 2 : 0) | (Bs >= 8 ? 1 : 0);
    int mod = (Bs & 7) == 5 ? 1 : 0;    /* (rbp, r13 as a base: a zero disp8) */
    if (rex != 0x40)
        g(rex);
    g(0x8d);
    g((mod << 6) | ((D & 7) << 3) | 4);
    g((ss << 6) | ((I & 7) << 3) | (Bs & 7));
    if (mod)
        g(0);
}

/* a 32- or 64-bit integer operation into register D: mov a, d; op b, d
   (b a register, a slot or an immediate); 0, having emitted nothing, when
   the form does not fit */
static int xs_binop_to(XLow *W, IRIns *in, int a, int b, int D)
{
    int A, B, ww = in->w == 64, op = in->op, isimm, e;
    int64_t imm = 0;
    if (D < 0 || D >= 16)
        return 0;
    A = xs_loc(W, a);
    B = xs_loc(W, b);
    isimm = xs_imm32(W, b, ww, &imm);
    if (xa_irsel && op == IR_AND && ww && A >= 0 && (A < 16 || (A >= XL_SLOT && A < XL_IMM))) {
        /* IR.12: and with 0xffffffff: a mov of 32 bits (zero-extends) */
        IRIns *bd = ir_def(W->f, ir_res(W->f, b)), *ad = ir_def(W->f, ir_res(W->f, a));
        if (ad && ad->op == IR_CONST && !ad->rel.sym && ad->imm == 0xffffffffLL && B >= 0 && (B < 16 || (B >= XL_SLOT && B < XL_IMM)))
            bd = ad, A = B;
        if (bd && bd->op == IR_CONST && !bd->rel.sym && bd->imm == 0xffffffffLL) {
            if (A < 16)
                xs_rr(0, 0x89, 1, 0, A, D);                 /* mov %a32, %d32 */
            else
                xs_rbp(1, 0x8b, 0, D, xs_slotoff(W, A));    /* mov slot, %d32 */
            return 1;
        }
    }
    if (!isimm && B == D && a != b) {
        /* d is b's register: a commutative operation the other way */
        if (op != IR_ADD && op != IR_AND && op != IR_OR && op != IR_XOR && op != IR_MUL)
            return 0;
        e = A, A = B, B = e;
        e = a, a = b, b = e;
        isimm = xs_imm32(W, b, ww, &imm);
    }
    if (XL_ISX(B))
        return 0;
    if (XL_ISX(A))
        return 0;
    if (op == IR_ADD && A >= 0 && A < 16 && A != D && (isimm || (B >= 0 && B < 16 && B != 4))) {
        /* a stays where it is: lea */
        xs_lea(D, A, isimm ? -1 : B, isimm ? (int)imm : 0, ww);
        return 1;
    }
    if (xa_irsel && (vec_isa & ISA_BMI2) && !isimm && (op == IR_SHL || op == IR_LSHR || op == IR_ASHR)
        && A >= 0 && A < 16 && B >= 0 && B < 16) {
        /* IR.3: BMI2's shlx, shrx, sarx: the count where it is (no rcx),
           the result in its own register (no mov) */
        xe_rr(0, op == IR_SHL ? 1 : op == IR_LSHR ? 3 : 2, 2, ww, 0xf7, D, B, A);
        return 1;
    }
    if (xa_irsel && (vec_isa & ISA_BMI2) && isimm && (op == IR_ROL || op == IR_ROR)
        && A >= 0 && A < 16 && A != D) {
        /* IR.3: rorx: a rotation by a constant into another register */
        int wb = ww ? 64 : 32, k = (int)(imm & (wb - 1));
        if (op == IR_ROL)
            k = (wb - k) & (wb - 1);
        xe_rr(0, 3, 3, ww, 0xf0, D, -1, A);
        g(k);
        return 1;
    }
    if (!isimm && ((B >= XL_IMM) || (op != IR_ADD && op != IR_SUB && op != IR_AND && op != IR_OR
                                     && op != IR_XOR && op != IR_MUL))) {
        /* b in rcx (a constant too wide for an immediate, a shift's
           count): not with the result there */
        if (D == 1)
            return 0;
        if (B != 1)
            xs_scr(W, 1);
    }
    xs_move(W, A, D);
    if (B >= XL_IMM && !isimm) {
        /* a constant too wide for an immediate: in rcx */
        xs_move(W, B, 1);
        B = 1;
    }
    switch (op) {
    case IR_ADD: case IR_OR: case IR_AND: case IR_SUB: case IR_XOR: {
        static const unsigned char rr[8] = { 0x01, 0x09, 0, 0, 0x21, 0x29, 0x31 };
        e = op == IR_ADD ? 0 : op == IR_OR ? 1 : op == IR_AND ? 4 : op == IR_SUB ? 5 : 6;
        if (isimm) {
            if (imm == (signed char)imm) {
                xs_rr(0, 0x83, 1, ww, e, D);
                g((int)imm);
            } else {
                xs_rr(0, 0x81, 1, ww, e, D);
                gen_le32((int)imm);
            }
        } else if (B >= 0 && B < 16)
            xs_rr(0, rr[e], 1, ww, B, D);
        else if (B >= XL_SLOT)
            xs_rbp(1, rr[e] + 2, ww, D, xs_slotoff(W, B));
        /* its ZF is its result's (of its width): == 0 or != 0 of it right
           after compares nothing (xs_cmp) */
        if (xa_irsel && in->dst && (in->w == 32 || in->w == 64))
            W->zfv = in->dst, W->zfat = ind, W->zfw = in->w;
        break;
    }
    case IR_MUL:
        if (isimm) {
            /* IR.12: by 3, 5, 9 a lea; by 2^k a shl; by 2^k - 1 and 2^k + 1
               a shl and a sub or add of a copy in rcx (2 cycles where imul
               takes 3) */
            int k = 0;
            while (k < 62 && imm > 0 && ((int64_t)1 << (k + 1)) <= imm)
                k++;
            if (imm == 3 || imm == 5 || imm == 9)
                xs_lea_s(D, D, D, imm == 3 ? 1 : imm == 5 ? 2 : 3, ww);
            else if (imm > 1 && imm == ((int64_t)1 << k))
                xs_rr(0, 0xc1, 1, ww, 4, D), g(k);
            else if (imm > 6 && D != 1 && (imm == ((int64_t)1 << (k + 1)) - 1 || imm == ((int64_t)1 << k) + 1)) {
                int sub = imm == ((int64_t)1 << (k + 1)) - 1, sh = sub ? k + 1 : k;
                xs_scr(W, 1);
                xs_rr(0, 0x89, 1, ww, D, 1);            /* mov %d, %rcx */
                xs_rr(0, 0xc1, 1, ww, 4, D), g(sh);     /* shl $sh, %d */
                xs_rr(0, sub ? 0x29 : 0x01, 1, ww, 1, D); /* sub / add %rcx, %d */
            } else if (imm == (signed char)imm) {
                xs_rr(0, 0x6b, 1, ww, D, D);
                g((int)imm);
            } else {
                xs_rr(0, 0x69, 1, ww, D, D);
                gen_le32((int)imm);
            }
        } else if (B >= 0 && B < 16)
            xs_rr(0, 0xaf0f, 2, ww, D, B);
        else if (B >= XL_SLOT)
            xs_rbp(2, 0xaf0f, ww, D, xs_slotoff(W, B));
        break;
    default:
        e = op == IR_ROL ? 0 : op == IR_ROR ? 1 : op == IR_SHL ? 4 : op == IR_LSHR ? 5 : 7;
        if (isimm) {
            xs_rr(0, 0xc1, 1, ww, e, D);
            g((int)imm);
        } else {
            xs_move(W, B, 1);
            xs_rr(0, 0xd3, 1, ww, e, D);
        }
        break;
    }
    if (!ww)
        ; /* (a 32-bit operation zero-extends) */
    return 1;
}

/* in in its result's place: a register, or (IR.12) a slot through rax,
   with the same forms (immediates, lea), then stored; 0 when the form
   does not fit */
static int xs_binop(XLow *W, IRIns *in, int a, int b)
{
    int D = xs_loc(W, in->dst);
    if (D >= 0 && D < 16)
        return xs_binop_to(W, in, a, b, D);
    if (xa_irregs && D >= XL_SLOT && D < XL_IMM && in->w == 64) {
        /* IR.13: the result in its first operand's slot (one group, taken
           apart): the operation on the slot in place (64 bits only: a
           32-bit one would leave the slot's upper half, which every value
           of 32 bits has zero) */
        int A = xs_loc(W, a), B = xs_loc(W, b), op = in->op, e, t;
        int64_t imm = 0;
        int isimm = xs_imm32(W, b, 1, &imm);
        if (A != D && B == D && a != b && (op == IR_ADD || op == IR_AND || op == IR_OR || op == IR_XOR)) {
            t = A, A = B, B = t;
            t = a, a = b, b = t;
            isimm = xs_imm32(W, b, 1, &imm);
        }
        if (A == D && a != b) {
            switch (op) {
            case IR_ADD: case IR_OR: case IR_AND: case IR_SUB: case IR_XOR: {
                static const unsigned char rr[8] = { 0x01, 0x09, 0, 0, 0x21, 0x29, 0x31 };
                e = op == IR_ADD ? 0 : op == IR_OR ? 1 : op == IR_AND ? 4 : op == IR_SUB ? 5 : 6;
                if (isimm) {
                    if (imm == (signed char)imm) {
                        xs_rbp(1, 0x83, 1, e, xs_slotoff(W, D));
                        g((int)imm);
                    } else {
                        xs_rbp(1, 0x81, 1, e, xs_slotoff(W, D));
                        gen_le32((int)imm);
                    }
                    return 1;
                }
                if (B >= 0 && B < 16) {
                    xs_rbp(1, rr[e], 1, B, xs_slotoff(W, D));   /* op %b, slot */
                    return 1;
                }
                break;
            }
            case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
                if (isimm) {
                    e = op == IR_ROL ? 0 : op == IR_ROR ? 1 : op == IR_SHL ? 4 : op == IR_LSHR ? 5 : 7;
                    xs_rbp(1, 0xc1, 1, e, xs_slotoff(W, D));
                    g((int)imm & 63);
                    return 1;
                }
                break;
            }
        }
    }
    if (D >= XL_SLOT && D < XL_IMM) {
        xs_scr(W, 0);
        if (xs_binop_to(W, in, a, b, 0)) {
            xs_st(W, 0, in->dst);
            return 1;
        }
    }
    return 0;
}

/* the flags of floating comparison in (ucomis, or comis where the code had
   it: imm 1, which signals on a quiet NaN), its operands in their xmm
   registers or xmm0, xmm1; the condition code that is its predicate, or -1
   (oeq, une: two flags) */
static int xs_fcmp(XLow *W, IRIns *in)
{
    /* ucomis y, x: the flags of x against y; olt, ole, ugt, uge swap */
    static const signed char swap[IRF_COUNT] = {
        0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0 };
    static const signed char cc[IRF_COUNT] = {
        -1, 0x5, 0x7, 0x3, 0x7, 0x3, 0x4, -1, 0x2, 0x6, 0x2, 0x6, 0xb, 0xa };
    IRFunc *f = W->f;
    int p = in->cc, a = ir_res(f, in->a), b = ir_res(f, in->b);
    int x = swap[p] ? b : a, y = swap[p] ? a : b;
    int X = xs_loc(W, x), Y = xs_loc(W, y);
    /* (xmm0 and xmm1 as temporaries: an operand whose life ends here may be
       in either, and the other operand takes the one it is not in) */
    if (!XL_ISX(X)) {
        int s = Y == XL_X ? XL_X + 1 : XL_X;
        xs_scr(W, s);
        xs_move(W, X, s);
        X = s;
    }
    if (!XL_ISX(Y)) {
        int s = X == XL_X + 1 ? XL_X : XL_X + 1;
        xs_scr(W, s);
        xs_move(W, Y, s);
        Y = s;
    }
    xs_sse_rr(in->w == 64 ? 0x66 : 0, in->imm ? 0x2f : 0x2e, 0, X - XL_X, -1, Y - XL_X);
    return cc[p];
}

/* the flags of an integer comparison (32 or 64 bits) of a with b */
static void xs_cmp(XLow *W, IRIns *in)
{
    int a = ir_res(W->f, in->a), b = ir_res(W->f, in->b), ww = in->w == 64;
    int A = xs_loc(W, a), B = xs_loc(W, b);
    int64_t imm;
    /* IR.3: == 0 or != 0 of what the BMI instruction right before made
       (xs_bmi_emit; its width or more: the result is zero-extended): its
       flags' ZF already */
    if ((in->cc == IRC_EQ || in->cc == IRC_NE) && W->zfv && a == W->zfv && W->zfat == ind
        && in->w >= W->zfw && xs_cis(W->f, b, in->w, 0))
        return;
    /* IR.3: s <u a of the add s = a + b right before (xs_addf), of its
       width: its carry */
    if (in->cc == IRC_ULT && W->cfv && a == W->cfv && W->cfat == ind) {
        IRIns *s = ir_def(W->f, a);
        if (s->w == in->w && (ir_res(W->f, s->a) == b || ir_res(W->f, s->b) == b))
            return;
    }
    /* the comparison made last, with nothing since but its jcc */
    if (xa_irsel && W->cma && W->cma == a && W->cmb == b && W->cmw == in->w && W->cmat == ind)
        return;
    /* (a comparison made at its branch, after its operands' lives ended:
       a scratch register is never the other operand's) */
    if (A < 0 || A >= 16) {
        int s = B == 0 ? 1 : 0;
        xs_ld(W, a, s);
        A = s;
    }
    if (xs_imm32(W, b, ww, &imm)) {
        if (imm == 0 && xa_irsel)
            xs_rr(0, 0x85, 1, ww, A, A);             /* test %a, %a: cmp $0's flags, a byte shorter */
        else if (imm == (signed char)imm) {
            xs_rr(0, 0x83, 1, ww, 7, A);
            g((int)imm);
        } else {
            xs_rr(0, 0x81, 1, ww, 7, A);
            gen_le32((int)imm);
        }
    } else if (B >= 0 && B < 16)
        xs_rr(0, 0x39, 1, ww, B, A);                 /* cmp %b, %a */
    else if (B >= XL_SLOT && B < XL_IMM)
        xs_rbp(1, 0x3b, ww, A, xs_slotoff(W, B));    /* cmp slot, %a */
    else {
        int s = A == 1 ? 0 : 1;
        xs_ld(W, b, s);
        xs_rr(0, 0x39, 1, ww, s, A);
    }
    W->cma = a, W->cmb = b, W->cmw = in->w, W->cmat = ind;
}

static void xv_lower(XLow *W, IRIns *in);
static void xw_lower(XLow *W, IRIns *in);   /* (x86_64-vloop.c) */
static void xv_vop(XLow *W, IRIns *in);

static void xv_vex(int L, int pp, int map, int W, int reg, int vvvv, int x, int b);

/* a VEX instruction (128 bits) on reg, vvvv and an operand where value v
   is: an xmm register, a general one, a slot, or a load of read-only data
   made where it is read (xs_remat: its rip-relative address); imm_after:
   bytes of immediate after it (an rip-relative operand counts them).
   0, having emitted nothing, for any other place */
static void xv_evop(XLow *W, IRIns *in);
static int xe_memop(IRFunc *f, IRIns *u, IRIns *ld);
static int xs_vex_op(XLow *W, int L, int pp, int map, int Wb, int opc, int reg, int vvvv, int v, int imm_after)
{
    int S = xs_loc(W, v);
    IRIns *d;
    if (XL_ISREG(S)) {
        xe_rr(L, pp, map, Wb, opc, reg, vvvv, S < 16 ? S : S - XL_X);
        return 1;
    }
    if (S >= XL_SLOT && S < XL_IMM) {
        xe_rbp(xe_op(L, pp, map, Wb, opc, reg, vvvv, 0, 0, 0), reg, xs_slotoff(W, S));
        return 1;
    }
    d = S >= XL_IMM ? ir_def(W->f, ir_res(W->f, v)) : NULL;
    if (d && d->op == IR_LOAD && d->m.kind == IRA_SYM) {
        xe_op(L, pp, map, Wb, opc, reg, vvvv, 0, 0, 0);
        g(0x05 | (reg & 7) << 3);                   /* disp32(%rip) */
        if (d->m.rel.type == IR_REL_SECT) {
            xs_sect_at(W);
            gen_le32((int)d->m.rel.addend - (ind + 4 + imm_after));
        } else {
            put_elf_reloca(symtab_section, cur_text_section, ind, d->m.rel.type, d->m.rel.sym,
                           d->m.rel.addend - 4 - imm_after);
            gen_le32(0);
        }
        return 1;
    }
    return 0;
}

/* value v in an xmm register for a VEX vvvv: its own, else loaded into
   xmm register t (0-15) */
static int xs_vex_reg(XLow *W, int v, int t)
{
    int S = xs_loc(W, v);
    if (XL_ISX(S))
        return S - XL_X;
    xs_scr(W, XL_X + t);
    xs_move(W, S, XL_X + t);
    return t;
}

/* IR.15: a VEX instruction on reg and the address of in->m (xs_mem's,
   with base and index in r11, r10 as needed); vvvv none */
static void xs_vmem(XLow *W, IRIns *in, int L, int pp, int map, int Wb, int opc, int reg, int vvvv, int imm_after)
{
    IRAddr *m = &in->m;
    int base = -1, index = -1, mod, disp = (int)m->disp, n;
    if (m->kind == IRA_VAL) {
        base = xs_loc(W, m->base);
        if (base < 0 || base >= 16) {
            xs_scr(W, 11);
            xs_ld(W, m->base, 11);
            W->r11other = 1;
            base = 11;
        }
    } else if (m->kind == IRA_FP)
        base = XR_RBP;
    else if (m->kind == IRA_SP)
        base = XR_RSP;
    else if (m->kind == IRA_TLS && m->index) {
        ir_fail(W->f, "lowering: a VEX access of thread-local memory with an index");
        return;
    } else if (m->kind != IRA_SYM && m->kind != IRA_TLS) {
        ir_fail(W->f, "lowering: a vector access of thread-local memory");
        return;
    }
    if (m->index) {
        index = xs_loc(W, m->index);
        if (index < 0 || index >= 16) {
            xs_scr(W, 10);
            xs_ld(W, m->index, 10);
            index = 10;
        }
    }
    if (m->kind == IRA_TLS)
        g(0x64);                                    /* %fs: (as xs_mem) */
    n = xe_op(L, pp, map, Wb, opc, reg, vvvv, index >= 8, base >= 8, 0);
    if (m->kind == IRA_TLS) {
        g(0x04 | ((reg & 7) << 3));
        g(0x25);
        if (m->rel.sym)
            put_elf_reloca(symtab_section, cur_text_section, ind, m->rel.type, m->rel.sym, m->rel.addend);
        gen_le32(disp);
        return;
    }
    if (m->kind == IRA_SYM) {
        g(0x05 | ((reg & 7) << 3));
        if (m->rel.type == IR_REL_SECT) {
            xs_sect_at(W);
            gen_le32((int)m->rel.addend - (ind + 4 + imm_after));
        } else {
            put_elf_reloca(symtab_section, cur_text_section, ind, m->rel.type, m->rel.sym, m->rel.addend - 4 - imm_after);
            gen_le32(0);
        }
        return;
    }
    if (n > 1) {
        evex_modrm(reg, base, index, m->scale, disp, n);
        return;
    }
    mod = disp == 0 && (base & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    if (index >= 0 || (base & 7) == 4) {
        int ss = m->scale == 8 ? 3 : m->scale == 4 ? 2 : m->scale == 2 ? 1 : 0;
        g((mod << 6) | ((reg & 7) << 3) | 4);
        g((ss << 6) | ((index >= 0 ? index & 7 : 4) << 3) | (base & 7));
    } else
        g((mod << 6) | ((reg & 7) << 3) | (base & 7));
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

/* IR.15, vmode: VEX on reg and slot off (disp32(%rbp)) */
static void xs_vrbp(int L, int pp, int map, int Wb, int opc, int reg, int off)
{
    xe_rbp(xe_op(L, pp, map, Wb, opc, reg, -1, 0, 0, 0), reg, off);
}

/* mask value v's register, else loaded into k (k7, or k0 for a second
   source: no value is there) */
static int xs_kreg(XLow *W, int v, int k)
{
    int S = xs_loc(W, v);
    if (XL_ISK(S))
        return S - XL_K;
    xs_move(W, S, XL_K + k);
    return k;
}

/* the register the result of an instruction that reads its destination
   too (value c there) is made in, c's value moved into it: D (the
   result's) when c is there already or D is neither of the operands' A
   and B; else xmm0, a temporary */
static int xs_inplace(XLow *W, int c, int D, int A, int B)
{
    int C = xs_loc(W, c);
    if (XL_ISX(D) && (C == D || (D != A && D != B))) {
        xs_move(W, C, D);
        return D - XL_X;
    }
    xs_scr(W, XL_X);
    xs_move(W, C, XL_X);
    return 0;
}

/* whether instruction u (XW_E) can have load ld as its operand b in
   memory: of the bytes it reads there */
static int xe_memop(IRFunc *f, IRIns *u, IRIns *ld)
{
    XForm o;
    int n;
    if (!xf_get(&o, XE_ROW(u->imm)) || o.mr != 'M' || o.dst == 'M' || !xf_isv(o.M) || ((u->imm & XE_B) && !(u->imm & XE_BC))
        || xe_pack((int)(u->imm >> 8 & 3), (int)(u->imm & 255)))
        return 0;
    if ((u->imm & 0xfff) == (0x6f | 1 << 8 | 1 << 10) || (u->imm & 0xbff) == (0x28 | 1 << 8))
        return 0;       /* (vmovdqa32, vmovaps: aligned memory only) */
    n = xf_unit(&o.v, XE_LEN(u->imm), (int)(u->imm >> 13 & 1), (u->imm & XE_BC) != 0);
    return n >= 4 && ld->w == 8 * n;
}

/* the VEX form of an EVEX instruction with nothing of EVEX's: its W, or -1 */
static int xe_vexw(XForm *o, int64_t e, IRIns *in, int mem)
{
    int opc = (int)(e & 255), map = (int)(e >> 8 & 3), dig = (int)(e >> 19 & 7), W = (int)(e >> 13 & 1);
    if (in->k || (e & (XE_B | XE_L2 | XE_Z)))
        return -1;
    if (o->v.flags & VF_VEX)
        return (o->v.flags & VF_VW1) != 0;
    if (map == 1 && (opc == 0xdb || opc == 0xdf || opc == 0xeb || opc == 0xef))
        return 0;
    if (map == 1 && ((opc == 0x71 && dig != 0) || (opc == 0x72 && dig != 0 && dig != 1 && !W) || opc == 0x73))
        return mem ? -1 : 0;     /* (VEX's shifts by an immediate: of a register) */
    return -1;
}

static int dkto(XForm *o, int map, int opc)
{
    return map == 1 && opc == 0x92 && o->R == 'k' && o->M != 'k';
}

/* kortest or ktest of in (XW_E, no register written): the condition its
   /digit field names, of the flags as they are after it */
static int xe_flags(XLow *W, IRIns *in)
{
    int64_t e = in->imm;
    static const unsigned char cc[4] = { 4, 2, 5, 3 };
    int a = xs_kreg(W, ir_res(W->f, in->a), 7), b = xs_kreg(W, ir_res(W->f, in->b), ir_res(W->f, in->b) == ir_res(W->f, in->a) ? 7 : 0);
    xv_vex(0, (int)(e >> 10 & 3), 1, (int)(e >> 13 & 1), a, -1, 0, 0);
    g((int)(e & 255)), g(0xc0 | a << 3 | b);
    return cc[e >> 19 & 3];
}

/* An IR_VOP of class XW_E: its instruction (xl_evex) with the values'
   registers. The merged vector or accumulator (c) in the result's register
   (xs_inplace), the mask in its own or k7; what is in no register in
   xmm1 (vvvv), xmm15 or memory (rm), k0, rax */
static void xv_evop(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int64_t e = in->imm;
    int opc = (int)(e & 255), map = (int)(e >> 8 & 3), pp = (int)(e >> 10 & 3), L = XE_LEN(e), Wb = (int)(e >> 13 & 1);
    int dig = (int)(e >> 19 & 7), a = ir_res(f, in->a), b = ir_res(f, in->b), c = ir_res(f, in->c), k = ir_res(f, in->k);
    int D = xs_loc(W, in->dst), A = a ? xs_loc(W, a) : -1, B = b ? xs_loc(W, b) : -1, R, V = -1, M = -1, fuse, dk, kn;
    XForm o;
    EvexDeco dc = { 0, (e & XE_Z) != 0, (e & XE_B) != 0 };
    struct xe_now now;
    IRIns *rd = NULL;       /* the load that is the memory operand */
    if (!xf_get(&o, XE_ROW(e))) {
        ir_fail(f, "lowering: an EVEX instruction not in the table");
        return;
    }
    kn = !(o.v.flags & VF_EVEX);    /* (one of mask registers, VEX's) */
    if (dkto(&o, map, opc) && b) {
        /* a mask of a constant, all ones or none: kxnor, kxor */
        IRIns *cd = ir_def(f, b);
        int64_t all = in->w >= 64 ? -1 : ((int64_t)1 << in->w) - 1;
        if (cd && cd->op == IR_CONST && !cd->rel.sym && ((cd->imm & all) == 0 || (cd->imm & all) == all)) {
            R = XL_ISK(D) ? D - XL_K : 7;
            xv_vex(1, in->w == 8 || in->w == 32, 1, in->w >= 32, R, R, 0, 0);
            g(cd->imm & all ? 0x46 : 0x47), g(0xc0 | R << 3 | R);
            xs_move(W, XL_K + R, D);
            return;
        }
    }
    dk = o.dst == 'R' ? o.R : o.dst == 'V' ? o.V : o.dst == 'M' ? o.M : 0;
    if (k)
        dc.k = xs_kreg(W, k, 7);
    /* rm */
    fuse = b && W->vfuse && W->vfuse[b];
    if (fuse)
        rd = ir_def(f, b);
    else if (b && o.dst != 'M' && xf_isv(o.M)) {
        if (B >= XL_IMM && ir_def(f, b) && ir_def(f, b)->op == IR_LOAD && xe_memop(f, in, ir_def(f, b)))
            rd = ir_def(f, b);
        else if (B < 0 || B >= XL_IMM || (B >= XL_SLOT && (o.mr != 'M' || dc.b || xe_pack(map, opc)))) {
            xs_scr(W, XL_X15);
            if (B >= 0)
                xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        if (XL_ISX(B))
            M = B - XL_X;
    } else if (b && o.dst != 'M' && o.M != 'k') {
        if (B < 0 || B >= 16) {
            xs_ld(W, b, 0);
            B = 0;
        }
        M = B;
    } else if (b && o.dst != 'M')
        M = xs_kreg(W, b, 0);
    else if (b) {
        /* the source in ModRM.reg */
        if (o.R == 'k')
            M = xs_kreg(W, b, 7);
        else {
            if (!XL_ISX(B)) {
                xs_scr(W, XL_X15);
                if (B >= 0)
                    xs_move(W, B, XL_X15);
                B = XL_X15;
            }
            M = B - XL_X;
        }
    }
    if ((e & XE_BC) && !rd) {
        /* (no longer a load's: the element broadcast first) */
        int q = o.v.esz == 8;
        xs_scr(W, XL_X15);
        xe_rr(L, 1, 2, q, q ? 0x59 : 0x58, 15, -1, M);
        M = 15, dc.b = 0;
    }
    /* vvvv, then the destination */
    if (a && !o.dst)
        V = -1;
    else if (a) {
        if (xf_isv(o.V)) {
            V = A < 0 ? (xs_scr(W, XL_X + 1), 1) : xs_vex_reg(W, a, 1);
            A = XL_X + V;
        } else
            V = xs_kreg(W, a, 7);
    }
    if (!o.dst) {
        /* kortest, ktest: the flag dig names as 0 or 1 (as vptest's) */
        int G, cc = xe_flags(W, in);
        G = D >= 0 && D < 16 ? D : (xs_scr(W, 0), 0);
        if (G >= 4)
            g(0x40 | (G >= 8));
        g(0x0f), g(0x90 | cc), g(0xc0 | (G & 7));      /* setcc %gb */
        if (G >= 8)
            g(0x45);
        else if (G >= 4)
            g(0x40);
        g(0x0f), g(0xb6), g(0xc0 | (G & 7) << 3 | (G & 7));    /* movzbl %gb, %g */
        xs_move(W, G, D);
        return;
    }
    if (dk == 'k')
        R = XL_ISK(D) ? D - XL_K : 7;
    else if (xf_isv(dk))
        R = c ? xs_inplace(W, c, D, A, rd || !XL_ISX(B) ? -1 : B) : xs_xres(W, D);
    else
        R = D >= 0 && D < 16 ? D : (xs_scr(W, 0), 0);
    /* the instruction */
    {
        int reg = o.dst == 'R' ? R : o.dst == 'M' ? M : dig, vv = o.dst == 'V' ? R : V, rm = o.dst == 'M' ? R : M;
        if (kn) {
            xv_vex((o.v.flags & VF_L256) != 0, pp, map, Wb, reg, vv, 0, rm >> 3);
            g(opc), g(0xc0 | (reg & 7) << 3 | (rm & 7));
        } else {
            now.d = &dc, now.vw = xe_vexw(&o, e, in, rd || rm < 0);
            now.n = xf_unit(&o.v, L, Wb, dc.b);
            if (dc.b && rm >= 0)
                L = XE_RC(e);
            if (rd) {
                IRIns at = *rd;
                /* (a base or an index loaded first: xs_vmem's own moves are
                   of general registers) */
                xe_now = &now;
                xs_vmem(W, &at, L, pp, map, Wb, opc, reg, vv, o.imm);
            } else {
                xe_now = &now;
                if (rm >= 0)
                    xe_rr(L, pp, map, Wb, opc, reg, vv, rm);
                else
                    xe_rbp(xe_op(L, pp, map, Wb, opc, reg, vv, 0, 0, 0), reg, xs_slotoff(W, B));
            }
            xe_now = NULL;
        }
    }
    if (o.imm)
        g((int)(e >> 24 & 255));
    xs_move(W, dk == 'k' ? XL_K + R : xf_isv(dk) ? XL_X + R : R, D);
}

/* an IR_VMASK of class XW_E: a gather's mask register, which it clears, a
   copy in k7 unless the value is read here alone, made in this block */
static void xv_evmask(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int64_t e = in->imm;
    int opc = (int)(e & 255), map = (int)(e >> 8 & 3), pp = (int)(e >> 10 & 3), L = XE_LEN(e), Wb = (int)(e >> 13 & 1);
    int a = ir_res(f, in->a), b = ir_res(f, in->b), c = ir_res(f, in->c), k = ir_res(f, in->k), D, R, X = -1, K;
    XForm o;
    EvexDeco dc = { 0, (e & XE_Z) != 0, 0 };
    struct xe_now now;
    IRIns at, *d;
    if (!xf_get(&o, XE_ROW(e))) {
        ir_fail(f, "lowering: an EVEX instruction not in the table");
        return;
    }
    K = k ? xs_kreg(W, k, 7) : 0;
    if (o.mr == 'X') {
        X = xs_vex_reg(W, a, 1);
        if (K != 7 && !(W->uses[k] == 1 && f->v[k].kind == 0 && in >= f->b[f->v[k].block].ins
                        && in < f->b[f->v[k].block].ins + f->b[f->v[k].block].nins)) {
            xs_move(W, XL_K + K, XL_K + 7);
            K = 7;
        }
    }
    dc.k = K;
    memset(&at, 0, sizeof at);
    d = ir_def(f, c);
    if (d && d->op == IR_ADDR && !d->m.index && (d->m.kind == IRA_FP || d->m.kind == IRA_SYM))
        at.m = d->m;
    else
        at.m.kind = IRA_VAL, at.m.base = c, at.m.scale = 1;
    D = in->dst ? xs_loc(W, in->dst) : -1;
    if (!in->dst)
        R = xs_vex_reg(W, b, 0);
    else if (b) {
        if (X >= 0 && XL_X + X == D && xs_loc(W, b) == D) {
            /* (the index the merged value too: a gather's registers differ) */
            xs_scr(W, XL_X + 1);
            xs_move(W, D, XL_X + 1);
            X = 1;
        }
        R = xs_inplace(W, b, D, X >= 0 ? XL_X + X : -1, -1);
    } else if (XL_ISX(D) && D != XL_X + X)
        R = D - XL_X;
    else
        R = 0, xs_scr(W, XL_X);
    now.d = &dc, now.vw = -1, now.n = xf_unit(&o.v, L, Wb, 0);
    if (X >= 0) {
        int base, disp = 0;
        if (at.m.kind == IRA_FP)
            base = XR_RBP, disp = (int)at.m.disp;
        else {
            base = xs_loc(W, c);
            if (base < 0 || base >= 16) {
                xs_scr(W, 11);
                xs_ld(W, c, 11);
                W->r11other = 1;
                base = 11;
            }
        }
        evex_prefix(L, pp, map, Wb, R, -1, X >> 3 & 1, base >> 3 & 1, X >> 4 & 1, &dc);
        g(opc);
        evex_modrm(R, base, X, XE_SC(e), disp, now.n);
    } else {
        xe_now = &now;
        xs_vmem(W, &at, L, pp, map, Wb, opc, R, -1, o.imm);
        xe_now = NULL;
    }
    if (o.imm)
        g((int)(e >> 24 & 255));
    if (in->dst)
        xs_move(W, XL_X + R, D);
}

/* IR.15: an IR_VMASK: its instruction again (xl_vex's XW_MASK). The mask
   in its register (or xmm1), the value stored in its (or xmm0), a load's
   result made in its (or xmm0); the address its register's (or r11), a
   frame's or a symbol's (an IR_ADDR made where it is read, xs_remat) the
   operand itself. maskmovdqu stores at rdi: the address's register
   exchanged with rdi around it (both as they were after) */
static void xv_vmask(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int64_t e = in->imm;
    int opc = (int)(e & 255), map = (int)(e >> 8 & 3), pp = (int)(e >> 10 & 3), L = (int)(e >> 12 & 1);
    int Wb = (int)(e >> 13 & 1), a = ir_res(f, in->a), b = ir_res(f, in->b), c = ir_res(f, in->c);
    int D, R, V, G;
    IRIns at, *d;
    if (XE_CLS(e) == XW_E) {
        xv_evmask(W, in);
        return;
    }
    if (map == 1) {
        R = xs_vex_reg(W, b, 0);
        V = xs_vex_reg(W, a, 1);
        G = xs_loc(W, c);
        if (G < 0 || G >= 16) {
            xs_scr(W, 11);
            xs_ld(W, c, 11);
            W->r11other = 1;
            G = 11;
        }
        if (G != 7)
            g(0x48 | (G >= 8 ? 4 : 0)), g(0x87), g(0xc7 | (G & 7) << 3);  /* xchg %g, %rdi */
        xe_rr(0, pp, map, Wb, opc, R, -1, V);
        if (G != 7)
            g(0x48 | (G >= 8 ? 4 : 0)), g(0x87), g(0xc7 | (G & 7) << 3);
        return;
    }
    memset(&at, 0, sizeof at);
    d = ir_def(f, c);
    if (d && d->op == IR_ADDR && !d->m.index && (d->m.kind == IRA_FP || d->m.kind == IRA_SYM))
        at.m = d->m;
    else
        at.m.kind = IRA_VAL, at.m.base = c, at.m.scale = 1;
    V = xs_vex_reg(W, a, 1);
    if (!in->dst) {
        R = xs_vex_reg(W, b, 0);
        xs_vmem(W, &at, L, pp, map, Wb, opc, R, V, 0);
        return;
    }
    D = xs_loc(W, in->dst);
    R = xs_xres(W, D);
    xs_vmem(W, &at, L, pp, map, Wb, opc, R, V, 0);
    xs_move(W, XL_X + R, D);
}

/* IR.3: whether value v is a constant of w bits all ones */
static int xs_imm_ones(IRFunc *f, int v, int w)
{
    int64_t c;
    if (!ir_constv(f, v, &c))
        return 0;
    return w == 64 ? c == -1 : ((uint64_t)c & 0xffffffffu) == 0xffffffffu;
}

/* a xor with all ones: a not (andn) */
static int xs_allones(IRFunc *f, IRIns *x)
{
    return x->op == IR_XOR && (xs_imm_ones(f, x->a, x->w) != xs_imm_ones(f, x->b, x->w));
}

/* IR.15: an IR_VOP: its instruction again (xl_vex, XV_ENC's fields), the
   result in its register (or made in xmm0 / rax and moved), vvvv's
   operand in its register (or xmm1), rm's where it is: a register or a
   slot (or xmm15 / rax) */
static void xv_vop(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int64_t e = in->imm;
    int opc = (int)(e & 255), map = (int)(e >> 8 & 3), pp = (int)(e >> 10 & 3), L = (int)(e >> 12 & 1);
    int Wb = (int)(e >> 13 & 1), cls = (int)(e >> 14 & 31), dig = (int)(e >> 19 & 7);
    int hasimm = (int)(e >> 22 & 1), imm8 = (int)(e >> 24 & 255);
    int a = ir_res(f, in->a), b = ir_res(f, in->b);
    int D = xs_loc(W, in->dst), B = xs_loc(W, b), R, V, G;
    switch (cls) {
    case XW_E:
        xv_evop(W, in);
        return;
    case XW_ZERO:
        R = xs_xres(W, D);
        xe_rr(L, 1, 1, 0, 0xef, R, R, R);                 /* vpxor %r, %r, %r */
        xs_move(W, XL_X + R, D);
        return;
    case XW_ONES:
        R = xs_xres(W, D);
        if (R >= 16 || (e & XE_L2)) {
            evex_rr(XE_LEN(e), 1, 3, 0, 0x25, R, R, R, NULL);     /* vpternlogd $0xff, %r, %r, %r */
            g(0xff);
        } else
            xe_rr(L, 1, 1, 0, 0x76, R, R, R);             /* vpcmpeqd %r, %r, %r */
        xs_move(W, XL_X + R, D);
        return;
    case XW_BIN: case XW_UN: case XW_SHI:
        R = xs_xres(W, D);
        V = cls == XW_BIN ? xs_vex_reg(W, a, 1) : cls == XW_SHI ? R : -1;
        if (cls == XW_BIN && b == a) {
            /* (the same value twice, an undefined one too: one register) */
            xe_rr(L, pp, map, Wb, opc, R, V, V);
            if (hasimm)
                g(imm8);
            xs_move(W, XL_X + R, D);
            return;
        }
        if (cls == XW_BIN && xv_regonly(map, opc, pp) && !XL_ISX(B)) {
            /* (its second operand from a register only) */
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        } else if (b && W->vfuse && W->vfuse[b] && cls != XW_SHI) {
            xs_vmem(W, ir_def(f, b), L, pp, map, Wb, opc, R, V, hasimm);
            if (hasimm)
                g(imm8);
            xs_move(W, XL_X + R, D);
            return;
        }
        if (!(B >= XL_X && B < XL_IMM) || (cls == XW_SHI && B >= XL_SLOT)) {
            /* (a shift by an immediate takes a register only) */
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        if (B == XL_X15 || !xs_vex_op(W, L, pp, map, Wb, opc, cls == XW_SHI ? dig : R, V, b, hasimm)) {
            if (B != XL_X15) {
                xs_scr(W, XL_X15);
                xs_move(W, B, XL_X15);
            }
            xe_rr(L, pp, map, Wb, opc, cls == XW_SHI ? dig : R, V, 15);
        }
        if (hasimm)
            g(imm8);
        xs_move(W, XL_X + R, D);
        return;
    case XW_FMA: case XW_BLENDV: {
        /* FMA: the result made in c's register (in place when the result
           has it and neither a nor b is there), else in xmm0; blendv: the
           mask in a register named by imm8's high bits */
        int c = ir_res(f, in->c), C = xs_loc(W, c), M;
        V = xs_vex_reg(W, a, 1);
        if (!(B >= XL_X && B < XL_IMM)) {
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        if (cls == XW_FMA) {
            int A = XL_X + V;
            if (XL_ISX(D) && C == D && A != D && B != D)
                R = D - XL_X;
            else {
                /* (xmm0 a temporary unless it is the result's and no
                   operand's) */
                R = 0;
                if (!(D == XL_X && A != XL_X && B != XL_X))
                    xs_scr(W, XL_X);
                xs_move(W, C, XL_X);
            }
            if (B == XL_X15)
                xe_rr(L, pp, map, Wb, opc, R, V, 15);
            else if (!xs_vex_op(W, L, pp, map, Wb, opc, R, V, b, 0))
                ir_fail(f, "lowering: an FMA operand");
        } else {
            R = xs_xres(W, D);
            if (XL_ISX(C))
                M = C - XL_X;
            else {
                xs_scr(W, XL_X15);
                xs_move(W, C, XL_X15);
                M = 15;
                if (B == XL_X15 && xs_loc(W, b) == XL_X15) {
                    /* (b's value in xmm15: allocated again without it here) */
                    W->x15 |= 1;
                    return;
                }
                if (B == XL_X15) {
                    ir_fail(f, "lowering: blendv's operands");
                    return;
                }
            }
            if (B == XL_X15)
                xe_rr(L, pp, map, Wb, opc, R, V, 15);
            else if (!xs_vex_op(W, L, pp, map, Wb, opc, R, V, b, 1))
                ir_fail(f, "lowering: a blendv operand");
            g(M << 4);
        }
        xs_move(W, XL_X + R, D);
        return;
    }
    case XW_PTEST: {
        /* the test, then the flag as 0 or 1: setz or setc into the result's
           low byte, the rest cleared after it (a mov before would be the
           flags' end only as an xor; movzbl keeps them out of it) */
        int A = XL_X + xs_vex_reg(W, a, 1);
        G = D >= 0 && D < 16 ? D : (xs_scr(W, 0), 0);
        if (!XL_ISX(B)) {
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        xe_rr(L, pp, map, Wb, opc, A - XL_X, -1, B - XL_X);
        if (G >= 4)
            g(0x40 | (G >= 8));                 /* (sil, dil, r8b ...: a REX) */
        g(0x0f), g(dig ? 0x92 : 0x94), g(0xc0 | (G & 7));      /* setc / setz %gb */
        if (G >= 8)
            g(0x45);
        else if (G >= 4)
            g(0x40);
        g(0x0f), g(0xb6), g(0xc0 | (G & 7) << 3 | (G & 7));    /* movzbl %gb, %g */
        xs_move(W, G, D);
        return;
    }
    case XW_TOGPR: case XW_EXTR:
        /* a general register's result from an xmm register */
        G = D >= 0 && D < 16 ? D : (xs_scr(W, 0), 0);
        if (!XL_ISX(B)) {
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        if (cls == XW_TOGPR)
            xe_rr(L, pp, map, Wb, opc, G, -1, B - XL_X);
        else
            xe_rr(L, pp, map, Wb, opc, B - XL_X, -1, G);
        if (hasimm)
            g(imm8);
        xs_move(W, G, D);
        return;
    case XW_INS:
        R = xs_xres(W, D);
        V = xs_vex_reg(W, a, 1);
        if (!(B >= 0 && B < 16)) {
            xs_ld(W, b, 0);
            B = 0;
        }
        xe_rr(L, pp, map, Wb, opc, R, V, B);
        if (hasimm)
            g(imm8);
        xs_move(W, XL_X + R, D);
        return;
    case XW_EXTR128:
        R = xs_xres(W, D);
        if (!XL_ISX(B)) {
            xs_scr(W, XL_X15);
            xs_move(W, B, XL_X15);
            B = XL_X15;
        }
        xe_rr(L, pp, map, Wb, opc, B - XL_X, -1, R);
        if (hasimm)
            g(imm8);
        xs_move(W, XL_X + R, D);
        return;
    }
    ir_fail(f, "lowering: a vector instruction of no class");
}

/* IR.14: scalar floating point in VEX's three-operand forms (x86-64-v3):
   the result where it lives, the first operand where it is, the second
   read from a register, a slot or .rodata; no copy before the operation.
   The upper part of the result is the first operand's (as with the legacy
   forms after their copy), or c's for the unary ones (the code's register
   it wrote into: zero when the front cleared it). xmm0 and xmm1 are
   scratch (no value is there), xmm15 too where xs_scr marks it. 1 when
   done */
static int xs_vex_fp(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int a = ir_res(f, in->a), c = ir_res(f, in->c), w = in->w;
    int D = xs_loc(W, in->dst), R = in->op == IR_FTOSI ? 0 : xs_xres(W, D);
    int pp = w == 64 ? 3 : 2, V;
    switch (in->op) {
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: {
        int o = in->op == IR_FADD ? 0x58 : in->op == IR_FSUB ? 0x5c : in->op == IR_FMUL ? 0x59 : 0x5e;
        int b = ir_res(f, in->b), Bl = xs_loc(W, b);
        /* (a second operand that is neither a register nor memory: into xmm15) */
        if (!(Bl >= XL_X && Bl < XL_IMM) && !(Bl >= XL_IMM && ir_def(f, b) && ir_def(f, b)->op == IR_LOAD
                                             && ir_def(f, b)->w == w && ir_def(f, b)->m.kind == IRA_SYM)) {
            if (Bl < 0)
                return 0;
            xs_scr(W, XL_X15);
            xs_move(W, Bl, XL_X15);
            V = xs_vex_reg(W, a, 1);
            xe_rr(0, pp, 1, 0, o, R, V, 15);
        } else if (Bl >= XL_IMM && ir_def(f, b)->w != w)
            return 0;
        else {
            V = xs_vex_reg(W, a, 1);
            if (!xs_vex_op(W, 0, pp, 1, 0, o, R, V, b, 0))
                return 0;
        }
        break;
    }
    case IR_FSQRT: case IR_FCVT: case IR_FROUND: {
        /* vsqrts R, C, A / vcvts R, C, A / vrounds R, C, A, imm */
        if (c)
            V = xs_vex_reg(W, c, 1);
        else {
            xs_scr(W, XL_X + 1);
            xe_rr(0, 0, 1, 0, 0x57, 1, 1, 1);     /* vxorps %xmm1, %xmm1, %xmm1 */
            V = 1;
        }
        if (in->op == IR_FROUND) {
            if (!xs_vex_op(W, 0, 1, 3, 0, w == 64 ? 0x0b : 0x0a, R, V, a, 1))
                return 0;
            g((int)in->imm);
        } else if (!xs_vex_op(W, 0, pp, 1, 0, in->op == IR_FSQRT ? 0x51 : 0x5a, R, V, a, 0))
            return 0;
        break;
    }
    case IR_SITOF: {
        /* vcvtsi2s R, C, r/m (32 or 64 bits) */
        int A = xs_loc(W, a);
        if (c)
            V = xs_vex_reg(W, c, 1);
        else {
            xs_scr(W, XL_X + 1);
            xe_rr(0, 0, 1, 0, 0x57, 1, 1, 1);
            V = 1;
        }
        if (!(A >= 0 && A < 16) && (in->cc || !(A >= XL_SLOT && A < XL_IMM))) {
            xs_ld(W, a, 0);
            A = 0;
        }
        if (in->cc)             /* vcvtusi2s */
            evex_rr(0, (in->imm == 64 ? 3 : 2), 1, w == 64, 0x7b, R, V, A, NULL);
        else if (A < 16)
            xe_rr(0, (in->imm == 64 ? 3 : 2), 1, w == 64, 0x2a, R, V, A);
        else if (!xs_vex_op(W, 0, (in->imm == 64 ? 3 : 2), 1, w == 64, 0x2a, R, V, a, 0))
            return 0;
        break;
    }
    case IR_FTOSI: {
        /* cvtts2si / cvts2si straight from where a is into the result's
           register */
        int A = xs_loc(W, a), G = xs_tmp0(W, D);
        if (in->cc == 2) {      /* vcvtts2usi */
            if (!XL_ISX(A)) {
                xs_scr(W, XL_X + 1);
                xs_ldx(W, a, 1);
                A = XL_X + 1;
            }
            evex_rr(0, w == 64 ? 3 : 2, 1, in->imm == 64, 0x78, G, -1, A - XL_X, NULL);
        } else if (XL_ISX(A))
            xs_sse_rr(w == 64 ? 0xf2 : 0xf3, in->cc ? 0x2d : 0x2c, in->imm == 64, G, -1, A - XL_X);
        else if (A >= XL_SLOT && A < XL_IMM)
            xs_sse_rbp(w == 64 ? 0xf2 : 0xf3, in->cc ? 0x2d : 0x2c, in->imm == 64, G, -1, xs_slotoff(W, A));
        else
            return 0;
        xs_move(W, G, D);
        return 1;
    }
    default:
        return 0;
    }
    if (XL_X + R != D)
        xs_move(W, XL_X + R, D);
    return 1;
}

/* the next instruction of block bi after j that is not a nop or a constant (no code: made where it is read), or NULL */
static IRIns *xs_next_ins(IRFunc *f, int bi, int j)
{
    IRBlock *b = &f->b[bi];
    for (j++; j < b->nins && (b->ins[j].op == IR_NOP || b->ins[j].op == IR_CONST); j++)
        ;
    return j < b->nins ? &b->ins[j] : NULL;
}

/* a quotient and the remainder of the same width and sign, either first
   (of the same operands the lowering makes them by one division:
   XB_DIVREM) */
static int xs_divrem_pair(IRIns *x, IRIns *y)
{
    int xq = x->op == IR_SDIV || x->op == IR_UDIV, xs = x->op == IR_SDIV || x->op == IR_SREM;
    if (x->op != IR_SDIV && x->op != IR_UDIV && x->op != IR_SREM && x->op != IR_UREM)
        return 0;
    return y->op == (xs ? (xq ? IR_SREM : IR_SDIV) : (xq ? IR_UREM : IR_UDIV)) && y->w == x->w;
}

/* whether x and y reach the same bytes by the same address */
static int xs_same_addr(IRFunc *f, IRIns *x, IRIns *y)
{
    return x->m.kind == y->m.kind && x->m.disp == y->m.disp && x->m.rel.sym == y->m.rel.sym
        && x->m.rel.addend == y->m.rel.addend && x->m.rel.type == y->m.rel.type
        && ir_res(f, x->m.base) == ir_res(f, y->m.base) && ir_res(f, x->m.index) == ir_res(f, y->m.index)
        && (!x->m.index || x->m.scale == y->m.scale);
}

/* W->mfuse: a load read once, by the next instruction, an add, sub, and, or
   or xor (sub: its first operand) of at least its width, whose result is
   read once, by the next instruction, a store of the load's width to the
   load's address: one instruction on the memory (add $1, m; or %r, m). Its
   low bits are the operation's on the load's bits, whatever the width the
   operation was made in */
static void xs_mfuse_find(XLow *W, int *uses)
{
    IRFunc *f = W->f;
    int i, j;
    W->mfuse = pecc_mallocz(f->nvals + 1);
    W->mop = pecc_mallocz((f->nvals + 1) * sizeof *W->mop);
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *x = &f->b[i].ins[j], *y, *z;
            int a, b, o;
            if (x->op != IR_LOAD || !x->dst || x->vol || x->t != IRT_I64 || uses[x->dst] != 1
                || (x->w != 8 && x->w != 16 && x->w != 32 && x->w != 64) || x->m.kind == IRA_TLS
                || x->m.kind == IRA_NONE || (W->sfuse && W->sfuse[x->dst]))
                continue;
            if (!(y = xs_next_ins(f, i, j)) || !y->dst || uses[y->dst] != 1 || y->t != IRT_I64 || y->w < x->w
                || (y->op != IR_ADD && y->op != IR_SUB && y->op != IR_AND && y->op != IR_OR && y->op != IR_XOR)
                || (W->bmi && W->bmi[y->dst]) || (W->sfuse && W->sfuse[y->dst]))
                continue;
            a = ir_res(f, y->a), b = ir_res(f, y->b);
            if ((a == x->dst) == (b == x->dst) || (y->op == IR_SUB && a != x->dst))
                continue;
            o = a == x->dst ? b : a;
            if (!o || f->v[o].t != IRT_I64)
                continue;
            if (!(z = xs_next_ins(f, i, (int)(y - f->b[i].ins))) || z->op != IR_STORE || z->vol || z->w != x->w
                || ir_res(f, z->a) != y->dst || !xs_same_addr(f, x, z))
                continue;
            W->mfuse[x->dst] = 1, W->mfuse[y->dst] = 2, W->mop[x->dst] = y;
        }
}

/* the load x of W->mfuse, its operation y: op o, m (y's other operand o an
   immediate or a register), here, where the address's values live */
static void xs_mfuse_emit(XLow *W, IRIns *x, IRIns *y)
{
    static const unsigned char digit[] = { [IR_ADD] = 0, [IR_OR] = 1, [IR_AND] = 4, [IR_SUB] = 5, [IR_XOR] = 6 };
    IRFunc *f = W->f;
    int w = x->w, a = ir_res(f, y->a), o = a == x->dst ? ir_res(f, y->b) : a, d = digit[y->op];
    int pre = w == 16 ? 0x66 : 0;
    int64_t imm;
    if (xs_imm32(W, o, w == 64, &imm)) {
        int i8 = w == 8 || imm == (signed char)imm, n = i8 ? 1 : w == 16 ? 2 : 4;
        xs_mem(W, x, pre, w == 8 ? 0x80 : i8 ? 0x83 : 0x81, 1, w == 64, d, n, 0);
        g((int)imm & 0xff);
        if (n >= 2) {
            g((int)(imm >> 8) & 0xff);
            if (n == 4)
                g((int)(imm >> 16) & 0xff), g((int)(imm >> 24) & 0xff);
        }
        return;
    }
    {
        int O = xs_loc(W, o);
        /* (r10 and r11 may be the address's: xs_mem) */
        if (!(O >= 0 && O < 16) || O == 10 || O == 11) {
            xs_ld(W, o, 0);
            O = 0;
        }
        xs_mem(W, x, pre, (w == 8 ? 0x00 : 0x01) | d << 3, 1, w == 64, O, 0, w == 8 && O >= 4 && O < 8);
    }
}

/* IR.3 (irsel): in, an and or xor of W->bmi: blsr, blsmsk, blsi or bzhi
   from x (a register or a slot) into the result's register (else rax);
   bzhi's count in a register (else r10). The flags' ZF is the result's */
static void xs_bmi_emit(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int kind = W->bmi[in->dst], ww = in->w == 64, a = ir_res(f, in->a), b = ir_res(f, in->b);
    int tv = W->sfuse[b] == 4 ? b : a, x = tv == b ? a : b;
    int X = xs_loc(W, x), D = xs_loc(W, in->dst), R = xs_tmp0(W, D), N = -1, reg, vvvv, opc;
    if (kind == XB_BZHI) {
        /* (the mask's sub, its shl's count) */
        int nv = ir_res(f, ir_def(f, ir_res(f, ir_def(f, tv)->a))->b);
        N = xs_loc(W, nv);
        if (!(N >= 0 && N < 16)) {
            xs_ld(W, nv, 10);
            N = 10;
        }
    }
    if (!(X >= 0 && X < 16) && !(X >= XL_SLOT && X < XL_IMM)) {
        /* (a constant: in the result's register, unless the count is there) */
        if (R == N) {
            xs_ld(W, x, 11);
            X = 11;
        } else {
            xs_move(W, X, R);
            X = R;
        }
    }
    if (kind == XB_BZHI)
        opc = 0xf5, reg = R, vvvv = N;     /* bzhi %n, x, %r */
    else
        opc = 0xf3, reg = kind == XB_BLSR ? 1 : kind == XB_BLSMSK ? 2 : 3, vvvv = R;
    if (X < 16)
        xe_rr(0, 0, 2, ww, opc, reg, vvvv, X);
    else {
        xv_vex(0, 0, 2, ww, reg, vvvv, 0, 0);
        g(opc);
        g(0x85 | (reg & 7) << 3);
        gen_le32(xs_slotoff(W, X));
    }
    W->zfv = in->dst, W->zfat = ind, W->zfw = in->w;
    xs_move(W, R, D);
}

/* IR.3 (irsel, BMI2): mulx: the high half of a * b into hi's place, and
   the low half into lo's (lo 0: none, the high half alone; mulx with one
   register for both keeps the high). One operand in rdx: where it is,
   else moved there (a result's register is free before the instruction:
   no temporary), the other a register or a slot (else r11). Made where
   lo's mul was, umulh's operands still live (its result's register free
   or one of them) */
static void xs_mulx(XLow *W, int a, int b, int lo, int hi)
{
    int A = xs_loc(W, a), B = xs_loc(W, b), Dl = lo ? xs_loc(W, lo) : -1, Dh = xs_loc(W, hi);
    int Rh = Dh >= 0 && Dh < 16 ? Dh : -1, Rl = lo ? (Dl >= 0 && Dl < 16 ? Dl : -1) : -2, t, S;
    if (B == 2 && A != 2) {
        t = a, a = b, b = t;
        t = A, A = B, B = t;
    }
    if (A != 2) {
        if (Dl == 2 || Dh == 2)
            xs_move(W, A, 2);   /* (rdx a result's: free here) */
        else
            xs_ld(W, a, 2);
    }
    /* the results in their registers, else rax and r10 */
    if (Rh < 0)
        Rh = Rl == 0 ? 10 : 0, xs_scr(W, Rh);
    if (Rl == -1)
        Rl = Rh == 0 ? 10 : 0, xs_scr(W, Rl);
    if (Rl == -2)
        Rl = Rh;
    S = B;
    if (!(B >= 0 && B < 16) && !(B >= XL_SLOT && B < XL_IMM)) {
        xs_ld(W, b, 11);
        S = 11;
    }
    if (S < 16)
        xe_rr(0, 3, 2, 1, 0xf6, Rh, Rl, S);         /* mulx %s, %lo, %hi */
    else {
        xv_vex(0, 3, 2, 1, Rh, Rl, 0, 0);
        g(0xf6);
        g(0x85 | (Rh & 7) << 3);
        gen_le32(xs_slotoff(W, S));                 /* mulx slot, %lo, %hi */
    }
    if (lo) {
        XMov m[2];
        m[0].s = Rh, m[0].d = Dh;
        m[1].s = Rl, m[1].d = Dl;
        xs_pmove(W, m, 2);
    } else
        xs_move(W, Rh, Dh);
}

/* IR.3 (irsel): an add of 32 or 64 bits whose carry the next instruction
   reads (s < a: xs_cmp, or adc: xs_adc), made an add (not lea) into the
   result's register (else rax), then moved where it goes (mov keeps the
   flags) */
static void xs_addf(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int a = ir_res(f, in->a), b = ir_res(f, in->b), ww = in->w == 64, t;
    int D = xs_loc(W, in->dst), R = xs_tmp0(W, D), A = xs_loc(W, a), B = xs_loc(W, b);
    int64_t imm;
    if (B == R && A != R)
        t = a, a = b, b = t, t = A, A = B, B = t;
    if (B == R) {
        xs_rr(0, 0x01, 1, ww, R, R);                /* add %r, %r (a + a) */
    } else {
        xs_move(W, A, R);
        if (xs_imm32(W, b, ww, &imm)) {
            if (imm == (signed char)imm)
                xs_rr(0, 0x83, 1, ww, 0, R), g((int)imm);
            else
                xs_rr(0, 0x81, 1, ww, 0, R), gen_le32((int)imm);
        } else if (B >= 0 && B < 16)
            xs_rr(0, 0x01, 1, ww, B, R);            /* add %b, %r */
        else if (B >= XL_SLOT && B < XL_IMM)
            xs_rbp(1, 0x03, ww, R, xs_slotoff(W, B));
        else {
            int s = R == 11 ? 10 : 11;
            xs_ld(W, b, s);
            xs_rr(0, 0x01, 1, ww, s, R);
        }
    }
    xs_move(W, R, D);
    W->cfv = in->dst, W->cfat = ind;
    W->ofv = in->dst, W->ofat = ind;
}

/* IR.3 (irsel): h + (s <u a), s the add of xs_addf right before, its
   carry in the flags: adc $0 on h in the result's register (else rax).
   And h - (a <u b) after s = a - b (xs_subf): sbb $0.
   h into it by mov (a constant 0 too: xor would take the flags) */
static void xs_adc(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int a = ir_res(f, in->a), b = ir_res(f, in->b), ww = in->w == 64;
    int sub = in->op == IR_SUB, c = sub || W->sfuse[b] == 4 ? b : a, h = c == b ? a : b;
    int D = xs_loc(W, in->dst), R = xs_tmp0(W, D), H = xs_loc(W, h);
    IRIns *cd = ir_def(f, c), *hd = ir_def(f, h);
    IRIns *sd = W->ofv ? ir_def(f, W->ofv) : NULL;
    if (sub ? !(sd && W->ofat == ind && sd->op == IR_SUB && ir_res(f, cd->a) == ir_res(f, sd->a)
                && ir_res(f, cd->b) == ir_res(f, sd->b))
            : !(W->cfv && ir_res(f, cd->a) == W->cfv && W->cfat == ind)) {
        ir_fail(f, "lowering: the carry lost (xs_adc)");
        return;
    }
    if (H != R) {
        if (H >= XL_IMM && hd && hd->op == IR_CONST && !hd->rel.sym && hd->imm == 0) {
            if (R & 8)
                g(0x41);
            g(0xb8 + (R & 7)); gen_le32(0);         /* mov $0, %r32 */
        } else
            xs_move(W, H, R);
    }
    xs_rr(0, 0x83, 1, ww, sub ? 3 : 2, R); g(0);    /* adc $0, %r (sbb) */
    xs_move(W, R, D);
}

/* IR.3 (irsel, MOVBE): a 16-bit byte swap, as the front makes it: a
   16-bit load or zext.16, bswap.32, lshr.32 by 16. Loaded: the lshr
   (XB_MOVBE16) movbe m16, %r16 and movzwl (the load and the bswap no
   code); stored (store.16 of the lshr, sfuse 6): movbe %r16, m16 of the
   bswap's operand (or the zext's), the zext, bswap and lshr no code. Each
   instruction the next one of the one before (nothing between writes the
   value's register) */
static void xs_movbe16(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    if (in->op == IR_LSHR) {
        IRIns *bs = ir_def(f, ir_res(f, in->a)), *ld = ir_def(f, ir_res(f, bs->a));
        int D = xs_loc(W, in->dst), R = xs_tmp0(W, D);
        xs_mem(W, ld, 0x66, 0xf0380f, 3, 0, R, 0, 0);  /* movbe m16, %r16 */
        xs_rr(0, 0xb70f, 2, 0, R, R);                   /* movzwl %r16, %r32 */
        xs_move(W, R, D);
        return;
    }
    {
        IRIns *sh = ir_def(f, ir_res(f, in->a)), *bs = ir_def(f, ir_res(f, sh->a));
        int x = ir_res(f, bs->a), X;
        IRIns *z = ir_def(f, x);
        if (z && z->op == IR_ZEXT && W->sfuse[x] == 4)
            x = ir_res(f, z->a);
        X = xs_loc(W, x);
        if (!(X >= 0 && X < 16)) {
            xs_ld(W, x, 0);
            X = 0;
        } else if (X == 10 || X == 11) {
            /* (the address's r10 or r11 may be its register: its life
               ended at the zext or the byte swap) */
            xs_scr(W, 0);
            xs_move(W, X, 0);
            X = 0;
        }
        xs_mem(W, in, 0x66, 0xf1380f, 3, 0, X, 0, 0);   /* movbe %r16, m16 */
    }
}

/* IR.3 (irsel): x an add or sub whose carry or borrow y (s <u a, a <u b)
   is next, z the instruction after: z = x2 + y2 (x2 - y2) read once, by
   the next, (z + y) or (y + z) ((z - y)), y read there alone: that one
   adc (sbb, xs_adc2), y and z no code; 1 when so marked */
static int xs_adc2_find(IRFunc *f, unsigned char *bmi, unsigned char *sfuse, const int *uses, int bi,
                        IRIns *x, IRIns *y, IRIns *z)
{
    IRIns *zz;
    int op = x->op;
    if (!z || z->op != op || z->w != x->w || !z->dst || z->t != IRT_I64 || uses[z->dst] != 1
        || uses[y->dst] != 1 || ir_res(f, z->a) == y->dst || ir_res(f, z->b) == y->dst
        || bmi[z->dst] || sfuse[z->dst] || sfuse[y->dst])
        return 0;
    zz = xs_next_ins(f, bi, (int)(z - f->b[bi].ins));
    if (!zz || zz->op != op || zz->w != x->w || !zz->dst || zz->t != IRT_I64 || bmi[zz->dst] || sfuse[zz->dst])
        return 0;
    if (!((ir_res(f, zz->a) == z->dst && ir_res(f, zz->b) == y->dst)
          || (op == IR_ADD && ir_res(f, zz->b) == z->dst && ir_res(f, zz->a) == y->dst)))
        return 0;
    bmi[zz->dst] = XB_ADC2, sfuse[y->dst] = 4, sfuse[z->dst] = 4;
    return 1;
}

/* IR.3 (irsel): s = a - b whose flags the next instruction reads (a
   comparison of a with b: its borrow, an sbb; the overflow, xs_ovf): sub,
   not lea, in the result's register (else rax; r11 where b is in it);
   then the flags are a's comparison with b (cma, xs_cmp) */
static void xs_subf(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int a = ir_res(f, in->a), b = ir_res(f, in->b), ww = in->w == 64;
    int D = xs_loc(W, in->dst), R = xs_tmp0(W, D), A = xs_loc(W, a), B = xs_loc(W, b);
    int64_t imm;
    if (B == R && A != R) {
        xs_scr(W, 11);
        R = 11;
    }
    xs_move(W, A, R);
    if (xs_imm32(W, b, ww, &imm)) {
        if (imm == (signed char)imm)
            xs_rr(0, 0x83, 1, ww, 5, R), g((int)imm);
        else
            xs_rr(0, 0x81, 1, ww, 5, R), gen_le32((int)imm);
    } else if (B >= 0 && B < 16)
        xs_rr(0, 0x29, 1, ww, B, R);                /* sub %b, %r */
    else if (B >= XL_SLOT && B < XL_IMM)
        xs_rbp(1, 0x2b, ww, R, xs_slotoff(W, B));
    else {
        int s = R == 10 ? 11 : 10;
        xs_scr(W, s);
        xs_ld(W, b, s);
        xs_rr(0, 0x29, 1, ww, s, R);
    }
    xs_move(W, R, D);
    W->cma = a, W->cmb = b, W->cmw = in->w, W->cmat = ind;
    W->ofv = in->dst, W->ofat = ind;
}

/* IR.3 (irsel): the high halves of a two-word add or sub, (x + y) + c or
   (x - y) - c, c the carry or borrow of the add or sub right before
   (xs_addf, xs_subf), x + y read only here: mov x, adc y (sbb y) in the
   result's register (else rax; r11 where y is in it). x into it by mov (a
   constant 0 too: xor would take the flags) */
static void xs_adc2(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int sub = in->op == IR_SUB, ww = in->w == 64;
    int c = !sub && ir_def(f, ir_res(f, in->a))->op == IR_ICMP ? ir_res(f, in->a) : ir_res(f, in->b);
    int h = ir_res(f, c == ir_res(f, in->a) ? in->b : in->a);
    IRIns *hd = ir_def(f, h), *cd = ir_def(f, c), *sd = W->ofv ? ir_def(f, W->ofv) : NULL;
    int x = ir_res(f, hd->a), y = ir_res(f, hd->b), t;
    int D = xs_loc(W, in->dst), R = xs_tmp0(W, D), X = xs_loc(W, x), Y = xs_loc(W, y);
    IRIns *xd = ir_def(f, x);
    int64_t imm;
    if (!sd || W->ofat != ind || cd->op != IR_ICMP || cd->cc != IRC_ULT
        || (sub ? !(sd->op == IR_SUB && ir_res(f, cd->a) == ir_res(f, sd->a) && ir_res(f, cd->b) == ir_res(f, sd->b))
                : !(sd->op == IR_ADD && ir_res(f, cd->a) == W->ofv))) {
        ir_fail(f, "lowering: the carry lost (xs_adc2)");
        return;
    }
    if (Y == R && X != R) {
        if (sub) {
            xs_scr(W, 11);
            R = 11;
        } else
            t = x, x = y, y = t, t = X, X = Y, Y = t, xd = ir_def(f, x);
    }
    if (X != R) {
        if (X >= XL_IMM && xd && xd->op == IR_CONST && !xd->rel.sym && xd->imm == 0) {
            if (R & 8)
                g(0x41);
            g(0xb8 + (R & 7)); gen_le32(0);         /* mov $0, %r32 */
        } else
            xs_move(W, X, R);
    }
    if (xs_imm32(W, y, ww, &imm)) {
        if (imm == (signed char)imm)
            xs_rr(0, 0x83, 1, ww, sub ? 3 : 2, R), g((int)imm);
        else
            xs_rr(0, 0x81, 1, ww, sub ? 3 : 2, R), gen_le32((int)imm);
    } else if (Y >= 0 && Y < 16)
        xs_rr(0, sub ? 0x19 : 0x11, 1, ww, Y, R);   /* sbb / adc %y, %r */
    else if (Y >= XL_SLOT && Y < XL_IMM)
        xs_rbp(1, sub ? 0x1b : 0x13, ww, R, xs_slotoff(W, Y));
    else {
        int s = R == 10 ? 11 : 10;
        xs_scr(W, s);
        xs_ld(W, y, s);
        xs_rr(0, sub ? 0x19 : 0x11, 1, ww, s, R);
    }
    xs_move(W, R, D);
}

/* IR.3 (irsel): xs_ovf_shape's comparison right after its add or sub
   (xs_addf, xs_subf), the and and xors no code: seto (setno) and movzx in
   the result's register; a branch on it right after jo (ccv) */
static void xs_ovf(XLow *W, IRIns *in)
{
    int s, v[3], D = xs_loc(W, in->dst), R = xs_tmp0(W, D), cc = in->cc == IRC_SLT ? 0 : 1;
    if (!xs_ovf_shape(W->f, in, &s, v) || W->ofv != s || W->ofat != ind) {
        ir_fail(W->f, "lowering: the overflow lost (xs_ovf)");
        return;
    }
    if (R >= 4)
        g(0x40 | (R >> 3));
    g(0x0f); g(0x90 + cc); g(0xc0 + (R & 7));      /* seto / setno */
    xs_rr(0, 0xb60f, 2, 1, R, R);                   /* movzbq %rb, %r */
    xs_move(W, R, D);
    W->ccv = in->dst, W->ccat = ind, W->ccx = cc;
}

/* IR.3 (irsel): a floating value's bits changed in a general register and
   moved back (the front's -x as an xorps of the sign, fabs as btr $63,
   copysign as shifts, and, or): bitcast to f64 (w bits) of a tree of and,
   or, xor with constants and of shl (lshr (p, k), k) (an and with the
   high bits), whose leaves are bitcasts of floating values to w bits,
   made in xmm registers: vandpd, vorpd, vxorpd with 16 bytes of .rodata
   (andpd ... after a move without AVX), no general register. Every inner
   value read once, by the tree; at most one operation of two trees (its
   one side without one is made first, in xmm1). The tree's instructions
   are the block's last ones before the root (nops and constants aside),
   so its leaves' values are still where they were. Not in a function
   with vector code (the bits above w are the first leaf's, not zeros).
   nodes: its values (at most XFB_MAX, the root not among them); 0 when it
   is not one */
#define XFB_MAX 12
enum { XFB_NONE, XFB_LEAF, XFB_KOP, XFB_SHIFT, XFB_BIN };

/* the kind of tree node v (w bits), its operand(s) and the constant mask */
static int xs_fbit_node(IRFunc *f, int v, int w, int *p, int *q, int64_t *k)
{
    IRIns *d = v ? ir_def(f, v) : NULL, *e;
    int64_t c;
    uint64_t m = w == 64 ? ~0ull : 0xffffffffull;
    if (!d || !d->dst || d->t != IRT_I64)
        return XFB_NONE;
    if (d->op == IR_BITCAST && d->w == w && d->a && f->v[ir_res(f, d->a)].t == IRT_F64) {
        *p = ir_res(f, d->a);
        return XFB_LEAF;
    }
    if ((d->op == IR_AND || d->op == IR_OR || d->op == IR_XOR) && d->w >= w) {
        int a = ir_res(f, d->a), b = ir_res(f, d->b);
        if (ir_constv(f, b, &c) || (ir_constv(f, a, &c) && (b = a, 1))) {
            *p = b == ir_res(f, d->b) ? a : ir_res(f, d->b);
            *k = (int64_t)((uint64_t)c & m);
            return XFB_KOP;
        }
        *p = a, *q = b;
        return XFB_BIN;
    }
    if (d->op == IR_SHL && d->w == w && ir_constv(f, d->b, &c) && c > 0 && c < w
        && (e = ir_def(f, ir_res(f, d->a))) && e->op == IR_LSHR && e->w == w && e->dst) {
        int64_t c2;
        if (!ir_constv(f, e->b, &c2) || c2 != c)
            return XFB_NONE;
        *p = ir_res(f, d->a);       /* (the lshr: a node too) */
        *k = (int64_t)((~0ull << c) & m);
        return XFB_SHIFT;
    }
    return XFB_NONE;
}

/* the tree below v (w bits) into nodes; *nbin its operations of two
   trees; 0 when it is not one */
static int xs_fbit_tree(IRFunc *f, int v, int w, const int *uses, int bi, int *nodes, int *nn, int *nbin)
{
    int p = 0, q = 0, kind;
    int64_t k;
    if (*nn >= XFB_MAX || uses[v] != 1 || f->v[v].block != bi)
        return 0;
    kind = xs_fbit_node(f, v, w, &p, &q, &k);
    if (!kind)
        return 0;
    nodes[(*nn)++] = v;
    if (kind == XFB_LEAF)
        return 1;
    if (kind == XFB_SHIFT) {
        /* the lshr is read once, by the shl; its operand the subtree */
        IRIns *e = ir_def(f, p);
        if (*nn >= XFB_MAX || uses[p] != 1 || f->v[p].block != bi)
            return 0;
        nodes[(*nn)++] = p;
        return xs_fbit_tree(f, ir_res(f, e->a), w, uses, bi, nodes, nn, nbin);
    }
    if (kind == XFB_BIN) {
        if (++*nbin > 1)
            return 0;
        return xs_fbit_tree(f, p, w, uses, bi, nodes, nn, nbin) && xs_fbit_tree(f, q, w, uses, bi, nodes, nn, nbin);
    }
    return xs_fbit_tree(f, p, w, uses, bi, nodes, nn, nbin);
}

static int xs_fbit(IRFunc *f, IRIns *in, const int *uses, int *nodes, int *nn)
{
    int bi, j, lo, nbin = 0, k;
    if (!xa_irsel || f->vmode || pecc_state->nosse || in->op != IR_BITCAST || in->t != IRT_F64 || !in->dst
        || (in->w != 32 && in->w != 64) || !in->a)
        return 0;
    bi = f->v[in->dst].block;
    *nn = 0;
    if (!xs_fbit_tree(f, ir_res(f, in->a), in->w, uses, bi, nodes, nn, &nbin))
        return 0;
    /* the block's instructions from the tree's first to the root: the
       tree's (nops and constants aside) */
    lo = f->v[in->dst].idx;
    for (k = 0; k < *nn; k++)
        if (f->v[nodes[k]].idx < lo)
            lo = f->v[nodes[k]].idx;
    for (j = lo; j < f->v[in->dst].idx; j++) {
        IRIns *x = &f->b[bi].ins[j];
        if (x->op == IR_NOP || x->op == IR_CONST)
            continue;
        for (k = 0; k < *nn && nodes[k] != x->dst; k++)
            ;
        if (!x->dst || k == *nn)
            return 0;
    }
    return 1;
}

/* .rodata's 16 bytes q[0], q[1] (xv_const's, each once) */
static Sym *xv_cst_sym(const uint64_t *q, int L);

/* op (54 and, 56 or, 57 xor; pd: 66) of 16 bytes of .rodata (k, 0) and
   xmm S into xmm R: vandpd k(%rip), S, R; without AVX R must be S
   (andpd k(%rip), R: the constant aligned) */
static void xs_fbit_k(int pd, int opc, int R, int S, int64_t k)
{
    uint64_t q[2];
    Sym *sym;
    q[0] = (uint64_t)k, q[1] = 0;
    sym = xv_cst_sym(q, 0);
    if (xa_irvex)
        xe_op(0, pd, 1, 0, opc, R, S, 0, 0, 0);
    else {
        if (pd)
            g(0x66);
        if (R & 8)
            g(0x44);
        g(0x0f);
        g(opc);
    }
    g(0x05 | (R & 7) << 3);
    greloca(cur_text_section, sym, ind, R_X86_64_PC32, -4);
    gen_le32(0);
}

/* the tree's value v in xmm R (0-15): the register it is in (R, or with
   VEX a leaf's own when the reader takes it as an operand: may_leaf) */
static int xs_fbit_emit(XLow *W, int v, int w, int R, int may_leaf)
{
    IRFunc *f = W->f;
    int p = 0, q = 0, kind, pd = w == 64, S;
    int64_t k = 0;
    kind = xs_fbit_node(f, v, w, &p, &q, &k);
    if (kind == XFB_LEAF) {
        int X = xs_loc(W, p);
        if (may_leaf && xa_irvex && XL_ISX(X))
            return X - XL_X;
        if (X != XL_X + R)
            xs_move(W, X, XL_X + R);
        return R;
    }
    if (kind == XFB_SHIFT)
        p = ir_res(f, ir_def(f, p)->a);
    if (kind == XFB_KOP || kind == XFB_SHIFT) {
        int opc = kind == XFB_SHIFT ? 0x54 : ir_def(f, v)->op == IR_AND ? 0x54 : ir_def(f, v)->op == IR_OR ? 0x56 : 0x57;
        S = xs_fbit_emit(W, p, w, R, 1);
        xs_fbit_k(pd, opc, R, S, k);
        return R;
    }
    {
        /* two trees: the one without an operation of two first, in xmm1 */
        int opc = ir_def(f, v)->op == IR_AND ? 0x54 : ir_def(f, v)->op == IR_OR ? 0x56 : 0x57;
        int n1 = 0, n2 = 0, nodes[XFB_MAX], nn = 0;
        int *uses = W->uses;
        xs_fbit_tree(f, q, w, uses, f->v[q].block, nodes, &nn, &n2);
        nn = 0;
        xs_fbit_tree(f, p, w, uses, f->v[p].block, nodes, &nn, &n1);
        if (n2) {
            int t = p;
            p = q, q = t;
        }
        xs_fbit_emit(W, q, w, 1, 0);
        S = xs_fbit_emit(W, p, w, R, 1);
        if (xa_irvex)
            xe_rr(0, pd, 1, 0, opc, R, S, 1);
        else
            xs_rr(pd ? 0x66 : 0, 0x0f | opc << 8, 2, 0, R, 1);
        return R;
    }
}

/* XB_FBIT: xs_fbit's root */
static void xs_fbit_root(XLow *W, IRIns *in)
{
    int D = xs_loc(W, in->dst), R = xs_xres(W, D);
    xs_fbit_emit(W, ir_res(W->f, in->a), in->w, R, 0);
    if (XL_X + R != D)
        xs_move(W, XL_X + R, D);
}

/* IR.3 (irsel): a floating select that is minss, maxss, minsd or maxsd of
   its two values: c ? t : f with c x <o y (or y >o x) is min (t x, f y)
   or max (t y, f x); with c x <=u y (or y >=u x), not y <o x, the two
   ways swapped. minss t, f gives t when t < f and f otherwise, f when
   either is NaN or both are zeros, which is the select exactly (<=o and
   <u are not: their equal or unordered cases go the other way). *t, *f:
   the instruction's first and second operand; the fcmp's width; 0 when
   it is not one */
static int xs_fsel(IRFunc *f, IRIns *in, int *t, int *fo, int *w)
{
    IRIns *c;
    int x, y, tv, fv, cc;
    if (!xa_irsel || pecc_state->nosse || in->op != IR_SELECT || in->t != IRT_F64 || !in->a)
        return 0;
    c = ir_def(f, ir_res(f, in->a));
    if (!c || c->op != IR_FCMP || (c->w != 32 && c->w != 64))
        return 0;
    x = ir_res(f, c->a), y = ir_res(f, c->b), tv = ir_res(f, in->b), fv = ir_res(f, in->c), cc = c->cc;
    if (cc == IRF_OGT || cc == IRF_UGE)
        cc = cc == IRF_OGT ? IRF_OLT : IRF_ULE, x = y, y = ir_res(f, c->a);
    if (cc == IRF_ULE) {
        /* not y <o x: the ways swapped */
        int s = tv;
        tv = fv, fv = s;
        s = x, x = y, y = s;
        cc = IRF_OLT;
    }
    if (cc != IRF_OLT || x == y || !x || !y)
        return 0;
    *w = c->w, *t = tv, *fo = fv;
    if (tv == x && fv == y)
        return XB_FMIN;
    if (tv == y && fv == x)
        return XB_FMAX;
    return 0;
}

/* xs_fsel's select: vminss f, t, r (or minss f, r after t into r), r the
   result's register or xmm0 */
static void xs_fminmax(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int t, fo, w, kind = xs_fsel(f, in, &t, &fo, &w), opc = kind == XB_FMIN ? 0x5d : 0x5f;
    int D = xs_loc(W, in->dst), R = xs_xres(W, D), Fl = xs_loc(W, fo), pp = w == 64 ? 3 : 2;
    IRIns *fd = Fl >= XL_IMM ? ir_def(f, fo) : NULL;
    int fmem = (Fl >= XL_SLOT && Fl < XL_IMM)
        || (fd && fd->op == IR_LOAD && fd->m.kind == IRA_SYM && fd->w >= w && fd->t == IRT_F64);
    if (!XL_ISX(Fl) && !fmem) {
        /* (neither a register nor memory: into xmm15) */
        xs_scr(W, XL_X15);
        xs_move(W, Fl, XL_X15);
        Fl = XL_X15;
    }
    if (xa_irvex) {
        int V = xs_vex_reg(W, t, 1);
        if (XL_ISX(Fl))
            xe_rr(0, pp, 1, 0, opc, R, V, Fl - XL_X);
        else
            xs_vex_op(W, 0, pp, 1, 0, opc, R, V, fo, 0);
    } else {
        int T = xs_loc(W, t);
        if (Fl == XL_X + R && T != Fl)
            R = 0;      /* (f in the result's register: the result in xmm0 first) */
        xs_move(W, T, XL_X + R);
        if (XL_ISX(Fl))
            xs_rr(w == 64 ? 0xf2 : 0xf3, 0x0f | opc << 8, 2, 0, R, Fl - XL_X);
        else if (Fl >= XL_SLOT && Fl < XL_IMM)
            xs_rbp(3, (w == 64 ? 0xf2 : 0xf3) | 0x0f00 | opc << 16, 0, R, xs_slotoff(W, Fl));
        else
            xs_mem(W, fd, w == 64 ? 0xf2 : 0xf3, 0x0f | opc << 8, 2, 0, R, 0, 0);
    }
    xs_move(W, XL_X + R, D);
}

/* xmm15 (no value's register) and [base + disp]: [pre] REX 0f opc (the
   legacy SSE2 form) */
static void xs_x15_mem(int pre, int opc, int base, int disp)
{
    int mod = disp == 0 && (base & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    g(pre);
    g(0x44 | (base >= 8));
    g(0x0f);
    g(opc);
    g(mod << 6 | 7 << 3 | (base & 7));
    if ((base & 7) == 4)
        g(0x24);
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

/* a move of L ? 32 : 16 bytes between xmm15 (ymm15) and [base + disp]
   (st: to the memory): vmovdqu, movdqu without AVX */
static void xs_memv_mv(int L, int st, int base, int disp)
{
    if (vec_isa & ISA_AVX)
        xv_rm(L, 2, 1, 0, st ? 0x7f : 0x6f, 15, base, -1, 1, disp);
    else
        xs_x15_mem(0xf3, st ? 0x7f : 0x6f, base, disp);
}

/* IR.20 (irmemv): copy or memset in of a constant size (xs_memv_on) in
   vector moves through xmm15: 16 bytes at a time, or 32 in ymm15 where
   AVX has them and the size is over 64 bytes (two 16-byte moves for each
   32 cost what one ymm move and vzeroupper at the end cost on Skylake), or
   the function keeps 256-bit values anyway; the last piece overlapping the
   one before (gcc's: the bytes moved twice the same). A memset's byte in
   every lane: vpxor for 0, else broadcast from a scratch register. After
   ymm moves vzeroupper, unless the function keeps 256-bit values (their
   upper halves). The addresses where they are in general registers, else
   in r11 and r10. 0 when in is not such (rep movs then) */
static int xs_memv(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int64_t sz, c = 0, off;
    int avx = (vec_isa & ISA_AVX) != 0, keep256 = f->vmode && !xs_v128, ymm, w, D, S = -1, set;
    if (!xs_memv_on(f, in))
        return 0;
    sz = ir_mem_size(f, in);
    set = in->op == IR_MEMSET;
    xs_scr(W, XL_X15);  /* (xmm15: no value's here, where the allocator may give it one) */
    if (set)
        ir_constv(f, in->b, &c);
    c &= 0xff;
    ymm = avx && (sz > 64 || (keep256 && sz >= 32));
    if (set && c && !(vec_isa & ISA_AVX2))
        ymm = 0;    /* (the byte in 32: vpbroadcastd) */
    D = xs_loc(W, ir_res(f, in->a));
    if (!set)
        S = xs_loc(W, ir_res(f, in->b));
    if (!(D >= 0 && D < 16)) {
        int t = S == 11 ? 10 : 11;
        xs_scr(W, t);
        xs_ld(W, in->a, t);
        D = t;
    }
    if (!set && !(S >= 0 && S < 16)) {
        int t = D == 10 ? 11 : 10;
        xs_scr(W, t);
        xs_ld(W, in->b, t);
        S = t;
    }
    if (set) {
        if (!c) {
            if (avx)
                xe_rr(0, 1, 1, 0, 0xef, 15, 15, 15);            /* vpxor %xmm15, %xmm15, %xmm15 */
            else {
                g(0x66); g(0x45); g(0x0f); g(0xef); g(0xff);    /* pxor %xmm15, %xmm15 */
            }
        } else {
            int t = D == 10 ? 11 : 10;
            xs_scr(W, t);
            if (t >= 8)
                g(0x41);
            g(0xb8 + (t & 7));
            gen_le32((int)(c * 0x01010101u));                   /* mov $c x 4, %t */
            if (avx) {
                xe_rr(0, 1, 1, 0, 0x6e, 15, -1, t);             /* vmovd %t, %xmm15 */
                if (vec_isa & ISA_AVX2)
                    xe_rr(ymm, 1, 2, 0, 0x58, 15, -1, 15);      /* vpbroadcastd */
                else {
                    xe_rr(0, 1, 1, 0, 0x70, 15, -1, 15);        /* vpshufd $0 */
                    g(0);
                }
            } else {
                g(0x66); g(0x44 | (t >= 8)); g(0x0f); g(0x6e); g(0xf8 | (t & 7)); /* movd %t, %xmm15 */
                g(0x66); g(0x45); g(0x0f); g(0x70); g(0xff); g(0);           /* pshufd $0 */
            }
        }
    }
    w = ymm ? 32 : 16;
    for (off = 0; off + w <= sz; off += w) {
        if (!set)
            xs_memv_mv(ymm, 0, S, (int)off);
        xs_memv_mv(ymm, 1, D, (int)off);
    }
    if (off < sz) {
        /* the rest: one piece ending at the end */
        int L = ymm && sz - off > 16, p = L ? 32 : 16;
        if (!set)
            xs_memv_mv(L, 0, S, (int)(sz - p));
        xs_memv_mv(L, 1, D, (int)(sz - p));
    }
    if (ymm && !keep256) {
        g(0xc5); g(0xf8); g(0x77);                              /* vzeroupper */
    }
    return 1;
}

static void xs_ins(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    int w = in->w, ww = w == 64, k;
    int a = ir_res(f, in->a), b = ir_res(f, in->b), c = ir_res(f, in->c);
    /* (xmm0 and xmm1, which a value may have: the code that takes one as
       a temporary tells xs_scr; that of a vector loop, of xs_fminmax and
       of xs_fbit's trees uses them as it likes) */
    if (in->op == IR_VLOOP
        || (W->bmi && in->dst && (W->bmi[in->dst] == XB_FMIN || W->bmi[in->dst] == XB_FMAX
                                  || W->bmi[in->dst] == XB_FBIT))
        || (W->sfuse && in->dst && W->sfuse[in->dst] == 4))
        xs_scr(W, XL_X), xs_scr(W, XL_X + 1);
    if (xa_irvex && (in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV
                     || in->op == IR_FSQRT || in->op == IR_FCVT || in->op == IR_FROUND
                     || in->op == IR_SITOF || in->op == IR_FTOSI)
        && xs_vex_fp(W, in))
        return;
    switch (in->op) {
    case IR_NOP: case IR_UNDEF: case IR_CALLRES: case IR_LINE:
        return;
    case IR_ENTRY:
        return; /* (moved from their registers at the start: ir_function) */
    case IR_CONST:
        return; /* made where it is needed (XL_IMM: xs_move) */
    case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
    case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
        if (in->op == IR_XOR && W->sfuse && in->dst && W->sfuse[in->dst] == 3)
            return; /* (andn: the next and reads its operand) */
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 4)
            return; /* (blsr, blsmsk, bzhi: made by the and or xor that reads it) */
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_MULX) {
            /* a * b and the umulh of a and b next: one mulx */
            IRIns *y = xs_next_ins(f, f->v[in->dst].block, f->v[in->dst].idx);
            xs_mulx(W, a, b, in->dst, y->dst);
            return;
        }
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_ADDF) {
            xs_addf(W, in);
            return;
        }
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_ADC) {
            xs_adc(W, in);
            return;
        }
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_MOVBE16) {
            xs_movbe16(W, in);
            return;
        }
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 6)
            return; /* (a 16-bit movbe store: xs_movbe16) */
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_SUBF) {
            xs_subf(W, in);
            return;
        }
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_ADC2) {
            xs_adc2(W, in);
            return;
        }
        if (W->bmi && in->dst && W->bmi[in->dst]) {
            xs_bmi_emit(W, in);
            return;
        }
        if (W->mfuse && in->dst && W->mfuse[in->dst] == 2)
            return; /* (made on the memory at the load: xs_mfuse_emit) */
        if (in->op == IR_AND && W->sfuse && ((b && W->sfuse[b] == 3) || (a && W->sfuse[a] == 3))) {
            /* IR.3: andn: ~x & o, x the not's operand (still in its
               place: the not was the instruction before) */
            int nt = b && W->sfuse[b] == 3 ? b : a, o = nt == b ? a : b;
            IRIns *nd = ir_def(f, nt);
            int x = ir_res(f, nd->op == IR_XOR && xs_imm_ones(f, nd->a, nd->w) ? nd->b : nd->a), X = xs_loc(W, x), O = xs_loc(W, o), D = xs_loc(W, in->dst), R;
            if (!(X >= 0 && X < 16)) {
                xs_ld(W, x, 0);
                X = 0;
            }
            if (!(O >= 0 && O < 16) && !(O >= XL_SLOT && O < XL_IMM)) {
                /* (x's life ended at the not: not its register) */
                int s = X == 1 ? 2 : 1;
                xs_ld(W, o, s);
                O = s;
            }
            R = D >= 0 && D < 16 ? D : (xs_scr(W, 0), 0);
            if (O < 16)
                xe_rr(0, 0, 2, ww, 0xf2, R, X, O);                 /* andn %o, %x, %r */
            else {
                xv_vex(0, 0, 2, ww, R, X, 0, 0);
                g(0xf2);
                g(0x85 | (R & 7) << 3);
                gen_le32(xs_slotoff(W, O));
            }
            xs_move(W, R, D);
            return;
        }
        if (w >= 32 && xs_binop(W, in, a, b))
            return;
        xs_ld(W, a, 0);
        xs_ld(W, b, 1);
        xs_iop(in->op, w);
        xs_zext(w);
        xs_st(W, 0, in->dst);
        return;
    case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM: {
        int sgn = in->op == IR_SDIV || in->op == IR_SREM;
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 4)
            return; /* (the division before made it: XB_DIVREM) */
        xs_scr(W, 0), xs_scr(W, 2); /* (the quotient and remainder) */
        xs_ld(W, a, 0);
        xs_ld(W, b, 1);
        if (sgn) {
            if (ww) { g(0x48); }
            g(0x99); /* cltd / cqto */
        } else
            xs_rr(0, 0x31, 1, 0, 2, 2); /* xor %edx, %edx */
        xs_rr(0, 0xf7, 1, ww, sgn ? 7 : 6, 1);
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_DIVREM) {
            /* the other half too, for the instruction after */
            IRIns *y = xs_next_ins(f, f->v[in->dst].block, f->v[in->dst].idx);
            XMov m[2];
            m[0].s = in->op == IR_SDIV || in->op == IR_UDIV ? 0 : 2, m[0].d = xs_loc(W, in->dst);
            m[1].s = m[0].s ^ 2, m[1].d = xs_loc(W, y->dst);
            xs_pmove(W, m, 2);
            return;
        }
        xs_st(W, in->op == IR_SDIV || in->op == IR_UDIV ? 0 : 2, in->dst);
        return;
    }
    case IR_NEG: case IR_NOT:
        if (W->sfuse && in->dst && (W->sfuse[in->dst] == 3 || W->sfuse[in->dst] == 4))
            return; /* (andn, blsi: the and reads its operand) */
        xs_ld(W, a, 0);
        xs_rr(w == 16 ? 0x66 : 0, w == 8 ? 0xf6 : 0xf7, 1, ww, in->op == IR_NEG ? 3 : 2, 0);
        xs_zext(w);
        xs_st(W, 0, in->dst);
        return;
    case IR_BSWAP: {
        /* in the result's register when it has one */
        int D = xs_loc(W, in->dst);
        if (W->sfuse && W->sfuse[in->dst] == 2)
            return; /* (movbe: the store swaps) */
        if (W->sfuse && W->sfuse[in->dst] == 4)
            return; /* (a 16-bit movbe: xs_movbe16) */
        if (W->sfuse && a && W->sfuse[a] == 1) {
            int R = xs_tmp0(W, D);
            xs_mem(W, ir_def(f, a), 0, 0xf0380f, 3, w == 64, R, 0, 0);  /* movbe m, %r */
            xs_move(W, R, D);
            return;
        }
        if (D >= 0 && D < 16 && (w == 32 || w == 64)) {
            xs_move(W, xs_loc(W, a), D);
            if (ww || D >= 8)
                g(0x40 | (ww ? 8 : 0) | (D >= 8 ? 1 : 0));
            g(0x0f); g(0xc8 + (D & 7));
            return;
        }
    }
        xs_ld(W, a, 0);
        if (ww) g(0x48);
        g(0x0f); g(0xc8);
        xs_st(W, 0, in->dst);
        return;
    case IR_UMULH: {
        /* mul: one operand in rax, the other where it is (a register but
           rax or rdx; else rcx), the high half in rdx (commutative) */
        int A = xs_loc(W, a), B = xs_loc(W, b), m;
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 4)
            return; /* (the mul before made it: xs_mulx) */
        if (xa_irsel && (vec_isa & ISA_BMI2)) {
            xs_mulx(W, a, b, 0, in->dst);
            return;
        }
        xs_scr(W, 0), xs_scr(W, 2);
        if (A >= 0 && A < 16 && A != 0 && A != 2) {
            xs_ld(W, b, 0);
            m = A;
        } else if (B >= 0 && B < 16 && B != 0 && B != 2) {
            xs_ld(W, a, 0);
            m = B;
        } else {
            xs_ld(W, b, 1);
            xs_ld(W, a, 0);
            m = 1;
        }
        xs_rr(0, 0xf7, 1, 1, 4, m);     /* mul %m */
        xs_st(W, 2, in->dst);
        return;
    }
    case IR_PREFETCH: {
        /* prefetchnta, t0, t1, t2 (imm the /digit): 0f 18 /h of the
           address in its register (else r11; rax without irsel) */
        int A = xs_loc(W, a), h = (int)in->imm & 3;
        if (!xa_irsel || !(A >= 0 && A < 16)) {
            A = xa_irsel ? 11 : 0;
            xs_ld(W, a, A);
        }
        if (A & 8)
            g(0x41);
        g(0x0f); g(0x18);
        if ((A & 7) == 4) {
            g(h << 3 | 4); g(0x24);             /* (%rsp), (%r12): a SIB */
        } else if ((A & 7) == 5) {
            g(0x40 | h << 3 | 5); g(0);         /* 0(%rbp), 0(%r13) */
        } else
            g(h << 3 | (A & 7));
        return;
    }
    case IR_BZHI: case IR_BEXTR: case IR_PDEP: case IR_PEXT: {
        /* bzhi, bextr: VEX.0f38 f5, f7, reg the result, rm a, vvvv b;
           pdep, pext: VEX.f2/f3.0f38 f5, vvvv a, rm b. The operands from
           their registers (else r10 for vvvv's, r11 for rm's), the result
           in its register (else rax, stored) */
        int pd = in->op == IR_PDEP || in->op == IR_PEXT;
        int pp = in->op == IR_PDEP ? 3 : in->op == IR_PEXT ? 2 : 0, opc = in->op == IR_BEXTR ? 0xf7 : 0xf5;
        int vv = pd ? a : b, rv = pd ? b : a, R, V, M;
        if (xa_irsel) {
            int D = xs_loc(W, in->dst);
            R = xs_tmp0(W, D);
            V = xs_loc(W, vv), M = xs_loc(W, rv);
            if (!(V >= 0 && V < 16)) {
                xs_ld(W, vv, 10);
                V = 10;
            }
            if (!(M >= 0 && M < 16)) {
                xs_ld(W, rv, 11);
                M = 11;
            }
            xe_rr(0, pp, 2, ww, opc, R, V, M);
            xs_move(W, R, D);
            return;
        }
        xs_ld(W, vv, 0);
        xs_ld(W, rv, 1);
        xe_rr(0, pp, 2, ww, opc, 0, 0, 1);
        xs_st(W, 0, in->dst);
        return;
    }
    case IR_CRC32: {
        /* crc32 %b, %r: f2 [66] [REX] 0f 38 f0 (a byte's) or f1, reg the crc.
           The crc moved into the result's register when that is one and
           not the value's (else rax, a temporary), the value from its
           register; a value in memory or a constant goes through rcx
           (rdx when the result is rcx's) after the crc is in its place,
           a value in rax when rax is the temporary through rcx before it
           (rdx when the crc is in rcx). Each temporary is told to xs_scr:
           under -fopt-irregs a value may live in rax, rcx or rdx */
        int bits = (int)in->imm, B = 1, R = 0, rex;
        if (xa_irsel) {
            int A = xs_loc(W, a), D = xs_loc(W, in->dst);
            B = xs_loc(W, b);
            R = D >= 0 && D < 16 && D != B ? D : xs_tmp0(W, -1);
            if (!(B >= 0 && B < 16)) {
                xs_move(W, A, R);
                B = R == 1 ? 2 : 1;
                xs_ld(W, b, B);
            } else if (B == R) {
                B = A == 1 ? 2 : 1;
                xs_ld(W, b, B);
                xs_move(W, A, R);
            } else
                xs_move(W, A, R);
        } else {
            xs_ld(W, a, 0);
            xs_ld(W, b, 1);
        }
        rex = 0x40 | (bits == 64 ? 8 : 0) | ((R & 8) ? 4 : 0) | ((B & 8) ? 1 : 0);
        if (bits == 16)
            g(0x66);
        g(0xf2);
        if (rex != 0x40 || (bits == 8 && B >= 4))
            g(rex);
        g(0x0f); g(0x38); g(bits == 8 ? 0xf0 : 0xf1);
        g(0xc0 | (R & 7) << 3 | (B & 7));
        if (xa_irsel)
            xs_move(W, R, xs_loc(W, in->dst));
        else
            xs_st(W, 0, in->dst);
        return;
    }
    case IR_POPCNT: case IR_LZCNT: case IR_TZCNT:
        if (xa_irsel) {
            /* from the operand's register into the result's (rax and rcx
               when either is in memory) */
            int A = xs_loc(W, a), D = xs_loc(W, in->dst), R = xs_tmp0(W, D);
            if (!(A >= 0 && A < 16)) {
                xs_ld(W, a, 1);
                A = 1;
            }
            xs_rr(0xf3, in->op == IR_POPCNT ? 0xb80f : in->op == IR_LZCNT ? 0xbd0f : 0xbc0f, 2, ww, R, A);
            xs_move(W, R, D);
            return;
        }
        xs_ld(W, a, 1);
        xs_rr(0xf3, in->op == IR_POPCNT ? 0xb80f : in->op == IR_LZCNT ? 0xbd0f : 0xbc0f, 2, ww, 0, 1);
        xs_st(W, 0, in->dst);
        return;
    case IR_SEXT: case IR_ZEXT: {
        /* from a's register or slot into the result's register (REX.W
           throughout: %sil and %dil as byte sources, the upper half
           zeroed or filled as the value is) */
        int D = xs_loc(W, in->dst), A, R = xs_tmp0(W, D);
        int sx = in->op == IR_SEXT;
        unsigned opc = w == 32 ? (sx ? 0x63 : 0x8b) : w == 8 ? (sx ? 0xbe0f : 0xb60f)
                                                               : (sx ? 0xbf0f : 0xb70f);
        int olen = w == 32 ? 1 : 2, rw = !(w == 32 && !sx);
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 4)
            return; /* (a 16-bit movbe store's value: xs_movbe16) */
        if (W->efuse && a && W->efuse[a]) {
            /* (the load before it extended it as it read it: a move) */
            xs_move(W, xs_loc(W, a), D);
            return;
        }
        A = xs_loc(W, a);
        if (w == 64) {
            xs_move(W, A, D);
            return;
        }
        if (A >= XL_SLOT && A < XL_IMM)
            xs_rbp(olen, opc, rw, R, xs_slotoff(W, A));
        else {
            int S = A >= 0 && A < 16 ? A : 0;
            if (S == 0 && A != 0)
                xs_ld(W, a, 0);
            if (w == 32 && !sx)
                xs_rr(0, 0x89, 1, 0, S, R);        /* mov %s32, %r32 */
            else
                xs_rr(0, opc, olen, rw, R, S);
        }
        xs_move(W, R, D);
        return;
    }
    case IR_INSERT:
        xs_scr(W, 0), xs_scr(W, 1);
        xs_ld(W, a, 0);
        xs_ld(W, b, 1);
        if (w == 32) {
            /* rax = (rax & ~0xffffffff) | (rcx & 0xffffffff) */
            xs_rr(0, 0xc1, 1, 1, 5, 0); g(32);      /* shr $32, %rax */
            xs_rr(0, 0xc1, 1, 1, 4, 0); g(32);      /* shl $32, %rax */
            xs_rr(0, 0x89, 1, 0, 1, 1);             /* mov %ecx, %ecx */
            xs_rr(0, 0x09, 1, 1, 1, 0);             /* or %rcx, %rax */
        } else if (w == 16)
            xs_rr(0x66, 0x89, 1, 0, 1, 0);          /* mov %cx, %ax */
        else
            xs_rr(0, 0x88, 1, 0, 1, 0);             /* mov %cl, %al */
        xs_st(W, 0, in->dst);
        return;
    case IR_ICMP:
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_OVF) {
            xs_ovf(W, in);
            return;
        }
        if (W->seluses && W->seluses[in->dst] && W->seluses[in->dst] == W->uses[in->dst])
            return; /* only selects read it: they compare themselves */
        if (W->sfuse && W->sfuse[in->dst] == 4)
            return; /* (the carry the next adc reads: xs_adc) */
        if (w >= 32) {
            /* cmp in place, setcc into the result's register */
            int D = xs_loc(W, in->dst), R = xs_tmp0(W, D);
            xs_cmp(W, in);
            if (R >= 4)
                g(0x40 | (R >> 3));                 /* %sil.. %r15b */
            g(0x0f); g(0x90 + xs_icc[in->cc]); g(0xc0 + (R & 7));
            xs_rr(0, 0xb60f, 2, 1, R, R);           /* movzbq %rb, %r */
            xs_move(W, R, D);
            /* (setcc, movzx and mov change no flag: the condition is still there) */
            if (xa_irsel)
                W->ccv = in->dst, W->ccat = ind, W->ccx = xs_icc[in->cc];
            return;
        }
        xs_ld(W, a, 0);
        xs_ld(W, b, 1);
        xs_rr(w == 16 ? 0x66 : 0, w == 8 ? 0x38 : 0x39, 1, ww, 1, 0); /* cmp %rcx, %rax */
        xs_setcc(xs_icc[in->cc]);
        xs_st(W, 0, in->dst);
        return;
    case IR_SELECT:
        if (W->bmi && in->dst && (W->bmi[in->dst] == XB_FMIN || W->bmi[in->dst] == XB_FMAX)) {
            xs_fminmax(W, in);
            return;
        }
        if ((xs_sel_icmp(f, in) || xs_sel_plain(W, in, a)) && (in->t == IRT_F64 || in->t == IRT_I64)) {
            /* its comparison made here: b and c in general registers
               first (a constant's xor would change the flags), cmp, then
               the result c, b moved over it on the condition (or the
               other way when the result's register holds b). A condition
               that is a value in a register or a slot (a _Bool kept, a
               parameter) the same way, its test for the cmp */
            IRIns *ci = xs_sel_icmp(f, in);
            int D = xs_loc(W, in->dst), B = xs_loc(W, b), C = xs_loc(W, c), A = xs_loc(W, a);
            int R = xs_tmp0(W, D), cc = ci ? xs_icc[ci->cc] : 5, sb = B, sc = C;
            if (!(B >= 0 && B < 16)) {
                xs_scr(W, 10);
                xs_move(W, B, 10);
                sb = 10;
            }
            if (!(C >= 0 && C < 16)) {
                xs_scr(W, 11);
                xs_move(W, C, 11);
                sc = 11;
            }
            if (ci)
                xs_cmp(W, ci);
            else if (A < 16)
                xs_rr(0, 0x85, 1, 1, A, A);             /* test %a, %a */
            else {
                xs_rbp(1, 0x83, 1, 7, xs_slotoff(W, A)); /* cmpq $0, slot */
                g(0);
            }
            if (sb == R && sc != R)
                xs_rr(0, 0x0f | ((0x40 + (cc ^ 1)) << 8), 2, ww, R, sc);  /* cmov!cc %c, %r */
            else {
                if (sc != R)
                    xs_rr(0, 0x89, 1, ww, sc, R);   /* mov %c, %r (no flags) */
                if (sb != sc)
                    xs_rr(0, 0x0f | ((0x40 + cc) << 8), 2, ww, R, sb); /* cmovcc %b, %r */
                else if (!ww)
                    xs_rr(0, 0x89, 1, 0, R, R);     /* (32 bits: zero-extended) */
            }
            xs_move(W, R, D);
            return;
        }
        if (in->t == IRT_F64 || in->t == IRT_I64) {
            xs_ld(W, b, 0);         /* a ? b : c */
            xs_ld(W, c, 1);
            xs_ld(W, a, 2);
            xs_rr(0, 0x85, 1, 1, 2, 2);             /* test %rdx, %rdx */
            xs_rr(0, 0x440f, 2, 1, 0, 1);           /* cmove %rcx, %rax */
            if (w == 32)
                xs_rr(0, 0x89, 1, 0, 0, 0);
            xs_st(W, 0, in->dst);
        }
        return;
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: {
        int o = in->op == IR_FADD ? 0x58 : in->op == IR_FSUB ? 0x5c : in->op == IR_FMUL ? 0x59 : 0x5e;
        int D = xs_loc(W, in->dst), A = xs_loc(W, a), B = xs_loc(W, b);
        int pre = w == 64 ? 0xf2 : 0xf3;
        if (XL_ISX(D) && B == D && a != b && (in->op == IR_FADD || in->op == IR_FMUL)) {
            /* d is b's register: the other way (a 32-bit operation's upper
               half is the first operand's: only with 64 bits); the values
               with their places, as a load folded below is b's (it was a's
               load the other way: x * c read x twice, pgen's doubles at
               x86-64 and -v2, PECC-RELIABILITY.md CR6) */
            if (w == 64) {
                int t = A; A = B; B = t;
                t = a; a = b; b = t;
            }
        }
        if (XL_ISX(D) && !(B == D && a != b)) {
            /* in the result's register: movq a, d; op b, d */
            xs_move(W, A, D);
            if (XL_ISX(B))
                xs_sse_rr(pre, o, 0, D - XL_X, D - XL_X, B - XL_X);
            else if (B >= XL_SLOT && B < XL_IMM)
                xs_sse_rbp(pre, o, 0, D - XL_X, D - XL_X, xs_slotoff(W, B));
            else if (B >= XL_IMM && ir_def(f, b) && ir_def(f, b)->op == IR_LOAD && ir_def(f, b)->w == w)
                xs_sse_mem(W, ir_def(f, b), pre, o, 0, D - XL_X, D - XL_X);
            else {
                xs_scr(W, XL_X + 1);
                xs_move(W, B, XL_X + 1);
                xs_sse_rr(pre, o, 0, D - XL_X, D - XL_X, 1);
            }
            return;
        }
        xs_ldx(W, a, 0);
        xs_ldx(W, b, 1);
        xs_sse_rr(pre, o, 0, 0, 0, 1);
        xs_stx(W, 0, in->dst);
        return;
    }
    case IR_FSQRT:
        if (c)
            xs_ldx(W, c, 0);
        else
            xs_scr(W, XL_X), xs_sse_rr(0, 0x57, 0, 0, 0, 0); /* xorps %xmm0, %xmm0 */
        xs_ldx(W, a, 1);
        xs_sse_rr(w == 64 ? 0xf2 : 0xf3, 0x51, 0, 0, 0, 1);
        xs_stx(W, 0, in->dst);
        return;
    case IR_FROUND:
        if (c)
            xs_ldx(W, c, 0);
        else
            xs_scr(W, XL_X), xs_sse_rr(0, 0x57, 0, 0, 0, 0);
        xs_ldx(W, a, 1);
        if (xa_irvex)
            xe_rr(0, 1, 3, 0, w == 64 ? 0x0b : 0x0a, 0, 0, 1);  /* vroundsd/ss */
        else
            xs_rr(0x66, 0x3a0f | ((w == 64 ? 0x0b : 0x0a) << 16), 3, 0, 0, 1);
        g((int)in->imm);
        xs_stx(W, 0, in->dst);
        return;
    case IR_FCMP: {
        int p = in->cc, cc;
        if (W->sfuse && W->sfuse[in->dst] == 4)
            return; /* (minss or maxss: the select reads its operands, xs_fminmax) */
        cc = xs_fcmp(W, in);
        if (p == IRF_OEQ || p == IRF_UNE) {
            xs_scr(W, 1);
            /* oeq: ZF and not PF; une: not ZF or PF */
            g(0x0f); g(p == IRF_OEQ ? 0x94 : 0x95); g(0xc0);  /* sete/setne %al */
            g(0x0f); g(p == IRF_OEQ ? 0x9b : 0x9a); g(0xc1);  /* setnp/setp %cl */
            if (p == IRF_OEQ) { g(0x20); g(0xc8); } else { g(0x08); g(0xc8); } /* and/or %cl, %al */
            xs_zext(8);
        } else
            xs_setcc(cc);
        xs_st(W, 0, in->dst);
        return;
    }
    case IR_BITCAST: {
        /* movd / movq straight between the places (32 bits zero-extended) */
        int D, S;
        if (W->sfuse && in->dst && W->sfuse[in->dst] == 4)
            return; /* (a leaf of xs_fbit's tree) */
        if (W->bmi && in->dst && W->bmi[in->dst] == XB_FBIT) {
            xs_fbit_root(W, in);
            return;
        }
        D = xs_loc(W, in->dst), S = xs_loc(W, a);
        if (in->t == IRT_I64 && (S >= XL_X && S < XL_IMM)) {
            int R = xs_tmp0(W, D);
            if (S < XL_SLOT)
                xs_sse_rr(0x66, 0x7e, w == 64, S - XL_X, -1, R);  /* movd/movq %xmm, %r */
            else
                xs_rbp(1, 0x8b, w == 64, R, xs_slotoff(W, S));
            xs_move(W, R, D);
            return;
        }
        if (in->t == IRT_F64 && S >= 0 && (S < 16 || (S >= XL_SLOT && S < XL_IMM))) {
            int X = xs_xres(W, D);
            if (f->vmode || xa_irvex) {
                /* IR.15: vmovd/vmovq, zero above (a vector may read it) */
                if (S < 16)
                    xe_rr(0, 1, 1, w == 64, 0x6e, X, -1, S);
                else if (w == 64)
                    xs_vrbp(0, 2, 1, 0, 0x7e, X, xs_slotoff(W, S));
                else
                    xs_vrbp(0, 1, 1, 0, 0x6e, X, xs_slotoff(W, S));
            } else if (S < 16)
                xs_rr(0x66, 0x6e0f, 2, w == 64, X, S);       /* movd/movq %r, %xmm */
            else if (w == 64)
                xs_rbp(3, 0x7e0ff3, 0, X, xs_slotoff(W, S));
            else
                xs_rbp(3, 0x6e0f66, 0, X, xs_slotoff(W, S));
            xs_move(W, XL_X + X, D);
            return;
        }
    }
        if (in->t == IRT_I64) {
            xs_ldx(W, a, 0);
            /* movq %xmm0, %rax */
            xs_sse_rr(0x66, 0x7e, 1, 0, -1, 0);
            if (w == 32)
                xs_rr(0, 0x89, 1, 0, 0, 0);
            xs_st(W, 0, in->dst);
        } else {
            xs_ld(W, a, 0);
            if (w == 32)
                xs_rr(0, 0x89, 1, 0, 0, 0);
            if (f->vmode || xa_irvex)
                xe_rr(0, 1, 1, 1, 0x6e, 0, -1, 0);  /* vmovq %rax, %xmm0 (IR.15) */
            else
                xs_rr(0x66, 0x6e0f, 2, 1, 0, 0);   /* movq %rax, %xmm0 */
            xs_stx(W, 0, in->dst);
        }
        return;
    case IR_SITOF:
        if (c)
            xs_ldx(W, c, 0);
        else
            xs_scr(W, XL_X), xs_sse_rr(0, 0x57, 0, 0, 0, 0);
        xs_ld(W, a, 0);
        xs_sse_rr(in->imm == 64 ? 0xf2 : 0xf3, 0x2a, w == 64, 0, 0, 0);
        xs_stx(W, 0, in->dst);
        return;
    case IR_FTOSI:
        xs_ldx(W, a, 0);
        xs_sse_rr(w == 64 ? 0xf2 : 0xf3, in->cc ? 0x2d : 0x2c, in->imm == 64, 0, -1, 0);
        xs_st(W, 0, in->dst);
        return;
    case IR_FCVT:
        if (c)
            xs_ldx(W, c, 0);
        else
            xs_scr(W, XL_X), xs_sse_rr(0, 0x57, 0, 0, 0, 0);
        xs_ldx(W, a, 1);
        xs_sse_rr(w == 64 ? 0xf2 : 0xf3, 0x5a, 0, 0, 0, 1);
        xs_stx(W, 0, in->dst);
        return;
    case IR_LOAD: {
        /* straight into the value's register when it has one */
        int D = xs_loc(W, in->dst);
        if (W->sfuse && W->sfuse[in->dst] == 1)
            return; /* (movbe: the byte swap reads it) */
        if (W->mfuse && W->mfuse[in->dst] == 1) {
            xs_mfuse_emit(W, in, W->mop[in->dst]);
            return;
        }
        if (W->efuse && W->efuse[in->dst] && D >= XL_IMM)
            W->efuse[in->dst] = 0; /* (made where it is needed: the extension as usual) */
        if (W->efuse && W->efuse[in->dst]) {
            /* extended as it is read (movsx, movzx, mov) into its own place,
               here, where its address's values still live: the extension
               after it, its one reader, is then a move. (Read at the
               extension, the address's registers may be another value's
               already: their lives end at the load) */
            int sx = W->efuse[in->dst] == 2, R = xs_tmp0(W, D);
            unsigned opc = w == 32 ? (sx ? 0x63 : 0x8b) : w == 8 ? (sx ? 0xbe0f : 0xb60f)
                                                                 : (sx ? 0xbf0f : 0xb70f);
            xs_mem(W, in, 0, opc, w == 32 ? 1 : 2, sx, R, 0, 0);
            xs_move(W, R, D);
            return;
        }
        if (D >= XL_IMM)
            return; /* made where it is needed (xs_remat) */
        if (W->vfuse && W->vfuse[in->dst])
            return; /* (its reader's memory operand: xv_vop) */
        if (in->t == IRT_V || ((f->vmode || xa_irvex) && in->t == IRT_F64 && (w == 64 || w == 32))) {
            /* IR.15: vmovdqu, or vmovq / vmovd (zero above) */
            int x = xs_xres(W, D);
            if (in->t == IRT_V)
                xs_vmem(W, in, w >> 8, 2, 1, 0, 0x6f, x, -1, 0);
            else if (w == 64)
                xs_vmem(W, in, 0, 2, 1, 0, 0x7e, x, -1, 0);
            else
                xs_vmem(W, in, 0, 1, 1, 0, 0x6e, x, -1, 0);
            xs_move(W, XL_X + x, D);
            return;
        }
        if (in->t == IRT_F64) {
            int x = xs_xres(W, D);
            if (w == 64)
                xs_mem(W, in, 0xf3, 0x7e0f, 2, 0, x, 0, 0);   /* movq m, %xmm */
            else
                xs_mem(W, in, 0x66, 0x6e0f, 2, 0, x, 0, 0);   /* movd m, %xmm */
            xs_move(W, XL_X + x, D);
        } else {
            int r = xs_tmp0(W, D);
            if (w == 64)
                xs_mem(W, in, 0, 0x8b, 1, 1, r, 0, 0);
            else if (w == 32)
                xs_mem(W, in, 0, 0x8b, 1, 0, r, 0, 0);
            else
                xs_mem(W, in, 0, w == 8 ? 0xb60f : 0xb70f, 2, 0, r, 0, 0);
            xs_move(W, r, D);
        }
        return;
    }
    case IR_STORE: {
        /* from the value's register when it has one */
        int A = xs_loc(W, a);
        if (W->mfuse && a && W->mfuse[a] == 2)
            return; /* (made on the memory at the load: xs_mfuse_emit) */
        if (W->sfuse && a && W->sfuse[a] == 6) {
            xs_movbe16(W, in);
            return;
        }
        if (W->sfuse && a && W->sfuse[a] == 2) {
            int x = ir_res(f, ir_def(f, a)->a), X = xs_loc(W, x);
            if (!(X >= 0 && X < 16)) {
                xs_ld(W, x, 0);
                X = 0;
            } else if (X == 10 || X == 11) {
                /* (its life ended at the byte swap: the address's r10 or
                   r11 may be its register) */
                xs_scr(W, 0);
                xs_move(W, X, 0);
                X = 0;
            }
            xs_mem(W, in, 0, 0xf1380f, 3, w == 64, X, 0, 0);    /* movbe %r, m */
            return;
        }
        if (w > 64) {
            /* IR.15: vmovdqu */
            int x = XL_ISX(A) ? A - XL_X : 0;
            if (!XL_ISX(A)) {
                xs_scr(W, XL_X);
                xs_move(W, A, XL_X);
            }
            xs_vmem(W, in, w >> 8, 2, 1, 0, 0x7f, x, -1, 0);
            return;
        }
        if (f->v[a].t == IRT_F64 || f->v[a].t == IRT_V) {
            int x = XL_ISX(A) ? A - XL_X : 0;
            if (!x)
                xs_ldx(W, a, 0);
            if (w == 64)
                xs_sse_mem(W, in, 0x66, 0xd6, 0, x, -1);      /* movq %xmm, m */
            else
                xs_sse_mem(W, in, 0x66, 0x7e, 0, x, -1);      /* movd %xmm, m */
        } else {
            int r = A >= 0 && A < 16 ? A : 0;
            IRIns *c = A >= XL_IMM ? ir_def(f, A - XL_IMM) : NULL;
            if (xa_irsel && c && c->op == IR_CONST && (w < 64 || c->imm == (int32_t)c->imm)) {
                /* IR.12: a constant stored as the instruction's immediate
                   (a JSValue's tag: xor %eax,%eax; mov %rax,8(%rbx) one
                   instruction) */
                int64_t v = c->imm;
                if (w == 8) {
                    xs_mem(W, in, 0, 0xc6, 1, 0, 0, 1, 0);          /* movb $v, m */
                    g((int)v & 0xff);
                } else if (w == 16) {
                    xs_mem(W, in, 0x66, 0xc7, 1, 0, 0, 2, 0);       /* movw $v, m */
                    g((int)v & 0xff);
                    g((int)(v >> 8) & 0xff);
                } else {
                    xs_mem(W, in, 0, 0xc7, 1, w == 64, 0, 4, 0);    /* movl/movq $v, m */
                    gen_le32((int)v);
                }
                return;
            }
            if (!r)
                xs_ld(W, a, 0);
            if (w == 8)
                /* %sil, %dil, %spl, %bpl need a REX prefix */
                xs_mem(W, in, 0, 0x88, 1, 0, r, 0, r >= 4 && r < 8);
            else
                xs_mem(W, in, w == 16 ? 0x66 : 0, 0x89, 1, w == 64, r, 0, 0);
        }
        return;
    }
    case IR_ADDR: {
        int D = xs_loc(W, in->dst), r;
        if (D >= XL_IMM)
            return; /* made where it is needed (xs_remat) */
        r = xs_tmp0(W, D);
        xs_mem(W, in, 0, 0x8d, 1, 1, r, 0, 0);
        xs_move(W, r, D);
        return;
    }
    case IR_TRAP:
        g(0x0f); g(0x0b);   /* ud2 */
        return;
    case IR_SPADJ:
        if (in->imm >= 0) {
            g(0x48); g(0x81); g(0xc4); gen_le32((int)in->imm);   /* add $n, %rsp */
        } else {
            g(0x48); g(0x81); g(0xec); gen_le32((int)-in->imm);  /* sub $n, %rsp */
        }
        return;
    case IR_SPSET: {
        /* mov %r, %rsp: the value from its register (else r11; rax
           without irsel) */
        int A = xs_loc(W, a);
        if (!(A >= 0 && A < 16)) {
            A = xa_irsel ? 11 : 0;
            xs_ld(W, a, A);
        }
        g(0x48 | (A >> 3) << 2); g(0x89); g(0xc4 | (A & 7) << 3);    /* (REX.R: A is the reg field) */
        return;
    }
    case IR_MEMCPY: case IR_MEMSET: {
        /* rdi, rsi (or rax), rcx at once: values may be in rdi and rsi */
        XMov m[3];
        if (xa_irmemv && xs_memv(W, in))
            return;
        m[0].s = xs_loc(W, a), m[0].d = 7;
        m[1].s = xs_loc(W, b), m[1].d = in->op == IR_MEMCPY ? 6 : 0;
        m[2].s = xs_loc(W, c), m[2].d = 1;
        xs_pmove(W, m, 3);
    }
        if (in->imm == 2)
            g(0x66);
        g(0xf3);                    /* rep */
        if (in->imm == 8)
            g(0x48);
        g((in->op == IR_MEMCPY ? 0xa4 : 0xaa) + (in->imm != 1));
        return;
    case IR_VLOOP:
        if (*(int *)W->f->vprog[in->imm])   /* (XVProg.v4) */
            xw_lower(W, in);
        else
            xv_lower(W, in);
        return;
    case IR_VOP:
        xv_vop(W, in);
        return;
    case IR_VMASK:
        xv_vmask(W, in);
        return;
    case IR_CALL: {
        IRBlock *bl = &f->b[f->v[in->dst].block];
        int j, at, nm = 0, cb = f->v[in->dst].block, cj = f->v[in->dst].idx;
        int pn = in->conv & IR_CONV_PN, tail = in->conv & IR_CONV_TAIL;
        int cr = pn ? 10 : 11; /* (preserve_none: r11 may be an argument's) */
        XMov m[24], sv[XL_NREG], rs[XL_NREG];  /* (a register holds one value at a call: that is all of them) */
        int nsv = 0;
        /* IR.13: values in caller-saved registers across this call to
           their slots first (their registers still hold them) */
        for (j = 0; j < xa_nspl && nsv < XL_NREG && !tail; j++)
            if (xa_spl[j].b == cb && xa_spl[j].j == cj)
                rs[nsv].s = xa_spl[j].slot, rs[nsv].d = xa_spl[j].r,
                sv[nsv].s = xa_spl[j].r, sv[nsv++].d = xa_spl[j].slot;
        if (nsv)
            xs_pmove(W, sv, nsv);
        if (pn && !tail)
            /* a preserve_none callee keeps no register: the callee-saved
               ones the code writes to their slots (the loads after it) */
            for (k = 0; k < 16; k++)
                if (W->pnsave_at[k])
                    xs_rbp(1, 0x89, 1, k, W->pnsave_at[k]);
        /* the arguments into their registers and the callee into r11, at
           once (a value may be in an argument register) */
        if (c) {
            m[nm].s = xs_loc(W, c), m[nm].n = 0, m[nm++].d = cr;
            if (!in->conv || m[nm - 1].s != cr)
                xs_scr(W, cr); /* (the callee there already: nothing written) */
        }
        for (k = 0; k < in->naux; k++)
            m[nm].s = xs_loc(W, in->aux[k]), m[nm].n = xs_vnar(W, in->aux[k]), m[nm++].d = xc_reg(in, k);
        xs_pmove_n(W, m, nm);
        if (tail) {
            /* musttail (x86_64-gen.c's gfunc_call): the saved registers
               back, the frame gone, a jump */
            if (f->vzu && in->w <= 128) {
                g(0xc5); g(0xf8); g(0x77);     /* vzeroupper (IR.15) */
            }
            for (k = 0; k < 16; k++)
                if (W->save_at[k])
                    xs_rbp(1, 0x8b, 1, k, W->save_at[k]);
            g(0xc9);                            /* leave */
            if (c) {
                g(0x41); g(0xff); g(0xe0 + (cr & 7)); /* jmp *%r11 (r10) */
            } else {
                g(0xe9);
                if (in->rel.type == IR_REL_SECT) {
                    xs_sect_at(W);
                    gen_le32((int)in->rel.addend - (ind + 4));
                } else {
                    put_elf_reloca(symtab_section, cur_text_section, ind, in->rel.type, in->rel.sym,
                                   in->rel.addend - 4);
                    gen_le32(0);
                }
            }
            W->uncond_end = ind;
            return;
        }
        if (!c && !pn && in->rel.type != IR_REL_SECT && in->rel.sym > 0
            && (size_t)in->rel.sym * sizeof(ElfW(Sym)) < symtab_section->data_offset) {
            /* an __atomic_ helper: its instructions here (x86_64-gen.c's
               gen_atomic_inline), a store's order from its constant */
            int64_t order;
            const char *name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            if (!ir_constv(f, in->aux[2], &order) || order < 0 || order > 5)
                order = -1;
            if (gen_atomic_inline(name, (int)order))
                goto results;
        }
        if (f->vzu && in->w <= 128) { /* (none before ymm arguments) */
            g(0xc5); g(0xf8); g(0x77);     /* vzeroupper (IR.15) */
        }
        if (c) {
            g(0x41); g(0xff); g(0xd0 + (cr & 7)); /* call *%r11 (r10) */
        } else {
            g(0xe8);
            if (in->rel.type == IR_REL_SECT) {
                xs_sect_at(W);
                gen_le32((int)in->rel.addend - (ind + 4));
            } else {
                put_elf_reloca(symtab_section, cur_text_section, ind, in->rel.type, in->rel.sym,
                               in->rel.addend - 4);
                gen_le32(0);
            }
        }
        if (pn)
            /* (back before the results: no result is in one of them) */
            for (k = 0; k < 16; k++)
                if (W->pnsave_at[k])
                    xs_rbp(1, 0x8b, 1, k, W->pnsave_at[k]);
    results:
        /* the results: the CALLRES values right after it, at once (one
           may live in another's register) */
        at = f->v[in->dst].idx;
        nm = 0;
        for (j = at + 1; j < bl->nins && (bl->ins[j].op == IR_NOP
                                       || (bl->ins[j].op == IR_CALLRES && bl->ins[j].a == in->dst)); j++) {
            if (bl->ins[j].op == IR_NOP)
                continue;
            int r = (int)bl->ins[j].imm;
            m[nm].s = r == 0 ? 0 : r == 1 ? 2 : XL_X + r - 2;
            m[nm].n = xs_vnar(W, bl->ins[j].dst);
            m[nm++].d = xs_loc(W, bl->ins[j].dst);
        }
        xs_pmove_n(W, m, nm);
        /* (and back: xs_pmove changes the list it is given) */
        if (nsv)
            xs_pmove(W, rs, nsv);
        return;
    }
    }
    ir_fail(f, "lowering: an operation without code");
}

/* the line program's map: an old offset to its new one */
static int ir_map_cb(int pc, void *u)
{
    XLow *W = u;
    int i = pc - W->base;
    if (i < 0)
        return pc;
    if (i > W->oldlen)
        i = W->oldlen;
    /* never back: code the IR placed elsewhere (an inlined call's rest at the
       end) takes its line row at the place reached so far */
    if (W->new_of[i] > W->lastmap)
        W->lastmap = W->new_of[i];
    return W->lastmap;
}

/* ------------------------------------------------------------------ */

static int xl_cmp_rel(const void *a, const void *b)
{
    const XRel *x = a, *y = b;
    return x->off - y->off;
}

/* the relocations of the function (cur_text_section's since rel_start) */
static void xl_rels(XLift *L, int rel_start)
{
    Section *sr = cur_text_section->reloc;
    ElfW_Rel *r;
    int n, i;
    if (!sr)
        return;
    n = (sr->data_offset - rel_start) / sizeof(ElfW_Rel);
    L->rel = pecc_malloc((n + 1) * sizeof *L->rel);
    for (i = 0; i < n; i++) {
        r = (ElfW_Rel *)(sr->data + rel_start) + i;
        L->rel[i].off = r->r_offset;
        L->rel[i].type = ELFW(R_TYPE)(r->r_info);
        L->rel[i].sym = ELFW(R_SYM)(r->r_info);
        L->rel[i].addend = r->r_addend;
    }
    L->nrel = n;
    if (n)
        qsort(L->rel, n, sizeof *L->rel, xl_cmp_rel);
}

/* -fopt-check (PECC-RELIABILITY.md CR1): the front's call
   notes are this function's calls. Each note of this section within the
   function ends exactly one call, and that call's target is the note's
   (its relocation's symbol; a call through a register has 0; a call to
   a function before this one in the same section has no relocation and
   is not compared). A call without a note is one pecc made itself (a
   helper: memcpy, a division), which the lifter reads as using every
   register */
static void xl_check_notes(XLift *L)
{
    int c, i;
    for (c = 0; c < ir_ncalls; c++) {
        struct ir_call *n = &ir_calls[c];
        XIns *x = NULL;
        if (n->sec != cur_text_section || n->end <= L->base || n->end > L->end)
            continue;
        for (i = 0; i < L->nins && !x; i++)
            if (L->ins[i].at + L->ins[i].len == n->end)
                x = &L->ins[i];
        if (!x || x->kind != XI_CALL)
            pecc_error("internal compiler error: -fopt-check: %s: the note of a call ending at %#x "
                       "ends %s", funcname, n->end - L->base, x ? "another instruction" : "no instruction");
        if (x->sub) {
            if (n->sym)
                pecc_error("internal compiler error: -fopt-check: %s: the note of a call of symbol %d "
                           "names a call through a register at %#x", funcname, n->sym, n->end - L->base);
        } else {
            XRel *r = xl_rel_at(L, x->rel_at);
            if (r && r->sym != n->sym)
                pecc_error("internal compiler error: -fopt-check: %s: the note of the call ending at %#x "
                           "is another call's (symbol %d, the call's %d)", funcname, n->end - L->base,
                           n->sym, r->sym);
        }
        for (i = 0; i < c; i++)
            if (ir_calls[i].sec == n->sec && ir_calls[i].end == n->end)
                pecc_error("internal compiler error: -fopt-check: %s: two notes for the call ending at %#x",
                           funcname, n->end - L->base);
    }
    /* the other notes about code (CR5): an object's load is one
       instruction [lo, hi); a local's own address a lea of disp(%rbp) at
       at; a volatile access's range begins and ends between instructions */
    for (c = 0; c < ir_nobjs; c++) {
        struct ir_obj *o = &ir_objs[c];
        XIns *x = NULL;
        if (o->sec != cur_text_section || o->lo < L->base || o->hi > L->end)
            continue;
        for (i = 0; i < L->nins && !x; i++)
            if (L->ins[i].at == o->lo)
                x = &L->ins[i];
        if (!x || x->at + x->len != o->hi)
            pecc_error("internal compiler error: -fopt-check: %s: the note of a load at %#x-%#x is no "
                       "instruction's", funcname, o->lo - L->base, o->hi - L->base);
    }
    for (c = 0; c < ir_nlstarts; c++) {
        struct ir_lstart *s = &ir_lstarts[c];
        XIns *x = NULL;
        if (s->sec != cur_text_section || s->at < L->base || s->at >= L->end)
            continue;
        for (i = 0; i < L->nins && !x; i++)
            if (L->ins[i].at == s->at)
                x = &L->ins[i];
        if (!x || x->kind != XI_LEA || x->s.kind != XO_MEM || x->s.base != XR_RBP || x->s.disp != s->disp)
            pecc_error("internal compiler error: -fopt-check: %s: the note of a local's address %d(%%rbp) "
                       "at %#x is no such lea", funcname, s->disp, s->at - L->base);
    }
    for (c = 0; c < ir_nvols; c++) {
        struct ir_region *v = &ir_vols[c];
        int lo_ok = 0, hi_ok = 0;
        if (v->sec != cur_text_section || v->lo < L->base || v->hi > L->end)
            continue;
        for (i = 0; i < L->nins; i++) {
            if (L->ins[i].at == v->lo)
                lo_ok = 1;
            if (L->ins[i].at + L->ins[i].len == v->hi)
                hi_ok = 1;
        }
        if (!lo_ok || !hi_ok)
            pecc_error("internal compiler error: -fopt-check: %s: the volatile access noted at %#x-%#x "
                       "is not whole instructions", funcname, v->lo - L->base, v->hi - L->base);
    }
}

/* whether x is a call the front says never returns (ir_call_noret) */
static int xl_noret(XIns *x)
{
    int c;
    if (x->kind != XI_CALL || !pecc_opt_on(pecc_state, OPTI_IRLOOPS))
        return 0;
    for (c = 0; c < ir_ncalls; c++)
        if (ir_calls[c].sec == cur_text_section && ir_calls[c].end == x->at + x->len)
            return ir_calls[c].noret;
    return 0;
}

/* the block of the code at off */
static int xl_blk(XLift *L, int off)
{
    int i = off - L->base;
    if (i < 11 || i >= L->end - L->base || L->blk_of[i] < 0) {
        ir_fail(L->f, "a jump out of the function");
        return 0;
    }
    return L->blk_of[i];
}

/* ir_promote's: DWARF forgets the frame bytes made values */
static void xl_dead(int off, int w)
{
    pecc_debug_ir_dead(pecc_state, off, w);
}

/* The frame the front laid out, without the objects the IR made values
   (ir_promote), and objects whose lives do not meet in the same bytes
   (IR.22): the objects (ir_regions, the front's allocations) some access,
   address or index still reaches are packed again from the frame pointer
   down, in their order, each at its offset modulo 16. Objects that overlap
   (the front shared their space) move as one group, so do two that an
   address at the end of one and the start of the other may name (unless
   the front says it is the second's own, ir_lstart_note); a group's scope
   is the one its objects' scopes are all in. A group takes the highest
   place where no group placed before it lies whose scope is not apart from
   its own (xl_scope_apart: a block's locals and temporaries and those of
   a block beside it; an inlined copy's and those of the caller's blocks
   beside its call, IR.18), never above the stack protector's canary when
   it was below it (an overflow reaches the canary before the saved rbp
   and the return address). An indexed access whose index is not negative
   reaches the object its displacement lies in (C keeps it there, as
   ir_promote takes it). Every frame access moves with its object, and a
   moved object's variable loses its debug location (xl_dead). Nothing
   changes when an access lies in no object or between two, an index may
   be negative, in a variadic function (its register save area) or with a
   vector loop. Objects share bytes only in a function that could not be
   kept for inlining anyway (packed without sharing, its frame is larger
   than XK_FRAME; a label's address, alloca, a volatile object): a kept
   function's objects, inlined, may become values (ir_promote), which one
   slot of two kinds of thing prevents. *frame: the front's frame size,
   made the new one. The bytes the frame shrank by */
#define XK_FRAME 256            /* bytes of frame a function kept for inlining may have (IR.18) */
typedef struct XFGroup {
    int lo, hi;         /* the bytes it takes, as the front laid them out */
    int delta;          /* what its accesses move by */
    int scope;          /* where its objects all are (-1: the whole function) */
    int ssp;            /* it holds the stack protector's canary */
    int root;           /* its objects' (xl_uf) */
} XFGroup;
#define XF_SHARE_MAX 2000       /* groups above which no bytes are shared (each placement looks at those before it) */
static int xl_frame_shared;     /* the last xl_frame_compact shared bytes (xk_frame_fits) */
static int xl_cmp_fgroup(const void *a, const void *b)
{
    const XFGroup *x = a, *y = b;
    return y->hi != x->hi ? y->hi - x->hi : y->lo - x->lo;
}
static int xl_cmp_fglo(const void *a, const void *b)
{
    const XFGroup *x = a, *y = b;
    return x->lo != y->lo ? x->lo - y->lo : x->hi - y->hi;
}
static int xl_cmp_rlo(const void *a, const void *b)
{
    const int *x = a, *y = b;
    return ir_regions[*x].lo != ir_regions[*y].lo ? ir_regions[*x].lo - ir_regions[*y].lo : *x - *y;
}
static int xl_uf(int *uf, int k)
{
    while (uf[k] != k)
        k = uf[k] = uf[uf[k]];
    return k;
}

/* the object (ir_regions' index) frame access in reaches: the first of
   those its bytes lie in (-1 when that cannot be told). With live, every
   object that has a byte the access may reach (a load's or a store's; the
   whole objects an address or an index points into; an address at the
   end of one and the start of the next, both, unless the front says it is
   the second's own) is marked live and joined to it (uf): an object whose
   bytes two others share holds them together. wild: an index that may be
   negative (xl_frame_obj: the instruction's own; xl_vloop_obj: a vector
   loop's counter) */
static int xl_frame_reach(IRFunc *f, IRIns *in, int wild, char *live, int *uf)
{
    int k, lo = (int)in->m.disp, first = -1, blo = lo, bhi = lo, own;
    if (in->m.index || in->op == IR_ADDR) {
        /* (an array's element: in the object its displacement lies in when
           the index is not negative; else w[i - 2], a constant folded into
           the displacement, may lie in another object: in any array or
           struct, as ir_promote takes it, or the object its displacement
           lies in, which all move as one) */
        if (wild) {
            for (k = 0; k < ir_nregions; k++)
                if (!ir_regions[k].scalar || (lo >= ir_regions[k].lo && lo <= ir_regions[k].hi)) {
                    if (first < 0)
                        first = k;
                    if (live) {
                        live[k] = 1;
                        uf[xl_uf(uf, k)] = xl_uf(uf, first);
                    }
                }
            return first;
        }
        own = in->m.index || (in->objlo == lo && in->objhi == lo);
        for (k = 0; k < ir_nregions; k++)
            if (lo >= ir_regions[k].lo && lo < ir_regions[k].hi) {
                if (first < 0)
                    first = k, blo = ir_regions[k].lo, bhi = ir_regions[k].hi;
                if (ir_regions[k].lo < blo)
                    blo = ir_regions[k].lo;
                if (ir_regions[k].hi > bhi)
                    bhi = ir_regions[k].hi;
            }
        if (first < 0 || !own)
            for (k = 0; k < ir_nregions; k++)
                if (lo == ir_regions[k].hi) {
                    if (first < 0)
                        first = k, blo = bhi = lo;
                    if (ir_regions[k].lo < blo)
                        blo = ir_regions[k].lo;
                }
    } else {
        bhi = lo + in->w / 8;
        for (k = 0; k < ir_nregions && first < 0; k++)
            if (lo >= ir_regions[k].lo && bhi <= ir_regions[k].hi)
                first = k;
    }
    if (first < 0 || !live)
        return first;
    live[first] = 1;
    for (k = 0; k < ir_nregions; k++)
        if (k != first && ir_regions[k].lo < bhi && blo < ir_regions[k].hi) {
            live[k] = 1;
            uf[xl_uf(uf, k)] = xl_uf(uf, first);
        }
    return first;
}

static int xl_frame_obj(IRFunc *f, IRIns *in, char *live, int *uf)
{
    return xl_frame_reach(f, in, in->m.index && !ir_nonneg(f, in->m.index), live, uf);
}

/* A vector loop reaches frame bytes by itself: a load of an array in the
   frame, the store into one, at rbp + a displacement its program holds +
   the counter's multiple (XVOp.disp, XVProg.st_disp: no instruction has
   them). xv_frame_place gives the k-th such displacement of program vp,
   the counter's extension there (XVOp.ext), an element's bytes and whether
   the access is under a mask; NULL past the last. The displacement holds
   the constant of a[i - 2], so it need not lie in a. The loop's first round
   is at the counter's start, the loop's aux[0], and an access not under a
   mask reads or writes there what the program's first round does: with a
   constant start the access is in the object that place lies in, the
   displacement + the start's multiple. Else (a start not known; a masked
   access, which may reach nothing in its first rounds) it may be in any
   array or struct, as an instruction's whose index may be negative
   (xl_frame_reach's wild) */
static int *xv_frame_place(void *vp, int k, int *ext, int *bytes, int *masked);
static int xl_vloop_obj(IRFunc *f, IRIns *vl, int disp, int ext, int bytes, int masked, char *live, int *uf)
{
    IRIns x;
    int64_t c;
    int wild = 1;
    memset(&x, 0, sizeof x);
    x.op = IR_LOAD, x.m.kind = IRA_FP, x.m.index = 1, x.m.disp = disp;
    if (!masked && ir_constv(f, vl->aux[0], &c)) {
        c = ext == 1 ? (int32_t)c : ext == 2 ? (uint32_t)c : c;
        if (c > -(1 << 24) && c < 1 << 24)
            x.m.disp = disp + (int)c * bytes, wild = 0;
    }
    return xl_frame_reach(f, &x, wild, live, uf);
}

/* the groups' places, in their order from the frame pointer down, each at
   its old offset modulo 16: without share, each right below the one before
   it; with share, the highest where no group placed before it lies that
   it may not share bytes with (scopes apart may), below a canary placed
   before it (one look down the groups placed so far, by their new ends
   from the highest: past one it is above, it is above all the rest). The
   frame's size */
static int xl_frame_place(XFGroup *g, int ng, int share)
{
    int k, p, n = 0, low = 0, ceil = 0, *by = share ? pecc_malloc((ng + 1) * sizeof *by) : NULL;
    for (k = 0; k < ng; k++) {
        int size = g[k].hi - g[k].lo, top = share ? ceil : low, nlo = 0;
        nlo = top - size;
        nlo -= ((nlo - g[k].lo) % 16 + 16) % 16;
        for (p = 0; share && p < n; p++) {
            XFGroup *q = &g[by[p]];
            int plo = q->lo + q->delta, phi = q->hi + q->delta;
            if (nlo >= phi)
                break;
            if (plo < nlo + size && plo < top && !xl_scope_apart(g[k].scope, q->scope)) {
                top = plo; /* (below it) */
                nlo = top - size;
                nlo -= ((nlo - g[k].lo) % 16 + 16) % 16;
            }
        }
        if (nlo < g[k].lo)
            nlo = g[k].lo; /* (never further down than it was: its old place is free) */
        g[k].delta = nlo - g[k].lo;
        if (g[k].ssp)
            ceil = nlo;
        if (nlo < low)
            low = nlo;
        if (share) {
            /* (by[]: the groups placed, their new ends from the highest) */
            for (p = n++; p > 0 && g[by[p - 1]].hi + g[by[p - 1]].delta < g[k].hi + g[k].delta; p--)
                by[p] = by[p - 1];
            by[p] = k;
        }
    }
    pecc_free(by);
    return (-low + 15) & -16;
}

static int xl_frame_compact(IRFunc *f, int *frame)
{
    int i, j, k, n = 0, ng = 0, ag = 0, nl = 0, nf, nfs, *uf = NULL, *gof = NULL, *ord = NULL;
    int *vd, vext, vby, vmk;
    char *live, *kept = NULL;
    IRIns **vfirst = NULL;
    XFGroup *g = NULL;
    xl_frame_shared = 0;
    if (func_var || !ir_nregions || !pecc_opt(pecc_state, OPTI_IR))
        return 0;
    live = pecc_mallocz(ir_nregions);
    vfirst = pecc_mallocz((f->nvprog + 1) * sizeof *vfirst);
    uf = pecc_malloc(ir_nregions * sizeof *uf);
    gof = pecc_malloc(ir_nregions * sizeof *gof);
    ord = pecc_malloc(ir_nregions * sizeof *ord);
    for (k = 0; k < ir_nregions; k++)
        uf[k] = k;
    /* the objects still reached */
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            if (in->op == IR_VLOOP) {
                /* (a program two loops have, a block copied: its
                   displacements move once, so the objects of both together) */
                IRIns *v1 = vfirst[in->imm];
                for (k = 0; (vd = xv_frame_place(f->vprog[in->imm], k, &vext, &vby, &vmk)); k++) {
                    int o = xl_vloop_obj(f, in, *vd, vext, vby, vmk, live, uf);
                    if (o < 0)
                        goto none;
                    if (v1)
                        uf[xl_uf(uf, o)] = xl_uf(uf, xl_vloop_obj(f, v1, *vd, vext, vby, vmk, NULL, NULL));
                }
                if (!v1)
                    vfirst[in->imm] = in;
                continue;
            }
            if (in->op == IR_NOP || in->m.kind != IRA_FP || in->m.disp >= 0)
                continue; /* (disp >= 0: the caller's, stack arguments) */
            if (xl_frame_obj(f, in, live, uf) < 0)
                goto none;
        }
    /* groups: live objects that overlap (the front shared their space),
       by their lowest bytes, a sweep */
    for (k = 0; k < ir_nregions; k++)
        if (live[k])
            ord[nl++] = k;
    qsort(ord, nl, sizeof *ord, xl_cmp_rlo);
    for (i = 0, j = -1; i < nl; i++) {
        struct ir_region *r = &ir_regions[ord[i]];
        if (j >= 0 && r->lo < ir_regions[j].hi)
            uf[xl_uf(uf, ord[i])] = xl_uf(uf, j);
        if (j < 0 || r->hi > ir_regions[j].hi)
            j = ord[i];
    }
    /* each group's bytes and scope; groups whose spans overlap (objects
       of one around another's) made one, until none do */
    for (;;) {
        int merged = 0, hi = 0;
        ng = 0;
        for (k = 0; k < ir_nregions; k++)
            gof[k] = -1;
        for (i = 0; i < nl; i++) {
            struct ir_region *o = &ir_regions[ord[i]];
            int r = xl_uf(uf, ord[i]), s = o->scope;
            XFGroup *q;
            if (gof[r] < 0) {
                IR_GROW(g, ng, ag);
                g[ng].lo = o->lo, g[ng].hi = o->hi, g[ng].delta = 0, g[ng].scope = s, g[ng].ssp = 0;
                g[ng].root = r;
                gof[r] = ng++;
            }
            q = &g[gof[r]];
            if (o->lo < q->lo)
                q->lo = o->lo;
            if (o->hi > q->hi)
                q->hi = o->hi;
            if (q->scope >= 0 && s >= 0) {
                /* (the scope both are in: a parent's number is below its child's) */
                int a = q->scope;
                while (a != s)
                    if (a > s)
                        a = ir_scope_up[a];
                    else
                        s = ir_scope_up[s];
                q->scope = a;
            } else
                q->scope = -1;
            if (ssp_slot < 0 && o->lo <= ssp_slot && ssp_slot + 8 <= o->hi)
                q->ssp = 1;
        }
        if (ng)
            qsort(g, ng, sizeof *g, xl_cmp_fglo);
        for (k = 0, j = -1; k < ng; k++) {
            if (j >= 0 && g[k].lo < hi) {
                int a = xl_uf(uf, g[k].root), b = xl_uf(uf, j);
                if (a != b)
                    uf[a] = b, merged = 1;
            }
            if (j < 0 || g[k].hi > hi)
                hi = g[k].hi, j = g[k].root;
        }
        if (!merged)
            break;
    }
    if (ng)
        qsort(g, ng, sizeof *g, xl_cmp_fgroup);
    for (k = 0; k < ng; k++)
        gof[g[k].root] = k;
    for (i = 0; i < nl; i++)
        gof[ord[i]] = gof[xl_uf(uf, ord[i])];
    nf = xl_frame_place(g, ng, 0);
    if ((nf > XK_FRAME || ir_nlbls || ir_alloca || ir_nkeeps) && ng <= XF_SHARE_MAX) {
        nfs = xl_frame_place(g, ng, 1);
        if (nfs < nf && pecc_opt(pecc_state, OPTI_STACKSHARE))
            nf = nfs, xl_frame_shared = 1;
        else
            xl_frame_place(g, ng, 0);
    }
    if (nf >= *frame)
        goto none;
    /* every access with its object; a vector loop's own in its program,
       once (by the first loop that has the program), each looked up at its
       old place (the objects' notes change below) */
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int lo = (int)in->m.disp;
            if (in->op == IR_VLOOP) {
                if (vfirst[in->imm] != in)
                    continue;
                for (k = 0; (vd = xv_frame_place(f->vprog[in->imm], k, &vext, &vby, &vmk)); k++) {
                    int o = xl_vloop_obj(f, in, *vd, vext, vby, vmk, NULL, NULL);
                    if (o < 0 || !live[o])
                        pecc_internal_error("ir: a vector loop's frame access in no object");
                    *vd += g[gof[o]].delta;
                }
                continue;
            }
            if (in->op == IR_NOP || in->m.kind != IRA_FP || in->m.disp >= 0)
                continue;
            k = xl_frame_obj(f, in, NULL, NULL);
            if (k < 0 || !live[k])
                pecc_internal_error("ir: a frame access in no object");
            in->m.disp += g[gof[k]].delta;
            /* (an object's own address stays its own: ir_lstart_note) */
            if (in->op == IR_ADDR && in->objlo == lo && in->objhi == lo)
                in->objlo = in->objhi = lo + g[gof[k]].delta;
        }
    for (k = 0; k < ng; k++)
        if (g[k].delta)
            xl_dead(g[k].lo, g[k].hi - g[k].lo);
    /* the objects' notes as the frame is now (IR.18: a function kept for
       inlining takes them along, xk_keep): the objects still reached
       moved with their group, the others gone; so the volatile ones */
    kept = pecc_mallocz(ir_nkeeps + 1);
    for (k = 0; k < ir_nkeeps; k++)
        for (i = 0; i < nl && !kept[k]; i++)
            if (ir_keeps[k].lo >= ir_regions[ord[i]].lo && ir_keeps[k].hi <= ir_regions[ord[i]].hi) {
                ir_keeps[k].lo += g[gof[ord[i]]].delta, ir_keeps[k].hi += g[gof[ord[i]]].delta;
                kept[k] = 1;
            }
    for (k = 0, j = 0; k < ir_nkeeps; k++)
        if (kept[k])
            ir_keeps[j++] = ir_keeps[k];
    ir_nkeeps = j;
    for (k = 0, j = 0; k < ir_nregions; k++) {
        if (!live[k])
            continue;
        ir_regions[j] = ir_regions[k];
        ir_regions[j].lo += g[gof[k]].delta, ir_regions[j].hi += g[gof[k]].delta;
        j++;
    }
    ir_nregions = j;
    n = *frame - nf;
    *frame = nf;
    pecc_free(vfirst);
    pecc_free(live), pecc_free(kept), pecc_free(uf), pecc_free(gof), pecc_free(ord), pecc_free(g);
    return n;
none:
    xl_frame_shared = 0;
    pecc_free(vfirst);
    pecc_free(live), pecc_free(uf), pecc_free(gof), pecc_free(ord), pecc_free(g);
    return 0;
}

/* put the function's own relocations back (the old code stays) */
static void xl_rels_back(XLift *L, int rel_start)
{
    int i;
    if (!cur_text_section->reloc)
        return;
    cur_text_section->reloc->data_offset = rel_start;
    for (i = 0; i < L->nrel; i++) {
        XRel *r = &L->rel[i];
        put_elf_reloca(symtab_section, cur_text_section, r->off, r->type, r->sym, r->addend);
    }
}

/* ------------------------------------------------------------------ */
/* inlining (IR.5): static functions written again are kept as IR, and a
   later call of one in the same file becomes a copy of it */

typedef struct XKeep {
    int sym;            /* its ELF symbol */
    Section *sec;       /* its section and offset there */
    int off;
    int size;           /* instructions (not nops) */
    int sect_refs;      /* places of its section without relocation */
    int asked;          /* declared inline 1, always_inline 2 */
    int nstack;         /* the 8-byte slots of parameters on the stack it reads */
    IRFunc *f;
    /* IR.18: its frame (the bytes below its frame pointer, a multiple of
       16) and the front's objects there (ir_regions, as compacted), which
       an inlined copy takes below the caller's */
    int frame;
    struct ir_region *reg;
    int nreg;
    int *sup, nsc;      /* IR.22: its scopes' parents (ir_scope_up), the regions' and calls' scopes */
    int v;              /* IR.18: its name's token (ir_called_once), 0 when global */
} XKeep;

static XKeep *xk;
static int nxk, axk;

#define XK_SMALL 30             /* instructions a function inlined anywhere may have */
#define XK_MAX 60               /* ... inlined into a small loop */
#define XK_LOOP 150             /* instructions of a small loop */
#define XK_GROWTH 300           /* instructions inlining may add to one function */
#define XK_INLINE 150           /* instructions a function declared inline may have, inlined anywhere */
#define XK_ALWAYS 2000          /* ... declared always_inline */
#define XK_GROWTH_ASKED 8000    /* instructions such functions may add to one */
#define XK_ONCE 1500            /* instructions of a static function called once, inlined so (IR.18) */
#define XK_GROWTH_ONCE 3000     /* ... such functions may add to one */
#define XK_FRAME_GROWTH 512     /* bytes such copies may add to one function's frame (each has its own) */
#define XK_FRAME_REC 128        /* ... to the frame of one that may recurse (xk_may_recurse) */

/* IR.18: whether in is part of a stack protector's canary (the guard's
   load from %fs:0x28 or __stack_chk_guard, the slot's volatile store and
   load, the call of __stack_chk_fail): not counted in a function's size
   for inlining. The copy keeps it (its slot moves with its frame, its
   objects stay guarded); -fstack-protector-strong gives one to exactly
   the functions IR.18 inlines (an array, an address taken) */
static int xk_canary_ins(IRIns *in)
{
    const char *name;
    ElfW(Sym) *s;
    if (in->m.kind == IRA_FP && in->vol)
        return 1;
    if (in->m.kind == IRA_TLS && in->m.disp == 0x28 && !in->m.rel.sym)
        return 1;
    {
        int sym = in->op == IR_CALL ? in->rel.sym : in->m.kind == IRA_SYM ? in->m.rel.sym : 0;
        if (sym <= 0 || (size_t)sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
            return 0;
        s = &((ElfW(Sym) *)symtab_section->data)[sym];
        name = (char *)symtab_section->link->data + s->st_name;
        return !strcmp(name, "__stack_chk_fail") || !strcmp(name, "__stack_chk_guard");
    }
}

/* whether f (written again, about to be freed) can be kept for inlining:
   no frame or stack of its own left (its locals all values), no stack
   pointer moved, entered only with argument registers' values; NULL when
   it can, else why not */
static const char *xk_fit(IRFunc *f, int max, int *size, int *sect, int *nstack)
{
    static const signed char argvar[] = { 7, 6, 2, 1, 8, 9, 0 };
    int i, j, k, n = 0;
    *sect = *nstack = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        int fail = 0; /* (the canary's failure: its block not counted) */
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op == IR_CALL && xk_canary_ins(&b->ins[j]))
                fail = 1;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            /* (an undef is no code: the registers a call clobbers, which
               the canary's failure call lists) */
            n += !fail && in->op != IR_UNDEF && !xk_canary_ins(in);
            if (!fail && (in->op == IR_MEMCPY || in->op == IR_MEMSET)) {
                /* (IR.20, irmemv: a copy of a constant size counted as
                   the moves of 8 bytes it stood for) */
                int64_t sz = ir_mem_size(f, in);
                if (sz > 8 && sz <= XS_MEMV_MAX)
                    n += (int)((sz + 7) / 8) * (in->op == IR_MEMCPY ? 2 : 1) - 1;
            }
            if (in->op == IR_VLOOP)
                return "a vector loop";
            if (in->op == IR_SPADJ || in->op == IR_SPSET || in->m.kind == IRA_SP)
                return "the stack pointer";
            if (in->m.kind == IRA_FP && in->op == IR_LOAD && !in->m.index && in->m.disp >= 16
                && (in->m.disp - 16) % 8 == 0 && in->w <= 64 && !in->vol) {
                /* a parameter passed on the stack: the call's value */
                if ((in->m.disp - 16) / 8 + 1 > *nstack)
                    *nstack = (int)(in->m.disp - 16) / 8 + 1;
                if (*nstack > 16)
                    return "the frame";
                continue;
            }
            if (in->op == IR_ADDR && in->m.kind == IRA_FP && !in->m.index && in->m.disp == 0)
                continue; /* (__builtin_frame_address(0): inlined, the caller's, as gcc's) */
            if (in->m.kind == IRA_FP && in->m.disp >= 0)
                return "the frame";
            /* (IR.18: its own objects below the frame pointer: xk_keep
               checks each lies in one of the front's objects) */
            if (in->op == IR_ENTRY) {
                int ok = in->imm >= XV_X && in->imm < XV_X + 8;
                for (k = 0; k < 7; k++)
                    if (in->imm == argvar[k])
                        ok = 1;
                if (!ok)
                    return "a register's value at the entry";
            }
            if (in->rel.type == IR_REL_SECT || in->m.rel.type == IR_REL_SECT)
                *sect = 1;
        }
    }
    *size = n;
    return n <= max ? NULL : "size";
}

/* IR.18: whether f reaches its own frame (below the frame pointer) */
static int xk_uses_frame(IRFunc *f)
{
    int i, j;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            if (in->op != IR_NOP && in->m.kind == IRA_FP && in->m.disp < 0)
                return 1;
        }
    return 0;
}

/* IR.18: whether f's own frame can go with it into a caller: frame bytes
   (a multiple of 16) at most XK_FRAME, no volatile object (ir_keeps), and
   every access below the frame pointer in one of the front's objects (an
   address in one or at its end, an indexed access's displacement in one),
   as ir_promote and the frame's compaction in the caller need. NULL when
   it can (or f reaches no frame), else why not */
static const char *xk_frame_fits(IRFunc *f, int frame)
{
    int i, j, k;
    if (!xk_uses_frame(f))
        return NULL;
    if (frame <= 0 || (frame & 15) || frame > XK_FRAME)
        return "the frame's size";
    if (xl_frame_shared)
        return "objects sharing bytes"; /* (IR.22: xl_frame_compact) */
    if (ir_nkeeps)
        return "a volatile object";
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int lo, hi;
            if (in->op == IR_NOP || in->m.kind != IRA_FP || in->m.disp >= 0)
                continue;
            lo = (int)in->m.disp, hi = in->op == IR_ADDR || in->m.index ? lo : lo + in->w / 8;
            if (lo < -frame)
                return "the frame";
            for (k = 0; k < ir_nregions; k++)
                if (in->op == IR_ADDR ? lo >= ir_regions[k].lo && lo <= ir_regions[k].hi
                                      : lo >= ir_regions[k].lo && hi <= ir_regions[k].hi)
                    break;
            if (k == ir_nregions)
                return "a frame access in no object";
        }
    return NULL;
}

/* ---- OPTI_IRCALLERS (PECC-IR.md 8): what every call of a static
   function passes ----
   A file is made more than once (pecc.c). Each making records, for each
   static function, what holds of the arguments at every call of it the
   IR writes (ir_call_record before the lowering) and at every call the
   inliner puts the function's kept IR in place of (xk_inline: those are
   calls too, though no call is left), and counts the relocations against
   the function's symbol in the sections that are loaded. A function
   whose every relocation is a call so recorded (its address taken
   nowhere, every caller written by the IR) gets, in the next making,
   what all of them gave as facts at its entry (f->callf): ir_range takes
   a_i + k <= a_j and a_i <= hi of its parameters' registers. After that
   making every call is recorded again under those facts; a function some
   call (a new one: a call inlined in the first making is a call in this
   one) no longer gives its facts to loses them, and the file is made
   again. When none does, each call gave what its callee assumed, by
   induction on how deep the calls are, a function calling itself too */
typedef struct XCallee {
    char *name;
    int calls, recs, relocs, bad, given;
    IRCallFacts k;
    /* OPTI_IRRETURNS: what it returns (rrecs: its makings recorded,
       rnone: one of them knew nothing), given to its callers (rgiven) */
    int rrecs, rnone, rbad, rgiven;
    IRRetFacts r;
} XCallee;
/* OPTI_IRRETURNS: the function being made's own returns (xc_pret_on 1:
   r; 2: nothing known), into the table when it is written */
static int xc_pret_on;
static char *xc_pret_name;
static IRRetFacts xc_pret;
static int xc_pass;
static XCallee *xc_old, *xc_new;        /* the making before's; this one's */
static int xc_nold, xc_nnew, xc_anew;
static struct XCPend { char *name; int call; IRCallFacts k; } *xc_pend;    /* the function being made's */
static int xc_npend, xc_apend;

static XCallee *xc_find(XCallee *t, int n, const char *name)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(t[i].name, name))
            return &t[i];
    return NULL;
}

static XCallee *xc_new_entry(const char *name)
{
    XCallee *e = xc_find(xc_new, xc_nnew, name);
    if (e)
        return e;
    IR_GROW(xc_new, xc_nnew, xc_anew);
    e = &xc_new[xc_nnew++];
    memset(e, 0, sizeof *e);
    e->name = pecc_strdup(name);
    return e;
}

/* the static function call in calls by name (its symbol's), or NULL */
static const char *xc_callee(IRIns *in)
{
    ElfW(Sym) *es;
    if (in->op != IR_CALL || in->c || in->rel.type < 0 || in->rel.sym <= 0
        || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
        return NULL;
    es = &((ElfW(Sym) *)symtab_section->data)[in->rel.sym];
    if (ELFW(ST_BIND)(es->st_info) != STB_LOCAL || ELFW(ST_TYPE)(es->st_info) == STT_SECTION || !es->st_name)
        return NULL;
    return (char *)symtab_section->link->data + es->st_name;
}

static int xc_want(IRFunc *f, IRIns *in)
{
    (void)f;
    return xc_pass && xc_callee(in) != NULL;
}

/* (a call the IR writes: xc_record_call 1; one the inliner takes: 0) */
static int xc_record_call;

static void xc_put(IRFunc *f, IRIns *in, const IRCallFacts *k)
{
    struct XCPend *p;
    (void)f;
    IR_GROW(xc_pend, xc_npend, xc_apend);
    p = &xc_pend[xc_npend++];
    p->name = pecc_strdup(xc_callee(in));
    p->call = xc_record_call;
    p->k = *k;
}

static void xc_pend_drop(void)
{
    int i;
    for (i = 0; i < xc_npend; i++)
        pecc_free(xc_pend[i].name);
    xc_npend = 0;
    pecc_free(xc_pret_name);
    xc_pret_name = NULL, xc_pret_on = 0;
}

/* OPTI_IRRETURNS: what the static function call in calls returns, from
   the making before: some making of it recorded, none knowing nothing */
static const IRRetFacts *xc_ret_get(IRFunc *f, IRIns *in)
{
    const char *name = xc_callee(in);
    XCallee *e;
    (void)f;
    if (xc_pass < 2 || !name || !(e = xc_find(xc_old, xc_nold, name)) || !e->rrecs || e->rnone || e->rbad)
        return NULL;
    e->rgiven = 1;
    return &e->r;
}

/* the function's calls into this making's table (it was written again) */
static void xc_pend_commit(void)
{
    int i, a, b;
    for (i = 0; i < xc_npend; i++) {
        struct XCPend *p = &xc_pend[i];
        XCallee *e = xc_new_entry(p->name);
        if (pecc_state->ir_dump) {
            /* (-fopt-ir-dump: each call's, a_i the i-th argument register) */
            fprintf(stderr, "ir: making %d: %s %s:", xc_pass, p->call ? "call of" : "inlined", p->name);
            for (a = 0; a < IR_CALL_ARGS; a++) {
                if (p->k.lo[a])
                    fprintf(stderr, " a%d>=%llu", a, (unsigned long long)p->k.lo[a]);
                if (p->k.hi[a] != ~(uint64_t)0)
                    fprintf(stderr, " a%d<=%llu", a, (unsigned long long)p->k.hi[a]);
                for (b = 0; b < IR_CALL_ARGS; b++)
                    if (p->k.k[a][b])
                        fprintf(stderr, " a%d+%d<=a%d", a, p->k.k[a][b], b);
            }
            fprintf(stderr, "\n");
        }
        if (!e->recs)
            e->k = p->k;
        else
            for (a = 0; a < IR_CALL_ARGS; a++) {
                if (p->k.lo[a] < e->k.lo[a])
                    e->k.lo[a] = p->k.lo[a];
                if (p->k.hi[a] > e->k.hi[a])
                    e->k.hi[a] = p->k.hi[a];
                for (b = 0; b < IR_CALL_ARGS; b++)
                    if (p->k.k[a][b] < e->k.k[a][b])
                        e->k.k[a][b] = p->k.k[a][b];
            }
        e->recs++;
        e->calls += p->call;
    }
    if (xc_pret_on && xc_pret_name) {
        XCallee *e = xc_new_entry(xc_pret_name);
        if (pecc_state->ir_dump) {
            fprintf(stderr, "ir: making %d: %s returns", xc_pass, xc_pret_name);
            if (xc_pret_on == 2)
                fprintf(stderr, " (nothing known)");
            else {
                fprintf(stderr, " %llu..%llu", (unsigned long long)xc_pret.lo, (unsigned long long)xc_pret.hi);
                for (a = 0; a < IR_CALL_ARGS; a++)
                    if (xc_pret.k[a] >= 0)
                        fprintf(stderr, " r+%d<=a%d", xc_pret.k[a], a);
            }
            fprintf(stderr, "\n");
        }
        if (xc_pret_on == 2)
            e->rnone = 1;
        else if (!e->rrecs)
            e->r = xc_pret;
        else {
            if (xc_pret.lo < e->r.lo)
                e->r.lo = xc_pret.lo;
            if (xc_pret.hi > e->r.hi)
                e->r.hi = xc_pret.hi;
            for (a = 0; a < IR_CALL_ARGS; a++)
                if (xc_pret.k[a] < e->r.k[a])
                    e->r.k[a] = xc_pret.k[a];
        }
        e->rrecs++;
    }
    xc_pend_drop();
}

/* f's facts, of function name, from the making before: every relocation
   against it a call recorded, and some call recorded */
static const IRCallFacts *xc_facts(const char *name)
{
    XCallee *e;
    e = xc_find(xc_old, xc_nold, name);
    if (pecc_state->ir_dump && xc_pass >= 2)
        fprintf(stderr, "ir: %s: callers' facts %s (%d relocations, %d calls, %d recorded%s)\n", name,
                e && !e->bad && e->relocs == e->calls && e->recs ? "taken" : "none", e ? e->relocs : 0,
                e ? e->calls : 0, e ? e->recs : 0, e && e->bad ? ", bad" : "");
    if (xc_pass < 2 || !e || e->bad || e->relocs != e->calls || !e->recs)
        return NULL;
    e->given = 1;
    return &e->k;
}

ST_FUNC void ir_callers_begin(int pass)
{
    int i;
    xc_pass = pass;
    for (i = 0; i < xc_nnew; i++)
        pecc_free(xc_new[i].name);
    xc_nnew = 0;
    for (i = 0; i < xc_nold; i++)
        xc_old[i].given = xc_old[i].rgiven = 0;
    xc_pend_drop();
    if (!pass) {
        for (i = 0; i < xc_nold; i++)
            pecc_free(xc_old[i].name);
        pecc_free(xc_old), pecc_free(xc_new), pecc_free(xc_pend);
        xc_old = xc_new = NULL, xc_pend = NULL;
        xc_nold = xc_anew = xc_apend = 0;
    }
}

/* every relocation, in the sections that are loaded, against a static
   function's symbol counted for it; one against the section a static
   function is in, at its first byte (or 4 before it, a call's), makes
   it bad (its address taken another way) */
static void xc_count_relocs(PECCState *s1)
{
    Section *st = symtab_section;        /* (s1's: ir_callers_end) */
    ElfW(Sym) *syms = (ElfW(Sym) *)st->data;
    const char *names = (const char *)st->link->data;
    int nsyms = (int)(st->data_offset / sizeof(ElfW(Sym))), i, j;
    for (i = 1; i < s1->nb_sections; i++) {
        Section *s = s1->sections[i];
        ElfW_Rel *r, *end;
        /* (the unwind tables name each function's first byte: not a use) */
        if (!s || !s->reloc || !(s->sh_flags & SHF_ALLOC) || !strncmp(s->name, ".eh_frame", 9))
            continue;
        r = (ElfW_Rel *)s->reloc->data;
        end = (ElfW_Rel *)(s->reloc->data + s->reloc->data_offset);
        for (; r < end; r++) {
            int si = (int)ELFW(R_SYM)(r->r_info);
            ElfW(Sym) *es;
            if (si <= 0 || si >= nsyms)
                continue;
            es = &syms[si];
            if (ELFW(ST_BIND)(es->st_info) != STB_LOCAL)
                continue;
            if (ELFW(ST_TYPE)(es->st_info) == STT_SECTION) {
                for (j = 1; j < nsyms; j++) {
                    ElfW(Sym) *fs = &syms[j];
                    if (ELFW(ST_BIND)(fs->st_info) == STB_LOCAL && ELFW(ST_TYPE)(fs->st_info) == STT_FUNC
                        && fs->st_shndx == es->st_shndx && fs->st_name
                        && ((int64_t)fs->st_value == r->r_addend || (int64_t)fs->st_value == r->r_addend + 4))
                        xc_new_entry(names + fs->st_name)->bad = 1;
                }
                continue;
            }
            if (!es->st_name)
                continue;
            xc_new_entry(names + es->st_name)->relocs++;
        }
    }
}

ST_FUNC int ir_callers_end(PECCState *s1)
{
    int i, a, b, fails = 0;
    PECCState *was = pecc_state;
    if (!xc_pass)
        return 0;
    /* (the making is over: pecc_state is no state now) */
    pecc_state = s1;
    xc_count_relocs(s1);
    pecc_state = was;
    if (xc_pass == 1) {
        for (i = 0; i < xc_nold; i++)
            pecc_free(xc_old[i].name);
        pecc_free(xc_old);
        xc_old = xc_new, xc_nold = xc_nnew;
        xc_new = NULL, xc_nnew = xc_anew = 0;
        return 1;
    }
    /* OPTI_IRRETURNS: a function whose returns were given, recorded again
       knowing at least as much at every return */
    for (i = 0; i < xc_nold; i++) {
        XCallee *o = &xc_old[i], *e;
        int ok;
        if (!o->rgiven)
            continue;
        e = xc_find(xc_new, xc_nnew, o->name);
        ok = e && e->rrecs && !e->rnone && e->r.lo >= o->r.lo && e->r.hi <= o->r.hi;
        for (a = 0; ok && a < IR_CALL_ARGS; a++)
            if (o->r.k[a] >= 0 && e->r.k[a] < o->r.k[a])
                ok = 0;
        if (!ok)
            o->rbad = 1, fails++;
    }
    for (i = 0; i < xc_nold; i++) {
        XCallee *o = &xc_old[i], *e;
        int ok = 1;
        if (!o->given)
            continue;
        e = xc_find(xc_new, xc_nnew, o->name);
        if (e) {
            ok = !e->bad && e->relocs == e->calls;
            for (a = 0; ok && a < IR_CALL_ARGS; a++) {
                if (e->recs && (e->k.hi[a] > o->k.hi[a] || e->k.lo[a] < o->k.lo[a]))
                    ok = 0;
                for (b = 0; e->recs && b < IR_CALL_ARGS; b++)
                    if (e->k.k[a][b] < o->k.k[a][b])
                        ok = 0;
            }
        }
        if (!ok)
            o->bad = 1, fails++;
    }
    return fails;
}

/* keep f, the function sym just written again, for inlining: static, or
   global and not weak (a library linked at a fixed place, no PLT: nothing
   takes its place); with dump, why not to stderr */
static int xk_keep(IRFunc *f, Sym *sym, int dump, int frame)
{
    struct FuncAttr *fa = &sym->type.ref->f;
    int size, sect, nstack;
    int asked = fa->func_alwinl || sym->f.func_alwinl ? 2 : sym->type.t & VT_INLINE ? 1 : 0;
    const char *why;
    XKeep *k;
    if (!pecc_opt_on(pecc_state, OPTI_IRINLINE) || sym->a.weak || func_var
        || fa->func_noinl || sym->f.func_noinl)
        return 0;
    /* alloca's room lives to the function's return, not the caller's; a
       label's address is the function's own */
    /* a function that does not return, not declared inline: a cold path's
       call (an error's report), kept small there */
    if (!asked && (fa->func_noreturn || sym->f.func_noreturn)) {
        if (dump)
            fprintf(stderr, "%s: not kept for inlining: noreturn\n", funcname);
        return 0;
    }
    if (ir_alloca || ir_nlbls) {
        if (dump)
            fprintf(stderr, "%s: not kept for inlining: %s\n", funcname, ir_alloca ? "alloca" : "a label's address");
        return 0;
    }
    /* preserve_none's entry registers and a musttail jump are the
       function's own (no caller's call becomes them) */
    {
        int i, j, tail = 0;
        for (i = 0; i < f->nblocks && !tail; i++)
            for (j = 0; j < f->b[i].nins; j++)
                if (f->b[i].ins[j].op == IR_CALL && (f->b[i].ins[j].conv & IR_CONV_TAIL))
                    tail = 1;
        if (gfunc_pn || tail) {
            if (dump)
                fprintf(stderr, "%s: not kept for inlining: %s\n", funcname, tail ? "musttail" : "preserve_none");
            return 0;
        }
    }
    if (!(why = xk_fit(f, asked == 2 ? XK_ALWAYS : asked ? XK_INLINE
                                  : (sym->type.t & VT_STATIC) ? XK_ONCE : XK_MAX, &size, &sect, &nstack)))
        why = xk_frame_fits(f, frame);
    if (why) {
        if (dump)
            fprintf(stderr, "%s: not kept for inlining: %s\n", funcname, why);
        return 0;
    }
    IR_GROW(xk, nxk, axk);
    k = &xk[nxk++];
    k->sym = sym->c, k->sec = cur_text_section, k->off = func_ind;
    k->size = size, k->sect_refs = sect, k->f = f, k->asked = asked, k->nstack = nstack;
    k->frame = 0, k->reg = NULL, k->nreg = 0, k->sup = NULL, k->nsc = 0;
    k->v = (sym->type.t & VT_STATIC) ? sym->v : 0;
    if (dump)
        fprintf(stderr, "%s: kept for inlining: %d instructions\n", funcname, size);
    if (xk_uses_frame(f)) {
        k->frame = frame;
        k->nreg = ir_nregions;
        k->reg = pecc_malloc(ir_nregions * sizeof *k->reg);
        memcpy(k->reg, ir_regions, ir_nregions * sizeof *k->reg);
    }
    /* (the scopes, for its regions and the calls in it) */
    k->nsc = ir_nscopes;
    k->sup = pecc_malloc(ir_nscopes * sizeof *k->sup);
    memcpy(k->sup, ir_scope_up, ir_nscopes * sizeof *k->sup);
    return 1;
}

/* the end of a file: nothing kept */
ST_FUNC void ir_end_file(void)
{
    int i;
    for (i = 0; i < nxk; i++)
        ir_free(xk[i].f), pecc_free(xk[i].reg), pecc_free(xk[i].sup);
    pecc_free(xk);
    xk = NULL, nxk = axk = 0;
}

/* the kept function call in calls, if any */
static XKeep *xk_find(IRIns *call)
{
    int i;
    if (call->c)
        return NULL;
    for (i = 0; i < nxk; i++) {
        XKeep *k = &xk[i];
        if (call->rel.type == IR_REL_SECT ? (k->sec == cur_text_section && k->off == call->rel.addend)
                                         : (call->rel.sym && call->rel.sym == k->sym && call->rel.addend == 0))
            return k;
    }
    return NULL;
}

/* every block's predecessors again from the edges */
static void xk_preds(IRFunc *f)
{
    int i, e;
    for (i = 0; i < f->nblocks; i++)
        f->b[i].npred = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            ir_add_pred(f, b->succ[e].to, i);
    }
}

/* the arguments the call at index j of block bi passes on the stack (pecc
   makes room with spadj and stores to [sp + d], then calls, then gives
   the room back with one spadj): since the stack pointer was last where
   the block began (each block begins and ends with it there), nothing but
   arithmetic, other memory and those stores, no call; slot s (s < n) the
   value of the last 64-bit store to [sp + 8s] at the call; the spadj
   giving the room back the first instruction after the call (results
   aside). vals: the slots' values; *from: where the room is made; *after:
   the index of the spadj after the call (-1: no room made). 1 when it is
   so */
static int xk_stack_args(IRFunc *f, int bi, int j, int n, int *vals, int *from, int *after)
{
    IRBlock *b = &f->b[bi];
    int q, cur = 0, s;
    *from = 0, *after = -1;
    for (q = 0; q < j; q++)
        if (b->ins[q].op == IR_SPADJ && (cur += (int)b->ins[q].imm) == 0)
            *from = q + 1;
        else if (b->ins[q].op == IR_SPSET)
            cur = 0, *from = q + 1;    /* (rsp a value: the room from there) */
    if (cur == 0)
        return n == 0;
    if (cur > 0)
        return 0;
    for (q = j + 1; q < b->nins; q++) {
        IRIns *in = &b->ins[q];
        if (in->op == IR_NOP || in->op == IR_CALLRES)
            continue;
        if (in->op == IR_SPADJ && in->imm == -cur)
            *after = q;
        break;
    }
    if (*after < 0)
        return 0;
    for (s = 0; s < n; s++)
        vals[s] = 0;
    {
        int at = 0;
        for (q = *from; q < j; q++) {
            IRIns *in = &b->ins[q];
            if (in->op == IR_SPADJ) {
                at += (int)in->imm;
                continue;
            }
            if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VLOOP || in->op == IR_VMASK
                || (in->m.kind == IRA_SP && in->op != IR_STORE) || (in->m.kind == IRA_SP && in->m.index)
                || in->vol)
                return 0;
            if (in->op == IR_STORE && in->m.kind == IRA_SP) {
                int off = at + (int)in->m.disp - cur; /* from the sp at the call */
                for (s = 0; s < n; s++)
                    if (off == 8 * s)
                        vals[s] = in->w == 64 ? ir_res(f, in->a) : 0;
                    else if (off < 8 * s + 8 && off + in->w / 8 > 8 * s)
                        vals[s] = 0; /* part of the slot */
            }
        }
    }
    for (s = 0; s < n; s++)
        if (!vals[s])
            return 0;
    return 1;
}

/* the call at index j of block bi, of kept function k, becomes its copy:
   the block is split after the call (the rest to a new block whose
   parameters are the call's results); the callee's blocks are copied with
   new values, its entry values the call's argument registers' values, its
   loads of parameters on the stack the values stored there
   (xk_stack_args: those stores and the room made go), its returns
   branches to the rest with the result registers' values */
static void xk_inline_call(IRFunc *f, int bi, int j, XKeep *k, int *stackv, int from, int after, int *frame)
{
    static const signed char argvar[] = { 7, 6, 2, 1, 8, 9, 0 };
    IRFunc *g = k->f;
    /* IR.18: the callee's frame goes below the caller's (its objects too,
       for ir_promote and the compaction): a frame access d of the callee
       is d - fbase in the caller */
    int fbase = *frame;
    /* IR.22: the callee's scopes, its own scope's parent the call's: the
       copy's scope s is sbase + s (-1: the call's scope unknown, the
       copy's objects meet every other) */
    int sbase = -1, cs = f->b[bi].ins[j].scope;
    if (cs > 0 && k->nsc > 0) {
        int s;
        sbase = ir_nscopes;
        for (s = 0; s < k->nsc; s++)
            xl_scope_new(s == 0 ? cs - 1 : sbase + k->sup[s]);
    }
    if (k->frame) {
        int r;
        *frame += k->frame;
        for (r = 0; r < k->nreg; r++) {
            if (ir_nregions >= ir_aregions) {
                ir_aregions = ir_aregions ? 2 * ir_aregions : 16;
                ir_regions = pecc_realloc(ir_regions, ir_aregions * sizeof *ir_regions);
            }
            ir_regions[ir_nregions] = k->reg[r];
            ir_regions[ir_nregions].lo -= fbase, ir_regions[ir_nregions].hi -= fbase;
            ir_regions[ir_nregions].scope = sbase < 0 || k->reg[r].scope < 0 ? -1 : sbase + k->reg[r].scope;
            ir_nregions++;
        }
    }
    /* (IR.15: a vector function's code makes this one's lowering keep whole registers) */
    f->vmode |= g->vmode;
    f->vzu |= g->vzu;
    IRIns call = f->b[bi].ins[j];
    int *vmap = pecc_mallocz(g->nvals * sizeof *vmap), res[4] = { 0, 0, 0, 0 };
    int c, base, i, q, e, undef = 0;
    unsigned char *reach;
    IRBlock *A, *C;

    /* the stack arguments' room and stores go (xk_stack_args) */
    if (after >= 0) {
        IRBlock *cb = &f->b[bi];
        for (q = from; q < j; q++)
            if (cb->ins[q].op == IR_SPADJ || (cb->ins[q].op == IR_STORE && cb->ins[q].m.kind == IRA_SP)) {
                cb->ins[q].op = IR_NOP, cb->ins[q].a = 0;
                memset(&cb->ins[q].m, 0, sizeof cb->ins[q].m);
            }
        cb->ins[after].op = IR_NOP;
    }
    /* the rest: a new block c */
    c = ir_block(f, f->b[bi].start);
    A = &f->b[bi], C = &f->b[c];
    C->term = A->term, C->cond = A->cond, C->nret = A->nret, C->ret = A->ret;
    C->succ[0] = A->succ[0], C->succ[1] = A->succ[1], C->term_orig = A->term_orig;
    A->ret = NULL, A->nret = 0;
    memset(A->succ, 0, sizeof A->succ);
    for (q = j + 1; q < A->nins; q++) {
        IRIns *in = &A->ins[q];
        IR_GROW(C->ins, C->nins, C->ains);
        C->ins[C->nins] = *in;
        if (in->dst)
            f->v[in->dst].block = c, f->v[in->dst].idx = C->nins;
        C->nins++;
    }
    A->nins = j; /* (the call itself goes too) */
    /* the call's results: c's parameters */
    for (q = 0; q < C->nins; q++) {
        IRIns *in = &C->ins[q];
        if (in->op == IR_CALLRES && in->a == call.dst) {
            int r = (int)in->imm, p;
            IR_GROW(C->param, C->nparam, C->aparam);
            C->param_var = pecc_realloc(C->param_var, C->aparam * sizeof *C->param_var);
            p = ir_value(f, in->t, 1, c, C->nparam);
            C->param[C->nparam] = p, C->param_var[C->nparam] = 0;
            C->nparam++;
            res[r] = p;
            f->v[in->dst].replaced = p;
            in->op = IR_NOP, in->dst = 0, in->a = 0;
        }
    }
    /* the callee's blocks */
    base = f->nblocks;
    for (i = 0; i < g->nblocks; i++)
        ir_block(f, f->b[bi].start);
    for (i = 0; i < g->nblocks; i++) {
        IRBlock *gb = &g->b[i], *nb = &f->b[base + i];
        for (q = 0; q < gb->nparam; q++) {
            int p = ir_value(f, g->v[gb->param[q]].t, 1, base + i, q);
            IR_GROW(nb->param, nb->nparam, nb->aparam);
            nb->param_var = pecc_realloc(nb->param_var, nb->aparam * sizeof *nb->param_var);
            nb->param[nb->nparam] = p, nb->param_var[nb->nparam] = 0;
            nb->nparam++;
            vmap[gb->param[q]] = p;
        }
    }
    /* entry values: the call's argument registers (undefined where the
       call passes nothing) */
    for (q = 0; q < g->b[0].nins; q++) {
        IRIns *in = &g->b[0].ins[q];
        int a = 0, x;
        if (in->op != IR_ENTRY || !in->dst)
            continue;
        if (in->imm >= XV_X)
            a = call.aux[7 + (int)in->imm - XV_X];
        else
            for (x = 0; x < 7; x++)
                if (in->imm == argvar[x])
                    a = call.aux[x];
        if (!a) {
            if (!undef) {
                IRIns u = { 0 };
                u.op = IR_UNDEF, u.t = IRT_I64, u.orig = call.orig;
                undef = ir_emit(f, bi, &u);
            }
            a = undef;
        }
        vmap[in->dst] = ir_res(f, a);
    }
    /* the instructions, values renumbered (a value used before its
       definition in the copy's order: its new number made at its use) */
#define MAPV(x_) ((x_) ? (vmap[(x_)] ? vmap[(x_)] : (vmap[(x_)] = ir_value(f, g->v[(x_)].t, 0, -1, -1))) : 0)
    /* the callee's blocks its entry reaches: one it does not (the code
       after a call that never returns) is copied as a stop, nothing in
       it: its values may be defined nowhere, and a return there would
       hand the rest one (picotls's ptls_buffer_push_asn1_ubigint: an edge
       passing a value defined nowhere, found by -fopt-check) */
    {
        int *stack = pecc_malloc((g->nblocks + 1) * sizeof *stack), sp = 0;
        reach = pecc_mallocz(g->nblocks);
        reach[0] = 1, stack[sp++] = 0;
        while (sp) {
            IRBlock *gb = &g->b[stack[--sp]];
            for (e = 0; e < (gb->term == IRT_CBR ? 2 : gb->term == IRT_BR ? 1 : 0); e++)
                if (!reach[gb->succ[e].to])
                    reach[gb->succ[e].to] = 1, stack[sp++] = gb->succ[e].to;
        }
        pecc_free(stack);
    }
    for (i = 0; i < g->nblocks; i++) {
        IRBlock *gb = &g->b[i];
        if (!reach[i]) {
            f->b[base + i].term = IRT_STOP, f->b[base + i].term_orig = call.orig;
            continue;
        }
        for (q = 0; q < gb->nins; q++) {
            IRIns in = gb->ins[q];
            IRBlock *nb;
            int gv = in.dst;
            if (in.op == IR_NOP || in.op == IR_ENTRY)
                continue;
            in.a = MAPV(ir_res(g, in.a));
            in.b = MAPV(ir_res(g, in.b));
            in.c = MAPV(ir_res(g, in.c));
            in.k = MAPV(ir_res(g, in.k));
            if (in.m.kind == IRA_VAL)
                in.m.base = MAPV(ir_res(g, in.m.base));
            in.m.index = MAPV(ir_res(g, in.m.index));
            if (in.naux) {
                int *aux = pecc_malloc(in.naux * sizeof *aux), x;
                for (x = 0; x < in.naux; x++)
                    aux[x] = MAPV(ir_res(g, in.aux[x]));
                in.aux = aux;
            }
            if (in.m.kind == IRA_FP && in.m.disp < 0) {
                /* IR.18: the callee's own frame, below the caller's (an
                   object's own address stays its own) */
                if (in.op == IR_ADDR && in.objlo == in.m.disp && in.objhi == in.m.disp)
                    in.objlo = in.objhi = (int)in.m.disp - fbase;
                in.m.disp -= fbase;
            } else if (in.op == IR_LOAD && in.m.kind == IRA_FP) {
                /* a parameter on the stack: the value the call stored */
                in.op = in.t == IRT_F64 ? IR_BITCAST : IR_ZEXT;
                in.a = stackv[(in.m.disp - 16) / 8];
                memset(&in.m, 0, sizeof in.m);
            }
            in.orig = call.orig;
            if (in.op == IR_CALL)
                in.scope = sbase < 0 || !in.scope ? 0 : sbase + in.scope;
            nb = &f->b[base + i];
            IR_GROW(nb->ins, nb->nins, nb->ains);
            if (gv) {
                int nv = MAPV(gv);
                f->v[nv].block = base + i, f->v[nv].idx = nb->nins;
                in.dst = nv;
            }
            nb->ins[nb->nins++] = in;
        }
        /* the end */
        {
            IRBlock *nb = &f->b[base + i];
            nb->term = gb->term, nb->term_orig = call.orig;
            if (gb->term == IRT_CBR)
                nb->cond = MAPV(ir_res(g, gb->cond));
            for (e = 0; e < (gb->term == IRT_CBR ? 2 : gb->term == IRT_BR ? 1 : 0); e++) {
                IREdge *x = &nb->succ[e];
                x->to = base + gb->succ[e].to;
                x->nargs = gb->succ[e].nargs;
                x->args = pecc_malloc((x->nargs + 1) * sizeof *x->args);
                for (q = 0; q < x->nargs; q++)
                    x->args[q] = MAPV(ir_res(g, gb->succ[e].args[q]));
            }
            if (gb->term == IRT_RET) {
                /* to the rest, with the results */
                IRBlock *cb = &f->b[c];
                int r, np = 0;
                nb->term = IRT_BR;
                nb->succ[0].to = c;
                nb->succ[0].args = pecc_malloc((cb->nparam + 1) * sizeof *nb->succ[0].args);
                for (r = 0; r < 4; r++)
                    if (res[r]) {
                        int v = r < gb->nret ? MAPV(ir_res(g, gb->ret[r])) : 0;
                        if (!v) {
                            if (!undef) {
                                IRIns u = { 0 };
                                u.op = IR_UNDEF, u.t = IRT_I64, u.orig = call.orig;
                                undef = ir_emit(f, bi, &u);
                            }
                            v = undef;
                        }
                        nb->succ[0].args[np++] = v;
                    }
                nb->succ[0].nargs = np;
                nb->nret = 0;
            }
        }
    }
#undef MAPV
    pecc_free(reach);
    /* the call's block goes to the copy's entry */
    A = &f->b[bi];
    A->term = IRT_BR;
    A->succ[0].to = base;
    A->succ[0].nargs = 0;
    A->succ[0].args = NULL;
    xk_preds(f);
    pecc_free(call.aux);
    pecc_free(vmap);
}

/* for every block, the instructions of the smallest loop it is in
   (natural loops: an edge u -> h where h dominates u, the blocks reaching
   u without h), -1 for one in none, into sz[f->nblocks]: one dominator
   tree and one walk a loop for all the blocks (xk_inline asks for blocks
   one call at a time, and asking again per call was quadratic in big
   functions: a quarter of quickjs.c's -O2 compile) */
static void xk_loop_sizes(IRFunc *f, int *sz)
{
    int nb = f->nblocks, nrpo, u, e;
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order), *body = pecc_malloc((nb + 1) * sizeof *body);
    char *in = pecc_mallocz(nb);
    ir_doms(f, idom, rpo, &nrpo, order);
    for (u = 0; u < nb; u++)
        sz[u] = -1;
    for (u = 0; u < nb; u++) {
        IRBlock *b = &f->b[u];
        if (idom[u] < 0)
            continue;
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
            int h = b->succ[e].to, n = 0, next = 1, size = 0, k;
            if (!ir_dominates(idom, h, u))
                continue;
            /* the loop's blocks in body[0..n): h, then u and what reaches
               it, the list itself the work list (h is never walked) */
            in[h] = 1, size += f->b[h].nins, body[n++] = h;
            if (!in[u])
                in[u] = 1, size += f->b[u].nins, body[n++] = u;
            while (next < n) {
                IRBlock *x = &f->b[body[next++]];
                for (k = 0; k < x->npred; k++) {
                    int p = x->pred[k];
                    if (!in[p] && idom[p] >= 0)
                        in[p] = 1, size += f->b[p].nins, body[n++] = p;
                }
            }
            for (k = 0; k < n; k++) {
                if (sz[body[k]] < 0 || size < sz[body[k]])
                    sz[body[k]] = size;
                in[body[k]] = 0;
            }
        }
    }
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(body);
    pecc_free(in);
}

/* 1 when f may be on the stack again under its own calls: its name on a
   cycle of the main file's names (ir_may_recurse); for a function the text
   cannot tell of, when it calls itself or a static function not defined
   yet (the only way back to it: a function defined before f calls f only
   through such a one). A frame it takes is taken at each level (a parser's
   recursion: lib/web's pseudo_fn, parse_list, compound_in on a 64 KiB
   stack) */
static int xk_may_recurse(IRFunc *f)
{
    int i, j, r = ir_may_recurse(tok_alloc(funcname, strlen(funcname))->tok);
    if (r >= 0)
        return r;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            ElfW(Sym) *es;
            if (in->op != IR_CALL || in->c || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            es = &((ElfW(Sym) *)symtab_section->data)[in->rel.sym];
            if ((es->st_shndx == SHN_UNDEF && ELFW(ST_BIND)(es->st_info) == STB_LOCAL)
                || !strcmp((char *)symtab_section->link->data + es->st_name, funcname))
                return 1;
        }
    return 0;
}

/* calls of kept functions copied in, within the limits: a function of at
   most XK_SMALL instructions (about what the call costs) anywhere, one of
   at most XK_MAX in a loop of at most XK_LOOP; one declared inline (or
   always_inline) up to its limit anywhere, within XK_GROWTH_ASKED. grown:
   what was added so far, plain and asked, and the frame bytes copies took
   (IR.18, within XK_FRAME_GROWTH); how many */
static int xk_inline(IRFunc *f, int *grown, int *frame)
{
    int i, j, n = 0, stackv[16], from, after, once, rec;
    int *lsz = NULL; /* xk_loop_sizes', made when first asked, until an inline */
    if (!nxk)
        return 0;
    rec = xk_may_recurse(f);
    for (i = 0; i < f->nblocks && n < 64; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            XKeep *k;
            if (in->op != IR_CALL || in->conv || !(k = xk_find(in)))
                continue;
            if (k->sect_refs && k->sec != cur_text_section)
                continue;
            /* (an interpreter's loop, its labels' addresses taken: its
               frame is every call's, its calls are its slow paths; nothing
               called once nor with a frame of its own goes in there:
               QuickJS's JS_CallInternal took them, and a JS call's stack
               grew, 1464 to 1175 calls deep) */
            if (ir_nlbls && k->frame)
                continue;
            /* (into a function that may recurse, XK_FRAME_REC at most:
               what its frame grows by, each level of the recursion takes) */
            if (rec && k->frame && grown[2] + k->frame > XK_FRAME_REC)
                continue;
            once = !ir_nlbls && !k->asked && k->v && ir_called_once(k->v);
            /* (IR.24: nor a large one into a function that may recurse, a
               frame or not: a CSS selector matcher's simple_matches, 971 instructions,
               once its frame was values, went into compound_matches, a
               loop over a selector's parts, and took 11 % more cycles there) */
            if (once && rec && k->size > XK_LOOP)
                once = 0;
            if (once) {
                /* (IR.18: its one call, whatever its size) */
                if (grown[3] + k->size > XK_GROWTH_ONCE)
                    continue;
            } else if (!k->asked && k->size > XK_MAX)
                continue; /* (kept for a call once only) */
            else if (k->asked) {
                if (grown[1] + k->size > XK_GROWTH_ASKED)
                    continue;
            } else if (grown[0] + k->size > (ir_heat_hot(f, i) ? 2 : 1) * XK_GROWTH)
                continue;
            else if (k->size > XK_SMALL && !(k->size <= XK_MAX && ir_heat_hot(f, i))) {
                /* (IR.9: one a profile says runs at least once a call, up
                   to XK_MAX wherever it is) */
                int ls;
                if (!lsz) {
                    lsz = pecc_malloc(f->nblocks * sizeof *lsz);
                    xk_loop_sizes(f, lsz);
                }
                ls = lsz[i];
                if (ls < 0 || ls > XK_LOOP)
                    continue;
            }
            if (k->frame && grown[2] + k->frame > XK_FRAME_GROWTH)
                continue; /* (IR.18: the frame this function may grow by) */
            if (!xk_stack_args(f, i, j, k->nstack, stackv, &from, &after))
                continue;
            if (!pecc_opt(pecc_state, OPTI_IRINLINE))
                continue;
            /* (OPTI_IRCALLERS: a call of the function, its kept IR made
               with what its calls give) */
            if (xc_pass) {
                xc_record_call = 0;
                ir_call_record(f, &f->b[i].ins[j]);
            }
            xk_inline_call(f, i, j, k, stackv, from, after, frame);
            grown[once ? 3 : k->asked != 0] += k->size;
            grown[2] += k->frame;
            n++;
            if (lsz) { /* (the blocks and the loops changed) */
                pecc_free(lsz);
                lsz = NULL;
            }
            break; /* (the rest of the block moved to a new block) */
        }
    if (lsz)
        pecc_free(lsz);
    return n;
}

/* IR.20: memcpy and memset of a constant size made inline up to this many
   bytes (16 eight-byte moves and a tail), and the width of the next piece of
   the n bytes left: 8, 4, 2 or 1 */
#define XS_MEM_MAX 128
static int64_t ir_mem_piece(int64_t n)
{
    return n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
}

/* a call of memcpy whose size is a constant of 1 to XS_MEM_MAX bytes: a
   load of that many bytes (8 at a time, then 4, 2, 1: ir_mem_piece) from the source
   and a store to the destination (what memcpy does, the two apart; their
   objects may then be values: memcpy(&bits, &f, 4), a 16-byte state
   copied), its result the destination. The number made so */
static int ir_small_memcpy(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int64_t sz;
            int dst, src, v, call, at;
            const char *name;
            IRIns ld = { 0 }, st = { 0 };
            if (in->op != IR_CALL || in->c || in->conv || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || in->naux < 3 || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            if (strcmp(name, "memcpy") || !in->aux[0] || !in->aux[1] || !ir_constv(f, in->aux[2], &sz)
                || sz < 1 || sz > XS_MEM_MAX)
                continue;
            dst = ir_res(f, in->aux[0]), src = ir_res(f, in->aux[1]), call = in->dst;
            at = j;
            {
                int64_t off, w;
                int orig = in->orig; /* (in moves as instructions go in before it) */
                for (off = 0; off < sz; off += w) {
                    w = ir_mem_piece(sz - off);
                    memset(&ld, 0, sizeof ld), memset(&st, 0, sizeof st);
                    ld.op = IR_LOAD, ld.t = IRT_I64, ld.w = (int)w * 8, ld.orig = orig;
                    ld.m.kind = IRA_VAL, ld.m.base = src, ld.m.scale = 1, ld.m.disp = off;
                    v = ir_insert(f, i, at++, &ld);
                    st.op = IR_STORE, st.t = IRT_VOID, st.w = (int)w * 8, st.a = v, st.orig = ld.orig;
                    st.m.kind = IRA_VAL, st.m.base = dst, st.m.scale = 1, st.m.disp = off;
                    ir_insert(f, i, at++, &st);
                }
            }
            in = &f->b[i].ins[at];
            pecc_free(in->aux);
            in->aux = NULL, in->naux = 0;
            in->op = IR_NOP;
            in->dst = 0;
            /* its results: rax the destination, the others anything */
            for (k = at + 1; k < f->b[i].nins; k++) {
                IRIns *r = &f->b[i].ins[k];
                if (r->op != IR_CALLRES || r->a != call)
                    continue;
                if (r->imm == 0)
                    ir_alias(f, r, dst);
                else
                    r->op = IR_UNDEF, r->a = 0;
            }
            f->v[call].replaced = 0;
            j = at;
            n++;
        }
    return n;
}

/* a call of memset whose value and size are constants, the size 1 to
   XS_MEM_MAX bytes (IR.20): stores of that byte, 8 bytes at a time, then
   4, 2, 1 (ir_mem_piece; a struct web_len's 12) (an array's
   initializer: int64_t x[3] = { ... } clears it first), its result the
   destination. The number made so */
static int ir_small_memset(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int64_t sz, c, off;
            int dst, call, at, cv, w, orig;
            const char *name;
            IRIns ci = { 0 };
            if (in->op != IR_CALL || in->c || in->conv || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || in->naux < 3 || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            if (strcmp(name, "memset") || !in->aux[0] || !ir_constv(f, in->aux[1], &c)
                || !ir_constv(f, in->aux[2], &sz) || sz < 1 || sz > XS_MEM_MAX)
                continue;
            dst = ir_res(f, in->aux[0]), call = in->dst;
            at = j;
            orig = in->orig; /* (in moves as instructions go in before it) */
            for (off = 0; off < sz; off += w / 8) {
                IRIns st = { 0 };
                /* (the byte in a constant of each piece's width) */
                w = (int)ir_mem_piece(sz - off) * 8;
                memset(&ci, 0, sizeof ci);
                ci.op = IR_CONST, ci.t = IRT_I64, ci.orig = orig;
                ci.imm = (int64_t)((uint64_t)(c & 0xff) * 0x0101010101010101ull);
                if (w < 64)
                    ci.imm &= ((int64_t)1 << w) - 1;
                cv = ir_insert(f, i, at++, &ci);
                st.op = IR_STORE, st.t = IRT_VOID, st.w = w, st.a = cv, st.orig = ci.orig;
                st.m.kind = IRA_VAL, st.m.base = dst, st.m.scale = 1, st.m.disp = off;
                ir_insert(f, i, at++, &st);
            }
            in = &f->b[i].ins[at];
            pecc_free(in->aux);
            in->aux = NULL, in->naux = 0;
            in->op = IR_NOP;
            in->dst = 0;
            for (k = at + 1; k < f->b[i].nins; k++) {
                IRIns *r = &f->b[i].ins[k];
                if (r->op != IR_CALLRES || r->a != call)
                    continue;
                if (r->imm == 0)
                    ir_alias(f, r, dst);
                else
                    r->op = IR_UNDEF, r->a = 0;
            }
            j = at;
            n++;
        }
    return n;
}

/* a floating comparison of a value with itself: ordered (not a NaN) or
   unordered (a NaN) alone, one ucomis and the parity flag (isnan's x != x
   one jp or setp, not jne and jp, setne, setp and or), or a constant. The
   number made so */
static int ir_fcmp_same(IRFunc *f)
{
    /* each predicate on x, x: ORD, UNO, 0 or 1 (-1: 0, -2: 1) */
    static const signed char to[IRF_COUNT] = {
        /* oeq one olt ole ogt oge */ IRF_ORD, -1, -1, IRF_ORD, -1, IRF_ORD,
        /* ueq une ult ule ugt uge */ -2, IRF_UNO, IRF_UNO, -2, IRF_UNO, -2,
        /* ord uno */ IRF_ORD, IRF_UNO };
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int c;
            if (in->op != IR_FCMP || !in->a || ir_res(f, in->a) != ir_res(f, in->b)
                || in->cc >= IRF_COUNT || (c = to[in->cc]) == in->cc)
                continue;
            if (c < 0) {
                in->op = IR_CONST, in->imm = c == -2;
                in->a = in->b = in->c = 0, in->w = 0, in->cc = 0;
            } else
                in->cc = c;
            n++;
        }
    return n;
}

/* the calls of __atomic_ helpers, which the lowering makes their
   instructions (gen_atomic_inline): the arguments those do not read are
   none (the memory order of all but a store, al's count of vector
   registers), so nothing is made for them */
static void ir_atomic_args(IRFunc *f)
{
    int i, j, k;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            const char *name;
            int keep, size, op;
            if (in->op != IR_CALL || in->c || in->conv || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || in->naux < 7 || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            if ((op = atomic_inline_op(name, &size)) < 0)
                continue;
            /* (rdi; rsi but for a load; rdx for compare_exchange and a store) */
            keep = op == 0 ? 1 : op == 1 || op == 3 ? 3 : 2;
            for (k = keep; k < 7; k++)
                in->aux[k] = 0;
        }
}

/* IR.23: memcmp and bcmp of a constant size made inline: up to this many
   bytes when only the result's being zero is read (bcmp's always), up to
   XS_CMP_ORD_MAX when its sign is too */
#define XS_CMP_MAX 32
#define XS_CMP_ORD_MAX 16

/* whether value x is read only by zero or sign extensions of at most its
   low w bits (or not at all) */
static int ir_low_only(IRFunc *f, int x, int w)
{
    int i, j, k;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            if (ir_res(f, in->a) == x && !((in->op == IR_ZEXT || in->op == IR_SEXT) && in->w <= w))
                return 0;
            if (ir_res(f, in->b) == x || ir_res(f, in->c) == x || ir_res(f, in->k) == x || ir_res(f, in->m.index) == x
                || (in->m.kind == IRA_VAL && ir_res(f, in->m.base) == x))
                return 0;
            for (k = 0; k < in->naux; k++)
                if (ir_res(f, in->aux[k]) == x)
                    return 0;
        }
        if (b->term == IRT_CBR && ir_res(f, b->cond) == x)
            return 0;
        for (k = 0; k < b->nret; k++)
            if (ir_res(f, b->ret[k]) == x)
                return 0;
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int a;
            for (a = 0; a < b->succ[k].nargs; a++)
                if (ir_res(f, b->succ[k].args[a]) == x)
                    return 0;
        }
    }
    return 1;
}

/* whether value v is read only as a test of it against zero: a branch on
   it, == or != 0, or a zero or sign extension of it read so; the low bits
   of a setcc's register replaced (IR_INSERT, the rest never read) are no
   read of it */
static int ir_zero_tested(IRFunc *f, int v, int depth)
{
    int i, j, k;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            int64_t c;
            int a = ir_res(f, in->a), bb = ir_res(f, in->b), u;
            if (in->op == IR_NOP)
                continue;
            if ((in->m.kind == IRA_VAL && ir_res(f, in->m.base) == v) || ir_res(f, in->m.index) == v)
                return 0;
            for (k = 0; k < in->naux; k++)
                if (ir_res(f, in->aux[k]) == v)
                    return 0;
            u = (a == v) + (bb == v) + (ir_res(f, in->c) == v) + (ir_res(f, in->k) == v);
            if (!u)
                continue;
            if (in->op == IR_ICMP && (in->cc == IRC_EQ || in->cc == IRC_NE) && u == 1
                && (a == v ? ir_constv(f, in->b, &c) : ir_constv(f, in->a, &c)) && c == 0)
                continue;
            if ((in->op == IR_ZEXT || in->op == IR_SEXT) && depth < 2 && in->dst
                && ir_zero_tested(f, in->dst, depth + 1))
                continue;
            if (in->op == IR_INSERT && a == v && u == 1 && in->dst && ir_low_only(f, in->dst, in->w))
                continue;
            return 0;
        }
        for (k = 0; k < b->nret; k++)
            if (ir_res(f, b->ret[k]) == v)
                return 0;
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int a;
            for (a = 0; a < b->succ[k].nargs; a++)
                if (ir_res(f, b->succ[k].args[a]) == v)
                    return 0;
        }
    }
    return 1;
}

/* the bytes [m + extra, m + extra + n) of a symbol defined in this file
   (not weak, its initializer written: ir_data_final) in a read-only
   section with contents that no relocation touches (ir_fold_rodata's
   rule), or NULL; n -1: up to and with the nul there, its length in *pn */
static int ir_rodata_anon;  /* (also of a symbol without a name in C, L.n: a literal's, written before it is read) */
static const unsigned char *ir_rodata_bytes(const IRAddr *m, int64_t extra, int64_t n, int64_t *pn)
{
    ElfW(Sym) *es;
    Section *s;
    int64_t off;
    if (m->kind != IRA_SYM || m->index || m->rel.type != R_X86_64_PC32 || m->rel.sym <= 0
        || (size_t)m->rel.sym * sizeof *es >= symtab_section->data_offset)
        return NULL;
    es = &((ElfW(Sym) *)symtab_section->data)[m->rel.sym];
    if ((m->rel.sym >= ir_nfinal || !ir_final[m->rel.sym])
        && !(ir_rodata_anon && ELFW(ST_BIND)(es->st_info) == STB_LOCAL
             && !strncmp((char *)symtab_section->link->data + es->st_name, "L.", 2)))
        return NULL;
    if (es->st_shndx == SHN_UNDEF || es->st_shndx >= SHN_LORESERVE
        || es->st_shndx >= pecc_state->nb_sections || ELFW(ST_BIND)(es->st_info) == STB_WEAK)
        return NULL;
    s = pecc_state->sections[es->st_shndx];
    if (!s || s->sh_type != SHT_PROGBITS || (s->sh_flags & (SHF_WRITE | SHF_EXECINSTR)) || !s->data)
        return NULL;
    off = (int64_t)es->st_value + m->rel.addend + m->disp + extra;
    if (off < 0 || off >= (int64_t)s->data_offset)
        return NULL;
    if (n < 0) {
        const unsigned char *z = memchr(s->data + off, 0, s->data_offset - off);
        if (!z)
            return NULL;
        n = z - (s->data + off) + 1;
        *pn = n - 1;
    }
    if (off + n > (int64_t)s->data_offset)
        return NULL;
    if (s->reloc) {
        ElfW_Rel *r = (ElfW_Rel *)s->reloc->data;
        ElfW_Rel *e = (ElfW_Rel *)(s->reloc->data + s->reloc->data_offset);
        for (; r < e; r++)
            if ((int64_t)r->r_offset < off + n && (int64_t)r->r_offset + 8 > off)
                return NULL;
    }
    return s->data + off;
}

/* an instruction of op on a and b (w bits) put before index *at of block
   i; its value */
static int ir_put(IRFunc *f, int i, int *at, int op, int w, int a, int b, int c, int64_t imm, int orig)
{
    IRIns x = { 0 };
    x.op = op, x.w = w, x.t = IRT_I64, x.a = a, x.b = b, x.c = c, x.imm = imm, x.orig = orig;
    return ir_insert(f, i, (*at)++, &x);
}

/* IR.23: calls of memcmp and bcmp of a constant size (XS_CMP_MAX,
   XS_CMP_ORD_MAX) made inline, and of strlen of a string in read-only
   data (a literal) made its length. memcmp whose result is only tested
   against zero, and bcmp: the two sides' pieces (8 bytes at a time, then
   4, 2, 1: ir_mem_piece) xored and ored together, the result whether that
   is not zero (a literal's pieces become constants: ir_fold_rodata); else
   each piece byte-swapped (the first byte the highest) and compared
   unsigned, -1, 0 or 1, the first piece's that is not 0. The number made
   so */
static int ir_small_memcmp(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int64_t sz, len = 0, off, w;
            int call, res = 0, eq, at, orig, v = 0, pa, pb, isstrlen;
            const char *name;
            if (in->op != IR_CALL || in->c || in->conv || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || in->naux < 3 || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            isstrlen = !strcmp(name, "strlen");
            if (isstrlen) {
                IRIns *d = in->aux[0] ? ir_def(f, ir_res(f, in->aux[0])) : NULL;
                if (!d || d->op != IR_ADDR || !ir_rodata_bytes(&d->m, 0, -1, &len))
                    continue;
            } else if ((strcmp(name, "memcmp") && strcmp(name, "bcmp")) || !in->aux[0] || !in->aux[1]
                       || !ir_constv(f, in->aux[2], &sz) || sz < 0 || sz > XS_CMP_MAX) {
                continue;
            }
            call = in->dst;
            for (k = j + 1; k < f->b[i].nins; k++)
                if (f->b[i].ins[k].op == IR_CALLRES && f->b[i].ins[k].a == call && f->b[i].ins[k].imm == 0)
                    res = f->b[i].ins[k].dst;
            at = j;
            orig = in->orig; /* (in moves as instructions go in before it) */
            if (isstrlen) {
                v = ir_put(f, i, &at, IR_CONST, 0, 0, 0, 0, len, orig);
                goto done;
            }
            eq = name[0] == 'b' || !res || ir_zero_tested(f, res, 0);
            if (!eq && sz > XS_CMP_ORD_MAX)
                continue;
            pa = ir_res(f, in->aux[0]), pb = ir_res(f, in->aux[1]);
            if (sz == 0) {
                v = ir_put(f, i, &at, IR_CONST, 0, 0, 0, 0, 0, orig);
            } else if (eq) {
                for (off = 0; off < sz; off += w) {
                    int x, y, d;
                    IRIns ld = { 0 };
                    w = ir_mem_piece(sz - off);
                    ld.op = IR_LOAD, ld.t = IRT_I64, ld.w = (int)w * 8, ld.orig = orig;
                    ld.m.kind = IRA_VAL, ld.m.base = pa, ld.m.scale = 1, ld.m.disp = off;
                    x = ir_insert(f, i, at++, &ld);
                    ld.m.base = pb;
                    y = ir_insert(f, i, at++, &ld);
                    d = ir_put(f, i, &at, IR_XOR, 64, x, y, 0, 0, orig);
                    v = v ? ir_put(f, i, &at, IR_OR, 64, v, d, 0, 0, orig) : d;
                }
                {
                    /* the result's tests against zero test the pieces
                       themselves (the result is 1 or 0 for the rest) */
                    int acc = v, ii, jj, zero = ir_put(f, i, &at, IR_CONST, 0, 0, 0, 0, 0, orig);
                    v = ir_put(f, i, &at, IR_ICMP, 64, acc, zero, 0, 0, orig);
                    f->b[i].ins[at - 1].cc = IRC_NE;
                    for (ii = 0; res && ii < f->nblocks; ii++)
                        for (jj = 0; jj < f->b[ii].nins; jj++) {
                            IRIns *u = &f->b[ii].ins[jj];
                            int64_t c;
                            if (u->op != IR_ICMP || (u->cc != IRC_EQ && u->cc != IRC_NE))
                                continue;
                            if (ir_res(f, u->a) == res && ir_constv(f, u->b, &c) && c == 0)
                                u->a = acc, u->b = zero, u->w = 64;
                            else if (ir_res(f, u->b) == res && ir_constv(f, u->a, &c) && c == 0)
                                u->b = acc, u->a = zero, u->w = 64;
                        }
                }
            } else {
                int piece[4], np = 0;
                for (off = 0; off < sz; off += w) {
                    int x, y, gt, lt;
                    IRIns ld = { 0 };
                    w = ir_mem_piece(sz - off);
                    ld.op = IR_LOAD, ld.t = IRT_I64, ld.w = (int)w * 8, ld.orig = orig;
                    ld.m.kind = IRA_VAL, ld.m.base = pa, ld.m.scale = 1, ld.m.disp = off;
                    x = ir_insert(f, i, at++, &ld);
                    ld.m.base = pb;
                    y = ir_insert(f, i, at++, &ld);
                    if (w > 1) {
                        /* (two bytes swapped in 32 bits: both sides shifted alike) */
                        x = ir_put(f, i, &at, IR_BSWAP, w == 8 ? 64 : 32, x, 0, 0, 0, orig);
                        y = ir_put(f, i, &at, IR_BSWAP, w == 8 ? 64 : 32, y, 0, 0, 0, orig);
                    }
                    gt = ir_put(f, i, &at, IR_ICMP, 64, x, y, 0, 0, orig);
                    f->b[i].ins[at - 1].cc = IRC_UGT;
                    lt = ir_put(f, i, &at, IR_ICMP, 64, x, y, 0, 0, orig);
                    f->b[i].ins[at - 1].cc = IRC_ULT;
                    piece[np++] = ir_put(f, i, &at, IR_SUB, 32, gt, lt, 0, 0, orig);
                }
                v = piece[--np];
                while (np--)
                    v = ir_put(f, i, &at, IR_SELECT, 64, piece[np], piece[np], v, 0, orig);
            }
        done:
            in = &f->b[i].ins[at];
            pecc_free(in->aux);
            in->aux = NULL, in->naux = 0;
            in->op = IR_NOP;
            in->dst = 0;
            /* its results: rax the value, the others anything */
            for (k = at + 1; k < f->b[i].nins; k++) {
                IRIns *r = &f->b[i].ins[k];
                if (r->op != IR_CALLRES || r->a != call)
                    continue;
                if (r->imm == 0)
                    ir_alias(f, r, v);
                else
                    r->op = IR_UNDEF, r->a = 0;
            }
            f->v[call].replaced = 0;
            j = at;
            n++;
        }
    return n;
}

/* IR.20 with -fopt-irmemv: copies and memsets of a constant size up to
   this many bytes in vector moves (xs_memv), those of fewer than
   XS_MEMV_MIN bytes and those of a frame object up to XS_MEM_MAX in
   general registers as before (ir_small_memcpy's pieces: the object may
   become values, ir_promote) */

/* whether address value v is a frame object's or the outgoing arguments' (its address plus constants) */
static int ir_frame_addr(IRFunc *f, int v)
{
    int k;
    for (k = 0; k < 16; k++) {
        IRIns *d = v ? ir_def(f, ir_res(f, v)) : NULL;
        int64_t c;
        if (!d)
            return 0;
        if (d->op == IR_ADDR)
            return d->m.kind == IRA_FP || d->m.kind == IRA_SP;
        if (d->op != IR_ADD || !ir_constv(f, d->b, &c))
            return 0;
        v = d->a;
    }
    return 0;
}

/* whether value v is value base plus constants, *delta their sum */
static int ir_addr_delta(IRFunc *f, int v, int base, int64_t *delta)
{
    int k;
    int64_t c;
    *delta = 0;
    base = ir_res(f, base);
    for (k = 0; k < 16; k++) {
        IRIns *d;
        v = ir_res(f, v);
        if (v == base)
            return 1;
        d = v ? ir_def(f, v) : NULL;
        if (!d || d->op != IR_ADD || !ir_constv(f, d->b, &c))
            return 0;
        *delta += c;
        v = d->a;
    }
    return 0;
}

/* the constant size of copy or memset in (IR_MEMCPY, IR_MEMSET: count
   times element size), or -1 */
static int64_t ir_mem_size(IRFunc *f, IRIns *in)
{
    int64_t n;
    if (!ir_constv(f, in->c, &n) || n < 0 || n > (1 << 20))
        return -1;
    return n * (in->imm ? in->imm : 1);
}

/* IR.20 (irmemv): whether copy or memset in is one xs_memv makes in
   vector moves: no call then (it changes xmm15 and the scratch registers
   only), as the allocator sees it */
static int xs_memv_on(IRFunc *f, IRIns *in)
{
    int64_t sz, c;
    if (!xa_irmemv || (in->op != IR_MEMCPY && in->op != IR_MEMSET))
        return 0;
    sz = ir_mem_size(f, in);
    return sz >= XS_MEMV_MIN && sz <= XS_MEMV_MAX && (in->op == IR_MEMCPY || ir_constv(f, in->b, &c));
}

/* IR.20 (irmemv), before ir_small_memcpy: one movs after another of a
   struct's copy (the lifter's IR_MEMCPY of one element each, the next's
   addresses the last's plus its size, nothing between them but those
   additions) one copy; a call of memcpy or memset of a constant size of
   XS_MEMV_MIN to XS_MEMV_MAX bytes an IR_MEMCPY or IR_MEMSET (xs_memv
   makes it in vector moves), unless a frame object's of up to
   XS_MEM_MAX bytes (ir_small_memcpy's pieces); a copy of a constant size
   smaller than XS_MEMV_MIN or a frame object's up to XS_MEM_MAX loads
   and stores of 8, 4, 2, 1 bytes (as ir_small_memcpy's, the movs as
   before). The number changed */
static int ir_memv(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *y;
            int64_t sz, sy, c, c2;
            if (in->op != IR_MEMCPY || (sz = ir_mem_size(f, in)) < 0)
                continue;
            for (k = j + 1; k < f->b[i].nins; k++) {
                y = &f->b[i].ins[k];
                if (y->op == IR_MEMCPY)
                    break;
                if (y->op != IR_ADD && y->op != IR_CONST && y->op != IR_NOP)
                    break;
            }
            if (k == f->b[i].nins || f->b[i].ins[k].op != IR_MEMCPY)
                continue;
            y = &f->b[i].ins[k];
            sy = ir_mem_size(f, y);
            if (sy < 0 || sz + sy > XS_MEMV_MAX || !ir_addr_delta(f, y->a, in->a, &c) || c != sz
                || !ir_addr_delta(f, y->b, in->b, &c2) || c2 != sz)
                continue;
            {
                IRIns ci = { 0 };
                ci.op = IR_CONST, ci.t = IRT_I64, ci.imm = sz + sy, ci.orig = in->orig;
                c = ir_insert(f, i, j, &ci);   /* (in and y move one on) */
                in = &f->b[i].ins[j + 1];
                in->c = (int)c, in->imm = 1;
                y = &f->b[i].ins[k + 1];
                y->op = IR_NOP, y->a = y->b = y->c = 0;
                j--;    /* (in again: the next movs) */
                n++;
            }
        }
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            const char *name;
            int64_t sz, cv;
            int frame, at, call, isset;
            if (in->op == IR_MEMCPY) {
                if ((sz = ir_mem_size(f, in)) < 1)
                    continue;
                frame = ir_frame_addr(f, in->a) || ir_frame_addr(f, in->b);
                if (sz >= XS_MEMV_MIN && !(frame && sz <= XS_MEM_MAX))
                    continue;
                if (sz > XS_MEM_MAX)
                    continue;
                {
                    /* loads and stores of 8, 4, 2, 1 bytes (one movs: its
                       one element, as the lifter made it) */
                    int dst = ir_res(f, in->a), src = ir_res(f, in->b), orig = in->orig, v;
                    int64_t off, w;
                    in->op = IR_NOP, in->a = in->b = in->c = 0;
                    at = j + 1;
                    for (off = 0; off < sz; off += w) {
                        IRIns ld = { 0 }, st = { 0 };
                        w = ir_mem_piece(sz - off);
                        ld.op = IR_LOAD, ld.t = IRT_I64, ld.w = (int)w * 8, ld.orig = orig;
                        ld.m.kind = IRA_VAL, ld.m.base = src, ld.m.scale = 1, ld.m.disp = off;
                        v = ir_insert(f, i, at++, &ld);
                        st.op = IR_STORE, st.t = IRT_VOID, st.w = (int)w * 8, st.a = v, st.orig = orig;
                        st.m.kind = IRA_VAL, st.m.base = dst, st.m.scale = 1, st.m.disp = off;
                        ir_insert(f, i, at++, &st);
                    }
                    j = at - 1;
                }
                n++;
                continue;
            }
            if (in->op != IR_CALL || in->c || in->conv || in->rel.type == IR_REL_SECT || in->rel.sym <= 0
                || in->naux < 3 || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
                continue;
            name = (char *)symtab_section->link->data
                + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name;
            isset = !strcmp(name, "memset");
            if ((!isset && strcmp(name, "memcpy")) || !in->aux[0] || !in->aux[1]
                || !ir_constv(f, in->aux[2], &sz) || sz < XS_MEMV_MIN || sz > XS_MEMV_MAX
                || (isset && !ir_constv(f, in->aux[1], &cv)))
                continue;
            frame = ir_frame_addr(f, in->aux[0]) || (!isset && ir_frame_addr(f, in->aux[1]));
            if (frame && sz <= XS_MEM_MAX)
                continue;   /* (ir_small_memcpy's, ir_small_memset's) */
            {
                int dst = ir_res(f, in->aux[0]), b = ir_res(f, in->aux[1]), szv = ir_res(f, in->aux[2]);
                call = in->dst;
                pecc_free(in->aux);
                in->aux = NULL, in->naux = 0;
                in->op = isset ? IR_MEMSET : IR_MEMCPY;
                in->t = IRT_VOID, in->w = isset ? 8 : 0, in->imm = 1;
                in->a = dst, in->b = b, in->c = szv;
                in->rel.type = 0, in->rel.sym = 0, in->rel.addend = 0;
                in->dst = 0;
                /* its results: rax the destination, the others anything */
                for (k = j + 1; k < f->b[i].nins; k++) {
                    IRIns *r = &f->b[i].ins[k];
                    if (r->op != IR_CALLRES || r->a != call)
                        continue;
                    if (r->imm == 0)
                        ir_alias(f, r, dst);
                    else
                        r->op = IR_UNDEF, r->a = 0;
                }
                f->v[call].replaced = 0;
            }
            n++;
        }
    return n;
}

/* an integer load (not volatile) of a symbol defined in this file (not
   weak, its initializer written already: a tentative definition's bytes
   are zeros until then) in a read-only section with contents, at a fixed
   place no relocation of that section touches: the bytes there, a constant (a
   const table indexed by constants: MSG_SCHEDULE[round][i]); a floating
   load there marked ro (the IR has no floating constants: a pure load,
   which LICM takes out of a loop). The number folded or marked */
static int ir_fold_rodata(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            ElfW(Sym) *es;
            Section *s;
            int64_t off;
            int w = in->w / 8, k, bad = 0;
            uint64_t v = 0;
            if (in->op == IR_BITCAST && in->t == IRT_I64 && in->a) {
                /* IR.24: the bits of a floating constant (a float's bits
                   in a struct built in registers, ir_promote): the same
                   bytes loaded as an integer, then folded as one */
                IRIns *ld = ir_def(f, ir_res(f, in->a));
                if (ld && ld->op == IR_LOAD && ld->t != IRT_I64 && ld->t != IRT_V && ld->ro && !ld->vol
                    && ld->w == in->w && ld->m.kind == IRA_SYM && !ld->m.index && !ld->m.base) {
                    IRAddr m = ld->m;
                    in->op = IR_LOAD, in->a = in->b = in->c = 0, in->m = m;
                    in->objlo = in->objhi = 0;
                }
            }
            if (in->op != IR_LOAD || in->vol || in->ro || in->m.kind != IRA_SYM
                || in->m.index || in->m.rel.type != R_X86_64_PC32 || in->m.rel.sym <= 0
                || w < 1 || w > 8)
                continue;
            /* (its initializer written, ir_data_final: for the bytes; a
               floating load marked needs only a read-only section) */
            if ((in->t == IRT_I64 && (in->m.rel.sym >= ir_nfinal || !ir_final[in->m.rel.sym]))
                || (size_t)in->m.rel.sym * sizeof *es >= symtab_section->data_offset)
                continue;
            es = &((ElfW(Sym) *)symtab_section->data)[in->m.rel.sym];
            if (es->st_shndx == SHN_UNDEF || es->st_shndx >= SHN_LORESERVE
                || es->st_shndx >= pecc_state->nb_sections || ELFW(ST_BIND)(es->st_info) == STB_WEAK)
                continue;
            s = pecc_state->sections[es->st_shndx];
            if (!s || s->sh_type != SHT_PROGBITS || (s->sh_flags & (SHF_WRITE | SHF_EXECINSTR))
                || !s->data)
                continue;
            off = (int64_t)es->st_value + in->m.rel.addend + in->m.disp;
            if (off < 0 || off + w > (int64_t)s->data_offset)
                continue;
            if (s->reloc) {
                ElfW_Rel *r = (ElfW_Rel *)s->reloc->data;
                ElfW_Rel *e = (ElfW_Rel *)(s->reloc->data + s->reloc->data_offset);
                for (; r < e && !bad; r++)
                    if ((int64_t)r->r_offset < off + w && (int64_t)r->r_offset + 8 > off)
                        bad = 1;
                if (bad)
                    continue;
            }
            if (in->t != IRT_I64) {
                /* a floating constant: the IR has none; the load marked
                   pure (ir_pure: LICM takes it out of a loop) */
                in->ro = 1;
                n++;
                continue;
            }
            for (k = w - 1; k >= 0; k--)
                v = v << 8 | s->data[off + k];
            in->op = IR_CONST;
            in->a = in->b = in->c = 0;
            in->w = 0, in->cc = 0;
            in->imm = (int64_t)v;
            memset(&in->m, 0, sizeof in->m);
            n++;
        }
    return n;
}

/* IR.3 (irsel): an FMA (vfmadd, vfmsub, vfnmadd, vfnmsub; 132, 213, 231;
   scalar or packed) whose operand is a vxorps / vxorpd of a value with
   .rodata's sign bits (the front's -x, x86_64-gen.c): the value itself,
   the FMA's form the one with that operand's sign flipped (the addend's:
   opcode bit 1, vfmadd to vfmsub; a factor's: bit 2, vfmadd to vfnmadd).
   The mask: the sign of each element (packed), of the low one and zeros
   above (scalar: the rest of the register then is the value's, as the
   xor left it). fma(a, b, -c) one vfmsub231sd */
static int ir_fma_neg_val(IRFunc *f, int v, int w, int es, int scalar)
{
    IRIns *x = v ? ir_def(f, v) : NULL, *ld;
    const unsigned char *p;
    int k, opc, map, pp, cls, side, n = w / 8;
    if (!x || x->op != IR_VOP || x->w != w)
        return 0;
    opc = (int)(x->imm & 255), map = (int)(x->imm >> 8 & 3), pp = (int)(x->imm >> 10 & 3);
    cls = (int)(x->imm >> 14 & 31);
    if (cls != XW_BIN || map != 1 || opc != 0x57 || pp > 1)
        return 0;
    for (side = 0; side < 2; side++) {
        ld = ir_def(f, ir_res(f, side ? x->a : x->b));
        if (!ld || ld->op != IR_LOAD || ld->vol || ld->w != w || ld->m.kind != IRA_SYM
            || !(p = ir_rodata_bytes(&ld->m, 0, n, NULL)))
            continue;
        for (k = 0; k < n; k++) {
            int top = k % es == es - 1;
            if (p[k] != ((scalar && k >= es) ? 0 : top ? 0x80 : 0))
                break;
        }
        if (k == n)
            return ir_res(f, side ? x->b : x->a);
    }
    return 0;
}

static int ir_fma_neg(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int opc = (int)(in->imm & 255), map = (int)(in->imm >> 8 & 3), es, scalar, form, k;
            if (in->op != IR_VOP || (int)(in->imm >> 14 & 31) != XW_FMA || map != 2
                || (opc & 15) < 8 || (opc >> 4) < 9 || (opc >> 4) > 11)
                continue;
            es = (in->imm >> 13 & 1) ? 8 : 4;
            scalar = opc & 1;
            form = opc >> 4;    /* 9: 132 (c * b + a), a: 213 (a * c + b), b: 231 (a * b + c) */
            for (k = 0; k < 3; k++) {
                int *op = k == 0 ? &in->a : k == 1 ? &in->b : &in->c;
                int addend = (form == 9 && k == 0) || (form == 10 && k == 1) || (form == 11 && k == 2);
                int v = ir_fma_neg_val(f, ir_res(f, *op), in->w, es, scalar);
                if (!v)
                    continue;
                *op = v;
                opc ^= addend ? 2 : 4;
                in->imm = (in->imm & ~(int64_t)255) | opc;
                n++;
            }
        }
    return n;
}

/* ---- the vectorizer (IR.7, x86_64 with AVX2) ----

   A loop of a header h, whose only instruction is the comparison of a
   counter with a bound the loop does not change (signed or unsigned, 32
   or 64 bits), and of one body block b back to h: the counter goes up by
   1 in b, or down by 1 (xv_form); every other parameter of h is a
   reduction (p = p + x, ^, |, & of 32 or 64 bits, p read nowhere else in
   the loop); b loads from
   addresses contiguous in the counter (a base the loop does not change,
   the counter, sign-extended when it was an int, times the element's
   size), computes with + - & | ^, shifts by constants, 32-bit *, sign and
   zero extension of 32 bits to 64, bswap of 32 bits, values the loop does
   not change and constants, and stores nothing. Integer arithmetic is
   the same modulo 2^w in any order, so the reductions can be done lane by
   lane and added up at the end.

   A block before h then runs IR_VLOOP: L lanes at a time (256 bits of the
   widest element) while L or more rounds are left, the reductions in
   vector registers, added up and given to h with the counter where it
   stopped: the loop as it was does the rest. For the allocation it is a
   call (values live across it are in callee-saved registers or slots),
   so its code may use rax-r11 and all the vector registers. */

#define XV_MAXOPS 64
#define XV_MAXARG 8
enum { XV_LOAD = 1, XV_BCAST, XV_IV, XV_BIN, XV_SHI, XV_EXT, XV_BSWAP, XV_CMP, XV_SEL, XV_FBIN, XV_FCMP, XV_CVT };

typedef struct XVOp {
    int kind, op;       /* XV_; the IR operation (XV_BIN, XV_SHI; XV_EXT: IR_SEXT, IR_ZEXT; XV_FBIN: also
                           IR_FSQRT of a, XB_FMIN, XB_FMAX; XV_CVT: IR_SITOF, IR_FTOSI, IR_FCVT of a, its
                           lanes' bits a's ew, imm 1 rounding as the mode does (cvtps2dq)) */
    int ew;             /* the element's bits */
    int a, b, c;        /* operands: ops (XV_SEL: a ? b : c, a a mask) */
    int arg;            /* XV_BCAST: aux index of its value (-1: imm); XV_LOAD: of the base (-1: rbp) */
    int64_t imm;        /* XV_SHI's count; XV_BCAST's constant; XV_FCMP's vcmpps predicate */
    int ext, disp;      /* XV_LOAD: [base + ext(counter) * ew/8 + disp]; ext 0 as it is, 1 sign-, 2 zero-extended from 32 */
    int reg, reg2;      /* the lowering's vector registers (reg2: xv_pair's high lanes) */
    int mask;           /* lanes all ones or zeros (XV_CMP, & | ^ of such), not 1 or 0 */
    int field;          /* XV_LOAD of every other element: 1 + which (the pair at disp) */
    int nw, sx;         /* XV_LOAD of nw bits in memory (0: ew) widened to ew, sign-extended when sx */
    int mk;             /* XV_LOAD masked by the mask op b (vpmaskmov): a load of an if's arm */
} XVOp;

typedef struct XVProg {
    int v4;             /* 0; 1: it is an XWProg (x86_64-vloop.c) */
    int nops;
    XVOp op[XV_MAXOPS];
    int iw, sgn;        /* the counter's bits; a signed comparison */
    int down;           /* the counter goes down: rounds while i > n, lanes i - L + 1 .. i */
    int L;              /* lanes */
    int nred, rop[4], rew[4], rsrc[4];   /* reductions: operation, bits, the op added */
    int rneg[4];        /* a mask added: subtracted (all ones is -1) */
    int rnarrow[4];     /* counted in 32-bit lanes, widened after the loop */
    int rmm[4];         /* a minimum or maximum (rop XB_MINS, XB_MAXS, XB_MINU, XB_MAXU): its lanes' own,
                           given as it is (xv_minmax; the IR then compares it with the start);
                           2 floating (rop XB_MINS, XB_MAXS: vminps/vmaxps, NaN elements passed
                           over), 3 floating with any NaN element all ones (xv_fminmax) */
    int naux;           /* aux: counter, bound, the reductions' starts, the rest */
    int st;             /* a store: its value's op, -1 none */
    int st_arg, st_ext, st_disp, st_ew;  /* its place, as an XV_LOAD's */
    int st_trunc;       /* the value in 32-bit lanes, stored as st_ew bits (8, 16) */
    int st_mask;        /* the store in an if's arm: its mask op (vpmaskmov); -1 stored whole */
    int fp;            /* floating sums in any order: #pragma omp simd reduction (ir_simds) */
    int rfl[4];         /* a floating sum (IR_FADD) */
    int rord[4];        /* a floating sum in the source's order: each round's lanes added one by one */
    int rswap[4];       /* (in order: the sum is the add's second operand, x + s) */
    int nord;           /* how many such: a register for the lanes */
} XVProg;

/* (xl_frame_compact, with xl_vloop_obj there) */
struct XWProg;
static int *xw_frame_place(struct XWProg *p, int k, int *ext, int *bytes, int *masked);
static int *xv_frame_place(void *vp, int k, int *ext, int *bytes, int *masked)
{
    XVProg *p = vp;
    int j;
    if (p->v4)
        return xw_frame_place(vp, k, ext, bytes, masked);
    for (j = 0; j < p->nops; j++)
        if (p->op[j].kind == XV_LOAD && p->op[j].arg < 0 && k-- == 0) {
            XVOp *o = &p->op[j];
            *ext = o->ext, *masked = o->mk;
            *bytes = o->field ? 8 : (o->nw ? o->nw : o->ew) / 8;   /* (the index's scale: XV_LOAD's code) */
            return &o->disp;
        }
    if (p->st >= 0 && p->st_arg < 0 && k == 0) {
        *ext = p->st_ext, *bytes = p->st_ew / 8, *masked = p->st_mask >= 0;
        return &p->st_disp;
    }
    return NULL;
}

struct XWA;
typedef struct XVA {
    IRFunc *f;
    struct XWA *w4;     /* xv_minmax for x86_64-vloop.c: its loop (else NULL) */
    XVProg *p;
    int h, b, i;        /* header, body, the counter (h's parameter) */
    int c, t, tneg;     /* an if in the body (xv_tri): its block and its arm's (-1 none); tneg: the arm runs where the condition is 0 */
    int amask[2];       /* xv_armmask's op + 1 in lanes of 32 and 64 bits (0: not made yet) */
    int nw, *nmap, *nex;  /* xv_nar: the lanes' bits (8, 16); value -> op + 1, what it is known to be */
    int *map;           /* value -> op + 1 */
    int aux[XV_MAXARG + 8], naux;
    int *chk, nchk;     /* the checks before the body (xv_chain) */
} XVA;

/* whether value v is defined outside the loop (or a constant) */
/* -fopt-vec-dump: why xv_loop refused a loop (its first reason), and
   the last value xv_val and the ones under it could not put in lanes
   (the reason under "stored value" and the like). Only read for the
   dump: no decision goes by them */
static const char *xv_why, *xv_vwhy;
static const char *xv_left_why; /* why the IR left the function as it was */
static char xv_vbuf[96];
static int xv_whyv; /* (xv_vwhy is the reason under xv_why) */

static int xv_no(const char *r)
{
    if (!xv_why)
        xv_why = r;
    return 0;
}

static int xv_nov(const char *r)
{
    if (!xv_why)
        xv_why = r, xv_whyv = 1;
    return 0;
}

static int xv_vno(const char *r)
{
    xv_vwhy = r;
    return -1;
}

static int xv_vnop(const char *r, int op)
{
    snprintf(xv_vbuf, sizeof xv_vbuf, "%s %s", r, op >= 0 && op < IR_OPCOUNT ? ir_opname[op] : "?");
    xv_vwhy = xv_vbuf;
    return -1;
}

static int xw_outside(struct XWA *A, int v);
static int xw_mmval(struct XWA *A, int v, int w, int fl);
static int xv_outside(XVA *A, int v)
{
    int b, k;
    if (A->w4)
        return xw_outside(A->w4, v);
    v = ir_res(A->f, v);
    b = A->f->v[v].block;
    for (k = 0; k < A->nchk; k++)
        if (b == A->chk[k])
            return 0;
    return b != A->h && b != A->b && b != A->c && b != A->t;
}

/* IR.8: checks before a loop's body. From x (h's successor on), blocks
   that each end in a branch one way of which goes to a block that stops
   (a check's failing call, IRT_STOP), the other to the next, each with
   only the one before as its way in, then the body: a block back to h by
   a jump. The body, or -1; chk[], *nchk: the check blocks (at most
   XV_MAXCHK) */
#define XV_MAXCHK 8
static int xv_chain(IRFunc *f, int h, int x, int *chk, int *nchk)
{
    int n = 0, prev = h, s, nx;
    while (f->b[x].term == IRT_CBR) {
        IRBlock *X = &f->b[x];
        if (n == XV_MAXCHK || x == h || X->ibr || X->npred != 1 || X->pred[0] != prev || X->succ[0].nargs
            || X->succ[1].nargs || X->succ[0].to == X->succ[1].to)
            return -1;
        for (s = 0, nx = -1; s < 2; s++)
            if (f->b[X->succ[s].to].term == IRT_STOP && f->b[X->succ[!s].to].term != IRT_STOP)
                nx = X->succ[!s].to;
        if (nx < 0 || nx == h)
            return -1;
        chk[n++] = x;
        prev = x, x = nx;
    }
    if (!n || f->b[x].term != IRT_BR || f->b[x].succ[0].to != h || f->b[x].npred != 1 || f->b[x].pred[0] != prev
        || f->b[x].ibr)
        return -1;
    *nchk = n;
    return x;
}

/* IR.7: a body that is an if without else, as `if (s[i] > 0) d[i] =
   s[i];` leaves it (a store is not if-converted): c, the only successor
   of h on, branches to t or j, t only to j, j (no parameters, its
   predecessors c and t) back to h, no edge with arguments. The arm t, or
   -1; *neg: t runs where c's condition is 0 */
static int xv_tri(IRFunc *f, int h, int c, int *neg)
{
    IRBlock *C = &f->b[c];
    int s, t, j;
    if (C->term != IRT_CBR || C->succ[0].nargs || C->succ[1].nargs)
        return -1;
    for (s = 0; s < 2; s++) {
        t = C->succ[s].to, j = C->succ[!s].to;
        if (t == h || j == h || t == c || j == c || t == j)
            continue;
        if (f->b[t].term == IRT_BR && f->b[t].succ[0].to == j && !f->b[t].succ[0].nargs && f->b[t].npred == 1
            && f->b[t].pred[0] == c && !f->b[j].nparam && f->b[j].npred == 2 && f->b[j].term == IRT_BR
            && f->b[j].succ[0].to == h) {
            *neg = s;
            return t;
        }
    }
    return -1;
}

/* whether load d may be done in every lane: it is not in the if's arm, or
   the same bytes are read where the arm's lanes are too (the if's block
   or the one after the arm, every round) */
static int xv_arm_safe(XVA *A, IRIns *d)
{
    IRFunc *f = A->f;
    int q, j;
    if (A->t < 0 || f->v[d->dst].block != A->t)
        return 1;
    for (q = 0; q < 2; q++) {
        IRBlock *X = &f->b[q ? A->b : A->c];
        for (j = 0; j < X->nins; j++) {
            IRIns *x = &X->ins[j];
            if (x->op == IR_LOAD && !x->vol && x->w == d->w && x->m.kind == d->m.kind && x->m.disp == d->m.disp
                && x->m.scale == d->m.scale && ir_res(f, x->m.index) == ir_res(f, d->m.index)
                && (d->m.kind != IRA_VAL || ir_res(f, x->m.base) == ir_res(f, d->m.base)))
                return 1;
        }
    }
    return 0;
}

static int xv_newop(XVA *A, int kind, int ew)
{
    XVProg *p = A->p;
    if (p->nops >= XV_MAXOPS)
        return xv_vno("more vector ops than XV_MAXOPS");
    memset(&p->op[p->nops], 0, sizeof p->op[0]);
    p->op[p->nops].kind = kind, p->op[p->nops].ew = ew, p->op[p->nops].arg = -1;
    return p->nops++;
}

static int xv_argof(XVA *A, int v)
{
    int k;
    v = ir_res(A->f, v);
    for (k = 0; k < A->naux; k++)
        if (A->aux[k] == v)
            return k;
    if (A->naux >= 2 + 4 + XV_MAXARG)
        return xv_vno("more loop invariants than XV_MAXARG");
    A->aux[A->naux] = v;
    return A->naux++;
}

static int xv_val(XVA *A, int v, int ew);

/* op o as numbers: a mask's lanes 1 or 0 (shifted right by ew - 1) */
static int xv_num(XVA *A, int o)
{
    int s;
    if (o < 0 || !A->p->op[o].mask)
        return o;
    if ((s = xv_newop(A, XV_SHI, A->p->op[o].ew)) < 0)
        return -1;
    A->p->op[s].op = IR_LSHR, A->p->op[s].a = o, A->p->op[s].imm = A->p->op[o].ew - 1;
    return s;
}

/* v in lanes of ew bits as numbers */
static int xv_nval(XVA *A, int v, int ew)
{
    return xv_num(A, xv_val(A, v, ew));
}

/* the lanes where the body's if (A->c) runs its arm, as a mask of ew bits
   (32 or 64); -1: not vectorizable */
static int xv_cmp(XVA *A, IRIns *d);

static int xv_armmask(XVA *A, int ew)
{
    IRFunc *f = A->f;
    int cv = ir_res(f, f->b[A->c].cond), m, neg = A->tneg;
    IRIns *d = ir_def(f, cv);
    if (A->amask[ew == 64])
        return A->amask[ew == 64] - 1;
    if (neg && d && d->op == IR_ICMP && f->v[cv].block == A->c && d->w == ew) {
        /* (where it is false: the comparison's opposite) */
        static const unsigned char inv[][2] = { { IRC_EQ, IRC_NE }, { IRC_NE, IRC_EQ }, { IRC_SLT, IRC_SGE },
            { IRC_SGE, IRC_SLT }, { IRC_SLE, IRC_SGT }, { IRC_SGT, IRC_SLE }, { IRC_ULT, IRC_UGE },
            { IRC_UGE, IRC_ULT }, { IRC_ULE, IRC_UGT }, { IRC_UGT, IRC_ULE } };
        IRIns x = *d;
        int k;
        for (k = 0; k < (int)(sizeof inv / sizeof inv[0]); k++)
            if (d->cc == inv[k][0]) {
                x.cc = inv[k][1];
                if ((m = xv_cmp(A, &x)) < 0)
                    return -1;
                A->amask[ew == 64] = m + 1;
                return m;
            }
    }
    m = xv_val(A, cv, ew);
    if (m < 0)
        return -1;
    if (!A->p->op[m].mask) {
        /* (a number: the arm runs where it is not 0) */
        int zero = xv_newop(A, XV_BCAST, ew), z;
        if (zero < 0 || (z = xv_newop(A, XV_CMP, ew)) < 0)
            return -1;
        A->p->op[z].op = 1, A->p->op[z].a = m, A->p->op[z].b = zero, A->p->op[z].mask = 1;
        m = z, neg = !neg;
    }
    if (neg) {
        int ones = xv_newop(A, XV_BCAST, ew), n;
        if (ones < 0 || (n = xv_newop(A, XV_BIN, ew)) < 0)
            return -1;
        A->p->op[ones].imm = -1;
        A->p->op[n].op = IR_XOR, A->p->op[n].a = m, A->p->op[n].b = ones, A->p->op[n].mask = 1;
        m = n;
    }
    A->amask[ew == 64] = m + 1;
    return m;
}

/* a comparison d (of d->w bits) as a mask: > and == of AVX2, the others
   by swapping the operands and the mask's complement */
static int xv_cmp(XVA *A, IRIns *d)
{
    int cw = d->w, x, y, o, sw = 0, neg = 0, eq = 0, un = 0;
    switch (d->cc) {
    case IRC_SGT: break;
    case IRC_SLT: sw = 1; break;
    case IRC_SLE: neg = 1; break;
    case IRC_SGE: sw = 1, neg = 1; break;
    case IRC_EQ: eq = 1; break;
    case IRC_NE: eq = 1, neg = 1; break;
    /* unsigned: AVX2 compares signed; with both sign bits flipped the
       signed order is the unsigned one */
    case IRC_UGT: un = 1; break;
    case IRC_ULT: un = 1, sw = 1; break;
    case IRC_ULE: un = 1, neg = 1; break;
    case IRC_UGE: un = 1, sw = 1, neg = 1; break;
    default: return -1;
    }
    if (cw != 32 && cw != 64)
        return xv_vno("a comparison of 8 or 16 bits");
    if ((x = xv_nval(A, d->a, cw)) < 0 || (y = xv_nval(A, d->b, cw)) < 0)
        return -1;
    if (un) {
        int sb = xv_newop(A, XV_BCAST, cw), fx, fy;
        if (sb < 0 || (fx = xv_newop(A, XV_BIN, cw)) < 0 || (fy = xv_newop(A, XV_BIN, cw)) < 0)
            return -1;
        A->p->op[sb].imm = (int64_t)((uint64_t)1 << (cw - 1));
        A->p->op[fx].op = IR_XOR, A->p->op[fx].a = x, A->p->op[fx].b = sb;
        A->p->op[fy].op = IR_XOR, A->p->op[fy].a = y, A->p->op[fy].b = sb;
        x = fx, y = fy;
    }
    if ((o = xv_newop(A, XV_CMP, cw)) < 0)
        return -1;
    A->p->op[o].op = eq, A->p->op[o].a = sw ? y : x, A->p->op[o].b = sw ? x : y;
    A->p->op[o].mask = 1;
    if (neg) {
        int ones = xv_newop(A, XV_BCAST, cw), n;
        if (ones < 0 || (n = xv_newop(A, XV_BIN, cw)) < 0)
            return -1;
        A->p->op[ones].imm = -1;
        A->p->op[n].op = IR_XOR, A->p->op[n].a = o, A->p->op[n].b = ones, A->p->op[n].mask = 1;
        o = n;
    }
    return o;
}

/* a floating comparison d (of d->w bits, floats or doubles) as a mask:
   vcmpps/pd with the predicate of IRF_, quiet where the scalar code's is
   (ucomis: an invalid only for a signaling NaN), signaling where it is
   (comis, d->imm) */
static int xv_fcmp(XVA *A, IRIns *d)
{
    /* oeq one olt ole ogt oge ueq une ult ule ugt uge ord uno */
    static const unsigned char q[IRF_COUNT] = { 0x00, 0x0c, 0x11, 0x12, 0x1e, 0x1d, 0x08, 0x04, 0x19, 0x1a, 0x16, 0x15,
                                                0x07, 0x03 };
    static const unsigned char s[IRF_COUNT] = { 0x10, 0x1c, 0x01, 0x02, 0x0e, 0x0d, 0x18, 0x14, 0x09, 0x0a, 0x06, 0x05,
                                                0x17, 0x13 };
    int cw = d->w, x, y, o;
    if (d->cc >= IRF_COUNT || (cw != 32 && cw != 64))
        return xv_vno("a floating comparison of this kind");
    if ((x = xv_val(A, d->a, cw)) < 0 || (y = xv_val(A, d->b, cw)) < 0)
        return -1;
    if (A->p->op[x].mask || A->p->op[y].mask)
        return xv_vno("a floating comparison of a comparison's result");
    if ((o = xv_newop(A, XV_FCMP, cw)) < 0)
        return -1;
    A->p->op[o].a = x, A->p->op[o].b = y, A->p->op[o].imm = d->imm ? s[d->cc] : q[d->cc], A->p->op[o].mask = 1;
    return o;
}

/* a load or store d of ew bits at [base + index * scale + disp], the base
   one the loop does not change, the index ext(counter) times a constant:
   the bytes from one round to the next (-1: not such); *ext 0 the counter
   as it is, 1 sign-, 2 zero-extended from 32 bits */
static int64_t xv_stride(XVA *A, IRIns *d, int ew, int *ext)
{
    IRFunc *f = A->f;
    IRIns *xi;
    int iv;
    int64_t coef = 1, c;
    *ext = 0;
    if (d->vol || d->w != ew || (ew != 8 && ew != 16 && ew != 32 && ew != 64))
        return xv_vno(d->vol ? "volatile access" : "access of another width");
    if (!d->m.index || (d->m.kind != IRA_VAL && d->m.kind != IRA_FP))
        return xv_vno("access not indexed (a pointer walked, or a fixed place)");
    if (d->m.kind == IRA_VAL && !xv_outside(A, d->m.base))
        return xv_vno("access's base changes in the loop");
    iv = ir_res(f, d->m.index);
    xi = ir_def(f, iv);
    if (xi && xi->op == IR_SEXT && xi->w == 32)
        *ext = 1, iv = ir_res(f, xi->a);
    else if (xi && xi->op == IR_ZEXT && xi->w == 32)
        *ext = 2, iv = ir_res(f, xi->a);
    xi = ir_def(f, iv);
    /* (an int's shift or product: overflow is undefined, as the sign
       extension shows; not under a zero extension) */
    if (xi && *ext != 2 && (xi->op == IR_SHL || xi->op == IR_MUL) && ir_constv(f, xi->b, &c)
        && c >= 0 && c < 8 && xi->w == (*ext ? 32 : 64)) {
        coef = xi->op == IR_SHL ? (int64_t)1 << c : c;
        iv = ir_res(f, xi->a);
    }
    if (iv == A->i && !*ext && A->p->iw == 32)
        *ext = 2; /* (a 32-bit counter as it is: zero-extended) */
    if (iv != A->i)
        return xv_vno("access's index not the counter (times a constant)");
    if ((*ext && A->p->iw != 32) || (!*ext && A->p->iw != 64))
        return xv_vno("access's index of another width than the counter");
    return coef * d->m.scale;
}

/* load ld of 8, 16 or 32 bits, contiguous, in lanes of ew > its bits:
   zero- or (sx) sign-extended as it is loaded (vpmovzx/vpmovsx); the op */
static int xv_narrow(XVA *A, IRIns *ld, int ew, int sx)
{
    int ext, o;
    int64_t s;
    if ((ld->w != 8 && ld->w != 16 && ld->w != 32) || ld->w >= ew || (ew != 32 && ew != 64))
        return xv_vno("widened load of this width");
    if (!xv_arm_safe(A, ld))
        return xv_vno("widened load in the if's arm that may fault");
    if ((s = xv_stride(A, ld, ld->w, &ext)) != ld->w / 8)
        return s < 0 ? -1 : xv_vno("load not contiguous (a stride, a gather)");
    if ((o = xv_newop(A, XV_LOAD, ew)) < 0)
        return -1;
    A->p->op[o].nw = ld->w, A->p->op[o].sx = sx;
    A->p->op[o].ext = ext, A->p->op[o].disp = (int)ld->m.disp;
    if (ld->m.kind == IRA_VAL && (A->p->op[o].arg = xv_argof(A, ld->m.base)) < 0)
        return -1;
    return o;
}

/* the op giving v in lanes of ew bits; -1: not vectorizable */
static int xv_val(XVA *A, int v, int ew)
{
    IRFunc *f = A->f;
    IRIns *d;
    int64_t c;
    int o, x, y;
    v = ir_res(f, v);
    if (!v)
        return -1;
    if (A->map[v] && A->p->op[A->map[v] - 1].ew == ew)
        return A->map[v] - 1;
    d = v == A->i ? NULL : ir_def(f, v);
    /* (lanes of 8 or 16 bits: only a load copied to a store of its width) */
    if (ew != 32 && ew != 64 && !(d && d->op == IR_LOAD && d->w == ew && !xv_outside(A, v)))
        return xv_vno("lanes of 8 or 16 bits for more than a load copied");
    if (d && !xv_outside(A, v) && (d->op == IR_ICMP || d->op == IR_FCMP
                                   || ((d->op == IR_AND || d->op == IR_OR || d->op == IR_XOR) && ir_bool(f, v, 0)))) {
        /* 1 or 0 in any width: a mask of the comparison's width, of 32
           bits where 64 are read sign-extended (all ones stays all ones) */
        int cw = d->op == IR_ICMP || d->op == IR_FCMP ? d->w : 32;
        if (d->op == IR_ICMP)
            o = cw == ew || ew == 64 ? xv_cmp(A, d) : xv_vno("a comparison read at another width");
        else if (d->op == IR_FCMP)
            o = cw == ew || (cw == 32 && ew == 64) ? xv_fcmp(A, d) : xv_vno("a comparison read at another width");
        else {
            o = -1;
            if (ew == 64)
                o = xv_val(A, v, 32);
            if (o < 0 || !A->p->op[o].mask) {
                cw = ew;
                if ((x = xv_val(A, d->a, ew)) < 0 || (y = xv_val(A, d->b, ew)) < 0)
                    return -1;
                if (A->p->op[x].mask != A->p->op[y].mask)
                    x = xv_num(A, x), y = xv_num(A, y);
                if (x < 0 || y < 0 || (o = xv_newop(A, XV_BIN, ew)) < 0)
                    return -1;
                A->p->op[o].op = d->op, A->p->op[o].a = x, A->p->op[o].b = y;
                A->p->op[o].mask = A->p->op[x].mask;
            } else
                cw = 32;
        }
        if (o < 0)
            return -1;
        if (cw != ew) {
            int e;
            if (cw != 32 || ew != 64 || (e = xv_newop(A, XV_EXT, 64)) < 0)
                return -1;
            A->p->op[e].op = A->p->op[o].mask ? IR_SEXT : IR_ZEXT, A->p->op[e].a = o;
            A->p->op[e].mask = A->p->op[o].mask;
            A->map[v] = o + 1;
            return e; /* (v mapped to the 32-bit op) */
        }
        A->map[v] = o + 1;
        return o;
    }
    if (ew == 64) {
        /* a value of 32 bits where 64 are read: the IR's zero extension */
        int w32 = v == A->i ? A->p->iw == 32 : 0;
        if (d && d->t == IRT_I64 && d->w == 32 && d->op != IR_SEXT && d->op != IR_CONST
            && !xv_outside(A, v))
            w32 = 1;
        if (w32) {
            if ((x = xv_nval(A, v, 32)) < 0 || (o = xv_newop(A, XV_EXT, 64)) < 0)
                return -1;
            A->p->op[o].op = IR_ZEXT, A->p->op[o].a = x;
            return o; /* (not mapped: v is the 32-bit op) */
        }
    }
    if (v == A->i) {
        if (ew != A->p->iw)
            return xv_vno("the counter read at another width");
        o = xv_newop(A, XV_IV, ew);
    } else if (ir_constv(f, v, &c)) {
        if ((o = xv_newop(A, XV_BCAST, ew)) >= 0)
            A->p->op[o].imm = c;
    } else if (xv_outside(A, v)) {
        if (f->v[v].t != IRT_I64 && f->v[v].t != IRT_F64)
            return xv_vno("a loop invariant of another class (float, vector)");
        if ((o = xv_newop(A, XV_BCAST, ew)) < 0)
            return -1;
        if ((A->p->op[o].arg = xv_argof(A, v)) < 0)
            return -1;
    } else {
        d = ir_def(f, v);
        if (!d)
            return xv_vno("a header parameter not the counter read in the body (a recurrence, a second induction)");
        if (d->t != IRT_I64 && d->t != IRT_F64)
            return xv_vno("a value of another class (float, vector)");
        switch (d->op) {
        case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
            if (d->w != ew || (ew != 32 && ew != 64))
                return xv_vno("an operation of another width than its lanes");
            if ((x = xv_nval(A, d->a, ew)) < 0 || (y = xv_nval(A, d->b, ew)) < 0
                || (o = xv_newop(A, XV_BIN, ew)) < 0)
                return -1;
            A->p->op[o].op = d->op, A->p->op[o].a = x, A->p->op[o].b = y;
            break;
        case IR_SHL: case IR_LSHR: case IR_ASHR:
            if (d->w != ew || (ew != 32 && ew != 64))
                return xv_vno("an operation of another width than its lanes");
            if (d->op == IR_ASHR && ew != 32)
                return xv_vno("a 64-bit arithmetic shift right");
            if (!ir_constv(f, d->b, &c) || c < 0 || c >= ew)
                return xv_vno("a shift by a variable count");
            if ((x = xv_nval(A, d->a, ew)) < 0 || (o = xv_newop(A, XV_SHI, ew)) < 0)
                return -1;
            A->p->op[o].op = d->op, A->p->op[o].a = x, A->p->op[o].imm = c;
            break;
        case IR_SEXT: case IR_ZEXT:
            if (d->w == ew)
                return xv_val(A, d->a, ew); /* (of the same width: nothing) */
            {
                /* a load of those bits: widened as it is loaded */
                IRIns *ld = ir_def(f, ir_res(f, d->a));
                if (ld && ld->op == IR_LOAD && ld->w == d->w && d->w < ew && !xv_outside(A, d->a)) {
                    if ((o = xv_narrow(A, ld, ew, d->op == IR_SEXT)) < 0)
                        return -1;
                    break;
                }
            }
            if ((d->w == 8 || d->w == 16) && (ew == 32 || (ew == 64 && d->op == IR_ZEXT))) {
                /* of a value computed: its low bits, and'ed (zero) or
                   shifted up and arithmetically down (sign, 32 bits) */
                int k1;
                if ((x = xv_nval(A, d->a, ew)) < 0 || (k1 = xv_newop(A, d->op == IR_ZEXT ? XV_BCAST : XV_SHI, ew)) < 0)
                    return -1;
                if (d->op == IR_ZEXT) {
                    A->p->op[k1].imm = ((int64_t)1 << d->w) - 1;
                    if ((o = xv_newop(A, XV_BIN, ew)) < 0)
                        return -1;
                    A->p->op[o].op = IR_AND, A->p->op[o].a = x, A->p->op[o].b = k1;
                } else {
                    A->p->op[k1].op = IR_SHL, A->p->op[k1].a = x, A->p->op[k1].imm = 32 - d->w;
                    if ((o = xv_newop(A, XV_SHI, ew)) < 0)
                        return -1;
                    A->p->op[o].op = IR_ASHR, A->p->op[o].a = k1, A->p->op[o].imm = 32 - d->w;
                }
                break;
            }
            if (d->w != 32 || ew != 64)
                return xv_vno("an extension of these widths");
            if ((x = xv_nval(A, d->a, 32)) < 0 || (o = xv_newop(A, XV_EXT, 64)) < 0)
                return -1;
            A->p->op[o].op = d->op, A->p->op[o].a = x;
            break;
        case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
            /* floats (32) or doubles (64): each lane's operation is the
               scalar one, rounded as it is (a sum across the rounds stays
               in the source's order unless the loop allows any: rord) */
            if (d->w != ew)
                return xv_vno("an operation of another width than its lanes");
            if ((x = xv_val(A, d->a, ew)) < 0 || (y = xv_val(A, d->b, ew)) < 0)
                return -1;
            if (A->p->op[x].mask || A->p->op[y].mask)
                return xv_vno("a floating operation on a comparison's result");
            if ((o = xv_newop(A, XV_FBIN, ew)) < 0)
                return -1;
            A->p->op[o].op = d->op, A->p->op[o].a = x, A->p->op[o].b = y;
            break;
        case IR_FSQRT:
            /* (the IR's sqrt: vsqrtps/pd, correctly rounded as sqrtss) */
            if (d->w != ew)
                return xv_vno("an operation of another width than its lanes");
            if ((x = xv_val(A, d->a, ew)) < 0)
                return -1;
            if (A->p->op[x].mask)
                return xv_vno("a floating operation on a comparison's result");
            if ((o = xv_newop(A, XV_FBIN, ew)) < 0)
                return -1;
            A->p->op[o].op = IR_FSQRT, A->p->op[o].a = A->p->op[o].b = x;
            break;
        case IR_SITOF: case IR_FTOSI: case IR_FCVT: {
            /* int32 to float or double, float or double to int32
               (truncated, or rounded as the mode is), float to double and
               back: lanes of the result's bits from lanes of the
               operand's, each the scalar instruction's result (its
               rounding, 0x80000000 for a NaN or one out of range). A
               register's other lanes the scalar instruction keeps (c)
               nothing in lanes reads */
            int sw = d->w, dw = d->op == IR_FCVT ? (d->w == 64 ? 32 : 64) : d->op == IR_SITOF ? (d->imm == 64 ? 64 : 32)
                                                                          : (int)d->imm;
            if (dw != ew || (sw != 32 && sw != 64))
                return xv_vno("a conversion read at another width");
            if (d->op == IR_SITOF && sw != 32)
                return xv_vno("a conversion of a 64-bit integer (none in AVX2)");
            if (d->op == IR_FTOSI && dw != 32)
                return xv_vno("a conversion to a 64-bit integer (none in AVX2)");
            if ((x = d->op == IR_SITOF ? xv_nval(A, d->a, sw) : xv_val(A, d->a, sw)) < 0)
                return -1;
            if (A->p->op[x].mask)
                return xv_vno("a floating operation on a comparison's result");
            if ((o = xv_newop(A, XV_CVT, dw)) < 0)
                return -1;
            A->p->op[o].op = d->op, A->p->op[o].a = x, A->p->op[o].imm = d->op == IR_FTOSI && d->cc;
            break;
        }
        case IR_BITCAST:
            /* (a float's bits as an int's and back: the lanes as they are) */
            if (d->w != ew)
                return xv_vno("a bitcast read at another width");
            if ((o = xv_val(A, d->a, ew)) < 0)
                return -1;
            break;
        case IR_SELECT: {
            /* p ? x : y lane by lane: blended by a mask of p; p not a mask,
               p == 0 is one, x and y swapped. A floating one that is
               minss or maxss (xs_fsel: x <o y ? x : y and the like, the
               scalar code's own instruction) vminps/pd, vmaxps/pd */
            int m, s, t, fo, fw, kind;
            if (d->t == IRT_F64 && (kind = xs_fsel(f, d, &t, &fo, &fw)) && fw == ew) {
                if ((x = xv_val(A, t, ew)) < 0 || (y = xv_val(A, fo, ew)) < 0)
                    return -1;
                if (A->p->op[x].mask || A->p->op[y].mask)
                    return xv_vno("a floating operation on a comparison's result");
                if ((o = xv_newop(A, XV_FBIN, ew)) < 0)
                    return -1;
                A->p->op[o].op = kind, A->p->op[o].a = x, A->p->op[o].b = y;
                break;
            }
            if ((x = xv_nval(A, d->b, ew)) < 0 || (y = xv_nval(A, d->c, ew)) < 0
                || (m = xv_val(A, d->a, ew)) < 0)
                return -1;
            if (!A->p->op[m].mask) {
                int zero = xv_newop(A, XV_BCAST, ew), z;
                if (zero < 0 || (z = xv_newop(A, XV_CMP, ew)) < 0)
                    return -1;
                A->p->op[z].op = 1, A->p->op[z].a = m, A->p->op[z].b = zero, A->p->op[z].mask = 1;
                m = z, s = x, x = y, y = s;
            }
            if ((o = xv_newop(A, XV_SEL, ew)) < 0)
                return -1;
            A->p->op[o].a = m, A->p->op[o].b = x, A->p->op[o].c = y;
            break;
        }
        case IR_BSWAP:
            if (d->w != 32 || ew != 32)
                return xv_vno("a bswap not of 32 bits");
            if ((x = xv_nval(A, d->a, 32)) < 0 || (o = xv_newop(A, XV_BSWAP, 32)) < 0)
                return -1;
            A->p->op[o].a = x;
            break;
        case IR_LOAD: {
            int ext;
            int64_t stride;
            if (d->w < ew && d->t == IRT_I64) {
                /* (the IR's loads zero-extend) */
                if ((o = xv_narrow(A, d, ew, 0)) < 0)
                    return -1;
                break;
            }
            stride = xv_stride(A, d, ew, &ext);
            if (stride < 0)
                return -1;
            /* (or a member of 32 bits of structs of two: the front's
               object, read every round, is the pair; loaded as pairs,
               every other element taken) */
            if (stride == 8 && ew == 32 && d->objhi - d->objlo == 8 && pecc_opt_on(pecc_state, OPTI_IRSPEC) && (d->objlo == 0 || d->objlo == -4)
                && xv_arm_safe(A, d)) {
                if ((o = xv_newop(A, XV_LOAD, ew)) < 0)
                    return -1;
                A->p->op[o].field = 1 - d->objlo / 4;
                A->p->op[o].ext = ext, A->p->op[o].disp = (int)(d->m.disp + d->objlo);
                if (d->m.kind == IRA_VAL && (A->p->op[o].arg = xv_argof(A, d->m.base)) < 0)
                    return -1;
                break;
            }
            if (stride != ew / 8)
                return xv_vno("load not contiguous (a stride, a gather)");
            {
                /* (a load of the if's arm that may fault: only the lanes
                   that run it, the others 0) */
                int mk = -1;
                if (!xv_arm_safe(A, d) && (ew < 32 || (mk = xv_armmask(A, ew)) < 0))
                    return ew < 32 ? xv_vno("load of 8 or 16 bits in the if's arm that may fault") : -1;
                if ((o = xv_newop(A, XV_LOAD, ew)) < 0)
                    return -1;
                if (mk >= 0)
                    A->p->op[o].mk = 1, A->p->op[o].b = mk;
            }
            A->p->op[o].ext = ext, A->p->op[o].disp = (int)d->m.disp;
            if (d->m.kind == IRA_VAL && (A->p->op[o].arg = xv_argof(A, d->m.base)) < 0)
                return -1;
            break;
        }
        default:
            return xv_vnop("an operation the lanes do not have:", d->op);
        }
    }
    if (o < 0)
        return -1;
    A->map[v] = o + 1;
    return o;
}

/* ---- lanes of 8 and 16 bits ----

   A store of 8 or 16 bits whose value C computes in int (its promotions)
   is computed in lanes of the store's width when that gives the same low
   bits: + - * & | ^ and << of the low bits are the low bits of the
   result. A comparison or a shift right needs the value itself: it is
   taken where both operands are known to be their lanes, zero-extended
   (XN_U: a load, a zero extension, a constant that fits) or
   sign-extended (XN_S: a sign extension, a constant that fits; valid for
   a reader of at most the width the value was made at, XN_D64 64, else
   32: a 32-bit value read in 64 bits is zero-extended). The selects gcc
   makes one instruction: a > b ? a - b : 0 (psubus), a + b > K ? K : a + b
   with K the lane's maximum (paddus), a < b ? a : b and the other orders
   (pminu, pmaxu, pmins, pmaxs). Only for a loop whose ops are all such
   (no reduction, no counter in lanes): its L is 256 / the store's bits. */
#define XN_U 1
#define XN_S 2
#define XN_D64 4
enum { XB_ADDUS = 1000, XB_SUBUS, XB_MINU, XB_MAXU, XB_MINS, XB_MAXS };

static const unsigned char xn_inv[IRC_COUNT] = {
    IRC_NE, IRC_EQ, IRC_SGE, IRC_SGT, IRC_SLE, IRC_SLT, IRC_UGE, IRC_UGT, IRC_ULE, IRC_ULT };

/* raw exactness e as a reader of rw bits sees it: XN_U, XN_S */
static int xn_ex(int e, int rw)
{
    return (e & XN_U) | ((e & XN_S) && rw <= (e & XN_D64 ? 64 : 32) ? XN_S : 0);
}

static int xn_op(XVA *A, int kind, int op, int a, int b)
{
    int o = xv_newop(A, kind, A->nw);
    if (o >= 0)
        A->p->op[o].op = op, A->p->op[o].a = a, A->p->op[o].b = b;
    return o;
}

/* constant c in every lane; *ex what it is known to be */
static int xn_bcast(XVA *A, int64_t c, int *ex)
{
    int ew = A->nw, o = xv_newop(A, XV_BCAST, ew);
    int64_t h = (int64_t)1 << (ew - 1);
    if (o >= 0)
        A->p->op[o].imm = c;
    /* (an int's constant may be its 32 bits zero-extended: sign-extended
       as a 32-bit value) */
    *ex = (c >= 0 && c < 2 * h ? XN_U : 0) | (c >= -h && c < h ? XN_S | XN_D64 : 0)
          | ((int32_t)c >= -h && (int32_t)c < h ? XN_S : 0);
    return o;
}

/* whether values x and y are the same (or constants equal in w bits) */
static int xn_same(IRFunc *f, int x, int y, int w)
{
    int64_t a, b;
    x = ir_res(f, x), y = ir_res(f, y);
    return x == y || (ir_constv(f, x, &a) && ir_constv(f, y, &b) && (w == 32 ? (int32_t)a == (int32_t)b : a == b));
}

static int xv_nar(XVA *A, int v, int *ex);

/* comparison d as a mask of the lanes, its operands known to be their
   lanes; -1: not so */
static int xn_cmp(XVA *A, IRIns *d)
{
    int ea, eb, x, y, o, un, sw = 0, neg = 0, eq = 0, ew = A->nw;
    if ((d->w != 32 && d->w != 64) || d->cc >= IRC_COUNT || (x = xv_nar(A, d->a, &ea)) < 0
        || (y = xv_nar(A, d->b, &eb)) < 0)
        return -1;
    ea = xn_ex(ea, d->w), eb = xn_ex(eb, d->w);
    /* (both zero-extended: their order is the lanes' unsigned one, signed
       or not; both sign-extended: the lanes' signed or unsigned order as
       the comparison's) */
    if (ea & eb & XN_U)
        un = 1;
    else if (ea & eb & XN_S)
        un = d->cc >= IRC_ULT;
    else
        return -1;
    switch (d->cc) {
    case IRC_SGT: case IRC_UGT: break;
    case IRC_SLT: case IRC_ULT: sw = 1; break;
    case IRC_SLE: case IRC_ULE: neg = 1; break;
    case IRC_SGE: case IRC_UGE: sw = 1, neg = 1; break;
    case IRC_EQ: eq = 1; break;
    default: eq = 1, neg = 1; break;
    }
    if (un && !eq) {
        /* the sign bits flipped: the signed order is the unsigned one (a
           constant flipped as it is made) */
        int k, *z[2] = { &x, &y };
        int64_t sb = (int64_t)1 << (ew - 1);
        for (k = 0; k < 2; k++) {
            XVOp *zo = &A->p->op[*z[k]];
            int t;
            if (zo->kind == XV_BCAST && zo->arg < 0)
                t = xn_bcast(A, zo->imm ^ sb, &ea);
            else {
                int s = xn_bcast(A, sb, &ea);
                t = s < 0 ? -1 : xn_op(A, XV_BIN, IR_XOR, *z[k], s);
            }
            if (t < 0)
                return -1;
            *z[k] = t;
        }
    }
    if ((o = xn_op(A, XV_CMP, eq, sw ? y : x, sw ? x : y)) < 0)
        return -1;
    A->p->op[o].mask = 1;
    if (neg) {
        int ones = xn_bcast(A, -1, &ea), n;
        if (ones < 0 || (n = xn_op(A, XV_BIN, IR_XOR, o, ones)) < 0)
            return -1;
        A->p->op[n].mask = 1;
        o = n;
    }
    return o;
}

/* a select d whose condition is comparison cd as one instruction: min,
   max, psubus, paddus; -2: none of them */
static int xn_pattern(XVA *A, IRIns *d, IRIns *cd, int *ex)
{
    IRFunc *f = A->f;
    int ew = A->nw, l = ir_res(f, cd->a), r = ir_res(f, cd->b), arm, x, y, ea, eb, k;
    int64_t c, kmax = ((int64_t)1 << ew) - 1;
    if (cd->cc >= IRC_COUNT)
        return -2;
    /* min and max: the arms the comparison's operands */
    for (k = 0; k < 2; k++) {
        /* (the arm taken where cc holds: tv; the condition for the other
           is the inverse) */
        int tv = ir_res(f, k ? d->c : d->b), fv = ir_res(f, k ? d->b : d->c);
        int cc = k ? xn_inv[cd->cc] : cd->cc, mn, sg;
        int w = cd->w, et, ef;
        /* (an arm a constant equal to the operand in the comparison's
           width: the same low bits) */
        if (!(xn_same(f, tv, l, w) && xn_same(f, fv, r, w)) && !(xn_same(f, tv, r, w) && xn_same(f, fv, l, w)))
            continue;
        if (cc == IRC_EQ || cc == IRC_NE)
            return -2;
        /* l < r (<=) taking l: the minimum; taking r: the maximum */
        mn = (cc == IRC_SLT || cc == IRC_SLE || cc == IRC_ULT || cc == IRC_ULE) == xn_same(f, tv, l, w);
        if ((x = xv_nar(A, l, &ea)) < 0 || (y = xv_nar(A, r, &eb)) < 0)
            return -1;
        if (xn_ex(ea, w) & xn_ex(eb, w) & XN_U)
            sg = 0;
        else if (xn_ex(ea, w) & xn_ex(eb, w) & XN_S)
            sg = cc < IRC_ULT;
        else
            break;   /* (a sum's clamp: paddus, psubus below) */
        /* (what the result is known to be: its arms') */
        if (xv_nar(A, tv, &et) < 0 || xv_nar(A, fv, &ef) < 0)
            return -1;
        *ex = et & ef;
        return xn_op(A, XV_BIN, mn ? (sg ? XB_MINS : XB_MINU) : (sg ? XB_MAXS : XB_MAXU), x, y);
    }
    for (arm = 0; arm < 2; arm++) {
        int av = ir_res(f, arm ? d->c : d->b), ov = ir_res(f, arm ? d->b : d->c);
        int cc = arm ? xn_inv[cd->cc] : cd->cc;   /* (where av is taken) */
        IRIns *s = xv_outside(A, av) ? NULL : ir_def(f, av);
        int sa, sb;
        if (!s || (s->w != 32 && s->w != 64) || !ir_constv(f, ov, &c))
            continue;
        sa = ir_res(f, s->a), sb = ir_res(f, s->b);
        if (s->op == IR_SUB && c == 0) {
            /* a - b where a > b (>=), else 0, a and b zero-extended:
               psubus; also a - b where a - b > 0 (>=) of a signed
               comparison no wider than the subtraction */
            int ok = ((xn_same(f, l, sa, cd->w) && xn_same(f, r, sb, cd->w)) && (cc == IRC_SGT || cc == IRC_SGE || cc == IRC_UGT || cc == IRC_UGE))
                || ((xn_same(f, l, sb, cd->w) && xn_same(f, r, sa, cd->w)) && (cc == IRC_SLT || cc == IRC_SLE || cc == IRC_ULT || cc == IRC_ULE))
                || (l == av && ir_constv(f, r, &c) && c == 0 && (cc == IRC_SGT || cc == IRC_SGE) && cd->w <= s->w)
                || (r == av && ir_constv(f, l, &c) && c == 0 && (cc == IRC_SLT || cc == IRC_SLE) && cd->w <= s->w);
            if (!ok)
                continue;
            if ((x = xv_nar(A, sa, &ea)) < 0 || (y = xv_nar(A, sb, &eb)) < 0)
                return -1;
            if (!(ea & eb & XN_U))
                return -2;
            *ex = XN_U;
            return xn_op(A, XV_BIN, XB_SUBUS, x, y);
        }
        if (s->op == IR_ADD && c == kmax) {
            /* a + b where a + b < K (< K + 1, <= K - 1, <= K), else K, the
               lane's maximum, a and b zero-extended (the sum is not
               negative in any width): paddus, their sum or K */
            int64_t kc;
            int ok = 0;
            if (l == av && ir_constv(f, r, &kc))
                ok = ((cc == IRC_SLT || cc == IRC_ULT) && (kc == kmax || kc == kmax + 1))
                     || ((cc == IRC_SLE || cc == IRC_ULE) && (kc == kmax - 1 || kc == kmax));
            else if (r == av && ir_constv(f, l, &kc))
                ok = ((cc == IRC_SGT || cc == IRC_UGT) && (kc == kmax || kc == kmax + 1))
                     || ((cc == IRC_SGE || cc == IRC_UGE) && (kc == kmax - 1 || kc == kmax));
            if (!ok)
                continue;
            if ((x = xv_nar(A, sa, &ea)) < 0 || (y = xv_nar(A, sb, &eb)) < 0)
                return -1;
            if (!(ea & eb & XN_U))
                return -2;
            *ex = XN_U;
            return xn_op(A, XV_BIN, XB_ADDUS, x, y);
        }
    }
    return -2;
}

/* a select's value in lanes; *ex what it is known to be */
static int xn_select(XVA *A, IRIns *d, int *ex)
{
    IRFunc *f = A->f;
    IRIns *cd = xv_outside(A, d->a) ? NULL : ir_def(f, ir_res(f, d->a));
    int x, y, m, ea, eb, o;
    if (cd && cd->op == IR_ICMP && (o = xn_pattern(A, d, cd, ex)) != -2)
        return o;
    if ((x = xv_nar(A, d->b, &ea)) < 0 || (y = xv_nar(A, d->c, &eb)) < 0)
        return -1;
    if (cd && cd->op == IR_ICMP)
        m = xn_cmp(A, cd);
    else {
        /* (a number: lanes where it is 0 take the other arm) */
        int e, z, s;
        if ((m = xv_nar(A, d->a, &e)) < 0 || (z = xn_bcast(A, 0, &e)) < 0 || (m = xn_op(A, XV_CMP, 1, m, z)) < 0)
            return -1;
        A->p->op[m].mask = 1;
        s = x, x = y, y = s;
    }
    if (m < 0 || (o = xn_op(A, XV_SEL, 0, m, x)) < 0)
        return -1;
    A->p->op[o].c = y;
    *ex = ea & eb;
    return o;
}

/* the op giving v in lanes of A->nw bits (8 or 16); *ex: XN_ bits; -1:
   not so */
static int xv_nar(XVA *A, int v, int *ex)
{
    IRFunc *f = A->f;
    IRIns *d;
    int64_t c;
    int o, x, y, e1, e2, ew = A->nw, ext;
    v = ir_res(f, v);
    *ex = 0;
    if (!v || v == A->i)
        return -1;
    if (A->nmap[v]) {
        *ex = A->nex[v];
        return A->nmap[v] - 1;
    }
    if (ir_constv(f, v, &c))
        o = xn_bcast(A, c, ex);
    else if (xv_outside(A, v)) {
        if (f->v[v].t != IRT_I64 || (o = xv_newop(A, XV_BCAST, ew)) < 0 || (A->p->op[o].arg = xv_argof(A, v)) < 0)
            return -1;
    } else {
        d = ir_def(f, v);
        if (!d || d->t != IRT_I64)
            return -1;
        switch (d->op) {
        case IR_LOAD:
            /* (the IR's loads zero-extend; bytes into 16-bit lanes by
               vpmovzxbw) */
            if ((d->w != ew && !(d->w == 8 && ew == 16)) || !xv_arm_safe(A, d)
                || xv_stride(A, d, d->w, &ext) != d->w / 8 || (o = xv_newop(A, XV_LOAD, ew)) < 0)
                return -1;
            if (d->w < ew)
                A->p->op[o].nw = d->w;
            A->p->op[o].ext = ext, A->p->op[o].disp = (int)d->m.disp;
            if (d->m.kind == IRA_VAL && (A->p->op[o].arg = xv_argof(A, d->m.base)) < 0)
                return -1;
            *ex = XN_U | (d->w < ew ? XN_S | XN_D64 : 0);
            break;
        case IR_SEXT: case IR_ZEXT:
            if ((x = xv_nar(A, d->a, &e1)) < 0)
                return -1;
            if (d->w == ew) {
                o = x;
                *ex = d->op == IR_ZEXT ? XN_U : XN_S | XN_D64;
            } else if (d->w > ew) {
                /* (the lanes' bits as they are; a value that fits stays,
                   one sign-extended stays so if it was at d->w bits: in
                   64 (sign) or as a 32-bit value (zero from 32)) */
                o = x;
                *ex = e1 & XN_U;
                if (xn_ex(e1, d->w) & XN_S) {
                    if (d->op == IR_SEXT)
                        *ex |= XN_S | XN_D64;
                    else if (d->w == 32)
                        *ex |= XN_S;
                }
            } else if (d->op == IR_ZEXT) {
                int k = xn_bcast(A, 0xff, &e2);
                if (k < 0 || (o = xn_op(A, XV_BIN, IR_AND, x, k)) < 0)
                    return -1;
                *ex = XN_U | XN_S | XN_D64;
            } else {
                int s = xn_op(A, XV_SHI, IR_SHL, x, 0);
                if (s < 0 || (o = xn_op(A, XV_SHI, IR_ASHR, s, 0)) < 0)
                    return -1;
                A->p->op[s].imm = A->p->op[o].imm = 8;
                *ex = XN_S | XN_D64;
            }
            break;
        case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
            if ((d->w != 32 && d->w != 64) || (d->op == IR_MUL && ew != 16)
                || (x = xv_nar(A, d->a, &e1)) < 0 || (y = xv_nar(A, d->b, &e2)) < 0
                || (o = xn_op(A, XV_BIN, d->op, x, y)) < 0)
                return -1;
            /* (& of a value that fits fits; | ^ of two) */
            if (d->op == IR_AND)
                *ex = (e1 | e2) & XN_U;
            else if (d->op == IR_OR || d->op == IR_XOR)
                *ex = e1 & e2 & XN_U;
            break;
        case IR_SHL: case IR_LSHR: case IR_ASHR:
            /* (psllw, psrlw of a value that fits, psraw of one
               sign-extended in 16-bit lanes; bytes as words, masked) */
            if ((d->w != 32 && d->w != 64) || !ir_constv(f, d->b, &c) || c < 0 || c >= ew
                || (x = xv_nar(A, d->a, &e1)) < 0)
                return -1;
            e1 = xn_ex(e1, d->w);
            if (d->op == IR_SHL)
                o = xn_op(A, XV_SHI, IR_SHL, x, 0);
            else if (e1 & XN_U) {
                o = xn_op(A, XV_SHI, IR_LSHR, x, 0);
                *ex = XN_U;
            } else if (d->op == IR_ASHR && (e1 & XN_S) && ew == 16) {
                o = xn_op(A, XV_SHI, IR_ASHR, x, 0);
                *ex = XN_S | (d->w == 64 ? XN_D64 : 0);
            } else
                return -1;
            if (o < 0)
                return -1;
            A->p->op[o].imm = c;
            if (ew == 8) {
                /* (bytes: shifted as words, the bits from the next byte
                   cleared) */
                int k = xn_bcast(A, (d->op == IR_SHL ? 0xff << c : 0xff >> c) & 0xff, &e2);
                if (k < 0 || (o = xn_op(A, XV_BIN, IR_AND, o, k)) < 0)
                    return -1;
            }
            break;
        case IR_ICMP: {
            /* (1 or 0) */
            int m = xn_cmp(A, d), k;
            if (m < 0 || (k = xn_bcast(A, 1, &e2)) < 0 || (o = xn_op(A, XV_BIN, IR_AND, m, k)) < 0)
                return -1;
            *ex = XN_U | XN_S | XN_D64;
            break;
        }
        case IR_SELECT:
            if ((o = xn_select(A, d, ex)) < 0)
                return -1;
            break;
        default:
            return -1;
        }
    }
    if (o < 0)
        return -1;
    A->nmap[v] = o + 1, A->nex[v] = *ex;
    return o;
}

/* a store's value v in lanes of its ew bits (8, 16), the loop's ops all
   such: the op; -1 (and nothing made) when it cannot be */
static int xv_nstore(XVA *A, int v, int ew)
{
    int naux = A->naux, ex, o;
    A->nw = ew;
    A->nmap = pecc_mallocz(A->f->nvals * sizeof *A->nmap);
    A->nex = pecc_mallocz(A->f->nvals * sizeof *A->nex);
    o = xv_nar(A, v, &ex);
    pecc_free(A->nmap), pecc_free(A->nex);
    A->nmap = A->nex = NULL;
    if (o < 0)
        A->p->nops = 0, A->naux = naux;
    return o;
}

/* whether op o is a pair of registers: 64-bit lanes in a loop of 8, the
   first four in reg, the others in reg2 (a broadcast: one register) */
static int xv_pair(XVProg *p, XVOp *o)
{
    return p->L * o->ew == 512 && o->kind != XV_BCAST;
}

/* an XV_LOAD's bytes from one round to the next */
static int xv_lstride(XVOp *o)
{
    return (o->nw ? o->nw : o->ew) / 8;
}

/* whether op o is a 64-bit multiply (xv_lower's three vpmuludq: its
   register is none of its operands') */
static int xv_mul64(XVOp *o)
{
    return o->kind == XV_BIN && o->op == IR_MUL && o->ew == 64;
}

/* whether op o is a conversion from 64-bit lanes in a pair to 32 (two
   conversions, the second's into the high half: its register is none of
   its operand's) */
static int xv_halves(XVProg *p, XVOp *o)
{
    return o->kind == XV_CVT && o->ew == 32 && xv_pair(p, &p->op[o->a]);
}

static void xv_rr(int L, int pp, int map, int W, int opc, int reg, int vvvv, int rm);

/* d = a * b in 64-bit lanes (L: 256 bits), tmp a temporary, d none of a
   and b: a's low half times b's, plus the cross products (high times low)
   shifted up 32; a constant b below 2^32 has no high half (bhi0) */
static void xv_mul64_emit(int L, int d, int a, int b, int tmp, int bhi0)
{
    xv_rr(L, 1, 1, 0, 0x73, 2, d, a); g(32);           /* vpsrlq $32, a, d */
    xv_rr(L, 1, 1, 0, 0xf4, d, d, b);                  /* vpmuludq b, d, d: a.hi * b.lo */
    if (!bhi0) {
        xv_rr(L, 1, 1, 0, 0x73, 2, tmp, b); g(32);     /* vpsrlq $32, b, tmp */
        xv_rr(L, 1, 1, 0, 0xf4, tmp, tmp, a);          /* a.lo * b.hi */
        xv_rr(L, 1, 1, 0, 0xd4, d, d, tmp);            /* vpaddq */
    }
    xv_rr(L, 1, 1, 0, 0x73, 6, d, d); g(32);           /* vpsllq $32, d, d */
    xv_rr(L, 1, 1, 0, 0xf4, tmp, a, b);                /* a.lo * b.lo */
    xv_rr(L, 1, 1, 0, 0xd4, d, d, tmp);                /* vpaddq */
}

/* the accumulators' registers: a pair for a reduction of 64 bits in 8
   lanes */
static int xv_naccs(XVProg *p)
{
    int k, n = 0;
    for (k = 0; k < p->nred; k++)
        n += !p->rnarrow[k] && !p->rord[k] && p->L * p->rew[k] == 512 ? 2 : 1;
    return n + (p->nord > 0);   /* (and a register for the lanes in order) */
}

/* the ops' vector registers: the ones made before the loop (broadcasts,
   the counter's lanes) each its own, the others one that is free again
   after its last read (an op may write the register of an operand it
   reads last). The number of registers used */
static int xv_regs(XVProg *p)
{
    int last[XV_MAXOPS], owner[16], k, j, r, n = 0;
    for (k = 0; k < p->nops; k++)
        last[k] = p->op[k].kind == XV_BCAST || p->op[k].kind == XV_IV ? 1 << 20 : k;
    for (k = 0; k < p->nops; k++) {
        XVOp *o = &p->op[k];
        if (o->kind == XV_BIN || o->kind == XV_FBIN || o->kind == XV_CMP || o->kind == XV_SHI || o->kind == XV_EXT
            || o->kind == XV_BSWAP || o->kind == XV_SEL || o->kind == XV_FCMP || o->kind == XV_CVT)
            last[o->a] = last[o->a] > k ? last[o->a] : k;
        if (o->kind == XV_BIN || o->kind == XV_FBIN || o->kind == XV_CMP || o->kind == XV_SEL || o->kind == XV_FCMP)
            last[o->b] = last[o->b] > k ? last[o->b] : k;
        if (o->kind == XV_SEL)
            last[o->c] = last[o->c] > k ? last[o->c] : k;
        if (o->kind == XV_LOAD && o->mk)
            last[o->b] = last[o->b] > k ? last[o->b] : k;
    }
    for (k = 0; k < p->nred; k++)
        if (last[p->rsrc[k]] < p->nops)
            last[p->rsrc[k]] = p->nops;
    if (p->st >= 0 && last[p->st] < p->nops)
        last[p->st] = p->nops;   /* (stored at the round's end) */
    if (p->st_mask >= 0 && last[p->st_mask] < p->nops)
        last[p->st_mask] = p->nops;
    for (r = 0; r < 16; r++)
        owner[r] = -1;
    for (j = 0; j < 2; j++)
        for (k = 0; k < p->nops; k++) {
            XVOp *o = &p->op[k];
            int inv = o->kind == XV_BCAST || o->kind == XV_IV;
            if (!o->kind)
                continue; /* (one dropped: xv_same_bcast) */
            if (inv != !j)
                continue;
            /* (the operands read last here: free; not for a pair, whose
               halves are made one after the other) */
            for (r = 0; r < 16 && !inv; r++)
                if (owner[r] >= 0 && (last[owner[r]] < k || (last[owner[r]] == k && !xv_pair(p, o) && !xv_mul64(o)
                                                             && !xv_halves(p, o))))
                    owner[r] = -1;
            for (r = 0; r < 16 && owner[r] >= 0; r++)
                ;
            if (r == 16)
                return 99;
            owner[r] = k, o->reg = o->reg2 = r;
            if (r + 1 > n)
                n = r + 1;
            if (xv_pair(p, o)) {
                for (r = 0; r < 16 && owner[r] >= 0; r++)
                    ;
                if (r == 16)
                    return 99;
                owner[r] = k, o->reg2 = r;
                if (r + 1 > n)
                    n = r + 1;
            }
        }
    return n;
}

/* an op equal to a broadcast already made: that one */
static int xv_same_bcast(XVProg *p, int o)
{
    int k;
    for (k = 0; k < o; k++)
        if (p->op[k].kind == XV_BCAST && p->op[k].ew == p->op[o].ew && p->op[k].arg == p->op[o].arg
            && (p->op[k].arg >= 0 || p->op[k].imm == p->op[o].imm))
            return k;
    return -1;
}

/* the ops nothing reads (a pattern's operands made before it was found)
   dropped: the store's value and mask and the reductions' sources read,
   then each live op's operands (an op's operands come before it) */
static void xv_dead(XVProg *p)
{
    char live[XV_MAXOPS];
    int k;
    memset(live, 0, sizeof live);
    if (p->st >= 0)
        live[p->st] = 1;
    if (p->st_mask >= 0)
        live[p->st_mask] = 1;
    for (k = 0; k < p->nred; k++)
        live[p->rsrc[k]] = 1;
    for (k = p->nops - 1; k >= 0; k--) {
        XVOp *o = &p->op[k];
        if (!live[k] || !o->kind)
            continue;
        if (o->kind == XV_BIN || o->kind == XV_FBIN || o->kind == XV_CMP || o->kind == XV_SEL || o->kind == XV_SHI
            || o->kind == XV_EXT || o->kind == XV_BSWAP || o->kind == XV_FCMP || o->kind == XV_CVT)
            live[o->a] = 1;
        if (o->kind == XV_BIN || o->kind == XV_FBIN || o->kind == XV_CMP || o->kind == XV_SEL || o->kind == XV_FCMP
            || (o->kind == XV_LOAD && o->mk))
            live[o->b] = 1;
        if (o->kind == XV_SEL)
            live[o->c] = 1;
    }
    for (k = 0; k < p->nops; k++)
        if (!live[k])
            p->op[k].kind = 0;
}

/* -fopt-vec-dump: why loop h's body is not of xv_loop's shapes (a guess
   from the header's successors: one that branches on to a block that
   stops is a run-time check, Personal C's or another) */
static const char *xv_shape_why(IRFunc *f, int h)
{
    IRBlock *H = &f->b[h];
    int e, k, br = 0;
    if (H->succ[0].to == h || H->succ[1].to == h)
        return "shape: one block, its test at the bottom (not rotated into header and body)";
    for (e = 0; e < 2; e++) {
        IRBlock *S = &f->b[H->succ[e].to];
        if (S->term != IRT_CBR)
            continue;
        for (k = 0; k < 2; k++)
            if (f->b[S->succ[k].to].term == IRT_STOP)
                return "shape: the body branches to a block that stops (a run-time check)";
        br = 1;
    }
    return br ? "shape: the body branches (an if, a break, a nested loop)"
              : "shape: the body is not one block back to the header";
}

/* whether header parameter prm is only the register a conversion or a
   square root of the loop merges its result into (`sitof ..., _, prm`, the
   scalar instruction's other lanes: cvtsi2ss leaves them, the IR keeps
   them from the last one against a false dependence) and nothing reads it
   after the loop: its values mean nothing to the lanes, the scalar loop
   after the vector one starts it as it was */
static int xv_merge(IRFunc *f, int prm, int h, const int *body, int nbody, const int *uses)
{
    int q, j, e, n = 0, nall = 0;
    for (q = 0; q < f->nblocks; q++) {
        IRBlock *x = &f->b[q];
        int in_loop = q == h;
        for (j = 0; j < nbody && !in_loop; j++)
            in_loop = body[j] == q;
        for (j = 0; j < x->nins; j++) {
            IRIns *in = &x->ins[j];
            if (in->op == IR_NOP)
                continue;
            if (ir_res(f, in->c) == prm && in_loop
                && (in->op == IR_SITOF || in->op == IR_FCVT || in->op == IR_FSQRT || in->op == IR_FROUND))
                n++;
            nall += (ir_res(f, in->a) == prm) + (ir_res(f, in->b) == prm) + (ir_res(f, in->c) == prm)
                + (in->m.kind == IRA_VAL && ir_res(f, in->m.base) == prm) + (ir_res(f, in->m.index) == prm);
        }
        if (x->term == IRT_CBR)
            nall += ir_res(f, x->cond) == prm;
        for (j = 0; j < x->nret; j++)
            nall += ir_res(f, x->ret[j]) == prm;
        for (e = 0; e < (x->term == IRT_CBR ? 2 : x->term == IRT_BR ? 1 : 0); e++)
            for (j = 0; j < x->succ[e].nargs; j++)
                nall += ir_res(f, x->succ[e].args[j]) == prm;
    }
    return n && n == nall && uses[prm] == n;
}

/* a minimum or maximum reduction (xv_minmax): what the IR after the
   vector loop needs to compare its lanes' value with the start */
typedef struct XVMM {
    int sel;            /* the select: p's next value */
    int xarm;           /* its arm that is x: 1 b, 2 c (p the other) */
    int mside;          /* the comparison's operand that is E(p): 0 a, 1 b */
    int ch[2], nch;     /* E: the extensions on p's side, outermost first */
    int k;              /* x's bits (the lanes' low k bits are x's, or y's where x = E(y)) */
    int xe;             /* x = E(y), compared as it is */
    int fl;             /* floating (xv_fminmax): rmm 2 or 3 */
} XVMM;

/* a floating minimum or maximum (xv_minmax's d with c an IR_FCMP of x and
   p, both as they are, 32 or 64 bits). The scalar loop's result depends
   on the order only through elements of equal value: -0.0 and +0.0
   (several of another value are the same bits), and NaNs. "Take x where
   P(x, p)" with P ordered (x > p, >=, <, <=): a NaN x is never taken, a
   NaN start never replaced; the lanes pass NaN elements over (vmaxps x,
   acc: acc where x is NaN; acc starts at -inf, +inf for a minimum, and is
   never NaN), so their value M is the largest (smallest) element that is
   not NaN, exact as a value. P unordered (not p > x and the like, the
   arms the other way round): a NaN x is taken and the next x replaces it,
   so a NaN anywhere makes the result depend on where it is; the lanes
   make any NaN all ones (rmm 3: vcmpunordps and vorps), NaN to the end.
   After the loop the IR takes M against the start as the body does, and
   where M is ±0, the lanes' start (±inf: no element taken, or only
   infinities) or a NaN, it gives the counter and every reduction their
   starts back: the scalar loop runs the range again (no store in such a
   loop, xv_loop). Else M's bits are the one element the scalar loop
   keeps. 1 taken, 0 not of this form, -1 refused (the reason given) */
static int xv_fminmax(XVA *A, IRIns *d, IRIns *cd, int prm, int xv, const int *uses, XVMM *mm)
{
    IRFunc *f = A->f;
    XVProg *p = A->p;
    int cv = ir_res(f, d->a), ca = ir_res(f, cd->a), cb = ir_res(f, cd->b), cc = cd->cc, w = cd->w, o;
    static const unsigned char swp[IRF_COUNT] = {
        IRF_OEQ, IRF_ONE, IRF_OGT, IRF_OGE, IRF_OLT, IRF_OLE,
        IRF_UEQ, IRF_UNE, IRF_UGT, IRF_UGE, IRF_ULT, IRF_ULE, IRF_ORD, IRF_UNO };
    static const unsigned char inv[IRF_COUNT] = {
        IRF_UNE, IRF_UEQ, IRF_UGE, IRF_UGT, IRF_ULE, IRF_ULT,
        IRF_ONE, IRF_OEQ, IRF_OGE, IRF_OGT, IRF_OLE, IRF_OLT, IRF_UNO, IRF_ORD };
    if (f->v[prm].t != IRT_F64 || d->t != IRT_F64 || (w != 32 && w != 64) || cc >= IRF_COUNT
        || xv_outside(A, cv) || uses[cv] != 1 || uses[prm] != 2)
        return 0;
    if (!((ca == prm && cb == xv) || (cb == prm && ca == xv)))
        return 0;
    mm->mside = cb == prm;
    /* "take x where P(x, p)" */
    if (ca == prm)
        cc = swp[cc];
    if (mm->xarm == 2)
        cc = inv[cc];
    if (cc != IRF_OGT && cc != IRF_OGE && cc != IRF_OLT && cc != IRF_OLE
        && cc != IRF_UGT && cc != IRF_UGE && cc != IRF_ULT && cc != IRF_ULE)
        return 0;
    xv_vwhy = NULL;
    o = A->w4 ? xw_mmval(A->w4, xv, w, 1) : xv_val(A, xv, w);
    if (o < 0 || (!A->w4 && p->op[o].mask))
        return xv_nov("a minimum's or maximum's operand not in lanes"), -1;
    mm->sel = d->dst, mm->fl = 1, mm->nch = 0, mm->k = w, mm->xe = 0;
    p->rop[p->nred] = cc == IRF_OGT || cc == IRF_OGE || cc == IRF_UGT || cc == IRF_UGE ? XB_MAXS : XB_MINS;
    p->rew[p->nred] = w, p->rsrc[p->nred] = o;
    p->rmm[p->nred] = cc >= IRF_UEQ ? 3 : 2;
    return 1;
}

/* p's next value d (p header parameter prm, read twice: here and in the
   comparison) as a minimum or maximum of p and x: d = c ? x : p or c ? p
   : x, c a comparison of E(x) and E(p) (32 or 64 bits), E the same
   extensions of 8, 16 or 32 bits (at most two) on both sides, those of p
   read only there. Taking x where E(x) > E(p) or >= (signed or not) is a
   maximum, < or <= a minimum: in lanes of E(x) (32 or 64 bits; 64 signed
   only, AVX2 has no unsigned 64-bit comparison), every lane's own, then
   the lanes' (xv_lower). Each lane's value is one of the x it saw, x being
   known zero-extended from k bits (k E's innermost width, else the
   comparison's) and E one to one on such values: equal lanes are the
   same x. After the loop the IR compares that x with the start as the
   body does (a tie, a start of other upper bits, the condition's own
   order: the scalar loop's choice) where a round ran, else keeps the
   start. 1: taken (*mm, the reduction p->nred's fields); 0: not of this
   form; -1: of it but refused (the reason given) */
static int xv_minmax(XVA *A, IRIns *d, int prm, const int *uses, unsigned char **zb, XVMM *mm)
{
    IRFunc *f = A->f;
    XVProg *p = A->p;
    IRIns *cd, *x;
    int b = ir_res(f, d->b), c = ir_res(f, d->c), xv, cv, side, v, i, j, cc, w, op, o;
    if ((b == prm) == (c == prm))
        return 0;
    xv = b == prm ? c : b;
    mm->xarm = b == prm ? 2 : 1;
    cv = ir_res(f, d->a);
    cd = ir_def(f, cv);
    mm->fl = 0;
    if (cd && cd->op == IR_FCMP)
        return xv_fminmax(A, d, cd, prm, xv, uses, mm);
    if (!cd || cd->op != IR_ICMP || xv_outside(A, cv) || uses[cv] != 1 || uses[prm] != 2)
        return 0;
    /* p's side: E(p) */
    for (side = 0; side < 2; side++) {
        v = ir_res(f, side ? cd->b : cd->a);
        mm->nch = 0;
        while (v != prm && mm->nch < 2 && (x = ir_def(f, v)) && (x->op == IR_SEXT || x->op == IR_ZEXT)
               && (x->w == 8 || x->w == 16 || x->w == 32) && !xv_outside(A, v) && uses[v] == 1) {
            mm->ch[mm->nch++] = v;
            v = ir_res(f, x->a);
        }
        if (v == prm)
            break;
    }
    if (side == 2)
        return 0;
    mm->mside = side;
    /* x's side: E(x); or x itself, made by E (x = E(y): E(x) is x, E
       reading only its innermost width's bits and keeping them) */
    mm->xe = 0;
    for (j = 0; j < 2; j++) {
        v = j ? xv : ir_res(f, side ? cd->a : cd->b);
        if (j && v != ir_res(f, side ? cd->a : cd->b))
            return 0;
        for (i = 0; i < mm->nch; i++) {
            IRIns *e = ir_def(f, mm->ch[i]);
            x = ir_def(f, v);
            if (!x || x->op != e->op || x->w != e->w)
                break;
            v = ir_res(f, x->a);
        }
        if (i == mm->nch && (j || v == xv))
            break;
    }
    if (j == 2)
        return 0;
    mm->xe = j;
    /* "take x where E(x) cc E(p)" */
    cc = cd->cc;
    if (side == 0)
        cc = cc == IRC_SLT ? IRC_SGT : cc == IRC_SGT ? IRC_SLT : cc == IRC_SLE ? IRC_SGE : cc == IRC_SGE ? IRC_SLE
           : cc == IRC_ULT ? IRC_UGT : cc == IRC_UGT ? IRC_ULT : cc == IRC_ULE ? IRC_UGE : cc == IRC_UGE ? IRC_ULE : cc;
    if (mm->xarm == 2)
        cc = xn_inv[cc];
    op = cc == IRC_SGT || cc == IRC_SGE ? XB_MAXS : cc == IRC_UGT || cc == IRC_UGE ? XB_MAXU
       : cc == IRC_SLT || cc == IRC_SLE ? XB_MINS : cc == IRC_ULT || cc == IRC_ULE ? XB_MINU : 0;
    if (!op)
        return 0;
    w = cd->w;
    if (w != 32 && w != 64)
        return xv_no("a minimum or maximum compared in 8 or 16 bits"), -1;
    if (w == 64 && !A->w4 && (op == XB_MAXU || op == XB_MINU))
        return xv_no("an unsigned minimum or maximum of 64 bits (no such comparison in AVX2)"), -1;
    mm->k = mm->nch ? ir_def(f, mm->ch[mm->nch - 1])->w : w;
    if (mm->k > w)
        return 0;
    for (i = 0; i < mm->nch; i++)
        if (ir_def(f, mm->ch[i])->w < mm->k)
            return 0;   /* (E one to one on k bits) */
    if (!*zb) {
        *zb = pecc_malloc(f->nvals);
        ir_zbits_all(f, *zb);
    }
    if (!mm->xe && (*zb)[xv] > mm->k)
        return xv_no("a minimum's or maximum's value not known zero-extended from its compared bits"), -1;
    xv_vwhy = NULL;
    o = A->w4 ? xw_mmval(A->w4, side ? cd->a : cd->b, w, 0) : xv_nval(A, side ? cd->a : cd->b, w);
    if (o < 0)
        return xv_nov("a minimum's or maximum's operand not in lanes"), -1;
    mm->sel = d->dst;
    p->rop[p->nred] = op, p->rew[p->nred] = w, p->rmm[p->nred] = 1, p->rsrc[p->nred] = o;
    return 1;
}

/* after the vector loop (block vb): the minimum or maximum mm's value from
   its lanes (lanes, x in its low k bits) compared with the start as the
   body compares x with p, taken as the body takes it, where the counter
   moved from ctr0 to ctr (a round ran); else the start */
static int xv_mm_ir(IRFunc *f, int vb, XVMM *mm, int lanes, int start, int ctr, int ctr0, int iw, int orig)
{
    IRIns in, *sd = ir_def(f, mm->sel), *cd = ir_def(f, ir_res(f, sd->a));
    int scc = cd->cc, cw = cd->w, sw = sd->w, chop[2], chw[2], i, xr = lanes, ex, es, c, s, ran;
    for (i = 0; i < mm->nch; i++)
        chop[i] = ir_def(f, mm->ch[i])->op, chw[i] = ir_def(f, mm->ch[i])->w;
#define XM_OP(o, ww, x, y, z, ccv) (memset(&in, 0, sizeof in), in.op = (o), in.w = (ww), in.t = IRT_I64, in.a = (x), \
                                    in.b = (y), in.c = (z), in.cc = (ccv), in.orig = orig, ir_emit(f, vb, &in))
    if (mm->k < 32 || (mm->k == 32 && cw == 64))
        xr = XM_OP(IR_ZEXT, mm->k, lanes, 0, 0, 0);
    ex = xr, es = start;
    for (i = mm->nch - 1; i >= 0; i--) {
        ex = XM_OP(chop[i], chw[i], ex, 0, 0, 0);
        es = XM_OP(chop[i], chw[i], es, 0, 0, 0);
    }
    if (mm->xe)
        xr = ex;   /* (x = E(y)) */
    c = XM_OP(IR_ICMP, cw, mm->mside ? ex : es, mm->mside ? es : ex, 0, scc);
    s = XM_OP(IR_SELECT, sw, c, mm->xarm == 1 ? xr : start, mm->xarm == 1 ? start : xr, 0);
    ran = XM_OP(IR_ICMP, iw, ctr, ctr0, 0, IRC_NE);
    s = XM_OP(IR_SELECT, 64, ran, s, start, 0);
#undef XM_OP
    return s;
}

/* the same for a floating one (xv_fminmax; rmm its kind): the lanes' M
   (bits, a general register's) taken against the start as the body
   does (max: a maximum); *bad or'ed with whether M is ±0, the lanes'
   start (-inf, +inf for a minimum) or (rmm 3) a NaN: then the scalar
   loop runs the range again (xv_loop) */
static int xv_fmm_ir(IRFunc *f, int vb, XVMM *mm, int rmm, int max, int bits, int start, int *bad, int orig)
{
    IRIns in, *sd = ir_def(f, mm->sel), *cd = ir_def(f, ir_res(f, sd->a));
    int w = cd->w, scc = cd->cc, sw = sd->w, m, c, s, ab, u, k0, k1, k2, k3;
    int64_t sgn = w == 64 ? INT64_MAX : 0x7fffffff, inf = w == 64 ? 0x7ff0000000000000ll : 0x7f800000;
#define XM_OP(o, ww, tt, x, y, z, ccv) (memset(&in, 0, sizeof in), in.op = (o), in.w = (ww), in.t = (tt), in.a = (x), \
                                        in.b = (y), in.c = (z), in.cc = (ccv), in.orig = orig, ir_emit(f, vb, &in))
#define XM_K(v) (memset(&in, 0, sizeof in), in.op = IR_CONST, in.t = IRT_I64, \
                 in.imm = w == 32 ? (int64_t)(int32_t)(v) : (v), in.orig = orig, ir_emit(f, vb, &in))
    m = XM_OP(IR_BITCAST, w, IRT_F64, bits, 0, 0, 0);
    c = XM_OP(IR_FCMP, w, IRT_I64, mm->mside ? m : start, mm->mside ? start : m, 0, scc);
    s = XM_OP(IR_SELECT, sw, IRT_F64, c, mm->xarm == 1 ? m : start, mm->xarm == 1 ? start : m, 0);
    k0 = XM_K(sgn), k1 = XM_K(0), k2 = XM_K(max ? inf | ~sgn : inf), k3 = XM_K(inf);
    ab = XM_OP(IR_AND, w, IRT_I64, bits, k0, 0, 0);
    u = XM_OP(IR_ICMP, w, IRT_I64, ab, k1, 0, IRC_EQ);
    c = XM_OP(IR_ICMP, w, IRT_I64, bits, k2, 0, IRC_EQ);
    u = XM_OP(IR_OR, 64, IRT_I64, u, c, 0, 0);
    if (rmm == 3) {
        c = XM_OP(IR_ICMP, w, IRT_I64, ab, k3, 0, IRC_UGT);
        u = XM_OP(IR_OR, 64, IRT_I64, u, c, 0, 0);
    }
    *bad = XM_OP(IR_OR, 64, IRT_I64, *bad, u, 0, 0);
#undef XM_OP
#undef XM_K
    return s;
}

/* the forms of the loop's test "on while i cc n" xv_loop takes, i the
   counter: 0 i < n (up; down i > n), 1 i <= n (up; down i >= n), 2 i !=
   n; -1 none. The vector loop runs while i < n' (up) or i > n' (down),
   at least L rounds left, n' made before it so that every round it runs
   is one the scalar loop runs: n, n + 1 for i <= n unless n is the
   largest value (then n: the round of n and on are the scalar loop's,
   its wrap too), n - 1 for i >= n (the smallest n wraps to the largest:
   no vector round). i != n: the rounds from i to n, if any, compared
   signed or not (xv_loop); a start past n runs no vector round */
static int xv_form(int cc, int down)
{
    if (cc == IRC_NE)
        return 2;
    if (!down)
        return cc == IRC_SLT || cc == IRC_ULT ? 0 : cc == IRC_SLE || cc == IRC_ULE ? 1 : -1;
    return cc == IRC_SGT || cc == IRC_UGT ? 0 : cc == IRC_SGE || cc == IRC_UGE ? 1 : -1;
}

/* loop h (its header) made a vector loop and the scalar one after it;
   1 when it was */
static int xv_loop(IRFunc *f, int h)
{
    IRBlock *H = &f->b[h], *B;
    IRIns *c = NULL, *st;
    XVA A;
    XVProg *p;
    int bi, e, pre, k, j, cc, ia, na, ok = 1, maxew = 0, ntot;
    int inc = 0;
    int64_t c64;
    int tc = -1, tt = -1, tneg = 0, nbody, body[3 + XV_MAXCHK], q, stb = -1;
    int chk[XV_MAXCHK], nchk = 0, cbnd[XV_MAXCHK], ckon[XV_MAXCHK];
    int64_t coff[XV_MAXCHK], ckv[XV_MAXCHK];
    int z32 = -1, down = 0, form, dz = 0;
    XVMM mm[4];
    uint64_t mrg = 0;  /* header parameters (by index) only an operation's register to merge into (xv_merge) */
    unsigned char *zbm = NULL;
    xv_why = xv_vwhy = NULL, xv_whyv = 0;
    if (H->term != IRT_CBR)
        return xv_no("shape: the header does not end in a conditional branch (the test at the bottom)");
    if (H->npred != 2)
        return xv_no("shape: the header has other than two ways in (continue, several back edges)");
    for (e = 0; e < 2; e++) {
        bi = H->succ[e].to;
        if (bi != h && f->b[bi].term == IRT_BR && f->b[bi].succ[0].to == h && f->b[bi].npred == 1
            && f->b[bi].pred[0] == h)
            break;
        /* (or an if without else: h to c, c to t or j, t to j, j back) */
        if (bi != h && f->b[bi].npred == 1 && f->b[bi].pred[0] == h && (tt = xv_tri(f, h, bi, &tneg)) >= 0) {
            tc = bi;
            bi = f->b[tt].succ[0].to;
            break;
        }
        /* (or checks, then the body: xv_chain) */
        if (bi != h && (k = xv_chain(f, h, bi, chk, &nchk)) >= 0) {
            bi = k;
            break;
        }
        nchk = 0;
    }
    if (e == 2)
        return xv_no(xv_shape_why(f, h));
    if (H->succ[e].nargs || H->succ[!e].to == h || H->succ[!e].to == bi
        || (tc >= 0 && (H->succ[!e].to == tc || H->succ[!e].to == tt)))
        return xv_no("shape: the edges between header, body and exit");
    B = &f->b[bi];
    nbody = 0;
    for (q = 0; q < nchk; q++)
        body[nbody++] = chk[q];
    if (tc >= 0)
        body[nbody++] = tc, body[nbody++] = tt;
    body[nbody++] = bi;
    pre = H->pred[0] == bi ? H->pred[1] : H->pred[0];
    if (pre == bi || pre == h || (f->b[pre].term == IRT_CBR && f->b[pre].succ[0].to == h
                                  && f->b[pre].succ[1].to == h))
        return xv_no("shape: no one way in from before the loop");
    /* the header: the comparison alone */
    for (j = 0; j < H->nins; j++) {
        IRIns *in = &H->ins[j];
        if (in->op == IR_NOP || in->op == IR_CONST)
            continue;
        if (in->op != IR_ICMP || c || in->dst != ir_res(f, H->cond)) {
            snprintf(xv_vbuf, sizeof xv_vbuf, "header: more than the loop's comparison in it: %s%s",
                     ir_opname[in->op], in->op == IR_LOAD ? " (a bound read again each round)" : "");
            return xv_no(xv_vbuf);
        }
        c = in;
    }
    if (!c)
        return xv_no("header: its branch is on no comparison made there");
    if (c->w != 32 && c->w != 64)
        return xv_no("header: a comparison of 8 or 16 bits");
    /* "on to b while i < n", i a header parameter (the counter), or of
       the other forms (xv_form) */
    cc = c->cc, ia = ir_res(f, c->a), na = ir_res(f, c->b);
    if (e == 1)
        cc = xn_inv[cc];
    for (k = 0; k < H->nparam && H->param[k] != ia; k++)
        ;
    if (k == H->nparam) {
        for (k = 0; k < H->nparam && H->param[k] != na; k++)
            ;
        if (k < H->nparam) {
            /* (n > i is i < n) */
            j = ia, ia = na, na = j;
            cc = cc == IRC_SLT ? IRC_SGT : cc == IRC_SGT ? IRC_SLT : cc == IRC_SLE ? IRC_SGE : cc == IRC_SGE ? IRC_SLE
               : cc == IRC_ULT ? IRC_UGT : cc == IRC_UGT ? IRC_ULT : cc == IRC_ULE ? IRC_UGE : cc == IRC_UGE ? IRC_ULE : cc;
        }
    }
    {
        /* (the counter's step: 1 up, -1 down; another the parameters'
           loop below refuses) */
        IRIns *sd = NULL;
        int64_t sv = 0;
        for (k = 0; k < H->nparam && H->param[k] != ia; k++)
            ;
        if (k < H->nparam && k < B->succ[0].nargs)
            sd = ir_def(f, ir_res(f, B->succ[0].args[k]));
        if (sd && (sd->op == IR_ADD || sd->op == IR_SUB) && ir_res(f, sd->a) == ia && ir_constv(f, sd->b, &sv)
            && (sd->w == 32 ? (int32_t)sv : sv) == (sd->op == IR_SUB ? 1 : -1))
            down = 1;
    }
    form = xv_form(cc, down);
    if (form < 0) {
        snprintf(xv_vbuf, sizeof xv_vbuf, "header: not `on while i < n`: on while %s%s",
                 c->cc < IRC_COUNT ? ir_icc[c->cc] : "?", e == 1 ? " is false" : "");
        return xv_no(xv_vbuf);
    }
    /* (the body: one store at most, no load after it; nothing else that
       writes memory) */
    st = NULL;
    for (q = 0; q < nbody; q++) {
        IRBlock *X = &f->b[body[q]];
        for (j = 0; j < X->nins; j++) {
            IRIns *in = &X->ins[j];
            if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_SPADJ || in->op == IR_SPSET
                || in->op == IR_VLOOP || in->op == IR_UNDEF || (in->op == IR_LOAD && (in->vol || st))
                || (in->op == IR_STORE && (st || in->vol)) || in->op == IR_VMASK)
                return xv_no(in->op == IR_CALL ? "body: a call"
                             : in->op == IR_VMASK ? "body: a masked load or store"
                             : in->op == IR_MEMCPY || in->op == IR_MEMSET ? "body: a memcpy or memset"
                             : in->op == IR_STORE && st ? "body: more than one store"
                             : in->op == IR_LOAD && st && !in->vol ? "body: a load after the store"
                             : in->op == IR_LOAD || in->op == IR_STORE ? "body: a volatile access"
                             : "body: a stack adjustment, a vector loop or an undefined value");
            if (in->op == IR_STORE)
                st = in, stb = body[q];
        }
    }
    memset(&A, 0, sizeof A);
    A.f = f, A.h = h, A.b = bi, A.i = -1;
    A.c = tc, A.t = tt, A.tneg = tneg;
    A.chk = chk, A.nchk = nchk;
    for (k = 0; k < H->nparam; k++)
        if (H->param[k] == ia)
            A.i = ia;
    if (A.i < 0)
        return xv_no("counter: the comparison's operand is no header parameter");
    if (!(xv_outside(&A, na) || ir_constv(f, na, &c64)))
        return xv_no("counter: the bound changes in the loop");
    /* IR.8: the checks before the body (xv_chain). Each goes on where
       idx <u bound (64 bits), its other way a block that stops; idx the
       counter (64 bits) or its zero extension (32), plus a constant d,
       bound from outside the loop or a constant; the loop's own
       comparison unsigned (a signed one runs no rounds for a negative n).
       While i < L = min(n, bound_j - d_j, 0 for a bound_j below d_j) no
       check fails: i + d_j < bound_j as integers, so idx neither wrapped
       nor reached its bound. The vector loop runs while i < L; the loop
       as it was, every check in place, goes on from where it stopped, so
       a check that fails does so in the same round, after the same work,
       with the same message (PERSONALC.md 4.7). Other checks, or one of
       another form: not vectorized */
    if (nchk && (cc != IRC_ULT || form || down || tc >= 0))
        return xv_no("check: in a loop with an if or a comparison not unsigned");
    for (q = 0; q < nchk; q++) {
        IRBlock *X = &f->b[chk[q]];
        IRIns *d = ir_def(f, ir_res(f, X->cond)), *x;
        int kc, ix, bd;
        int64_t dv = 0, t;
        if (!d || d->op != IR_ICMP || d->w != 64)
            return xv_no("check: not idx <u bound, idx the counter plus a constant, bound from outside the loop");
        /* (the condition on which it goes on: its comparison where the
           failing way is the second, the opposite where it is the first) */
        kc = f->b[X->succ[0].to].term == IRT_STOP ? rr_neg(d->cc) : d->cc;
        if (kc == IRC_ULT)
            ix = ir_res(f, d->a), bd = ir_res(f, d->b);
        else if (kc == IRC_UGT)
            ix = ir_res(f, d->b), bd = ir_res(f, d->a);
        else
            return xv_no("check: not idx <u bound, idx the counter plus a constant, bound from outside the loop");
        if ((x = ir_def(f, ix)) && x->op == IR_ADD && x->w == 64) {
            if (ir_constv(f, x->b, &t))
                ix = ir_res(f, x->a), dv = t;
            else if (ir_constv(f, x->a, &t))
                ix = ir_res(f, x->b), dv = t;
        }
        if (c->w == 32) {
            /* (the counter's zero extension; or the counter itself where
               every value passed to it is known zero-extended from 32
               bits, ir_zbits_all: its 64 bits are then its 32) */
            x = ir_def(f, ix);
            if (x && x->op == IR_ZEXT && x->w == 32)
                ix = ir_res(f, x->a);
            else if (ix == A.i) {
                if (z32 < 0) {
                    unsigned char *zb = pecc_malloc(f->nvals);
                    ir_zbits_all(f, zb);
                    z32 = zb[A.i] <= 32;
                    pecc_free(zb);
                }
                if (!z32)
                    return xv_no("check: a 32-bit counter not known zero-extended");
            } else
                return xv_no("check: not idx <u bound, idx the counter plus a constant, bound from outside the loop");
        }
        if (ix != A.i || dv < 0 || dv >= ((int64_t)1 << 30) || f->v[bd].t != IRT_I64)
            return xv_no("check: not idx <u bound, idx the counter plus a constant, bound from outside the loop");
        ckon[q] = 0;
        if (!xv_outside(&A, bd)) {
            if (!ir_constv(f, bd, &ckv[q]))
                return xv_no("check: not idx <u bound, idx the counter plus a constant, bound from outside the loop");
            ckon[q] = 1;
        }
        cbnd[q] = bd, coff[q] = dv;
    }
    p = pecc_mallocz(sizeof *p);
    p->st = -1, p->st_mask = -1;
    A.p = p;
    A.map = pecc_mallocz(f->nvals * sizeof *A.map);
    p->iw = c->w, p->sgn = cc == IRC_SLT || cc == IRC_SLE || cc == IRC_SGT || cc == IRC_SGE;
    p->down = down;
    if (form == 2) {
        /* i != n: the vector loop's comparison unsigned where the rounds
           start (up) or end (down) at a constant of 0 or more, which then
           covers every round; else signed (either is exact: rounds the
           comparison does not see are the scalar loop's) */
        IRBlock *P = &f->b[pre];
        int64_t s0;
        int z = down ? na : 0, ee;
        for (ee = 0; ee < (P->term == IRT_CBR ? 2 : 1) && !z; ee++)
            if (P->succ[ee].to == h)
                for (k = 0; k < H->nparam; k++)
                    if (H->param[k] == ia && k < P->succ[ee].nargs)
                        z = ir_res(f, P->succ[ee].args[k]);
        p->sgn = !(z && ir_constv(f, z, &s0) && (c->w == 64 ? s0 : (int32_t)s0) >= 0);
    }
    for (k = 0; k < ir_nsimds; k++)
        if (ir_simds[k].sec == cur_text_section && H->start >= ir_simds[k].lo && H->start < ir_simds[k].hi) {
            if (ir_simds[k].scalar)
                ok = xv_no("the last rounds of the front's vector loop");  /* (the last rounds of the front's vector loop, OPTI_VECTOR: fewer than a vector's) */
            else
                p->fp = 1;   /* (#pragma omp simd reduction: floating sums in any order) */
        }
    /* (a bound made anew, n + 1 or n - 1: not n in rcx for the body) */
    A.aux[0] = -1, A.aux[1] = form == 1 ? -2 : na, A.naux = 2;
    /* the parameters: the counter, the reductions */
    {
        /* (reads within the loop: h and b; after it the exit reads the
           reductions too) */
        int *uses = pecc_mallocz(f->nvals * sizeof *uses), ninc = 0;
        for (q = 0; q <= nbody; q++) {
            IRBlock *x = &f->b[q ? body[q - 1] : h];
            for (j = 0; j < x->nins; j++) {
                IRIns *in = &x->ins[j];
                if (in->op == IR_NOP)
                    continue;
                ir_use(f, uses, in->a);
                ir_use(f, uses, in->b);
                ir_use(f, uses, in->c);
                if (in->m.kind == IRA_VAL)
                    ir_use(f, uses, in->m.base);
                ir_use(f, uses, in->m.index);
            }
            if (x->term == IRT_CBR)
                ir_use(f, uses, x->cond);
            for (e = 0; e < (x->term == IRT_CBR ? 2 : x->term == IRT_BR ? 1 : 0); e++)
                if (x->succ[e].to == h)
                    for (j = 0; j < x->succ[e].nargs; j++)
                        ir_use(f, uses, x->succ[e].args[j]);
        }
        for (k = 0; k < H->nparam && ok; k++) {
            int prm = H->param[k], arg = ir_res(f, B->succ[0].args[k]), x;
            IRIns *d = ir_def(f, arg);
            int64_t one;
            if (prm == A.i) {
                if (!d || (d->op != IR_ADD && d->op != IR_SUB) || d->w != p->iw || ir_res(f, d->a) != A.i
                    || !ir_constv(f, d->b, &one)
                    || (d->w == 32 ? (int32_t)one : one) != (d->op == IR_SUB ? (down ? 1 : -1) : down ? -1 : 1)
                    || (f->v[arg].block != bi && !(nchk && !xv_outside(&A, arg))))
                    ok = xv_no("counter: not stepped by 1 in the body");
                /* (made in a check block, `s[i + 1]` checked as i + 1:
                   the checks' comparisons may read it too, they are not
                   in the vector loop) */
                for (q = 0; q < nchk; q++) {
                    IRIns *cd = ir_def(f, ir_res(f, f->b[chk[q]].cond));
                    ninc += (ir_res(f, cd->a) == arg) + (ir_res(f, cd->b) == arg);
                }
                inc = arg;
                continue;
            }
            if (k < 64 && xv_merge(f, prm, h, body, nbody, uses)) {
                mrg |= (uint64_t)1 << k;
                continue;
            }
            if (p->nred < 4 && d && d->op == IR_SELECT && f->v[arg].block == bi && uses[arg] == 1) {
                int r = xv_minmax(&A, d, prm, uses, &zbm, &mm[p->nred]);
                if (r > 0) {
                    p->nred++;
                    continue;
                }
                if (r < 0) {
                    ok = 0;
                    break;
                }
            }
            if (p->nred >= 4 || !d || (f->v[arg].block != bi && f->v[arg].block != tc)
                || (d->op != IR_ADD && d->op != IR_XOR && d->op != IR_OR && d->op != IR_AND
                    && !(d->op == IR_FADD && f->v[prm].t == IRT_F64))
                || (d->w != 32 && d->w != 64) || uses[prm] != 1 || uses[arg] != 1) {
                if (p->nred >= 4)
                    ok = xv_no("reductions: more than 4");
                else if (!d)
                    ok = xv_no("a header parameter carried on as it is or from another one (a recurrence)");
                else if (f->v[arg].block != bi && f->v[arg].block != tc)
                    ok = xv_no("a header parameter's next value not made in the body (an induction, a value of the if's arm)");
                else if (d->op != IR_ADD && d->op != IR_XOR && d->op != IR_OR && d->op != IR_AND
                         && !(d->op == IR_FADD && f->v[prm].t == IRT_F64)) {
                    snprintf(xv_vbuf, sizeof xv_vbuf, "a header parameter not a sum, and, or, xor: %s",
                             ir_opname[d->op]);
                    ok = xv_no(xv_vbuf);
                } else if (d->w != 32 && d->w != 64)
                    ok = xv_no("a reduction of 8 or 16 bits");
                else
                    ok = xv_no("a reduction's value read elsewhere in the loop (a running value, a scan)");
                break;
            }
            x = ir_res(f, d->a) == prm ? d->b : ir_res(f, d->b) == prm ? d->a : 0;
            if (!x) {
                ok = xv_no("a reduction's operation does not read the parameter itself");
                break;
            }
            p->rop[p->nred] = d->op, p->rew[p->nred] = d->w, p->rfl[p->nred] = d->op == IR_FADD;
            if (d->op == IR_FADD && !p->fp) {
                /* (no pragma: the lanes added to the sum one by one, in
                   the scalar loop's order, its operands' order too) */
                p->rord[p->nred] = 1, p->nord++;
                p->rswap[p->nred] = ir_res(f, d->a) != prm;
            }
            xv_vwhy = NULL;
            p->rsrc[p->nred] = xv_val(&A, x, d->w);
            if (p->rsrc[p->nred] >= 0 && p->op[p->rsrc[p->nred]].mask) {
                if (d->op == IR_ADD)
                    p->rneg[p->nred] = 1; /* (p - mask: p + 1 where all ones) */
                else
                    p->rsrc[p->nred] = xv_num(&A, p->rsrc[p->nred]);
            }
            if (p->rsrc[p->nred] < 0)
                ok = xv_nov("a reduction's operand not in lanes");
            p->nred++;
        }
        /* the counter's increment read only by the edge back */
        if (ok && (!inc || uses[inc] != 1 + ninc))
            ok = xv_no("counter: its next value read in the loop too");
        pecc_free(uses);
    }
    /* the store: contiguous in the counter, every load contiguous with the
       same index (the run-time check before the loop, xv_lower, compares
       each load's place with the store's) */
    if (ok && st) {
        int ext;
        xv_vwhy = NULL;
        /* (8 or 16 bits: in lanes of those when every op can be, a loop
           of nothing else; else in 32-bit lanes, each lane's low bits
           stored) */
        if (st->w <= 16 && !p->nops && !p->nred && tt < 0 && xv_stride(&A, st, st->w, &ext) == st->w / 8
            && f->v[ir_res(f, st->a)].t == IRT_I64)
            p->st = xv_nstore(&A, st->a, st->w);
        if (xv_stride(&A, st, st->w, &ext) != st->w / 8
            || (f->v[ir_res(f, st->a)].t != IRT_I64 && f->v[ir_res(f, st->a)].t != IRT_F64)
            || (p->st < 0 && (p->st = xv_nval(&A, st->a, st->w)) < 0 && (st->w > 16
                || (p->st = xv_nval(&A, st->a, 32)) < 0 || !(p->st_trunc = 1)))
            || (st->m.kind == IRA_VAL && (p->st_arg = xv_argof(&A, st->m.base)) < 0)) {
            const char *vw = xv_vwhy;
            ok = 0;
            if (xv_stride(&A, st, st->w, &ext) != st->w / 8) {
                if (xv_vwhy == vw)
                    xv_vwhy = "store not contiguous (a stride, a scatter)";
                xv_nov("the store's place");
            } else if (f->v[ir_res(f, st->a)].t != IRT_I64 && f->v[ir_res(f, st->a)].t != IRT_F64)
                xv_no("the store: a value of another class (float, vector)");
            else if (p->st < 0)
                xv_nov("the stored value not in lanes");
            else
                xv_nov("the store's base");
        } else {
            if (st->m.kind != IRA_VAL)
                p->st_arg = -1;
            p->st_ext = ext, p->st_disp = (int)st->m.disp, p->st_ew = st->w;
            /* (in the if's arm: only the lanes that run it written, never
               the others, vpmaskmovd/q; none for 8 or 16 bits) */
            if (stb == tt && (p->st_trunc || st->w < 32 || (p->st_mask = xv_armmask(&A, st->w)) < 0))
                ok = p->st_trunc || st->w < 32 ? xv_no("a store of 8 or 16 bits in the if's arm")
                                               : xv_nov("the if's condition not in lanes");
            for (k = 0; k < p->nops; k++)
                if (p->op[k].kind == XV_LOAD && (p->op[k].field || p->op[k].ext != ext))
                    ok = xv_no("a load indexed unlike the store (a pair's member, another extension)");
        }
    }
    for (k = 0; k < p->nred && ok && st; k++)
        if (p->rmm[k] >= 2)
            ok = xv_no("a floating minimum or maximum beside a store (the scalar loop may run the range again)");
    if (ok && !p->nred && p->st < 0)
        ok = xv_no("body: no store and no reduction");
    /* a count of a 32-bit mask in 64 bits, the counter of 32: counted in
       32-bit lanes (fewer than 2^32 rounds: no lane wraps), widened after
       the loop; its extension goes when nothing else reads it */
    for (k = 0; k < p->nred && ok; k++) {
        int s = p->rsrc[k], q, used = 0;
        if (!p->rneg[k] || p->iw != 32 || p->rew[k] != 64 || p->op[s].kind != XV_EXT
            || p->op[s].op != IR_SEXT || !p->op[p->op[s].a].mask || p->op[p->op[s].a].ew != 32)
            continue;
        for (q = 0; q < p->nops; q++)
            if (p->op[q].kind && (p->op[q].a == s || p->op[q].b == s || (p->op[q].kind == XV_SEL && p->op[q].c == s)) && q != s
                && (p->op[q].kind != XV_LOAD || p->op[q].mk) && p->op[q].kind != XV_BCAST && p->op[q].kind != XV_IV)
                used = 1;
        if (p->st_mask == s || p->st == s)
            used = 1;
        for (q = 0; q < p->nred; q++)
            if (q != k && p->rsrc[q] == s)
                used = 1;
        p->rnarrow[k] = 1;
        p->rsrc[k] = p->op[s].a;
        if (!used)
            p->op[s].kind = 0;
    }
    if (ok)
        xv_dead(p);
    /* (down: the counter in lanes and a floating sum in order left scalar) */
    for (k = 0; k < p->nops && ok && down; k++)
        if (p->op[k].kind == XV_IV)
            ok = xv_no("down: the counter read in lanes");
    if (ok && down && p->nord)
        ok = xv_no("down: a floating sum in the source's order");
    /* (down, compared signed, a place of the counter zero-extended: the
       vector rounds only at 0 and above, where that is the index) */
    for (k = 0; k < p->nops && ok && down && p->sgn; k++)
        if (p->op[k].kind == XV_LOAD && p->op[k].ext == 2)
            dz = 1;
    if (ok && down && p->sgn && p->st >= 0 && p->st_ext == 2)
        dz = 1;
    for (k = 0; k < p->nops && ok; k++)
        if (p->op[k].kind && p->op[k].ew > maxew)
            maxew = p->op[k].ew;
    for (k = 0; k < p->nred && ok; k++)
        if ((p->rnarrow[k] ? 32 : p->rew[k]) > maxew)
            maxew = p->rnarrow[k] ? 32 : p->rew[k];
    if (ok) {
        p->L = 256 / maxew;
        /* (a broadcast made twice: once) */
        for (k = 0; k < p->nops; k++) {
            int s = p->op[k].kind == XV_BCAST ? xv_same_bcast(p, k) : -1;
            if (s < 0)
                continue;
            for (j = k + 1; j < p->nops; j++) {
                if (p->op[j].a == k)
                    p->op[j].a = s;
                if (p->op[j].b == k)
                    p->op[j].b = s;
                if (p->op[j].kind == XV_SEL && p->op[j].c == k)
                    p->op[j].c = s;
            }
            for (j = 0; j < p->nred; j++)
                if (p->rsrc[j] == k)
                    p->rsrc[j] = s;
            p->op[k].kind = 0;
        }
        /* registers: the ops', the accumulators, the counter's step, a
           mask, a temporary. 64-bit values made from 32-bit ones: 8
           lanes, each such value a pair of registers (xv_pair), when they
           fit; else 256 / maxew lanes */
        {
            int minew = 64;
            for (k = 0; k < p->nops; k++)
                if (p->op[k].kind && p->op[k].ew < minew)
                    minew = p->op[k].ew;
            for (k = 0; k < p->nred; k++)
                if (p->rnarrow[k])
                    minew = 32;
            ntot = 99;
            if (maxew == 64 && minew == 32) {
                p->L = 8;
                ntot = xv_regs(p) + xv_naccs(p) + 3 + 2 * p->st_trunc;
            }
            if (ntot > 16) {
                p->L = 256 / maxew;
                ntot = xv_regs(p) + xv_naccs(p) + 3 + 2 * p->st_trunc;
            }
        }
        /* (the values: counter rax, bound rcx, the reductions' starts and
           the rest in the six of xv_lower's gp) */
        if (ntot > 16 || p->nred + A.naux - 2 > 6)
            ok = xv_no(ntot > 16 ? "more than 16 vector registers" : "more than 6 invariants and reductions");
    }
    if (!ok || !pecc_opt(pecc_state, OPTI_IRVECTOR)) {
        if (ok)
            xv_no("-fopt-limit");
        pecc_free(p);
        pecc_free(A.map);
        pecc_free(zbm);
        return 0;
    }
    pecc_free(A.map);
    pecc_free(zbm);
    /* the reductions' starts after the bound, the others after them */
    {
        int aux[XV_MAXARG + 8], n = 0, r = 0, q;
        IREdge *pe = NULL;
        int pei = 0;
        IRBlock *P = &f->b[pre];
        for (e = 0; e < (P->term == IRT_CBR ? 2 : 1); e++)
            if (P->succ[e].to == h)
                pe = &P->succ[e], pei = e;
        aux[n++] = 0, aux[n++] = na;
        for (k = 0; k < H->nparam; k++) {
            if (H->param[k] == A.i)
                aux[0] = ir_res(f, pe->args[k]);
            else if (!(k < 64 && (mrg >> k & 1)))
                aux[2 + r++] = ir_res(f, pe->args[k]);
        }
        n = 2 + r;
        /* the rest, their indexes in the ops renumbered */
        for (q = 2; q < A.naux; q++) {
            aux[n] = A.aux[q];
            for (k = 0; k < p->nops; k++)
                if (p->op[k].arg == q)
                    p->op[k].arg = -100 - n;
            if (p->st_arg == q)
                p->st_arg = -100 - n;
            n++;
        }
        for (k = 0; k < p->nops; k++)
            if (p->op[k].arg <= -100)
                p->op[k].arg = -100 - p->op[k].arg;
        if (p->st_arg <= -100)
            p->st_arg = -100 - p->st_arg;
        p->naux = n;
        /* the new block v: the vector loop, then h with what it gave */
        {
            int vb = ir_block(f, H->start), call, res[5], bad = 0;
            H = &f->b[h], pe = &f->b[pre].succ[pei]; /* (the blocks may have moved) */
            IRIns vl = { 0 };
            IRBlock *V;
            int *args;
            if (!xv_outside(&A, na)) {
                /* a constant bound made in h: made again here */
                IRIns kc = { 0 };
                kc.op = IR_CONST, kc.t = IRT_I64, kc.imm = c64, kc.orig = H->term_orig;
                aux[1] = ir_emit(f, vb, &kc);
            }
            if (form == 1) {
                /* i <= n: n + 1 where n is not the largest value, else n;
                   down, i >= n: n - 1 (xv_form) */
                IRIns in;
                int w = c->w, orig = H->term_orig;
                int64_t kv, mx = p->sgn ? (w == 64 ? INT64_MAX : INT32_MAX) : (w == 64 ? -1 : (int64_t)UINT32_MAX);
                memset(&in, 0, sizeof in);
                in.t = IRT_I64, in.orig = orig;
                if (ir_constv(f, aux[1], &kv)) {
                    uint64_t u = (uint64_t)kv;
                    if (w == 32)
                        u &= 0xffffffffu;
                    if (down)
                        u--;
                    else if (u != (uint64_t)mx)
                        u++;
                    in.op = IR_CONST, in.imm = w == 32 ? (int64_t)(int32_t)(uint32_t)u : (int64_t)u;
                    aux[1] = ir_emit(f, vb, &in);
                } else if (down) {
                    in.op = IR_CONST, in.imm = 1;
                    in.b = ir_emit(f, vb, &in);
                    in.op = IR_SUB, in.w = w, in.a = aux[1], in.imm = 0;
                    aux[1] = ir_emit(f, vb, &in);
                } else {
                    int ne;
                    in.op = IR_CONST, in.imm = w == 32 ? (int64_t)(int32_t)(uint32_t)mx : mx;
                    in.b = ir_emit(f, vb, &in);
                    in.op = IR_ICMP, in.cc = IRC_NE, in.w = w, in.a = aux[1], in.imm = 0;
                    ne = ir_emit(f, vb, &in);
                    memset(&in, 0, sizeof in);
                    in.t = IRT_I64, in.orig = orig;
                    in.op = IR_ADD, in.w = w, in.a = aux[1], in.b = ne;
                    aux[1] = ir_emit(f, vb, &in);
                }
            }
            if (dz) {
                /* (n' = max(n', -1), signed) */
                IRIns in;
                int m1, lt;
                memset(&in, 0, sizeof in);
                in.t = IRT_I64, in.orig = H->term_orig;
                in.op = IR_CONST, in.imm = -1;
                m1 = ir_emit(f, vb, &in);
                in.op = IR_ICMP, in.cc = IRC_SLT, in.w = c->w, in.a = aux[1], in.b = m1, in.imm = 0;
                lt = ir_emit(f, vb, &in);
                memset(&in, 0, sizeof in);
                in.t = IRT_I64, in.orig = H->term_orig;
                in.op = IR_SELECT, in.w = c->w, in.a = lt, in.b = m1, in.c = aux[1];
                aux[1] = ir_emit(f, vb, &in);
            }
            if (nchk) {
                /* the vector loop's bound L = min(n, bound_j - d_j), each
                   term 0 where bound_j < d_j (n of 32 bits zero-extended:
                   L fits in them) */
                IRIns in;
                int cur = aux[1], bnd, kd, ge, sb, k0, lt, orig = H->term_orig;
#define XC_OP(o, ww, x, y, z, ccv) (memset(&in, 0, sizeof in), in.op = (o), in.w = (ww), in.t = IRT_I64, in.a = (x), \
                                    in.b = (y), in.c = (z), in.cc = (ccv), in.orig = orig, ir_emit(f, vb, &in))
#define XC_K(v) (memset(&in, 0, sizeof in), in.op = IR_CONST, in.t = IRT_I64, in.imm = (v), in.orig = orig, \
                 ir_emit(f, vb, &in))
                if (c->w == 32)
                    cur = XC_OP(IR_ZEXT, 32, cur, 0, 0, 0);
                for (q = 0; q < nchk; q++) {
                    bnd = ckon[q] ? XC_K(ckv[q]) : cbnd[q];
                    if (coff[q]) {
                        kd = XC_K(coff[q]);
                        ge = XC_OP(IR_ICMP, 64, bnd, kd, 0, IRC_UGE);
                        sb = XC_OP(IR_SUB, 64, bnd, kd, 0, 0);
                        k0 = XC_K(0);
                        bnd = XC_OP(IR_SELECT, 64, ge, sb, k0, 0);
                    }
                    lt = XC_OP(IR_ICMP, 64, bnd, cur, 0, IRC_ULT);
                    cur = XC_OP(IR_SELECT, 64, lt, bnd, cur, 0);
                }
#undef XC_OP
#undef XC_K
                aux[1] = cur;
            }
            vl.op = IR_VLOOP, vl.t = IRT_I64, vl.orig = H->term_orig;
            vl.naux = n;
            vl.aux = pecc_malloc(n * sizeof *vl.aux);
            memcpy(vl.aux, aux, n * sizeof *aux);
            f->vprog = pecc_realloc(f->vprog, (f->nvprog + 1) * sizeof *f->vprog);
            f->vprog[f->nvprog] = p;
            vl.imm = f->nvprog++;
            call = ir_emit(f, vb, &vl);
            for (k = 0; k <= p->nred; k++) {
                IRIns cr = { 0 };
                cr.op = IR_CALLRES, cr.t = IRT_I64, cr.a = call, cr.imm = k, cr.orig = vl.orig;
                res[k] = ir_emit(f, vb, &cr);
            }
            for (r = 0; r < p->nred; r++)
                if (p->rmm[r] >= 2) {
                    if (!bad) {
                        /* (no round ran: the scalar loop's too) */
                        IRIns in = { 0 };
                        in.op = IR_ICMP, in.t = IRT_I64, in.w = p->iw, in.a = res[0], in.b = aux[0];
                        in.cc = IRC_EQ, in.orig = vl.orig;
                        bad = ir_emit(f, vb, &in);
                    }
                    res[1 + r] = xv_fmm_ir(f, vb, &mm[r], p->rmm[r], p->rop[r] == XB_MAXS, res[1 + r], aux[2 + r],
                                           &bad, vl.orig);
                } else if (p->rmm[r])
                    res[1 + r] = xv_mm_ir(f, vb, &mm[r], res[1 + r], aux[2 + r], res[0], aux[0], p->iw, vl.orig);
            V = &f->b[vb];
            args = pecc_malloc((H->nparam + 1) * sizeof *args);
            for (k = 0, r = 0; k < H->nparam; k++) {
                /* (a register to merge into: what it was before the loop) */
                args[k] = H->param[k] == A.i ? res[0] : k < 64 && (mrg >> k & 1) ? ir_res(f, pe->args[k]) : res[1 + r++];
                if (bad && !(k < 64 && (mrg >> k & 1))) {
                    /* (a floating minimum or maximum the lanes cannot
                       give: the loop from its start, every parameter's
                       value before it) */
                    IRIns in = { 0 };
                    IRIns *ad = ir_def(f, args[k]);
                    if (ad && ad->op == IR_CALLRES && f->v[H->param[k]].t != IRT_I64)
                        ad->t = f->v[args[k]].t = f->v[H->param[k]].t;
                    in.op = IR_SELECT, in.t = f->v[H->param[k]].t, in.w = 64, in.a = bad;
                    in.b = ir_res(f, pe->args[k]), in.c = args[k], in.orig = vl.orig;
                    args[k] = ir_emit(f, vb, &in);
                }
                if (f->v[H->param[k]].t != IRT_I64 && !(k < 64 && (mrg >> k & 1))) {
                    /* (a floating sum: its result of the parameter's class) */
                    f->v[args[k]].t = f->v[H->param[k]].t;
                    ir_def(f, args[k])->t = f->v[H->param[k]].t;
                }
            }
            V->term = IRT_BR, V->term_orig = H->term_orig;
            V->succ[0].to = h, V->succ[0].args = args, V->succ[0].nargs = H->nparam;
            pecc_free(pe->args);
            pe->args = NULL, pe->nargs = 0, pe->to = vb;
            ir_add_pred(f, vb, pre);
            H = &f->b[h];
            for (k = 0; k < H->npred; k++)
                if (H->pred[k] == pre)
                    H->pred[k] = vb;
        }
    }
    return 1;
}

/* IR.7: a loop the vectorizer takes only with a counter from 0 by 1 and
   addresses indexed by it, as `for (i = 0; i < n; i++) d[i] = ...`, made
   so when it walks pointers or counts down instead (`while (d < e) *d++ =
   *s++ + 1`, `while (n--) *d++ = v`): the loop of xv_loop's shape (a
   header, one body block back to it) whose header parameters that step by
   a constant (inductions: p = p + c, the add in the header or the body)
   are each read only by its own step, the header's comparison (the one
   that decides the loop, against a value from outside it) or as the base
   of a load or store of the body without an index (p a pointer, c 1, 2, 4
   or 8). Its rounds T are computed before the loop: the comparison's
   induction (s its start, n the bound, c its step, a power of two) runs
   while p < n (c > 0) or p > n (c < 0), signed or not, T = (|n - s| +
   |c| - 1) / |c| when it runs at all, else 0; while p <= n (c > 0) or p >=
   n (c < 0), n a constant no step from it wraps past (n <= MAX - |c|, n
   >= MIN + |c|), T = |n - s| / |c| + 1 when it runs at all, else 0; or
   while p != n, T = (n - s) / c exactly (the loop's own arithmetic, of
   its width). A new
   parameter i counts from 0 by 1 while i < T (64 bits); each access at
   [p + d] becomes [s + i * c + d], and the inductions go. Only when an
   access is rewritten or the comparison was not already i < n by 1 (the
   vectorizer's own form). 1: rewritten. */
static int xv_ivcanon(IRFunc *f, int h)
{
    IRBlock *H = &f->b[h], *B, *P;
    IRIns *c = NULL;
    int e, bi = 0, pre, j, k, np, ctl = -1, bnd, cc, w, ok = 1, naddr = 0, *uses, *inc, incl = 0;
    int64_t *step;
    if (H->term != IRT_CBR || H->npred != 2 || !H->nparam)
        return 0;
    for (e = 0; e < 2; e++) {
        bi = H->succ[e].to;
        if (bi != h && f->b[bi].term == IRT_BR && f->b[bi].succ[0].to == h && f->b[bi].npred == 1
            && f->b[bi].pred[0] == h)
            break;
    }
    if (e == 2 || H->succ[e].nargs || H->succ[!e].to == h || H->succ[!e].to == bi)
        return 0;
    B = &f->b[bi];
    pre = H->pred[0] == bi ? H->pred[1] : H->pred[0];
    if (pre == bi || pre == h || f->b[pre].term != IRT_BR || f->b[pre].succ[0].to != h)
        return 0;
    np = H->nparam;
    step = pecc_mallocz(np * sizeof *step);
    inc = pecc_mallocz(np * sizeof *inc);
    /* the inductions: the argument back a parameter plus or minus a
       constant */
    for (k = 0; k < np; k++) {
        int arg = ir_res(f, B->succ[0].args[k]);
        IRIns *d = ir_def(f, arg);
        int64_t s, m;
        if (d && (d->op == IR_ADD || d->op == IR_SUB) && (d->w == 32 || d->w == 64) && f->v[arg].kind == 0
            && (f->v[arg].block == h || f->v[arg].block == bi) && ir_res(f, d->a) == H->param[k]
            && ir_constv(f, d->b, &s) && s >= -8 && s <= 8 && s) {
            /* (|s| a power of two: the rounds are a shift) */
            m = s < 0 ? -s : s;
            if (!(m & (m - 1)))
                step[k] = d->op == IR_SUB ? -s : s, inc[k] = arg;
        }
    }
    /* the header: the comparison and inductions' steps */
    for (j = 0; j < H->nins && ok; j++) {
        IRIns *in = &H->ins[j];
        if (in->op == IR_NOP || in->op == IR_CONST)
            continue;
        if (in->op == IR_ICMP && !c && in->dst == ir_res(f, H->cond)) {
            c = in;
            continue;
        }
        for (k = 0; k < np; k++)
            if (step[k] && in->dst == inc[k])
                break;
        if (k == np)
            ok = 0;
    }
    if (!ok || !c || (c->w != 32 && c->w != 64)) {
        pecc_free(step), pecc_free(inc);
        return 0;
    }
    /* "on while p cc n", p an induction */
    cc = c->cc, w = c->w;
    if (e == 1)
        cc = cc == IRC_EQ ? IRC_NE : cc == IRC_NE ? IRC_EQ : cc == IRC_SLT ? IRC_SGE : cc == IRC_SGE ? IRC_SLT
           : cc == IRC_SLE ? IRC_SGT : cc == IRC_SGT ? IRC_SLE : cc == IRC_ULT ? IRC_UGE : cc == IRC_UGE ? IRC_ULT
           : cc == IRC_ULE ? IRC_UGT : IRC_ULE;
    bnd = 0;
    for (k = 0; k < np; k++)
        if (step[k] && ir_res(f, c->a) == H->param[k])
            ctl = k, bnd = ir_res(f, c->b);
        else if (step[k] && ir_res(f, c->b) == H->param[k]) {
            ctl = k, bnd = ir_res(f, c->a);
            cc = cc == IRC_SLT ? IRC_SGT : cc == IRC_SGT ? IRC_SLT : cc == IRC_ULT ? IRC_UGT : cc == IRC_UGT ? IRC_ULT
               : cc == IRC_SLE ? IRC_SGE : cc == IRC_SGE ? IRC_SLE : cc == IRC_ULE ? IRC_UGE : cc == IRC_UGE ? IRC_ULE : cc;
        }
    if (ctl >= 0 && (f->v[bnd].block == h || f->v[bnd].block == bi)) {
        int64_t kv;
        if (ir_constv(f, bnd, &kv)) {
            /* (a constant bound made in the header: made again before) */
            IRIns kc = { 0 };
            kc.op = IR_CONST, kc.t = IRT_I64, kc.imm = kv, kc.orig = H->term_orig;
            bnd = ir_emit(f, pre, &kc);
            H = &f->b[h], B = &f->b[bi];
            for (j = 0; j < H->nins; j++)
                if (H->ins[j].dst == ir_res(f, H->cond))
                    c = &H->ins[j];
        } else
            ctl = -1;
    }
    /* (p <= n up, p >= n down: n a constant the last step from it does
       not wrap past, n <= MAX - |c| or n >= MIN + |c| of the comparison's
       kind, so that the loop ends where the count says) */
    if (ctl >= 0 && ((step[ctl] > 0 && (cc == IRC_SLE || cc == IRC_ULE)) || (step[ctl] < 0 && (cc == IRC_SGE || cc == IRC_UGE)))) {
        int64_t kv, m = step[ctl] < 0 ? -step[ctl] : step[ctl];
        int sg = cc == IRC_SLE || cc == IRC_SGE;
        if (!ir_constv(f, bnd, &kv))
            ctl = -1;
        else if (w == 32 ? (step[ctl] > 0 ? (sg ? (int32_t)kv > INT32_MAX - m : (uint32_t)kv > UINT32_MAX - m)
                                          : (sg ? (int32_t)kv < INT32_MIN + m : (uint32_t)kv < (uint64_t)m))
                         : (step[ctl] > 0 ? (sg ? kv > INT64_MAX - m : (uint64_t)kv > UINT64_MAX - m)
                                          : (sg ? kv < INT64_MIN + m : (uint64_t)kv < (uint64_t)m)))
            ctl = -1;
        else
            incl = 1;
    }
    if (ctl < 0
        || !(cc == IRC_NE || (step[ctl] > 0 && (cc == IRC_SLT || cc == IRC_ULT || incl))
             || (step[ctl] < 0 && (cc == IRC_SGT || cc == IRC_UGT || incl)))
        || ir_def(f, inc[ctl])->w != w) {
        pecc_free(step), pecc_free(inc);
        return 0;
    }
    /* every read of an induction one this allows */
    uses = pecc_malloc(f->nvals * sizeof *uses);
    ir_count_uses(f, uses);
    for (k = 0; k < np && ok; k++) {
        int pk = H->param[k], n = 0, q, x;
        if (!step[k])
            continue;
        if (uses[inc[k]] != 1)
            ok = 0;
        for (q = 0; q < 2 && ok; q++) {
            IRBlock *X = &f->b[q ? bi : h];
            for (j = 0; j < X->nins; j++) {
                IRIns *in = &X->ins[j];
                if (in->op == IR_NOP)
                    continue;
                if (in->dst == inc[k]) {
                    n++;   /* (its own step's operand) */
                    continue;
                }
                if (in == c && k == ctl) {
                    n++;
                    continue;
                }
                if ((in->op == IR_LOAD || in->op == IR_STORE) && in->m.kind == IRA_VAL && ir_res(f, in->m.base) == pk
                    && !in->m.index && X == B && step[k] > 0 && step[k] <= 8 && ir_res(f, in->a) != pk
                    && ir_res(f, in->b) != pk) {
                    n++;
                    continue;
                }
            }
        }
        x = n;
        if (x != uses[pk])
            ok = 0;
    }
    pecc_free(uses);
    if (ok)
        for (j = 0; j < B->nins; j++) {
            IRIns *in = &B->ins[j];
            if (in->op != IR_LOAD && in->op != IR_STORE)
                continue;
            for (k = 0; k < np; k++)
                if (step[k] && in->m.kind == IRA_VAL && ir_res(f, in->m.base) == H->param[k])
                    naddr++;
        }
    /* (p <= n, p >= n: only a body xv_loop may take, one store at most,
       no call: the many byte loops of several stores a round stay as
       they are, not counted for nothing) */
    if (ok && incl) {
        int nst = 0;
        for (j = 0; j < B->nins; j++) {
            IRIns *in = &B->ins[j];
            if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->vol)
                ok = 0;
            nst += in->op == IR_STORE;
        }
        if (nst > 1)
            ok = 0;
    }
    if (!ok || (!naddr && step[ctl] == 1 && cc != IRC_NE) || !pecc_opt(pecc_state, OPTI_IRVECTOR)) {
        pecc_free(step), pecc_free(inc);
        return 0;
    }
    /* T before the loop */
    {
        IREdge *pe = &f->b[pre].succ[0];
        int s = ir_res(f, pe->args[ctl]), n = bnd, a = s, b = n, d, t, orig = H->term_orig, sh = 0, i, i1, zero;
        int64_t m = step[ctl] < 0 ? -step[ctl] : step[ctl];
        IRIns in = { 0 };
        while (((int64_t)1 << sh) < m)
            sh++;
#define XI_OP(o, ww, x, y, im) (memset(&in, 0, sizeof in), in.op = (o), in.w = (ww), in.t = IRT_I64, in.a = (x), \
                                in.b = (y), in.imm = (im), in.orig = orig, ir_emit(f, pre, &in))
#define XI_K(v) (memset(&in, 0, sizeof in), in.op = IR_CONST, in.t = IRT_I64, in.imm = (v), in.orig = orig, ir_emit(f, pre, &in))
        if (step[ctl] < 0)
            a = n, b = s;    /* |n - s|: s - n */
        if (cc == IRC_NE) {
            d = XI_OP(IR_SUB, w, b, a, 0);
            if (w == 32)
                d = XI_OP(IR_ZEXT, 32, d, 0, 0);
            if (sh) {
                int ks = XI_K(sh);
                t = XI_OP(IR_LSHR, 64, d, ks, 0);
            } else
                t = d;
        } else {
            int sg = cc == IRC_SLT || cc == IRC_SGT || cc == IRC_SLE || cc == IRC_SGE, a64 = a, b64 = b, lt;
            if (w == 32)
                a64 = XI_OP(sg ? IR_SEXT : IR_ZEXT, 32, a, 0, 0), b64 = XI_OP(sg ? IR_SEXT : IR_ZEXT, 32, b, 0, 0);
            memset(&in, 0, sizeof in);
            in.op = IR_ICMP, in.w = 64, in.t = IRT_I64, in.cc = incl ? (sg ? IRC_SLE : IRC_ULE) : sg ? IRC_SLT : IRC_ULT,
            in.a = a64, in.b = b64, in.orig = orig;
            lt = ir_emit(f, pre, &in);   /* runs at all */
            d = XI_OP(IR_SUB, 64, b64, a64, 0);
            if (m > 1 && !incl) {
                int km = XI_K(m - 1);
                d = XI_OP(IR_ADD, 64, d, km, 0);
            }
            if (sh) {
                int ks = XI_K(sh);
                d = XI_OP(IR_LSHR, 64, d, ks, 0);
            }
            if (incl) {
                /* (|n - s| / |c| + 1: n is reached or passed by a step that
                   ends the loop, no wrap) */
                int k1 = XI_K(1);
                d = XI_OP(IR_ADD, 64, d, k1, 0);
            }
            {
                int k0 = XI_K(0);
                memset(&in, 0, sizeof in);
                in.op = IR_SELECT, in.w = 64, in.t = IRT_I64, in.a = lt, in.b = d, in.c = k0, in.orig = orig;
                t = ir_emit(f, pre, &in);
            }
        }
        zero = XI_K(0);
#undef XI_OP
#undef XI_K
        /* the counter: a new parameter, 0 from before, i + 1 back */
        H = &f->b[h], B = &f->b[bi], P = &f->b[pre];
        i = ir_value(f, IRT_I64, 1, h, H->nparam);
        IR_GROW(H->param, H->nparam, H->aparam);
        H->param_var = pecc_realloc(H->param_var, H->aparam * sizeof *H->param_var);
        H->param[H->nparam] = i, H->param_var[H->nparam] = H->param_var[0];
        H->nparam++;
        memset(&in, 0, sizeof in);
        in.op = IR_ADD, in.w = 64, in.t = IRT_I64, in.a = i, in.orig = orig;
        {
            IRIns k1 = { 0 };
            k1.op = IR_CONST, k1.t = IRT_I64, k1.imm = 1, k1.orig = orig;
            in.b = ir_emit(f, bi, &k1);
        }
        i1 = ir_emit(f, bi, &in);
        B = &f->b[bi], H = &f->b[h], P = &f->b[pre];
        P->succ[0].args = pecc_realloc(P->succ[0].args, (P->succ[0].nargs + 1) * sizeof(int));
        P->succ[0].args[P->succ[0].nargs++] = zero;
        B->succ[0].args = pecc_realloc(B->succ[0].args, (B->succ[0].nargs + 1) * sizeof(int));
        B->succ[0].args[B->succ[0].nargs++] = i1;
        /* the comparison: i < T on */
        for (j = 0; j < H->nins; j++)
            if (H->ins[j].dst == ir_res(f, H->cond))
                c = &H->ins[j];
        c->a = i, c->b = t, c->w = 64, c->cc = e == 0 ? IRC_ULT : IRC_UGE;
        /* the accesses */
        for (j = 0; j < B->nins; j++) {
            IRIns *x = &B->ins[j];
            if (x->op != IR_LOAD && x->op != IR_STORE)
                continue;
            for (k = 0; k < np; k++)
                if (step[k] && x->m.kind == IRA_VAL && ir_res(f, x->m.base) == H->param[k]) {
                    x->m.base = ir_res(f, P->succ[0].args[k]), x->m.index = i, x->m.scale = (unsigned char)step[k];
                    break;
                }
        }
        /* the inductions go: their steps, then the parameters */
        for (k = 0; k < np; k++) {
            int q;
            if (!step[k])
                continue;
            for (q = 0; q < 2; q++) {
                IRBlock *X = &f->b[q ? bi : h];
                for (j = 0; j < X->nins; j++)
                    if (X->ins[j].dst == inc[k])
                        X->ins[j].op = IR_NOP, X->ins[j].dst = 0, X->ins[j].a = X->ins[j].b = 0;
            }
        }
        for (k = np - 1; k >= 0; k--)
            if (step[k])
                ir_drop_param(f, h, k);
    }
    pecc_free(step), pecc_free(inc);
    return 1;
}

/* -fopt-vec-dump: the lines of a function, written when ir_function1 is
   done with it (not for the first making of one a profile makes again) */
static char *xv_dbuf;
static int xv_dlen, xv_dcap;

static void xv_dput(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (xv_dlen + n + 1 > xv_dcap) {
        xv_dcap = (xv_dlen + n + 1) * 2;
        xv_dbuf = pecc_realloc(xv_dbuf, xv_dcap);
    }
    va_start(ap, fmt);
    vsnprintf(xv_dbuf + xv_dlen, n + 1, fmt, ap);
    va_end(ap);
    xv_dlen += n;
}

/* -fopt-vec-dump: per block, 1 when it is a loop's header (a predecessor
   it dominates, as ir_inner_loops finds them), 2 when that loop has no
   other header in it (innermost); of h's loop (h and the blocks that
   reach a back edge to it without passing it) info[5 * h] its blocks,
   + 1 the edges that leave it, + 2 those of them to a block that stops,
   at once or after one more (a run-time check, or another call that does
   not return), + 3 its blocks other than h with two ways on both inside
   it (an if), + 4 1 when it calls __stack_chk_fail (no loop: the
   canary's failure goes on into the code after it, ssp_tail's store of
   the canary, which jumps back to the body). NULL for a function too
   large */
static char *xv_loopinfo(IRFunc *f, int **info)
{
    int nb = f->nblocks, h, k, i, nrpo, n, e;
    char *hdr, *inloop;
    int *idom, *rpo, *order, *stack, *in4;
    *info = NULL;
    if (nb > 2000)
        return NULL;
    idom = pecc_malloc(nb * sizeof *idom), rpo = pecc_malloc(nb * sizeof *rpo);
    order = pecc_malloc(nb * sizeof *order), stack = pecc_malloc((nb + 1) * sizeof *stack);
    inloop = pecc_malloc(nb), hdr = pecc_mallocz(nb);
    in4 = *info = pecc_mallocz(5 * nb * sizeof **info);
    ir_doms(f, idom, rpo, &nrpo, order);
    for (h = 0; h < nb; h++)
        for (k = 0; k < f->b[h].npred; k++)
            if (order[h] >= 0 && order[f->b[h].pred[k]] >= 0 && ir_dominates(idom, h, f->b[h].pred[k]))
                hdr[h] = 1;
    for (h = 0; h < nb; h++) {
        int sp = 0, other = 0;
        if (!hdr[h])
            continue;
        memset(inloop, 0, nb);
        inloop[h] = 1;
        for (k = 0; k < f->b[h].npred; k++) {
            int p = f->b[h].pred[k];
            if (order[p] >= 0 && ir_dominates(idom, h, p) && !inloop[p])
                inloop[p] = 1, stack[sp++] = p;
        }
        while (sp) {
            int b = stack[--sp];
            if (hdr[b])
                other = 1;
            for (k = 0; k < f->b[b].npred; k++) {
                int p = f->b[b].pred[k];
                if (!inloop[p] && order[p] >= 0)
                    inloop[p] = 1, stack[sp++] = p;
            }
        }
        for (i = n = 0; i < nb; i++) {
            IRBlock *X = &f->b[i];
            int ns = X->term == IRT_CBR ? 2 : X->term == IRT_BR ? 1 : 0;
            if (!inloop[i])
                continue;
            n++;
            if (ns == 2 && i != h && inloop[X->succ[0].to] && inloop[X->succ[1].to])
                in4[5 * h + 3]++;
            for (k = 0; k < X->nins; k++)
                if (X->ins[k].op == IR_CALL && xk_canary_ins(&X->ins[k]))
                    in4[5 * h + 4] = 1;
            for (e = 0; e < ns; e++) {
                IRBlock *T = &f->b[X->succ[e].to];
                if (inloop[X->succ[e].to])
                    continue;
                in4[5 * h + 1]++;
                if (T->term == IRT_STOP || (T->term == IRT_BR && f->b[T->succ[0].to].term == IRT_STOP))
                    in4[5 * h + 2]++;
            }
        }
        in4[5 * h] = n;
        if (!other)
            hdr[h] = 2;
    }
    pecc_free(idom), pecc_free(rpo), pecc_free(order), pecc_free(stack), pecc_free(inloop);
    return hdr;
}

/* -fopt-vec-dump: the source file compiled (the outermost one read) */
static const char *xv_srcname(void)
{
    struct BufferedFile *b = file;
    while (b && b->prev)
        b = b->prev;
    return b && b->true_filename ? b->true_filename : b ? b->filename : "?";
}

static int xw_on(void);
static int xw_loop(IRFunc *f, int h);
/* every loop that can be, vectorized (AVX2 at least); how many */
static int xv_loops(IRFunc *f)
{
    int i, n = 0, nb = f->nblocks, *info = NULL, r;
    char *hdr = NULL;
    const char *fn = funcname ? funcname : "?";
    const char *file = xv_srcname();
    if (!(vec_isa & ISA_AVX2) || !pecc_opt_on(pecc_state, OPTI_IRVECTOR))
        return 0;
    if (pecc_state->vec_dump)
        hdr = xv_loopinfo(f, &info);
    /* (IR.9: not a loop a profile says never ran: its vector code and
       checks would only take room) */
    for (i = 1; i < nb; i++) {
        int cold = !f->b[i].npred || ir_heat_cold(f, i);
        r = 0;
        if (!cold) {
            xv_ivcanon(f, i);
            if (xw_on())
                r = xw_loop(f, i);
            if (!r)
                r = xv_loop(f, i);
            if (r)
                n++;
        }
        if (pecc_state->vec_dump && f->b[i].npred && (!cold || (hdr && hdr[i])))
            xv_dput("vec: %s %s b%d header=%s inner=%d blocks=%d exits=%d checks=%d ifs=%d canary=%d %s%s%s\n",
                    file, fn, i, !hdr ? "?" : hdr[i] ? "1" : "0", hdr && hdr[i] == 2,
                    info ? info[5 * i] : 0, info ? info[5 * i + 1] : 0, info ? info[5 * i + 2] : 0,
                    info ? info[5 * i + 3] : 0, info ? info[5 * i + 4] : 0,
                    cold ? "cold by the profile" : r ? "vectorized" : xv_why ? xv_why : "?",
                    !r && !cold && xv_whyv && xv_vwhy ? ": " : "", !r && !cold && xv_whyv && xv_vwhy ? xv_vwhy : "");
    }
    pecc_free(hdr), pecc_free(info);
    if (n && xw_on())
        ir_dce(f);  /* (loops gone, x86_64-vloop.c) */
    return n;
}

/* the lowering of IR_VLOOP: VEX instructions */
static void xv_vex(int L, int pp, int map, int W, int reg, int vvvv, int x, int b)
{
    int v = (vvvv < 0 ? 0 : vvvv) ^ 15;
    if (map == 1 && !W && !x && !b) {
        g(0xc5);
        g(((reg >> 3) ^ 1) << 7 | v << 3 | L << 2 | pp);
    } else {
        g(0xc4);
        g(((reg >> 3) ^ 1) << 7 | (x ^ 1) << 6 | (b ^ 1) << 5 | map);
        g(W << 7 | v << 3 | L << 2 | pp);
    }
}

/* op reg, vvvv, rm (registers) */
static void xv_rr(int L, int pp, int map, int W, int opc, int reg, int vvvv, int rm)
{
    xv_vex(L, pp, map, W, reg, vvvv, 0, rm >> 3);
    g(opc);
    g(0xc0 | (reg & 7) << 3 | (rm & 7));
}

/* op reg, [base + idx * scale + disp] */
static void xv_rm(int L, int pp, int map, int W, int opc, int reg, int base, int idx, int scale, int disp)
{
    int mod, ss = scale == 8 ? 3 : scale == 4 ? 2 : scale == 2 ? 1 : 0;
    xv_vex(L, pp, map, W, reg, -1, idx >= 0 ? idx >> 3 : 0, base >> 3);
    g(opc);
    mod = disp == 0 && (base & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    if (idx >= 0 || (base & 7) == 4) {
        g(mod << 6 | (reg & 7) << 3 | 4);
        g(ss << 6 | ((idx >= 0 ? idx : 4) & 7) << 3 | (base & 7));
    } else
        g(mod << 6 | (reg & 7) << 3 | (base & 7));
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

/* op reg, vvvv, [base + idx * scale + disp] (vpmaskmov's forms) */
static void xv_rmv(int L, int pp, int map, int W, int opc, int reg, int vvvv, int base, int idx, int scale, int disp)
{
    int mod, ss = scale == 8 ? 3 : scale == 4 ? 2 : scale == 2 ? 1 : 0;
    xv_vex(L, pp, map, W, reg, vvvv, idx >= 0 ? idx >> 3 : 0, base >> 3);
    g(opc);
    mod = disp == 0 && (base & 7) != 5 ? 0 : disp == (signed char)disp ? 1 : 2;
    if (idx >= 0 || (base & 7) == 4) {
        g(mod << 6 | (reg & 7) << 3 | 4);
        g(ss << 6 | ((idx >= 0 ? idx : 4) & 7) << 3 | (base & 7));
    } else
        g(mod << 6 | (reg & 7) << 3 | (base & 7));
    if (mod == 1)
        g(disp);
    else if (mod == 2)
        gen_le32(disp);
}

/* a general register's low 32 or 64 bits into every lane (ew) of vector
   register x (L: 256 bits) */
static void xv_bcast(int x, int gr, int ew, int L)
{
    xv_rr(0, 1, 1, ew == 64, 0x6e, x, -1, gr);              /* vmovd/vmovq %gr, %x */
    xv_rr(L, 1, 2, 0, ew == 64 ? 0x59 : ew == 32 ? 0x58 : ew == 16 ? 0x79 : 0x78, x, -1, x);   /* vpbroadcastd/q/w/b */
}

/* IR.12 (-fopt-irsel): the constants a function's vector code loaded
   from .rodata, each once (the lowering may run again: the same) */
static struct xv_cst { uint64_t q[4]; int L; Sym *sym; } *xv_csts;
static int xv_ncst, xv_acst;

/* the symbol of a 128- or 256-bit constant (q[0] the lowest) in .rodata */
static Sym *xv_cst_sym(const uint64_t *q, int L)
{
    int n = L ? 32 : 16, c;
    for (c = 0; c < xv_ncst; c++)
        if (xv_csts[c].L == L && !memcmp(xv_csts[c].q, q, n))
            break;
    if (c == xv_ncst) {
        size_t off = section_add(rodata_section, n, n);
        CType t;
        memset(&t, 0, sizeof t);
        t.t = VT_BYTE;
        memcpy(rodata_section->data + off, q, n);
        IR_GROW(xv_csts, xv_ncst, xv_acst);
        memset(xv_csts[c].q, 0, sizeof xv_csts[c].q);
        memcpy(xv_csts[c].q, q, n);
        xv_csts[c].L = L;
        xv_csts[c].sym = get_sym_ref(&t, rodata_section, off, n);
        xv_ncst++;
    }
    return xv_csts[c].sym;
}

/* a 128- or 256-bit constant (q[0] the lowest) into x, through rdx */
static void xv_const(int x, const uint64_t *q, int L, int tmp)
{
    int k;
    if (xa_irsel) {
        /* one load of the constant from .rodata (vmovdqu c(%rip), %x) */
        Sym *sym = xv_cst_sym(q, L);
        xv_vex(L, 2, 1, 0, x, -1, 0, 0);
        g(0x6f);
        g(0x05 | (x & 7) << 3);
        greloca(cur_text_section, sym, ind, R_X86_64_PC32, -4);
        gen_le32(0);
        (void)tmp;
        return;
    }
    for (k = 0; k < (L ? 4 : 2); k += 2) {
        int r = k ? tmp : x;
        g(0x48); g(0xba); gen_le64(q[k]);                   /* movabs $q, %rdx */
        xv_rr(0, 1, 1, 1, 0x6e, r, -1, 2);                  /* vmovq %rdx, %r */
        g(0x48); g(0xba); gen_le64(q[k + 1]);
        xv_rr(0, 1, 3, 1, 0x22, r, r, 2); g(1);             /* vpinsrq $1, %rdx, %r, %r */
    }
    if (L) {
        xv_rr(1, 1, 3, 0, 0x38, x, x, tmp); g(1);           /* vinserti128 $1, %tmp, %x, %x */
    }
}

/* a lane-wise operation of ew bits: d = a op b */
static void xv_bin(int op, int ew, int L, int d, int a, int b)
{
    int map = 1, opc;
    switch (op) {
    case IR_FADD:
        xv_rr(L, ew == 64, 1, 0, 0x58, d, a, b);         /* vaddps/pd */
        return;
    case IR_ADD: opc = ew == 64 ? 0xd4 : ew == 32 ? 0xfe : ew == 16 ? 0xfd : 0xfc; break;
    case IR_SUB: opc = ew == 64 ? 0xfb : ew == 32 ? 0xfa : ew == 16 ? 0xf9 : 0xf8; break;
    case IR_AND: opc = 0xdb; break;
    case IR_OR:  opc = 0xeb; break;
    case IR_XOR: opc = 0xef; break;
    /* lanes of 8 and 16 bits (xv_nar): saturating, minimum, maximum */
    case XB_ADDUS: opc = ew == 8 ? 0xdc : 0xdd; break;  /* vpaddusb/w */
    case XB_SUBUS: opc = ew == 8 ? 0xd8 : 0xd9; break;  /* vpsubusb/w */
    case XB_MINU: if (ew == 8) opc = 0xda; else opc = 0x3a, map = 2; break;   /* vpminub, vpminuw */
    case XB_MAXU: if (ew == 8) opc = 0xde; else opc = 0x3e, map = 2; break;   /* vpmaxub, vpmaxuw */
    case XB_MINS: if (ew == 8) opc = 0x38, map = 2; else opc = 0xea; break;   /* vpminsb, vpminsw */
    case XB_MAXS: if (ew == 8) opc = 0x3c, map = 2; else opc = 0xee; break;   /* vpmaxsb, vpmaxsw */
    default:
        if (ew == 16)
            opc = 0xd5;                                  /* vpmullw */
        else
            opc = 0x40, map = 2;                         /* vpmulld */
        break;
    }
    xv_rr(L, 1, map, 0, opc, d, a, b);
}

/* register dst = the counter's (src 0: rax) or the bound's (1: rcx) value
   as an index: ext 0 as it is, 1 sign-, 2 zero-extended from 32 bits */
static void xv_ext_mov(int ext, int src, int dst)
{
    if (ext == 1)
        xs_rr(0, 0x63, 1, 1, dst, src);         /* movslq */
    else
        xs_rr(0, 0x89, 1, ext == 0, src, dst);  /* mov (32 bits: zero-extends) */
}

/* a sum in the source's order: the n lanes of floats or doubles (ew) of
   src (and src2's, a pair's high four) added to lane 0 of acc one by one,
   lane 0 first; vaddss/sd acc, lane (swap: lane, acc, the scalar x + s);
   t and t2 temporaries */
static void xv_ordsum(int n, int ew, int acc, int src, int src2, int t, int t2, int swap)
{
    int per = 128 / ew, q, j;
    for (q = 0; q * per < n; q++) {
        int r = src;
        if (q >= 2)
            r = src2;
        if (q & 1) {
            xv_rr(1, 1, 3, 0, 0x19, r, -1, t2); g(1);         /* vextractf128 $1, %r, %t2 */
            r = t2;
        }
        for (j = 0; j < per; j++) {
            int l = r;
            if (j) {
                xv_rr(0, 1, 3, 0, ew == 64 ? 0x05 : 0x04, t, -1, r); g(j);   /* vpermilpd/ps $j: lane j to 0 */
                l = t;
            }
            if (swap)
                xv_rr(0, ew == 64 ? 3 : 2, 1, 0, 0x58, acc, l, acc);   /* vaddss/sd %acc, %l, %acc */
            else
                xv_rr(0, ew == 64 ? 3 : 2, 1, 0, 0x58, acc, acc, l);   /* vaddss/sd %l, %acc, %acc */
        }
    }
}

/* reduction k's operation, d = a op b (L: 256 bits; ew its lanes'): a
   minimum or maximum (rmm: vpmins/vpmaxs/vpminu/vpmaxu d; of 64 bits,
   signed, vpcmpgtq into t, none of a and b, and vpblendvb), else xv_bin's */
static void xv_red(XVProg *p, int k, int L, int d, int a, int b, int t)
{
    int op = p->rop[k], ew = p->rew[k];
    if (!p->rmm[k]) {
        xv_bin(op, ew, L, d, a, b);
        return;
    }
    if (p->rmm[k] >= 2) {
        /* floating (xv_fminmax): vmaxps/vminps b, a (b where b > a, a
           where either is NaN: a NaN element b passed over); rmm 3 all
           ones where either is NaN (vcmpunordps into t, vorps) */
        int pp = ew == 64;
        if (p->rmm[k] == 3) {
            xv_rr(L, pp, 1, 0, 0xc2, t, a, b); g(3);    /* vcmpunordps */
        }
        xv_rr(L, pp, 1, 0, op == XB_MAXS ? 0x5f : 0x5d, d, b, a);
        if (p->rmm[k] == 3)
            xv_rr(L, pp, 1, 0, 0x56, d, d, t);         /* vorps */
        return;
    }
    if (ew == 32) {
        xv_rr(L, 1, 2, 0, op == XB_MINS ? 0x39 : op == XB_MINU ? 0x3b : op == XB_MAXS ? 0x3d : 0x3f, d, a, b);
        return;
    }
    xv_rr(L, 1, 2, 0, 0x37, t, a, b);                   /* vpcmpgtq: t = a > b */
    xv_rr(L, 1, 3, 0, 0x4c, d, op == XB_MAXS ? b : a, op == XB_MAXS ? a : b);
    g(t << 4);                                          /* vpblendvb: the larger (smaller) */
}

/* rdx = the lowest index of the rounds from the counter on, extended as
   the store's: the counter (rax); down the bound + 1 (rcx + 1, a round's
   index: no wrap) */
static void xv_low_mov(XVProg *p)
{
    if (!p->down) {
        xv_ext_mov(p->st_ext, 0, 2);
        return;
    }
    g(0x48); g(0x8d); g(0x51); g(0x01);            /* lea 1(%rcx), %rdx */
    xv_ext_mov(p->st_ext, 2, 2);
}

/* rdx = the rounds left beyond the bound: rcx - rax, down rax - rcx */
static void xv_left(int iw64, int down)
{
    xs_rr(0, 0x89, 1, iw64, down ? 0 : 1, 2);      /* mov %rcx (down: %rax), %rdx */
    xs_rr(0, 0x29, 1, iw64, down ? 1 : 0, 2);      /* sub %rax (down: %rcx), %rdx */
}

/* IR.7: whether the vector loop ends with a round of L / 2 lanes (128
   bits) where L / 2 or more rounds are left, before the scalar loop: L 8
   or more (the scalar rounds left at most 3 then, not 7, 15 or 31), every
   op in one register (no pair), no count widened after the loop, and a
   body small enough to have twice (24 ops) */
static int xv_half(XVProg *p)
{
    int k, n = 0;
    if (p->L < 8)
        return 0;
    for (k = 0; k < p->nred; k++)
        if (p->rnarrow[k])
            return 0;
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind) {
            if (xv_pair(p, &p->op[k]) || p->op[k].ew * p->L > 256)
                return 0;
            n += p->op[k].kind != XV_BCAST && p->op[k].kind != XV_IV;
        }
    return n <= 24;
}

static void xv_lower(XLow *W, IRIns *in)
{
    static const signed char gp[6] = { 6, 7, 8, 9, 10, 11 };
    IRFunc *f = W->f;
    XVProg *p = f->vprog[in->imm];
    IRBlock *bl = &f->b[f->v[in->dst].block];
    XMov m[XV_MAXARG + 8];
    int gr[XV_MAXARG + 8], k, j, nm = 0, L = p->L, iv = -1, step, mask = -1, tmp, at, top, done1, done2 = 0, cs;
    int iw64 = p->iw == 64, nreg = 0, accr[4], accr2[4], edx, done3[XV_MAXOPS], ndone3, tmask, tmp2;
    int vlim, tlane = -1, pass, half, skip = 0;
#define XH(o) (xv_pair(p, o) ? (o)->reg2 : (o)->reg)
    /* the values into registers: counter rax, bound rcx, the rest rsi.. r11 */
    for (k = 0; k < p->naux; k++) {
        gr[k] = k == 0 ? 0 : k == 1 ? 1 : gp[k - 2];
        m[nm].s = xs_loc(W, in->aux[k]), m[nm++].d = gr[k];
    }
    xs_pmove(W, m, nm);
    /* vector registers: the ops' (xv_regs), then the accumulators, the
       step, a mask, a temporary */
    nreg = xv_regs(p);
    for (k = 0; k < p->nred; k++) {
        accr[k] = accr2[k] = nreg++;
        if (!p->rnarrow[k] && !p->rord[k] && L * p->rew[k] == 512)
            accr2[k] = nreg++;
    }
    if (p->nord)
        tlane = nreg++;
    step = nreg++;
    tmp = nreg++;
    tmask = tmp2 = -1;
    if (p->st_trunc)
        tmask = nreg++, tmp2 = nreg++;
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XV_BSWAP && mask < 0)
            mask = nreg++;
    /* before the loop: broadcasts, the counter's lanes, the mask, the
       accumulators (0, all ones for &) */
    for (k = 0; k < p->nops; k++) {
        XVOp *o = &p->op[k];
        int lw = L * o->ew >= 256;
        if (o->kind == XV_BCAST) {
            if (o->arg >= 0)
                xv_bcast(o->reg, gr[o->arg], o->ew, lw);
            else {
                if ((uint64_t)o->imm <= 0xffffffffull || o->ew <= 32) {
                    g(0xba); gen_le32((int)o->imm);             /* mov $c, %edx (IR.12) */
                } else {
                    g(0x48); g(0xba); gen_le64((uint64_t)o->imm); /* movabs $c, %rdx */
                }
                xv_bcast(o->reg, 2, o->ew, lw);
            }
        } else if (o->kind == XV_IV) {
            uint64_t q[4];
            int ln;
            for (ln = 0; ln < 4; ln++)
                q[ln] = o->ew == 64 ? (uint64_t)ln : ((uint64_t)(2 * ln + 1) << 32 | (uint64_t)(2 * ln));
            xv_const(tmp, q, lw, step);
            xv_bcast(o->reg, 0, o->ew, lw);
            xv_bin(IR_ADD, o->ew, lw, o->reg, o->reg, tmp);
            if (xv_pair(p, o)) {
                /* (lanes 4..7) */
                for (ln = 0; ln < 4; ln++)
                    q[ln] = (uint64_t)ln + 4;
                xv_const(tmp, q, 1, step);
                xv_bcast(o->reg2, 0, 64, 1);
                xv_bin(IR_ADD, 64, 1, o->reg2, o->reg2, tmp);
            }
            g(0x48); g(0xc7); g(0xc2); gen_le32(L);            /* mov $L, %rdx */
            xv_bcast(step, 2, o->ew, lw);
            iv = k;
        }
    }
    if (tmask >= 0) {
        /* the low byte (0 4 8 12) or word (0 1 4 5 8 9 12 13) of each
           dword of 128 bits to its start; the rest 0 */
        uint64_t q[4];
        q[0] = q[2] = p->st_ew == 8 ? 0x808080800c080400ull : 0x0d0c090805040100ull;
        q[1] = q[3] = 0x8080808080808080ull;
        xv_const(tmask, q, L * 32 == 256, tmp);
    }
    if (mask >= 0) {
        static const uint64_t bs[4] = { 0x0405060700010203ull, 0x0c0d0e0f08090a0bull,
                                        0x0405060700010203ull, 0x0c0d0e0f08090a0bull };
        xv_const(mask, bs, L * 32 == 256, tmp);
    }
    for (k = 0; k < p->nred; k++) {
        int lw = L * (p->rnarrow[k] ? 32 : p->rew[k]) >= 256, h;
        for (h = 0; h < (accr2[k] != accr[k] ? 2 : 1); h++) {
            int a = h ? accr2[k] : accr[k];
            if (p->rmm[k]) {
                /* a minimum or maximum: the identity (the other extreme;
                   0 or all ones unsigned) */
                int op = p->rop[k], ew = p->rew[k];
                if (p->rmm[k] >= 2) {
                    /* (floating: -inf, +inf for a minimum) */
                    uint64_t e = ew == 64 ? 0x7ff0000000000000ull : 0x7f800000ull;
                    if (op == XB_MAXS)
                        e |= ew == 64 ? 0x8000000000000000ull : 0x80000000ull;
                    g(0x48); g(0xba); gen_le64(e);              /* movabs $e, %rdx */
                    xv_bcast(a, 2, ew, lw);
                } else if (op == XB_MAXU)
                    xv_rr(lw, 1, 1, 0, 0xef, a, a, a);          /* vpxor: 0 */
                else if (op == XB_MINU)
                    xv_rr(lw, 1, 1, 0, 0x76, a, a, a);          /* vpcmpeqd: all ones */
                else {
                    uint64_t e = ew == 64 ? 0x8000000000000000ull : 0x80000000ull;
                    if (op == XB_MINS)
                        e -= 1;
                    g(0x48); g(0xba); gen_le64(e);              /* movabs $e, %rdx */
                    xv_bcast(a, 2, ew, lw);
                }
            } else if (p->rord[k])
                xv_rr(0, 1, 1, p->rew[k] == 64, 0x6e, a, -1, gr[2 + k]);   /* vmovd/q %start, %a: the sum so far */
            else if (p->rfl[k]) {
                /* -0.0 in every lane: x + -0.0 is x, -0.0 too */
                g(0x48); g(0xba); gen_le64(p->rew[k] == 64 ? 0x8000000000000000ull : 0x80000000ull);
                xv_bcast(a, 2, p->rew[k], lw);
            } else if (p->rop[k] == IR_AND)
                xv_rr(lw, 1, 1, 0, 0x76, a, a, a);  /* vpcmpeqd: all ones */
            else
                xv_rr(lw, 1, 1, 0, 0xef, a, a, a);  /* vpxor: 0 */
        }
    }
    /* the loop, while i < n and n - i >= L: both checked before it, n - i
       >= L at its end (i < n holds in it); the counter extended once a
       round for the loads (edx: which extension it holds, -1 none) */
    xs_rr(0, 0x39, 1, iw64, 1, 0);                  /* cmp %rcx, %rax */
    g(0x0f); g(p->down ? (p->sgn ? 0x8e : 0x86) : p->sgn ? 0x8d : 0x83); done1 = ind; gen_le32(0);   /* jge / jae done (down: jle / jbe) */
    half = xv_half(p);
    if (!half) {
    xv_left(iw64, p->down);                      /* rdx = n - i (down: i - n) */
    xs_rr(0, 0x83, 1, iw64, 7, 2); g(L);            /* cmp $L, %rdx */
    g(0x0f); g(0x82); done2 = ind; gen_le32(0);     /* jb done */
    }
    /* a store: each load's place (same stride, same index) not 1 to L*s - 1
       bytes below the store's, so that no round reads what an earlier
       lane of it would have written (the same place, or one the store
       passed whole rounds before, is the scalar loop's order) */
    ndone3 = 0;
    if (p->st >= 0) {
        int sb = p->st_arg >= 0 ? gr[p->st_arg] : XR_RBP, s = p->st_ew / 8;
        for (k = 0; k < p->nops; k++) {
            XVOp *o = &p->op[k];
            int lb;
            if (o->kind != XV_LOAD)
                continue;
            lb = o->arg >= 0 ? gr[o->arg] : XR_RBP;
            /* (down: the rounds go the other way, so a load's place not 1
               to L*s - 1 bytes above the store's: the distance the other
               way round) */
            xs_rr(0, 0x89, 1, 1, p->down ? lb : sb, 2);             /* mov %sbase, %rdx (down: %lbase) */
            xs_rr(0, 0x29, 1, 1, p->down ? sb : lb, 2);             /* sub %lbase, %rdx (down: %sbase) */
            g(0x48); g(0x81); g(0xc2); gen_le32(p->down ? o->disp - p->st_disp : p->st_disp - o->disp);   /* add $(sd - ld), %rdx */
            if (xv_lstride(o) == s) {
                g(0x74); g(0x0d);                                   /* je (the next load: 13 bytes on) */
                g(0x48); g(0x81); g(0xfa); gen_le32(L * s);         /* cmp $L*s, %rdx */
                g(0x0f); g(0x82); done3[ndone3++] = ind; gen_le32(0);   /* jb done */
            } else {
                /* strides apart: the distance changes every round, so the
                   whole ranges, rounds i to n, must not meet: D's end at or
                   below A's start, or A's end at or below D's start (rbx
                   kept on the stack) */
                int sl = xv_lstride(o), j1, j2;
                int shs = s == 8 ? 3 : s == 4 ? 2 : s == 2 ? 1 : 0, shl = sl == 8 ? 3 : sl == 4 ? 2 : sl == 2 ? 1 : 0;
                g(0x53);                                            /* push %rbx */
                /* rbx = (sb + sd + ss*n) - (lb + ld + sl*i); down, the
                   rounds n + 1 to i: (sb + sd + ss*(i + 1)) - (lb + ld +
                   sl*(n + 1)), n + 1 the lowest index of a round (made in
                   rdx, then extended) */
                xv_ext_mov(p->st_ext, p->down ? 0 : 1, 3);
                xs_rr(0, 0xc1, 1, 1, 4, 3); g(shs);                 /* shl $log2 ss, %rbx */
                xs_rr(0, 0x01, 1, 1, sb, 3);                        /* add %sbase, %rbx */
                xs_rr(0, 0x29, 1, 1, lb, 3);                        /* sub %lbase, %rbx */
                xs_rr(0, 0x81, 1, 1, 0, 3); gen_le32(p->st_disp - o->disp + (p->down ? s - sl : 0));
                xv_low_mov(p);
                xs_rr(0, 0xc1, 1, 1, 4, 2); g(shl);                 /* shl $log2 sl, %rdx */
                xs_rr(0, 0x29, 1, 1, 2, 3);                         /* sub %rdx, %rbx */
                xs_rr(0, 0x85, 1, 1, 3, 3);                         /* test %rbx, %rbx */
                g(0x0f); g(0x8e); j1 = ind; gen_le32(0);            /* jle apart */
                /* rbx = (lb + ld + sl*n) - (sb + sd + ss*i); down
                   (lb + ld + sl*(i + 1)) - (sb + sd + ss*(n + 1)) */
                xv_ext_mov(p->st_ext, p->down ? 0 : 1, 3);
                xs_rr(0, 0xc1, 1, 1, 4, 3); g(shl);
                xs_rr(0, 0x01, 1, 1, lb, 3);
                xs_rr(0, 0x29, 1, 1, sb, 3);
                xs_rr(0, 0x81, 1, 1, 0, 3); gen_le32(o->disp - p->st_disp + (p->down ? sl - s : 0));
                xv_low_mov(p);
                xs_rr(0, 0xc1, 1, 1, 4, 2); g(shs);
                xs_rr(0, 0x29, 1, 1, 2, 3);
                xs_rr(0, 0x85, 1, 1, 3, 3);
                g(0x0f); g(0x8e); j2 = ind; gen_le32(0);            /* jle apart */
                g(0x5b);                                            /* pop %rbx */
                g(0xe9); done3[ndone3++] = ind; gen_le32(0);        /* jmp done: they meet */
                write32le(cur_text_section->data + j1, ind - (j1 + 4));
                write32le(cur_text_section->data + j2, ind - (j2 + 4));
                g(0x5b);                                            /* apart: pop %rbx */
            }
        }
    }
    if (half) {
        /* (the places checked first: fewer than L rounds go to the round
           of L / 2) */
        xv_left(iw64, p->down);                      /* rdx = n - i (down: i - n) */
        xs_rr(0, 0x83, 1, iw64, 7, 2); g(L);        /* cmp $L, %rdx */
        g(0x0f); g(0x82); done2 = ind; gen_le32(0); /* jb half */
    }
    /* IR.6 (irloops): a 64-bit counter whose loads need no extension (rdx
       free in the loop): its last round's start n - L in rdx, once (n - i
       >= L holds here, so no overflow), and the test i <= n - L */
    vlim = 0;
    if (xa_irloops && iw64) {
        for (k = 0; k < p->nops && !p->op[k].ext; k++)
            ;
        if (k == p->nops) {
            xs_rr(0, 0x89, 1, 1, 1, 2);             /* mov %rcx, %rdx */
            xs_rr(0, 0x83, 1, 1, p->down ? 0 : 5, 2); g(L);   /* sub $L, %rdx (down: add: n + L, the test i >= n + L) */
            vlim = 1;
        }
    }
    /* the rounds of L lanes, then (half) one of L / 2 where that many are
       left: the same code in 128 bits (pass 1) */
    for (pass = 0; pass <= half; pass++) {
    if (pass) {
        /* (where the loop ends or never ran: the accumulators of 256 bits
           added into their low 128 first, which the round adds to) */
        write32le(cur_text_section->data + done2, ind - (done2 + 4));
        for (k = 0; k < p->nred; k++)
            if (!p->rord[k] && p->rew[k] * L >= 256) {
                xv_rr(1, 1, 3, 0, 0x39, accr[k], -1, tmp); g(1);      /* vextracti128 $1, %a, %tmp */
                xv_red(p, k, 0, accr[k], accr[k], tmp, step);
            }
        xv_left(iw64, p->down);                      /* rdx = n - i (down: i - n) */
        xs_rr(0, 0x83, 1, iw64, 7, 2); g(L / 2);    /* cmp $L/2, %rdx */
        g(0x0f); g(0x82); skip = ind; gen_le32(0);  /* jb done */
        L = p->L / 2;
    } else {
    /* IR.11: the padding xs_layout chose before this loop's top */
    if (W->vpad && W->nvl < W->nvpad && W->vpad[W->nvl])
        xs_nops(W->vpad[W->nvl]);
    top = ind;
    }
    edx = -1;
    for (k = 0; k < p->nops; k++) {
        XVOp *o = &p->op[k], *oa = &p->op[o->a], *ob = &p->op[o->b];
        int lw = L * o->ew >= 256, d = o->reg, pr = xv_pair(p, o);
        switch (o->kind) {
        case XV_LOAD: {
            int idx = 0, base = o->arg >= 0 ? gr[o->arg] : XR_RBP;
            /* (down: the lanes i - L + 1 .. i, below the counter's place) */
            int dj = p->down ? -(L - 1) * (o->field ? 8 : xv_lstride(o)) : 0;
            if (o->ext == 1) {
                if (edx != 1)
                    xs_rr(0, 0x63, 1, 1, 2, 0);     /* movslq %eax, %rdx */
                idx = 2, edx = 1;
            } else if (o->ext == 2) {
                if (edx != 2)
                    xs_rr(0, 0x89, 1, 0, 0, 2);     /* mov %eax, %edx */
                idx = 2, edx = 2;
            }
            if (o->nw) {
                /* vpmovzx/vpmovsx from memory: bw 30, bd 31, bq 32, wd 33, wq 34, dq 35 (sx - 0x10) */
                int opc = o->nw == 8 ? (o->ew == 16 ? 0x30 : o->ew == 32 ? 0x31 : 0x32) : o->nw == 16 ? (o->ew == 32 ? 0x33 : 0x34) : 0x35;
                if (o->sx)
                    opc -= 0x10;
                xv_rm(lw, 1, 2, 0, opc, d, base, idx, o->nw / 8, o->disp + dj);
                if (pr)
                    xv_rm(1, 1, 2, 0, opc, o->reg2, base, idx, o->nw / 8, o->disp + 4 * o->nw / 8 + dj);
                break;
            }
            if (o->field) {
                /* L pairs in two loads, the members of field - 1 taken:
                   vshufps per 128 bits gives (0 1 4 5 | 2 3 6 7), vpermq
                   puts the qwords in order */
                xv_rm(lw, 2, 1, 0, 0x6f, d, base, idx, 8, o->disp + dj);
                xv_rm(lw, 2, 1, 0, 0x6f, tmp, base, idx, 8, o->disp + (lw ? 32 : 16) + dj);
                xv_rr(lw, 0, 1, 0, 0xc6, d, d, tmp); g(o->field == 1 ? 0x88 : 0xdd);   /* vshufps */
                if (lw) {
                    xv_rr(1, 1, 3, 1, 0x00, d, -1, d); g(0xd8);                     /* vpermq */
                }
                break;
            }
            if (o->mk) {
                /* vpmaskmovd/q [m], mask, d: the lanes outside the mask 0,
                   their memory not read */
                xv_rmv(lw, 1, 2, o->ew == 64, 0x8c, d, ob->reg, base, idx, o->ew / 8, o->disp + dj);
                if (pr)
                    xv_rmv(1, 1, 2, 1, 0x8c, o->reg2, XH(ob), base, idx, 8, o->disp + 32 + dj);
                break;
            }
            xv_rm(lw, 2, 1, 0, 0x6f, d, base, idx, o->ew / 8, o->disp + dj);   /* vmovdqu */
            if (pr)
                xv_rm(1, 2, 1, 0, 0x6f, o->reg2, base, idx, 8, o->disp + 32 + dj);
            break;
        }
        case XV_CMP: {
            /* vpcmpgtd/q, vpcmpeqd/q: d = a > b, a == b (a pair: twice) */
            int h;
            for (h = 0; h <= pr; h++) {
                int dd = h ? o->reg2 : d, ra = h ? XH(oa) : oa->reg, rb = h ? XH(ob) : ob->reg;
                if (o->ew == 64)
                    xv_rr(lw, 1, 2, 0, o->op ? 0x29 : 0x37, dd, ra, rb);
                else    /* (vpcmpeqb/w/d 74 75 76, vpcmpgtb/w/d 64 65 66) */
                    xv_rr(lw, 1, 1, 0, (o->op ? 0x74 : 0x64) + (o->ew == 32 ? 2 : o->ew == 16), dd, ra, rb);
            }
            break;
        }
        case XV_FBIN: {
            /* vaddps/pd 58, vmulps/pd 59, vsubps/pd 5c, vdivps/pd 5e,
               vsqrtps/pd 51 (of a), vminps/pd 5d, vmaxps/pd 5f */
            int opc = o->op == IR_FADD ? 0x58 : o->op == IR_FMUL ? 0x59 : o->op == IR_FDIV ? 0x5e
                    : o->op == IR_FSQRT ? 0x51 : o->op == XB_FMIN ? 0x5d : o->op == XB_FMAX ? 0x5f : 0x5c, h;
            for (h = 0; h <= pr; h++)
                xv_rr(lw, o->ew == 64, 1, 0, opc, h ? o->reg2 : d, o->op == IR_FSQRT ? -1 : h ? XH(oa) : oa->reg,
                      o->op == IR_FSQRT ? (h ? XH(oa) : oa->reg) : h ? XH(ob) : ob->reg);
            break;
        }
        case XV_FCMP: {
            /* vcmpps/pd $pred: d = a pred b, all ones or zeros */
            int h;
            for (h = 0; h <= pr; h++) {
                xv_rr(lw, o->ew == 64, 1, 0, 0xc2, h ? o->reg2 : d, h ? XH(oa) : oa->reg, h ? XH(ob) : ob->reg);
                g((int)o->imm);
            }
            break;
        }
        case XV_CVT:
            if (oa->ew == o->ew) {
                /* vcvtdq2ps (0f 5b), vcvttps2dq (f3), vcvtps2dq (66) */
                xv_rr(lw, o->op == IR_SITOF ? 0 : o->imm ? 1 : 2, 1, 0, 0x5b, d, -1, oa->reg);
            } else if (o->ew == 64) {
                /* 32 to 64 bits, the low four lanes (a pair also the high
                   four, as XV_EXT): vcvtdq2pd (f3 0f e6), vcvtps2pd (0f 5a) */
                int pp = o->op == IR_SITOF ? 2 : 0, opc = o->op == IR_SITOF ? 0xe6 : 0x5a;
                xv_rr(1, pp, 1, 0, opc, d, -1, oa->reg);
                if (pr) {
                    xv_rr(1, 1, 3, 0, 0x39, oa->reg, -1, o->reg2); g(1);   /* vextracti128 $1 */
                    xv_rr(1, pp, 1, 0, opc, o->reg2, -1, o->reg2);
                }
            } else {
                /* 64 to 32 bits (xmm from ymm; a pair's high four into
                   the high half, xv_halves): vcvttpd2dq (66 0f e6),
                   vcvtpd2dq (f2), vcvtpd2ps (66 0f 5a) */
                int pp = o->op == IR_FCVT || !o->imm ? 1 : 3, opc = o->op == IR_FCVT ? 0x5a : 0xe6;
                xv_rr(1, pp, 1, 0, opc, d, -1, oa->reg);
                if (xv_pair(p, oa)) {
                    xv_rr(1, pp, 1, 0, opc, tmp, -1, oa->reg2);
                    xv_rr(1, 1, 3, 0, 0x38, d, d, tmp); g(1);              /* vinserti128 $1, %tmp, %d, %d */
                }
            }
            break;
        case XV_SEL: {
            /* vpblendvb d, c, b, a: b where a's lanes are all ones */
            XVOp *oc = &p->op[o->c];
            int h;
            for (h = 0; h <= pr; h++) {
                xv_rr(lw, 1, 3, 0, 0x4c, h ? o->reg2 : d, h ? XH(oc) : oc->reg, h ? XH(ob) : ob->reg);
                g((h ? XH(oa) : oa->reg) << 4);
            }
            break;
        }
        case XV_BIN:
            if (xv_mul64(o)) {
                int bhi0 = ob->kind == XV_BCAST && ob->arg < 0 && ob->imm >= 0 && ob->imm <= 0xffffffffLL;
                xv_mul64_emit(lw, d, oa->reg, ob->reg, tmp, bhi0);
                if (pr)
                    xv_mul64_emit(lw, o->reg2, XH(oa), XH(ob), tmp, bhi0);
                break;
            }
            xv_bin(o->op, o->ew, lw, d, oa->reg, ob->reg);
            if (pr)
                xv_bin(o->op, o->ew, lw, o->reg2, XH(oa), XH(ob));
            break;
        case XV_SHI: {
            int h;
            for (h = 0; h <= pr; h++) {
                xv_rr(lw, 1, 1, 0, o->ew == 64 ? 0x73 : o->ew == 32 ? 0x72 : 0x71 /* (8: as 16, xv_nar masks) */, o->op == IR_SHL ? 6 : o->op == IR_LSHR ? 2 : 4,
                      h ? o->reg2 : d, h ? XH(oa) : oa->reg);
                g((int)o->imm);
            }
            break;
        }
        case XV_EXT:
            /* 32 to 64 bits: the low four lanes; a pair also the high four
               (vextracti128; a pair writes no register its operand has) */
            xv_rr(1, 1, 2, 0, o->op == IR_SEXT ? 0x25 : 0x35, d, -1, oa->reg);
            if (pr) {
                xv_rr(1, 1, 3, 0, 0x39, oa->reg, -1, o->reg2); g(1);   /* vextracti128 $1 */
                xv_rr(1, 1, 2, 0, o->op == IR_SEXT ? 0x25 : 0x35, o->reg2, -1, o->reg2);
            }
            break;
        case XV_BSWAP:
            xv_rr(lw, 1, 2, 0, 0x00, d, p->op[o->a].reg, mask);   /* vpshufb */
            break;
        }
    }
    if (p->st >= 0) {
        /* the store: vmovdqu %v, [base + index * s + disp] */
        XVOp *o = &p->op[p->st];
        int idx = 0, base = p->st_arg >= 0 ? gr[p->st_arg] : XR_RBP, s = p->st_ew / 8, sj = p->down ? -(L - 1) * s : 0;
        if (p->st_ext == 1) {
            if (edx != 1)
                xs_rr(0, 0x63, 1, 1, 2, 0);         /* movslq %eax, %rdx */
            idx = 2, edx = 1;
        } else if (p->st_ext == 2) {
            if (edx != 2)
                xs_rr(0, 0x89, 1, 0, 0, 2);         /* mov %eax, %edx */
            idx = 2, edx = 2;
        }
        if (p->st_trunc) {
            /* each 32-bit lane's low byte or word: vpshufb gathers them in
               each 128 bits, the high 128 bits' joined to the low's */
            int w = L * 32 == 256;
            xv_rr(w, 1, 2, 0, 0x00, tmp, o->reg, tmask);               /* vpshufb */
            if (w) {
                xv_rr(1, 1, 3, 0, 0x39, tmp, -1, tmp2); g(1);          /* vextracti128 $1 */
                xv_rr(0, 1, 1, 0, s == 1 ? 0x62 : 0x6c, tmp, tmp, tmp2);   /* vpunpckl(dq|qdq) */
            }
            /* the L lanes' bytes: 4 or 8 (vmovd, vmovq), 16 (vmovdqu) */
            if (L * s == 16)
                xv_rm(0, 2, 1, 0, 0x7f, tmp, base, idx, s, p->st_disp + sj);
            else
                xv_rm(0, 1, 1, 0, L * s == 8 ? 0xd6 : 0x7e, tmp, base, idx, s, p->st_disp + sj);
        } else if (p->st_mask >= 0) {
            /* vpmaskmovd/q %v, mask, [m]: the lanes outside the mask not
               written */
            XVOp *mo = &p->op[p->st_mask];
            xv_rmv(L * o->ew >= 256, 1, 2, s == 8, 0x8e, o->reg, mo->reg, base, idx, s, p->st_disp + sj);
            if (L * o->ew == 512)   /* (a pair's high lanes; a broadcast's are its one register) */
                xv_rmv(1, 1, 2, s == 8, 0x8e, XH(o), XH(mo), base, idx, s, p->st_disp + sj + 32);
        } else {
            xv_rm(L * o->ew >= 256, 2, 1, 0, 0x7f, o->reg, base, idx, s, p->st_disp + sj);
            if (L * o->ew == 512)
                xv_rm(1, 2, 1, 0, 0x7f, XH(o), base, idx, s, p->st_disp + sj + 32);
        }
    }
    for (k = 0; k < p->nred; k++) {
        XVOp *s = &p->op[p->rsrc[k]];
        int op = p->rneg[k] ? IR_SUB : p->rop[k], ew = p->rnarrow[k] ? 32 : p->rew[k];
        if (p->rord[k]) {
            xv_ordsum(L, ew, accr[k], s->reg, XH(s), tlane, tmp, p->rswap[k]);
            continue;
        }
        if (p->rmm[k]) {
            xv_red(p, k, L * ew >= 256, accr[k], accr[k], s->reg, tmp);
            if (accr2[k] != accr[k])
                xv_red(p, k, 1, accr2[k], accr2[k], XH(s), tmp);
            continue;
        }
        xv_bin(op, ew, L * ew >= 256, accr[k], accr[k], s->reg);
        if (accr2[k] != accr[k])
            xv_bin(op, ew, 1, accr2[k], accr2[k], XH(s));
    }
    if (iv >= 0 && !pass) {
        XVOp *o = &p->op[iv];
        xv_bin(IR_ADD, o->ew, L * o->ew >= 256, o->reg, o->reg, step);
        if (xv_pair(p, o))
            xv_bin(IR_ADD, 64, 1, o->reg2, o->reg2, step);
    }
    xs_rr(0, 0x83, 1, iw64, p->down ? 5 : 0, 0); g(L);   /* add $L, %rax (down: sub) */
    if (pass) {
        write32le(cur_text_section->data + skip, ind - (skip + 4));
        L = p->L;
        break;
    }
    if (vlim) {
        cs = ind;
        xs_rr(0, 0x39, 1, 1, 2, 0);                 /* cmp %rdx, %rax */
        if (W->lshort && top - (ind + 2) >= -128) {
            g(p->down ? (p->sgn ? 0x7d : 0x73) : p->sgn ? 0x7e : 0x76); g(top - (ind + 1));   /* jle / jbe top (down: jge / jae) */
        } else {
            g(0x0f); g(p->down ? (p->sgn ? 0x8d : 0x83) : p->sgn ? 0x8e : 0x86); gen_le32(top - (ind + 4));
        }
    } else {
    xv_left(iw64, p->down);                      /* rdx = n - i (down: i - n) */
    cs = ind;
    xs_rr(0, 0x83, 1, iw64, 7, 2); g(L);            /* cmp $L, %rdx */
    if (W->lshort && top - (ind + 2) >= -128) {
        g(0x73); g(top - (ind + 1));                /* jae top (rel8: IR.11) */
    } else {
        g(0x0f); g(0x83); gen_le32(top - (ind + 4)); /* jae top */
    }
    }
    IR_GROW(W->vl, W->nvl, W->avl);
    W->vl[W->nvl].top = top, W->vl[W->nvl].cs = cs, W->vl[W->nvl++].je = ind;
    }
    write32le(cur_text_section->data + done1, ind - (done1 + 4));
    if (!half)
        write32le(cur_text_section->data + done2, ind - (done2 + 4));
    for (k = 0; k < ndone3; k++)
        write32le(cur_text_section->data + done3[k], ind - (done3[k] + 4));
    /* the lanes of each accumulator added up, then to its start (with
       half: the high 128 bits already were, or are the start's 0 or ones) */
    for (k = 0; k < p->nred; k++) {
        int ew = p->rew[k], a = accr[k], op = p->rop[k], w256 = L * ew >= 256 && !half;
        if (p->rord[k]) {
            xv_rr(0, 1, 1, ew == 64, 0x7e, a, -1, gr[2 + k]);   /* vmovd/q %a, %start */
            continue;
        }
        if (p->rmm[k]) {
            /* a minimum or maximum: the lanes', as it is (xv_mm_ir) */
            if (accr2[k] != accr[k])
                xv_red(p, k, 1, a, a, accr2[k], tmp);
            if (w256) {
                xv_rr(1, 1, 3, 0, 0x39, a, -1, tmp); g(1);   /* vextracti128 $1, %a, %tmp */
                xv_red(p, k, 0, a, a, tmp, step);
            }
            xv_rr(0, 1, 1, 0, 0x70, tmp, -1, a); g(0x4e);    /* vpshufd: the other qword */
            xv_red(p, k, 0, a, a, tmp, step);
            if (ew == 32) {
                xv_rr(0, 1, 1, 0, 0x70, tmp, -1, a); g(0xb1);   /* the other dword */
                xv_red(p, k, 0, a, a, tmp, step);
            }
            xv_rr(0, 1, 1, ew == 64, 0x7e, a, -1, gr[2 + k]);  /* vmovd/q %a, %start */
            continue;
        }
        if (accr2[k] != accr[k])
            xv_bin(op, ew, 1, a, a, accr2[k]);      /* (a pair: its halves first) */
        if (p->rnarrow[k]) {
            /* the 32-bit counts zero-extended to 64: four lanes */
            if (L == 8) {
                xv_rr(1, 1, 3, 0, 0x39, a, -1, tmp); g(1);   /* vextracti128 $1, %a, %tmp */
                xv_rr(1, 1, 2, 0, 0x35, tmp, -1, tmp);       /* vpmovzxdq */
                xv_rr(1, 1, 2, 0, 0x35, a, -1, a);
                xv_bin(IR_ADD, 64, 1, a, a, tmp);
            } else
                xv_rr(1, 1, 2, 0, 0x35, a, -1, a);
            w256 = 1;
        }
        if (w256) {
            xv_rr(1, 1, 3, 0, 0x39, a, -1, tmp); g(1);       /* vextracti128 $1, %a, %tmp */
            xv_bin(op, ew, 0, a, a, tmp);
        }
        xv_rr(0, 1, 1, 0, 0x70, tmp, -1, a); g(0x4e);        /* vpshufd: the other qword */
        xv_bin(op, ew, 0, a, a, tmp);
        if (ew == 32) {
            xv_rr(0, 1, 1, 0, 0x70, tmp, -1, a); g(0xb1);    /* the other dword */
            xv_bin(op, ew, 0, a, a, tmp);
        }
        if (p->rfl[k]) {
            /* start + the lanes' sum: vaddss/sd through tmp */
            int s = gr[2 + k];
            xv_rr(0, 1, 1, ew == 64, 0x6e, tmp, -1, s);          /* vmovd/q %start, %tmp */
            xv_rr(0, ew == 64 ? 3 : 2, 1, 0, 0x58, tmp, tmp, a); /* vaddss/sd */
            xv_rr(0, 1, 1, ew == 64, 0x7e, tmp, -1, s);          /* vmovd/q %tmp, %start */
            continue;
        }
        xv_rr(0, 1, 1, ew == 64, 0x7e, a, -1, 2);            /* vmovd/q %a, %rdx */
        {
            int s = gr[2 + k];
            unsigned opc = op == IR_ADD ? 0x01 : op == IR_XOR ? 0x31 : op == IR_OR ? 0x09 : 0x21;
            xs_rr(0, opc, 1, ew == 64, 2, s);                 /* op %rdx, %start */
        }
    }
    g(0xc5); g(0xf8); g(0x77);                      /* vzeroupper */
    /* the results: the counter, the reductions */
    at = f->v[in->dst].idx;
    nm = 0;
    for (j = at + 1; j < bl->nins && (bl->ins[j].op == IR_NOP
                                   || (bl->ins[j].op == IR_CALLRES && bl->ins[j].a == in->dst)); j++) {
        int r;
        if (bl->ins[j].op == IR_NOP)
            continue;
        r = (int)bl->ins[j].imm;
        m[nm].s = r == 0 ? 0 : gr[2 + r - 1];
        m[nm++].d = xs_loc(W, bl->ins[j].dst);
    }
    xs_pmove(W, m, nm);
#undef XH
}

#include "x86_64-vloop.c" /* the vectorizer with AVX-512 (x86-64-v4) */

/* ---- IR.3 (-fopt-irjtab): a dense switch as a table ---- */

/* a chain of == tests of one value against constants (ir_chain_link): the
   head (any code before its test), then links each entered only from the
   one before, without parameters, nothing in them but constants and the
   test, the test read nowhere else (a constant may be: xj_head moves the
   links' constants to the head, the lowering makes one where it is read).
   Each case: its value (of w bits, as a signed
   number), its link and that link's way when equal (succ[e]); a value
   tested again later is never equal there: left out. The default: the
   last link's other way (succ[defe] of block def). lo and span: the
   cases' values */
typedef struct XJCase { int64_t k; int link, e; } XJCase;
typedef struct XJChain {
    int v, w, nl, al, *links, ncase, acase, def, defe;
    XJCase *c;
    int64_t lo, span;
} XJChain;

static void xj_free(XJChain *J)
{
    pecc_free(J->links), pecc_free(J->c);
    memset(J, 0, sizeof *J);
}

/* the chain from block h when it makes a table (min cases or more: XJ_MIN
   for values, XJ_MIN_JUMP for jumps; dense enough), else 0 */
static int xj_chain(IRFunc *f, int h, const int *uses, XJChain *J, int min)
{
    int v, w, eq, ne, cur = h, i;
    int64_t k, hi;
    memset(J, 0, sizeof *J);
    if (!ir_chain_link(f, h, &v, &k, &w, &eq, &ne, 1) || (w != 32 && w != 64))
        return 0;
    J->v = v, J->w = w;
    for (;;) {
        IRBlock *c = &f->b[cur];
        int v2 = v, w2 = w, eq2 = eq, ne2 = ne, j, ok = 1;
        int64_t k2 = k;
        /* (every link after the first: h too when the chain goes round to
           it, a switch in a loop on its own value that a value no case
           takes leaves unchanged; the head again is no link) */
        if (J->nl) {
            if (c->npred != 1 || c->pred[0] != J->links[J->nl - 1] || c->nparam
                || !ir_chain_link(f, cur, &v2, &k2, &w2, &eq2, &ne2, 0) || v2 != v || w2 != w)
                break;
            for (j = 0; j < c->nins && ok; j++)
                if (c->ins[j].op != IR_NOP && c->ins[j].op != IR_CONST && c->ins[j].dst && uses[c->ins[j].dst] != 1)
                    ok = 0;
            for (i = 0; i < J->nl && ok; i++)
                if (J->links[i] == cur)
                    ok = 0;
            if (!ok)
                break;
        }
        IR_GROW(J->links, J->nl, J->al);
        J->links[J->nl++] = cur;
        k2 = w == 64 ? k2 : (int64_t)(int32_t)k2;
        for (i = 0; i < J->ncase && J->c[i].k != k2; i++)
            ;
        if (i == J->ncase) {
            IR_GROW(J->c, J->ncase, J->acase);
            J->c[J->ncase].k = k2, J->c[J->ncase].link = cur, J->c[J->ncase].e = eq2;
            J->ncase++;
        }
        J->def = cur, J->defe = ne2;
        if (c->succ[ne2].nargs || J->nl > XJ_SPAN)
            break;
        cur = c->succ[ne2].to;
    }
    if (J->ncase < min)
        return 0;
    J->lo = hi = J->c[0].k;
    for (i = 1; i < J->ncase; i++) {
        if (J->c[i].k < J->lo)
            J->lo = J->c[i].k;
        if (J->c[i].k > hi)
            hi = J->c[i].k;
    }
    /* (64 bits: the cases within 32 bits, lo an immediate) */
    if (J->lo < -0x40000000LL || hi > 0x40000000LL || hi - J->lo >= XJ_SPAN)
        return 0;
    J->span = hi - J->lo + 1;
    return J->ncase * 100 >= XJ_DENSE * J->span;
}

/* ir_cmp_chain's ir_chain_table: whether block bi is in a chain made a
   table whose cases go more than one way (one way: ir_cmp_chain's mask is
   better). Its head is found back through the links before bi: the first
   of them, else one of the next few (a loop's test of the value before
   the switch's tests widens the span), else bi */
static int xj_in_table(IRFunc *f, int bi, const int *uses)
{
    int h = bi, v, w, eq, ne, v2, w2, eq2, ne2, l, q, a, r = 0, np = 0, t, found = 0;
    int *back = pecc_malloc(XJ_SPAN * sizeof *back);
    int64_t k;
    XJChain J;
    if (!ir_chain_link(f, bi, &v, &k, &w, &eq, &ne, 1)) {
        pecc_free(back);
        return 0;
    }
    while (np < XJ_SPAN && f->b[h].npred == 1) {
        int p = f->b[h].pred[0];
        if (!ir_chain_link(f, p, &v2, &k, &w2, &eq2, &ne2, 1) || v2 != v || w2 != w
            || f->b[p].succ[ne2].to != h || f->b[p].succ[ne2].nargs || p == bi)
            break;
        back[np++] = h = p;
    }
    for (t = 0; t < 8 && t <= np && !found; t++) {
        int c = t < np ? back[np - 1 - t] : bi;
        if (xj_chain(f, c, uses, &J, XJ_MIN_JUMP)) {
            for (l = 0; l < J.nl && J.links[l] != bi; l++)
                ;
            found = l < J.nl;
            for (q = 1; q < J.ncase && found && !r; q++) {
                IREdge *e0 = &f->b[J.c[0].link].succ[J.c[0].e], *e = &f->b[J.c[q].link].succ[J.c[q].e];
                if (e->to != e0->to || e->nargs != e0->nargs)
                    r = 1;
                for (a = 0; a < e->nargs && !r; a++)
                    if (ir_res(f, e->args[a]) != ir_res(f, e0->args[a]))
                        r = 1;
            }
        }
        xj_free(&J);
    }
    pecc_free(back);
    return r;
}

/* where edge e leads: past a block of constants alone that only J's
   links enter and that goes on to one block, that block's edge (*to,
   *args, *nargs; *fwd the block passed, else -1), else e's own */
static void xj_through(IRFunc *f, XJChain *J, IREdge *e, int *to, int **args, int *nargs, int *fwd)
{
    IRBlock *b = &f->b[e->to];
    int j, p, l;
    *to = e->to, *args = e->args, *nargs = e->nargs, *fwd = -1;
    if (e->nargs || b->nparam || b->term != IRT_BR || b->ibr || b->npred < 1)
        return;
    for (j = 0; j < b->nins; j++)
        if (b->ins[j].op != IR_NOP && b->ins[j].op != IR_CONST)
            return;
    for (p = 0; p < b->npred; p++) {
        for (l = 0; l < J->nl && J->links[l] != b->pred[p]; l++)
            ;
        if (l == J->nl)
            return;
    }
    *to = b->succ[0].to, *args = b->succ[0].args, *nargs = b->succ[0].nargs, *fwd = e->to;
}

/* case q's way on (xj_through) */
static void xj_case(IRFunc *f, XJChain *J, int q, int *to, int **args, int *nargs, int *fwd)
{
    xj_through(f, J, &f->b[J->c[q].link].succ[J->c[q].e], to, args, nargs, fwd);
}

/* the section a function's tables go to: pecc's constants (.data.ro), with
   -ffunction-sections .data.ro.NAME (the linker drops it with the function) */
static Section *xj_section(void)
{
    if (pecc_state->function_sections)
        return own_section(pecc_state, rodata_section->name, rodata_section->sh_type, rodata_section->sh_flags, funcname);
    return rodata_section;
}

/* a symbol for n bytes aligned to align in section s, *off where they are */
static int xj_sym(Section *s, int n, int align, size_t *off)
{
    CType t;
    Sym *sym;
    memset(&t, 0, sizeof t);
    t.t = VT_BYTE;
    if (s->sh_addralign < align)
        s->sh_addralign = align;
    *off = section_add(s, n, align);
    sym = get_sym_ref(&t, s, *off, n);
    return sym->c;
}

/* instruction in, a constant, moved to block h at *at (its value the same) */
static void xj_move_const(IRFunc *f, int h, int *at, IRIns *in)
{
    IRBlock *b = &f->b[h];
    IRIns c = *in;
    int k;
    IR_GROW(b->ins, b->nins, b->ains);
    memmove(b->ins + *at + 1, b->ins + *at, (b->nins - *at) * sizeof *b->ins);
    b->nins++;
    b->ins[*at] = c;
    for (k = *at; k < b->nins; k++)
        if (b->ins[k].dst)
            f->v[b->ins[k].dst].block = h, f->v[b->ins[k].dst].idx = k;
    ++*at;
    in->op = IR_NOP, in->dst = 0;
}

/* the chain's head made t = v - lo (w bits), t <u span: to x (made empty),
   else the default (its arguments: a constant of a link made again in the
   head); every link after the head and the blocks of constants that only
   they entered (but the default's) left reached by nothing, the links'
   constants moved to the head (read elsewhere too). t */
static int xj_head(IRFunc *f, XJChain *J, int x)
{
    int h = J->links[0], at, t, cl, q, p, l, e;
    IREdge de = f->b[J->def].succ[J->defe];
    int *dargs = pecc_malloc((de.nargs + 1) * sizeof *dargs), orig = f->b[h].term_orig;
    int *fw = pecc_malloc(J->ncase * sizeof *fw);
    IRBlock *b;
    IRIns in;
    for (q = 0; q < J->ncase; q++) {
        int to, *args, na;
        xj_case(f, J, q, &to, &args, &na, &fw[q]);
    }
    b = &f->b[h];
    at = b->nins;
    for (p = 0; p < de.nargs; p++) {
        int a = ir_res(f, de.args[p]);
        dargs[p] = a;
        for (l = 1; l < J->nl; l++)
            if (a && f->v[a].kind == 0 && f->v[a].block == J->links[l]) {
                in = *ir_def(f, a);     /* (a constant) */
                in.dst = 0;
                dargs[p] = ir_insert(f, h, at++, &in);
            }
    }
    b = &f->b[h];
    for (e = 0; e < 2; e++)
        ir_pred_drop(f, b->succ[e].to, h);
    for (l = 1; l < J->nl; l++) {
        IRBlock *lb = &f->b[J->links[l]];
        int j;
        for (e = 0; e < 2; e++)
            ir_pred_drop(f, lb->succ[e].to, J->links[l]);
        for (j = 0; j < lb->nins; j++) {
            if (lb->ins[j].op == IR_CONST && lb->ins[j].dst)
                xj_move_const(f, h, &at, &lb->ins[j]);
            lb->ins[j].op = IR_NOP, lb->ins[j].dst = 0;
        }
        lb->term = IRT_STOP, lb->cond = 0;
        memset(lb->succ, 0, sizeof lb->succ);
        lb->npred = 0;
    }
    for (q = 0; q < J->ncase; q++) {
        IRBlock *fb = fw[q] >= 0 ? &f->b[fw[q]] : NULL;
        int j;
        if (!fb || fb->npred || fb->term != IRT_BR || fw[q] == de.to)
            continue;
        ir_pred_drop(f, fb->succ[0].to, fw[q]);
        for (j = 0; j < fb->nins; j++)
            fb->ins[j].op = IR_NOP, fb->ins[j].dst = 0;
        fb->term = IRT_STOP;
        memset(fb->succ, 0, sizeof fb->succ);
    }
    pecc_free(fw);
    t = J->v;
    if (J->lo) {
        int lc = ir_before(f, h, &at, IR_CONST, 64, 0, 0, J->lo, orig);
        t = ir_before(f, h, &at, IR_SUB, J->w, J->v, lc, 0, orig);
    } else if (J->w < 64)
        t = ir_before(f, h, &at, IR_ZEXT, J->w, J->v, 0, 0, orig);
    cl = ir_before(f, h, &at, IR_CONST, 64, 0, 0, J->span, orig);
    memset(&in, 0, sizeof in);
    in.op = IR_ICMP, in.t = IRT_I64, in.w = 64, in.cc = IRC_ULT, in.a = t, in.b = cl, in.orig = orig;
    cl = ir_insert(f, h, at++, &in);
    b = &f->b[h];
    b->cond = cl;
    b->succ[0].to = x, b->succ[0].nargs = 0, b->succ[0].args = NULL;
    b->succ[1].to = de.to, b->succ[1].nargs = de.nargs, b->succ[1].args = dargs;
    ir_add_pred(f, x, h);
    ir_add_pred(f, de.to, h);
    return t;
}

/* IR.8's ir_join_is_oob: call in is one of the run time's pc_oob */
static int xjn_is_oob(IRFunc *f, IRIns *in)
{
    (void)f;
    if (in->rel.type == IR_REL_SECT || in->rel.sym <= 0
        || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
        return 0;
    return !strcmp((char *)symtab_section->link->data + ((ElfW(Sym) *)symtab_section->data)[in->rel.sym].st_name,
                   "pc_oob");
}

/* IR.8's ir_join_table: the n bytes of tab in read-only data, their
   symbol; *callee the run time's pc_oob_chain */
static int xjn_table(const unsigned char *tab, int n, int *callee)
{
    size_t off;
    Section *s = xj_section();
    int sym = xj_sym(s, n, 4, &off);
    memcpy(s->data + off, tab, n);
    *callee = set_elf_sym(symtab_section, 0, 0, ELFW(ST_INFO)(STB_GLOBAL, STT_NOTYPE), 0, SHN_UNDEF, "pc_oob_chain");
    return sym;
}

/* a table of n values in .rodata, entries of the fewest bytes (1, 2, 4,
   8) that hold them all (4 sign-extended from 32 bits: *sx), *ew bits;
   its symbol */
static int xj_table(const int64_t *tab, int n, int *ew, int *sx)
{
    int64_t mn = tab[0], mx = tab[0];
    int q, by, sym;
    size_t off;
    Section *s = xj_section();
    for (q = 1; q < n; q++) {
        if (tab[q] < mn)
            mn = tab[q];
        if (tab[q] > mx)
            mx = tab[q];
    }
    *sx = 0;
    *ew = mn >= 0 && mx <= 0xff ? 8 : mn >= 0 && mx <= 0xffff ? 16 : mn >= 0 && mx <= 0xffffffffLL ? 32
        : mn >= INT32_MIN && mx <= INT32_MAX ? (*sx = 1, 32) : 64;
    sym = xj_sym(s, n * *ew / 8, *ew / 8, &off);
    for (q = 0; q < n; q++)
        for (by = 0; by < *ew / 8; by++)
            s->data[off + (size_t)q * (*ew / 8) + by] = (unsigned char)((uint64_t)tab[q] >> (8 * by));
    return sym;
}

/* in xj_head's block x, table[t] of each column that differs (fixc[p] 2:
   the table syms[p], entries of ews[p] bits, sign-extended from 32 when
   sxs[p]), and its way to block to with those, the others fix[p] (fixc[p]
   1: the constant fixv[p], made there) */
static void xj_load_to(IRFunc *f, int x, int t, const int *syms, const int *ews, const int *sxs, int to, int na,
                       const int *fix, const unsigned char *fixc, const int64_t *fixv, int orig)
{
    IRBlock *xb;
    IRIns in;
    int at = f->b[x].nins, addr, r, p, *args = pecc_malloc((na + 1) * sizeof *args);
    for (p = 0; p < na; p++) {
        if (fixc[p] == 1)
            args[p] = ir_before(f, x, &at, IR_CONST, 64, 0, 0, fixv[p], orig);
        else if (fixc[p] == 0)
            args[p] = fix[p];
        else {
            memset(&in, 0, sizeof in);
            in.op = IR_ADDR, in.t = IRT_I64, in.w = 64, in.orig = orig;
            in.m.kind = IRA_SYM, in.m.rel.type = R_X86_64_PC32, in.m.rel.sym = syms[p], in.m.rel.addend = 0;
            addr = ir_insert(f, x, at++, &in);
            memset(&in, 0, sizeof in);
            in.op = IR_LOAD, in.t = IRT_I64, in.w = ews[p], in.orig = orig;
            in.m.kind = IRA_VAL, in.m.base = addr, in.m.index = t, in.m.scale = ews[p] / 8;
            r = ir_insert(f, x, at++, &in);
            if (sxs[p])
                r = ir_before(f, x, &at, IR_SEXT, 32, r, 0, 0, orig);
            args[p] = r;
        }
    }
    xb = &f->b[x];
    xb->term = IRT_BR, xb->term_orig = orig;
    xb->succ[0].to = to, xb->succ[0].nargs = na, xb->succ[0].args = args;
    ir_add_pred(f, to, x);
}

/* IR.3 (irjtab): a chain (xj_chain) each of whose cases goes to one block
   with the same values but constants that differ (a switch that returns
   or sets constants: case 0: return 11; ...), straight from its link or
   through a block of constants alone; a value of the span no case takes
   goes to the default, which passes the same values and constants (or
   there is none such). Then
       t = v - lo; t <u span ? to(..., table[t], ...) : default
   a table in .rodata for each argument that differs; the second link
   holds the loads. Before if-conversion, which makes a chain's last cases
   selects. The number of chains made so */
static int ir_switch_values(IRFunc *f)
{
    int i, n = 0, *uses = NULL;
    for (i = 0; i < f->nblocks; i++) {
        XJChain J;
        int q, p, jto = -1, njp = 0, nvar = 0, ok = 1, dto, *dargs, dn, dfwd;
        int64_t *tab, *gap = NULL, *fixv = NULL;
        int *fix = NULL, *syms = NULL, *ews = NULL, *sxs = NULL;
        unsigned char *fixc = NULL;
        if (f->b[i].term != IRT_CBR || f->b[i].ibr)
            continue;
        if (!uses) {
            uses = pecc_mallocz(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
        }
        if (!xj_chain(f, i, uses, &J, XJ_MIN)) {
            xj_free(&J);
            continue;
        }
        /* one block every case goes to, with arguments */
        for (q = 0; q < J.ncase && ok; q++) {
            int to, *args, na, fw;
            xj_case(f, &J, q, &to, &args, &na, &fw);
            if (q == 0)
                jto = to, njp = na;
            if (to != jto || na != njp || !na)
                ok = 0;
        }
        if (ok) {
            fix = pecc_mallocz(njp * sizeof *fix);
            fixc = pecc_mallocz(njp);
            fixv = pecc_mallocz(njp * sizeof *fixv);
            gap = pecc_mallocz(njp * sizeof *gap);
        }
        /* each argument: constants all equal (1) or one value (0), or
           constants that differ (2, a table) */
        for (p = 0; p < njp && ok; p++) {
            int allc = 1, same = 1, differ = 0, a0 = 0;
            int64_t c0 = 0, c;
            for (q = 0; q < J.ncase; q++) {
                int to, *args, na, fw, a;
                xj_case(f, &J, q, &to, &args, &na, &fw);
                a = ir_res(f, args[p]);
                if (q == 0)
                    a0 = a;
                if (a != a0)
                    same = 0;
                if (!a || !ir_constv(f, a, &c) || f->v[a].t != IRT_I64)
                    allc = 0;
                else if (q == 0)
                    c0 = c;
                else if (c != c0)
                    differ = 1;
            }
            if (allc && !differ)
                fixc[p] = 1, fixv[p] = c0;
            else if (allc)
                fixc[p] = 2, nvar++;
            else if (same && a0 && !(f->v[a0].kind == 0 && ir_def(f, a0)->op == IR_CONST))
                fix[p] = a0;
            else
                ok = 0;
        }
        if (!nvar || nvar > 4)
            ok = 0;
        /* a value of the span no case takes: the default's, to the same
           block with the same values and constants where tables are */
        xj_through(f, &J, &f->b[J.def].succ[J.defe], &dto, &dargs, &dn, &dfwd);
        if (ok && J.ncase < J.span) {
            if (dto != jto || dn != njp)
                ok = 0;
            for (p = 0; p < njp && ok; p++) {
                int64_t c;
                int a = ir_res(f, dargs[p]);
                if (fixc[p] == 2 ? !ir_constv(f, a, &gap[p])
                    : fixc[p] == 1 ? !(ir_constv(f, a, &c) && c == fixv[p]) : a != fix[p])
                    ok = 0;
            }
        }
        /* the default's arguments made before the chain, or constants */
        {
            IREdge *de = &f->b[J.def].succ[J.defe];
            int l;
            for (p = 0; p < de->nargs && ok; p++) {
                int a = ir_res(f, de->args[p]);
                for (l = 1; l < J.nl; l++)
                    if (a && f->v[a].kind == 0 && f->v[a].block == J.links[l] && ir_def(f, a)->op != IR_CONST)
                        ok = 0;
            }
        }
        if (ok) {
            syms = pecc_mallocz(njp * sizeof *syms);
            ews = pecc_mallocz(njp * sizeof *ews);
            sxs = pecc_mallocz(njp * sizeof *sxs);
            tab = pecc_malloc(J.span * sizeof *tab);
            for (p = 0; p < njp; p++) {
                if (fixc[p] != 2)
                    continue;
                for (q = 0; q < J.span; q++)
                    tab[q] = gap[p];
                for (q = 0; q < J.ncase; q++) {
                    int to, *args, na, fw;
                    int64_t c;
                    xj_case(f, &J, q, &to, &args, &na, &fw);
                    ir_constv(f, args[p], &c);
                    tab[J.c[q].k - J.lo] = c;
                }
                syms[p] = xj_table(tab, (int)J.span, &ews[p], &sxs[p]);
            }
            pecc_free(tab);
            {
                int x = J.links[1], orig = f->b[i].term_orig, t;
                t = xj_head(f, &J, x);
                xj_load_to(f, x, t, syms, ews, sxs, jto, njp, fix, fixc, fixv, orig);
            }
            n++;
            pecc_free(uses), uses = NULL; /* (counted again for the next) */
        }
        pecc_free(fix), pecc_free(fixc), pecc_free(fixv), pecc_free(gap);
        pecc_free(syms), pecc_free(ews), pecc_free(sxs);
        xj_free(&J);
    }
    pecc_free(uses);
    return n;
}

/* IR.3 (irjtab): a chain the lowering makes one jump through a table of
   32-bit offsets from the table (as gcc's, no relocation at run time): its
   entry each value of the span to the case's block, or to code before it
   that moves the case's edge's values (pos), the values no case takes to
   the default's */
struct xjt {
    XJChain J;
    int sym;            /* the table's symbol */
    size_t off;         /* where it is in sec */
    Section *sec;
    int *blk, *pos;     /* each entry's block (pos -1), else its code */
};

/* the tables made for this function, by the chain's head, so a lowering
   made again uses the same (ir_function1 empties it) */
static struct xj_made { int head, span, sym; size_t off; Section *sec; } *xj_made;
static int xj_nmade, xj_amade;

static void xs_jtab_free(XLow *W)
{
    int k;
    for (k = 0; k < W->njt; k++) {
        xj_free(&W->jt[k].J);
        pecc_free(W->jt[k].blk), pecc_free(W->jt[k].pos);
    }
    pecc_free(W->jt), W->jt = NULL;
    W->njt = W->ajt = 0;
    pecc_free(W->jof), W->jof = NULL;
}

/* the chains (xj_chain) left in the function when it is lowered: each a
   jump through a table at its head's end, its value in a register or a
   slot */
static void xs_jtab_find(XLow *W, const int *uses)
{
    IRFunc *f = W->f;
    int i, l, k;
    xs_jtab_free(W);
    if (!xa_irjtab)
        return;
    W->jof = pecc_mallocz(f->nblocks * sizeof *W->jof);
    for (i = 0; i < f->nblocks; i++) {
        XJChain J;
        struct xjt *T;
        int V, ok = 1;
        if (f->b[i].term != IRT_CBR || f->b[i].ibr || W->jof[i])
            continue;
        if (!xj_chain(f, i, uses, &J, XJ_MIN_JUMP)) {
            xj_free(&J);
            continue;
        }
        V = W->loc[J.v];
        for (l = 0; l < J.nl; l++)
            if (W->jof[J.links[l]])
                ok = 0;
        if (!ok || (!(V >= 0 && V < 16) && !(V >= XL_SLOT && V < XL_IMM))) {
            xj_free(&J);
            continue;
        }
        IR_GROW(W->jt, W->njt, W->ajt);
        T = &W->jt[W->njt++];
        memset(T, 0, sizeof *T);
        T->J = J;
        W->jof[i] = W->njt;
        for (l = 1; l < J.nl; l++)
            W->jof[J.links[l]] = -W->njt;
        for (k = 0; k < xj_nmade && !(xj_made[k].head == i && xj_made[k].span == J.span); k++)
            ;
        if (k == xj_nmade) {
            IR_GROW(xj_made, xj_nmade, xj_amade);
            xj_made[k].head = i, xj_made[k].span = (int)J.span;
            xj_made[k].sec = xj_section();
            xj_made[k].sym = xj_sym(xj_made[k].sec, 4 * (int)J.span, 4, &xj_made[k].off);
            xj_nmade++;
        }
        T->sym = xj_made[k].sym, T->off = xj_made[k].off, T->sec = xj_made[k].sec;
        T->blk = pecc_malloc(J.span * sizeof *T->blk);
        T->pos = pecc_malloc(J.span * sizeof *T->pos);
    }
}

/* the jump of the chain whose head is block bi, at its end (r11: the
   value less lo, r10: the table):
       lea -lo(v), %r11; cmp $span - 1, %r11; ja default
       lea table(%rip), %r10; movslq (%r10,%r11,4), %r11; add %r10, %r11; jmp *%r11
   then, for each case whose edge moves values, the moves and a jmp */
static void xs_jtab_jump(XLow *W, int bi)
{
    IRFunc *f = W->f;
    struct xjt *T = &W->jt[W->jof[bi] - 1];
    XJChain *J = &T->J;
    IREdge *de = &f->b[J->def].succ[J->defe];
    int V = xs_loc(W, J->v), ww = J->w == 64, q, dblk = de->to, dpos = -1;
    xs_scr(W, 10), xs_scr(W, 11);
    if (V >= 0 && V < 16) {
        if (J->lo)
            xs_lea(11, V, -1, (int)-J->lo, ww);          /* lea -lo(%v), %r11 */
        else
            xs_rr(0, 0x89, 1, ww, V, 11);               /* mov %v, %r11 (32 bits: zero-extended) */
    } else if (V >= XL_SLOT && V < XL_IMM) {
        xs_rbp(1, 0x8b, ww, 11, xs_slotoff(W, V));      /* mov slot, %r11 */
        if (J->lo)
            xs_rr(0, 0x81, 1, ww, 5, 11), gen_le32((int)J->lo); /* sub $lo, %r11 */
    } else {
        ir_fail(f, "lowering: a jump table's value");
        return;
    }
    W->r11c = 0;
    xs_rr(0, 0x81, 1, 1, 7, 11), gen_le32((int)J->span - 1);   /* cmp $span - 1, %r11 */
    if (xs_edge_none(W, de))
        xs_jmp_block(W, 0x7, de->to);                   /* ja default */
    else {
        int skip;
        g(0x0f); g(0x86); skip = ind; gen_le32(0);      /* jbe over: the default's moves */
        dpos = ind, dblk = -1;
        xs_edge(W, de);
        xs_jmp_block(W, -1, de->to);
        write32le(cur_text_section->data + skip, ind - (skip + 4));
    }
    g(0x4c); g(0x8d); g(0x15);                          /* lea table(%rip), %r10 */
    put_elf_reloca(symtab_section, cur_text_section, ind, R_X86_64_PC32, T->sym, -4);
    gen_le32(0);
    g(0x4f); g(0x63); g(0x1c); g(0x9a);                 /* movslq (%r10,%r11,4), %r11 */
    g(0x4d); g(0x01); g(0xd3);                          /* add %r10, %r11 */
    g(0x41); g(0xff); g(0xe3);                          /* jmp *%r11 */
    W->uncond_end = ind;
    for (q = 0; q < J->span; q++)
        T->blk[q] = dblk, T->pos[q] = dpos;
    for (q = 0; q < J->ncase; q++) {
        IREdge *e = &f->b[J->c[q].link].succ[J->c[q].e];
        int x = (int)(J->c[q].k - J->lo);
        if (xs_edge_none(W, e))
            T->blk[x] = e->to, T->pos[x] = -1;
        else {
            T->blk[x] = -1, T->pos[x] = ind;
            xs_edge(W, e);
            xs_jmp_block(W, -1, e->to);
        }
    }
}

/* the tables' entries, once the code is where it stays: each the place
   less the table's (S + A - P, P the entry's place), against the text
   section's symbol tsym, or past cold_at (>= 0: the function's cold part,
   moved) against its symbol csym */
static void xs_jtab_put(XLow *W, int cold_at, int csym, int tsym)
{
    int k, q;
    for (k = 0; k < W->njt; k++) {
        struct xjt *T = &W->jt[k];
        if (!T->blk || !T->pos)
            continue;
        for (q = 0; q < T->J.span; q++) {
            int d = T->blk[q] >= 0 ? W->blk_at[T->blk[q]] : T->pos[q];
            write32le(T->sec->data + T->off + 4 * q, 0);
            if (cold_at >= 0 && d >= cold_at)
                put_elf_reloca(symtab_section, T->sec, T->off + 4 * q, R_X86_64_PC32, csym, d - cold_at + 4 * q);
            else
                put_elf_reloca(symtab_section, T->sec, T->off + 4 * q, R_X86_64_PC32, tsym, d + 4 * q);
        }
    }
}

/* the passes once, in this order (round k: GVN in the first only, LICM in
   the first two: it needs the copies the frame left gone, which the round
   before removes); the number of changes */
/* -fopt-check (PECC-RELIABILITY.md CR1): the IR's form after
   each pass, dominance too. A pass that gives up on purpose (ir_fail with
   its reason) leaves the function as it was; one that leaves the IR
   broken is pecc's fault, which the fallback to the unoptimized code
   would hide: an internal error naming the pass */
static void xl_vcheck(IRFunc *f, const char *pass)
{
    if (!pecc_state->self_check || f->fail)
        return;
    ir_verify_ex(f, 1);
    if (f->fail)
        pecc_error("internal compiler error: -fopt-check: %s: after %s: %s", funcname, pass, f->why);
}

#include "x86_64-irk.c"

static int xl_passes(IRFunc *f, int k)
{
    int n = 0;
    n += ir_copies(f);
    xl_vcheck(f, "ir_copies");
    n += ir_sp_pairs(f);
    xl_vcheck(f, "ir_sp_pairs");
    n += ir_fold_consts(f);
    xl_vcheck(f, "ir_fold_consts");
    if (xa_irstr) {
        n += ir_small_memcmp(f);
        xl_vcheck(f, "ir_small_memcmp");
    }
    n += ir_fcmp_same(f);
    xl_vcheck(f, "ir_fcmp_same");
    n += ir_reassoc(f);
    xl_vcheck(f, "ir_reassoc");
    n += ir_masks(f);
    xl_vcheck(f, "ir_masks");
    n += ir_cond_cmp(f);
    xl_vcheck(f, "ir_cond_cmp");
    n += ir_divpow2(f);
    xl_vcheck(f, "ir_divpow2");
    n += ir_divconst(f);
    xl_vcheck(f, "ir_divconst");
    n += ir_fold_addr(f);
    xl_vcheck(f, "ir_fold_addr");
    n += ir_cse(f);
    xl_vcheck(f, "ir_cse");
    if (xa_irsel) {
        n += ir_divrem_join(f);
        xl_vcheck(f, "ir_divrem_join");
    }
    n += ir_store_widen(f);
    xl_vcheck(f, "ir_store_widen");
    n += ir_memfwd(f);
    xl_vcheck(f, "ir_memfwd");
    n += ir_combine_loads(f);
    xl_vcheck(f, "ir_combine_loads");
    n += ir_narrow_loads(f);
    xl_vcheck(f, "ir_narrow_loads");
    n += ir_rotate(f);
    xl_vcheck(f, "ir_rotate");
    if (xa_irsel) {
        n += ir_rotate_var(f);
        xl_vcheck(f, "ir_rotate_var");
        n += ir_known_bits(f);
        xl_vcheck(f, "ir_known_bits");
    }
    /* (a table of values before the mask of a chain's part) */
    if (xa_irjtab) {
        n += ir_switch_values(f);
        xl_vcheck(f, "ir_switch_values");
    }
    if (xa_irsel) {
        n += ir_cmp_chain(f);
        xl_vcheck(f, "ir_cmp_chain");
    }
    if (xa_irloops) {
        n += ir_sccp(f);
        xl_vcheck(f, "ir_sccp");
        n += ir_jthread(f);
        xl_vcheck(f, "ir_jthread");
        n += ir_dom_branch(f);
        xl_vcheck(f, "ir_dom_branch");
        if (xa_irrange && k < 2) {
            n += ir_range(f, pecc_state->range_trap);
            xl_vcheck(f, "ir_range");
        }
        if (xa_irjoin) {
            n += ir_check_join(f);
            xl_vcheck(f, "ir_check_join");
        }
        n += ir_loops(f);
        xl_vcheck(f, "ir_loops");
    }
    n += ir_fold_rodata(f);
    xl_vcheck(f, "ir_fold_rodata");
    if (xa_irsel) {
        n += ir_fma_neg(f);
        xl_vcheck(f, "ir_fma_neg");
        n += xk_fold(f);
        xl_vcheck(f, "xk_fold");
    }
    if (k == 0) {
        n += ir_gvn(f);
        xl_vcheck(f, "ir_gvn");
    }
    if (k < 2) {
        n += ir_licm(f);
        xl_vcheck(f, "ir_licm");
    }
    n += ir_skip_empty(f);
    xl_vcheck(f, "ir_skip_empty");
    n += ir_fcmp_join(f);
    xl_vcheck(f, "ir_fcmp_join");
    n += ir_fcmp_set(f);
    xl_vcheck(f, "ir_fcmp_set");
    n += ir_fcmp_set(f);
    xl_vcheck(f, "ir_fcmp_set");
    n += ir_merge_blocks(f);
    xl_vcheck(f, "ir_merge_blocks");
    n += ir_ifconv(f);
    xl_vcheck(f, "ir_ifconv");
    n += ir_select_add(f);
    xl_vcheck(f, "ir_select_add");
    n += ir_trivial_params(f);
    xl_vcheck(f, "ir_trivial_params");
    n += ir_dce(f);
    xl_vcheck(f, "ir_dce");
    return n;
}

/* the IR: the function [func_ind, ind) of cur_text_section, lifted and
   written again; 1 when it was written again, 0 when it stays as it was.
   rel_start: its relocation section's size when the function began. With
   dump, the IR and the reason a function stays go to stderr. The line
   program's events kept since pecc_debug_ir_begin are written again for
   the new code, or dropped. */
/* ---- IR.9: blocks laid out by a branch profile (PECC-IR.md 9) ----

   The profile's offsets are those of this function as pecc wrote it
   without a profile (the same source and flags make the same bytes). So
   the function is first lowered as it would be without one; that lowering
   says where each block starts and where each conditional block's jcc is,
   and the profile's counts become the blocks' and the edges' (ir_pgo_counts):

   * a block ran as often as the ranges run straight through its start;
   * a conditional block's jcc went to its target as often as ranges end
     in it (a range ends at the next branch taken), and on as often as
     ranges ran over it: the ranges alone, so that blocks and edges are
     counted alike (a sample's branches outnumber its ranges by one);
   * an unconditional block's one edge as often as the block ran.

   Then (ir_pgo_order) the blocks are chained by Pettis and Hansen's
   method, the hottest edges first; blocks that never ran (count 0) go
   last, in their order. The function is lowered again in that order: the hot path
   falls through, the cold code is out of its way. A function with fewer
   than PGO_MIN counts, or whose profile names offsets past its end (it was
   another build), stays as it was. */
#define PGO_MIN 20

/* the blocks' counts bc and the edges' counts e[2 * i + k]; 0: the profile does not fit */
static int ir_pgo_counts(IRFunc *f, XLow *W, const PfFunc *pf, int len, uint64_t *bc, uint64_t *e,
                         uint64_t *total)
{
    int nb = f->nblocks, i, j;
    *total = 0;
    for (j = 0; j < pf->nr; j++)
        if (pf->r[j].e >= (unsigned)len)
            return 0;
    for (j = 0; j < pf->nb; j++)
        if (pf->b[j].from >= (unsigned)len)
            return 0;
    for (i = 0; i < nb; i++) {
        unsigned st = (unsigned)(W->blk_at[i] - W->base);
        bc[i] = e[2 * i] = e[2 * i + 1] = 0;
        if (!xs_emits(f, i))
            continue;
        for (j = 0; j < pf->nr; j++)
            if (pf->r[j].s <= st && st <= pf->r[j].e)
                bc[i] += pf->r[j].n;
        *total += bc[i];
    }
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (b->term == IRT_BR)
            e[2 * i] = bc[i];
        else if (b->term == IRT_CBR && W->cbr_jcc[i] >= 0) {
            unsigned J = (unsigned)W->cbr_jcc[i];
            int k = W->cbr_k[i];
            uint64_t taken = 0, on = 0;
            for (j = 0; j < pf->nr; j++)
                if (pf->r[j].s <= J && J <= pf->r[j].e) {
                    if (J == pf->r[j].e)
                        taken += pf->r[j].n;    /* the range ended in the jcc: taken */
                    else
                        on += pf->r[j].n;       /* ran over it */
                }
            e[2 * i + k] = taken;
            e[2 * i + (k ^ 1)] = on;
        }
    }
    return 1;
}

/* the profile's counts (bc, e, by this lowering's offsets: ir_pgo_counts)
   kept by the lifted code's offsets, for the passes run again (peccir.c's
   IRHeat): each instruction's and block end's offset the count of the
   block it ended in (the most, when several), each edge's count by its
   two blocks' ends, each conditional branch's runs and the mispredicted
   ones of its taken records. lo, len: the lifted code */
static IRHeat *ir_heat_make(IRFunc *f, XLow *W, const PfFunc *pf, const uint64_t *bc, const uint64_t *e,
                            int lo, int len)
{
    IRHeat *h = pecc_mallocz(sizeof *h);
    int i, j, k, ae = 0, aj = 0, ab = 0;
    h->lo = lo, h->len = len;
    h->at = pecc_malloc(len * sizeof *h->at);
    for (i = 0; i < len; i++)
        h->at[i] = IR_HEAT_NONE;
#define HEAT_AT(o, c) do { int o_ = (o) - lo; if (o_ >= 0 && o_ < len \
        && (h->at[o_] == IR_HEAT_NONE || h->at[o_] < (c))) h->at[o_] = (c); } while (0)
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        if (!xs_emits(f, i))
            continue;
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op != IR_NOP)
                HEAT_AT(b->ins[j].orig, bc[i]);
        HEAT_AT(b->term_orig, bc[i]);
        if (bc[i] > h->top)
            h->top = bc[i];
        IR_GROW(h->b, h->nb, ab);
        h->b[h->nb].first = ir_heat_first(f, i, lo, len), h->b[h->nb].term = b->term_orig;
        h->b[h->nb++].n = bc[i];
    }
#undef HEAT_AT
    for (j = 0; j < pf->nr; j++)
        if (pf->r[j].s == 0)
            h->entry += pf->r[j].n;     /* (a range from the function's start: a call) */
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        int ns = b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0;
        for (k = 0; k < ns; k++) {
            IR_GROW(h->e, h->ne, ae);
            h->e[h->ne].from = b->term_orig, h->e[h->ne].to = f->b[b->succ[k].to].term_orig;
            h->e[h->ne++].n = e[2 * i + k];
        }
        if (b->term == IRT_CBR && W->cbr_jcc[i] >= 0) {
            uint64_t missed = 0;
            for (j = 0; j < pf->nb; j++)
                if (pf->b[j].from == (unsigned)W->cbr_jcc[i])
                    missed += pf->b[j].missed;
            for (k = 0; k < h->nj && h->j[k].at != b->term_orig; k++)
                ;
            if (k == h->nj) {
                IR_GROW(h->j, h->nj, aj);
                h->j[h->nj].at = b->term_orig, h->j[h->nj].runs = h->j[h->nj].missed = 0;
                h->nj++;
            }
            h->j[k].runs += bc[i], h->j[k].missed += missed;
        }
    }
    return h;
}

/* the counts of the blocks and edges (as ir_pgo_counts gives) from the
   heat, for code the heat changed: a block's by ir_heat_block, an edge's
   by its two blocks' ends; an edge the heat does not name, the block's
   count less its other edge's, or its target's when the target has no
   other way in */
static void ir_heat_counts(IRFunc *f, uint64_t *bc, uint64_t *e, uint64_t *total)
{
    const IRHeat *h = f->heat;
    int nb = f->nblocks, i, j, k;
    *total = 0;
    for (i = 0; i < nb; i++) {
        uint64_t c = xs_emits(f, i) ? ir_heat_block(f, i) : 0;
        bc[i] = c == IR_HEAT_NONE ? 0 : c;
        *total += bc[i];
    }
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        int ns = b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0, known[2] = { 0, 0 };
        e[2 * i] = e[2 * i + 1] = 0;
        if (ns == 1) {
            e[2 * i] = bc[i];
            continue;
        }
        if (ns != 2 || f->b[b->succ[0].to].term_orig == f->b[b->succ[1].to].term_orig)
            continue;
        for (k = 0; k < 2; k++)
            for (j = 0; j < h->ne; j++)
                if (h->e[j].from == b->term_orig && h->e[j].to == f->b[b->succ[k].to].term_orig) {
                    if (!known[k] || h->e[j].n > e[2 * i + k])
                        e[2 * i + k] = h->e[j].n;
                    known[k] = 1;
                }
        for (k = 0; k < 2; k++) {
            int s = b->succ[k].to;
            if (known[k])
                continue;
            if (known[k ^ 1])
                e[2 * i + k] = bc[i] > e[2 * i + (k ^ 1)] ? bc[i] - e[2 * i + (k ^ 1)] : 0;
            else
                e[2 * i + k] = f->b[s].npred == 1 || bc[s] < bc[i] ? bc[s] : bc[i];
        }
    }
}

/* the new order (perm[new] = old), or NULL when it is the old one:
   Pettis and Hansen's chains. Every block starts a chain of its own; the
   edges, hottest first (an unconditional block's by 1/16 more: its jmp
   goes away when it falls through, a conditional one's stays), join the
   chain ending in their source to the one
   starting at their target (never the entry's start, never a chain to
   itself), so the hot path falls through and a loop's back edge keeps
   its test at the bottom. The entry's chain comes first, then the chains
   that ran, in the order of their first blocks, then those that never
   ran. */
typedef struct { uint64_t w; int from, to; } PgoEdge;

static int pgo_edge_cmp(const void *a, const void *b)
{
    const PgoEdge *x = a, *y = b;
    if (x->w != y->w)
        return x->w > y->w ? -1 : 1;
    if (x->from != y->from)
        return x->from - y->from;
    return x->to - y->to;
}

static int *ir_pgo_order(IRFunc *f, const uint64_t *bc, const uint64_t *e)
{
    int nb = f->nblocks, n = 0, i, k, ne = 0, same = 1;
    int *perm = pecc_malloc(nb * sizeof *perm), *head = pecc_malloc(nb * sizeof *head);
    int *next = pecc_malloc(nb * sizeof *next), *tail = pecc_malloc(nb * sizeof *tail);
    PgoEdge *ed = pecc_malloc(2 * nb * sizeof *ed + 1);
    unsigned char *done = pecc_mallocz(nb);
    for (i = 0; i < nb; i++)
        head[i] = tail[i] = i, next[i] = -1;    /* head: each block's chain; tail: a chain's last */
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        int ns = b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0;
        for (k = 0; k < ns; k++)
            if (e[2 * i + k] && b->succ[k].to != i)   /* (a jmp falling through goes away: worth more) */
                ed[ne].w = e[2 * i + k] + (ns == 1 ? e[2 * i + k] / 16 : 0), ed[ne].from = i,
                ed[ne++].to = b->succ[k].to;
    }
    qsort(ed, ne, sizeof *ed, pgo_edge_cmp);
    for (k = 0; k < ne; k++) {
        int s = ed[k].from, t = ed[k].to, hs = head[s], ht = head[t];
        if (t == 0 || hs == ht || tail[hs] != s || ht != t)
            continue;
        next[s] = t;                     /* chain ht after chain hs */
        tail[hs] = tail[ht];
        for (i = t; i >= 0; i = next[i])
            head[i] = hs;
    }
    /* the entry's chain, the chains that ran, the rest; each chain in its order */
    for (int pass = 0; pass < 3; pass++)
        for (i = 0; i < nb; i++) {
            int c, hot = 0;
            if (head[i] != i || done[i])
                continue;
            for (c = i; c >= 0; c = next[c])
                hot |= bc[c] != 0;
            if ((pass == 0) != (i == 0) || (pass == 1 && !hot) || (pass == 2 && hot))
                continue;
            for (c = i; c >= 0; c = next[c])
                perm[n++] = c, done[c] = 1;
        }
    pecc_free(head), pecc_free(next), pecc_free(tail), pecc_free(ed), pecc_free(done);
    for (i = 0; i < nb; i++)
        same &= perm[i] == i;
    if (same || n != nb) {
        pecc_free(perm);
        return NULL;
    }
    return perm;
}

/* OPTI_IRHINT: without a profile, what __builtin_expect said (IRBlock's
   hint) as counts: a block the entry reaches without an edge it made
   unlikely runs (bc 1), the others not (0); and the order (perm[new] =
   old, NULL: the blocks' own) with those that run first, each part in its
   own order, so the likely way falls through and the unlikely blocks go
   last (ir_pgo_cold: to .text.unlikely when large enough). 0: no hint, or
   nothing to move */
static int *ir_hint_order(IRFunc *f, uint64_t *bc)
{
    int nb = f->nblocks, i, k, sp = 0, n = 0, any = 0, moved = 0;
    int *stack = pecc_malloc((nb + 1) * sizeof *stack), *perm;
    for (i = 0; i < nb; i++) {
        bc[i] = 0;
        any |= f->b[i].hint > 0;
    }
    if (!any || !nb) {
        pecc_free(stack);
        return NULL;
    }
    bc[0] = 1, stack[sp++] = 0;
    while (sp) {
        IRBlock *b = &f->b[stack[--sp]];
        int ns = b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0;
        for (k = 0; k < ns; k++) {
            int s = b->succ[k].to;
            /* (the other way of a hinted branch: unlikely) */
            if (b->term == IRT_CBR && b->hint > 0 && b->hint - 1 != s
                && (b->hint - 1 == b->succ[0].to || b->hint - 1 == b->succ[1].to))
                continue;
            if (s >= 0 && s < nb && !bc[s])
                bc[s] = 1, stack[sp++] = s;
        }
    }
    pecc_free(stack);
    for (i = 0; i < nb; i++)
        f->b[i].unlikely = !bc[i];
    perm = pecc_malloc(nb * sizeof *perm);
    for (i = 0; i < nb; i++)
        if (bc[i])
            perm[n++] = i;
    for (i = 0; i < nb; i++)
        if (!bc[i])
            perm[n++] = i;
    for (i = 0; i < nb; i++)
        moved |= perm[i] != i;
    if (!moved) {
        pecc_free(perm);
        return NULL;
    }
    return perm;
}

/* OPTI_IRORDER: without a profile, counts guessed for ir_pgo_order: a
   block 8 times as often as its loop's surroundings (xa_loop_blocks'
   depth), never when a hint made it unlikely (hbc 0, with hints); a
   test's ways as hinted or guessed 15 to 1, a way out of a loop 1 to 7,
   else even; none into a block that never runs */
static void ir_static_counts(IRFunc *f, uint64_t *bc, uint64_t *ec, const uint64_t *hbc, int hinted)
{
    int nb = f->nblocks, i;
    char *d = xa_loop_blocks(f);
    for (i = 0; i < nb; i++)
        bc[i] = hinted && !hbc[i] ? 0 : (uint64_t)1 << (10 + 3 * d[i]);
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        ec[2 * i] = ec[2 * i + 1] = 0;
        if (b->term == IRT_BR)
            ec[2 * i] = bc[b->succ[0].to] ? bc[i] : 0;
        else if (b->term == IRT_CBR) {
            int s0 = b->succ[0].to, s1 = b->succ[1].to, p0 = 8;
            if (b->hint > 0)
                p0 = b->hint - 1 == s0 ? 15 : 1;
            else if (d[s0] < d[i] && d[s1] >= d[i])
                p0 = 2;
            else if (d[s1] < d[i] && d[s0] >= d[i])
                p0 = 14;
            ec[2 * i] = bc[s0] ? bc[i] * p0 / 16 : 0;
            ec[2 * i + 1] = bc[s1] ? bc[i] * (16 - p0) / 16 : 0;
        }
    }
    pecc_free(d);
}

/* whether block t does nothing but return (no instruction left) */
static int ir_only_ret(IRFunc *f, int t)
{
    IRBlock *b = &f->b[t];
    int j;
    if (b->term != IRT_RET || b->ibr)
        return 0;
    for (j = 0; j < b->nins; j++)
        if (b->ins[j].op != IR_NOP)
            return 0;
    return 1;
}

/* the block that only returns edge e reaches: its target, or the target
   of a block of constants alone that jumps on (*via: that jump's edge,
   else e); -1: none */
static int ir_ret_target(IRFunc *f, IREdge *e, IREdge **via)
{
    IRBlock *t = &f->b[e->to];
    int j;
    *via = e;
    if (ir_only_ret(f, e->to))
        return e->to;
    if (t->term != IRT_BR || t->nparam || t->ibr || e->nargs || !ir_only_ret(f, t->succ[0].to))
        return -1;
    for (j = 0; j < t->nins; j++)
        if (t->ins[j].op != IR_NOP && t->ins[j].op != IR_CONST)
            return -1;
    *via = &t->succ[0];
    return t->succ[0].to;
}

/* what edge e returns as its first result when it reaches a block that
   only returns (ir_ret_target): the value (a parameter's argument), 0
   when it does not */
static int ir_edge_ret(IRFunc *f, IREdge *e)
{
    IRBlock *t;
    IREdge *via;
    int r, to = ir_ret_target(f, e, &via);
    if (to < 0 || (t = &f->b[to])->nret < 1)
        return 0;
    r = ir_res(f, t->ret[0]);
    if (r && f->v[r].kind == 1 && f->v[r].block == to && f->v[r].idx < via->nargs)
        r = ir_res(f, via->args[f->v[r].idx]);
    return r;
}

/* OPTI_IRGUESS: without a profile, a test no __builtin_expect hinted
   whose one way returns a constant at once (an early return: an error's
   code, NULL, false) while the other goes on: the other way likely (its
   hint), as gcc's PRED_CONST_RETURN and PRED_NULL_RETURN guess */
static void ir_guess(IRFunc *f)
{
    int i, k;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        int c[2];
        if (b->term != IRT_CBR || b->hint || b->ibr || b->succ[0].to == b->succ[1].to)
            continue;
        for (k = 0; k < 2; k++) {
            int r = ir_edge_ret(f, &b->succ[k]);
            IRIns *d = r ? ir_def(f, r) : NULL;
            c[k] = d && d->op == IR_CONST && !d->m.rel.sym;
            /* (a way that returns at once with nothing: void's early return) */
            if (!r && ir_only_ret(f, b->succ[k].to) && !f->b[b->succ[k].to].ret[0])
                c[k] = 1;
        }
        if (c[0] != c[1])
            b->hint = b->succ[c[0] ? 1 : 0].to + 1;
    }
}

/* OPTI_IRWRAP: when the entry's test (after the blocks that only go on to
   the next) has a way that only returns, its other way a block of its own
   (a jump on, with the edge's moves) where the target has other ways in or
   parameters: there xs_wrap can set the frame up */
static void ir_wrap_split(IRFunc *f)
{
    int e = 0, k, p, s, j;
    IRBlock *b;
    IREdge *via;
    while (e + 1 < f->nblocks && f->b[e].term == IRT_BR && f->b[e].succ[0].to == e + 1 && f->b[e + 1].npred == 1
           && !f->b[e].succ[0].nargs && !f->b[e].ibr)
        e++;
    b = &f->b[e];
    if (b->term != IRT_CBR || b->ibr || b->succ[0].to == b->succ[1].to)
        return;
    for (k = 0; k < 2; k++) {
        if (b->succ[k].nargs || f->b[b->succ[k].to].npred != 1 || ir_ret_target(f, &b->succ[k], &via) < 0)
            continue;
        s = b->succ[1 - k].to;
        if ((f->b[s].npred == 1 && !f->b[s].nparam) || f->b[s].ibr || s <= e)
            return;
        p = ir_block(f, f->b[s].start);
        b = &f->b[e];
        f->b[p].term = IRT_BR;
        f->b[p].term_orig = -1;
        f->b[p].succ[0] = b->succ[1 - k];
        b->succ[1 - k].to = p, b->succ[1 - k].nargs = 0, b->succ[1 - k].args = NULL;
        if (b->hint - 1 == s)
            b->hint = p + 1;
        ir_add_pred(f, p, e);
        for (j = 0; j < f->b[s].npred; j++)
            if (f->b[s].pred[j] == e) {
                f->b[s].pred[j] = p;
                break;
            }
        return;
    }
}

/* OPTI_IRHINT: each way a hint made unlikely that moves values (an edge
   with arguments, to a block the likely ways reach too: an early return's
   result) a block of its own, which moves them and jumps on, so that
   ir_hint_order lays it out last: the likely way falls through, where
   the lowering wrote the moves and a jump around them in line */
static void ir_hint_split(IRFunc *f)
{
    int nb = f->nblocks, i, k, j;
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (b->term != IRT_CBR || b->hint <= 0 || b->ibr || b->succ[0].to == b->succ[1].to)
            continue;
        for (k = 0; k < 2; k++) {
            int to = b->succ[k].to, e;
            IRBlock *t;
            if (to == b->hint - 1 || b->succ[1 - k].to != b->hint - 1 || !b->succ[k].nargs || f->b[to].ibr)
                continue;
            e = ir_block(f, f->b[to].start);
            b = &f->b[i], t = &f->b[to];
            f->b[e].term = IRT_BR;
            f->b[e].term_orig = -1;
            f->b[e].succ[0] = b->succ[k];
            b->succ[k].to = e, b->succ[k].nargs = 0, b->succ[k].args = NULL;
            ir_add_pred(f, e, i);
            for (j = 0; j < t->npred; j++)
                if (t->pred[j] == i) {
                    t->pred[j] = e;
                    break;
                }
        }
    }
}

/* how instruction in reads value v: 1 as an operand, 2 in its address
   only, 0 not at all */
static int ir_reads(IRFunc *f, IRIns *in, int v)
{
    int k;
    if (in->op == IR_NOP)
        return 0;
    if (ir_res(f, in->a) == v || ir_res(f, in->b) == v || ir_res(f, in->c) == v || ir_res(f, in->k) == v)
        return 1;
    for (k = 0; k < in->naux; k++)
        if (ir_res(f, in->aux[k]) == v)
            return 1;
    return (in->m.kind == IRA_VAL && ir_res(f, in->m.base) == v) || ir_res(f, in->m.index) == v ? 2 : 0;
}

/* whether block b's end reads value v (its condition, its results, its
   edges' arguments) */
static int ir_end_reads(IRFunc *f, IRBlock *b, int v)
{
    int e, k;
    if (b->term == IRT_CBR && ir_res(f, b->cond) == v)
        return 1;
    for (k = 0; k < b->nret; k++)
        if (ir_res(f, b->ret[k]) == v)
            return 1;
    for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
        for (k = 0; k < b->succ[e].nargs; k++)
            if (ir_res(f, b->succ[e].args[k]) == v)
                return 1;
    return 0;
}

/* ir_sink's instruction: v + c or v - c, c a constant, v not one; *v */
static int ir_sink_form(IRFunc *f, IRIns *in, int *v)
{
    int64_t c;
    int a, o;
    if ((in->op != IR_ADD && in->op != IR_SUB) || !in->dst || in->t != IRT_I64)
        return 0;
    a = in->a, o = in->b;
    if (in->op == IR_ADD && ir_constv(f, a, &c))
        a = in->b, o = in->a;
    if (!ir_constv(f, o, &c) || ir_constv(f, a, &c) || !(a = ir_res(f, a)) || a == in->dst)
        return 0;
    *v = a;
    return 1;
}

/* OPTI_IRSINK: d = v + c (v - c), c a constant, made before v's last
   reading in its block, where v is read nowhere after the block and not
   by its end: moved down past that reading. Then v's life ends where d's
   begins and the allocator makes them one register (xa_alloc's
   two-address coalescing): add $c, %r in place. The front makes p + 1
   before it reads *p for *p++, and the addresses folded to the block's
   own p keep p read after every p + c; so a pointer walked round a loop
   was lea 1(%p), %t; movzbl (%p), ..; mov %t, %p, and an interpreter's pc
   and sp at every dispatch the same. d goes right after v's last reading,
   or after the instructions there the lowering makes one with their next
   (one that reads the result before it as an operand: a load and its
   extension, the comparison of a branch, mul and umulh), before d's first
   reading; else it stays. The number moved */
static int ir_sink(IRFunc *f)
{
    int nb = f->nblocks, nv = f->nvals, i, j, k, e, n = 0, nc = 0, words, changed;
    int *cidx = pecc_malloc(nv * sizeof *cidx);
    unsigned *live, *kill, *out;
    char *moved;
    for (i = 0; i < nv; i++)
        cidx[i] = -1;
    /* the values such a sum is made of, read later in the sum's block */
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            int v;
            if (!ir_sink_form(f, &b->ins[j], &v) || cidx[v] >= 0)
                continue;
            for (k = j + 1; k < b->nins && !ir_reads(f, &b->ins[k], v); k++)
                ;
            if (k < b->nins)
                cidx[v] = nc++;
        }
    }
    if (!nc) {
        pecc_free(cidx);
        return 0;
    }
    /* where each of them is live into a block: read there and not made
       there (its parameter, its instruction's), or live out of it and
       not made there */
    words = (nc + 31) / 32;
    live = pecc_mallocz((size_t)nb * words * sizeof *live);
    kill = pecc_mallocz((size_t)nb * words * sizeof *kill);
    out = pecc_malloc(words * sizeof *out);
    moved = pecc_mallocz(nv);
    for (i = 1; i < nv; i++)
        if (cidx[i] >= 0)
            kill[(size_t)f->v[i].block * words + (cidx[i] >> 5)] |= 1u << (cidx[i] & 31);
#define SK_READ(x_) do { int g_ = ir_res(f, (x_)); if (g_ > 0 && cidx[g_] >= 0 && f->v[g_].block != i) \
    live[(size_t)i * words + (cidx[g_] >> 5)] |= 1u << (cidx[g_] & 31); } while (0)
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            SK_READ(in->a);
            SK_READ(in->b);
            SK_READ(in->c);
            SK_READ(in->k);
            if (in->m.kind == IRA_VAL)
                SK_READ(in->m.base);
            SK_READ(in->m.index);
            for (k = 0; k < in->naux; k++)
                SK_READ(in->aux[k]);
        }
        if (b->term == IRT_CBR)
            SK_READ(b->cond);
        for (k = 0; k < b->nret; k++)
            SK_READ(b->ret[k]);
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < b->succ[e].nargs; k++)
                SK_READ(b->succ[e].args[k]);
    }
#undef SK_READ
    do {
        changed = 0;
        for (i = nb - 1; i >= 0; i--) {
            IRBlock *b = &f->b[i];
            unsigned *li = live + (size_t)i * words, *ki = kill + (size_t)i * words;
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
                unsigned *ls = live + (size_t)b->succ[e].to * words;
                for (k = 0; k < words; k++)
                    if (ls[k] & ~ki[k] & ~li[k])
                        li[k] |= ls[k] & ~ki[k], changed = 1;
            }
        }
    } while (changed);

    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN)
            continue;
        memset(out, 0, words * sizeof *out);
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < words; k++)
                out[k] |= live[(size_t)b->succ[e].to * words + k];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j], t;
            int v, d, u = -1, first, p, prev;
            if (!ir_sink_form(f, in, &v) || moved[in->dst] || cidx[v] < 0
                || (out[cidx[v] >> 5] >> (cidx[v] & 31) & 1) || ir_end_reads(f, b, v))
                continue;
            d = in->dst;
            /* v's last reading after it, d's first */
            first = b->nins;
            for (k = j + 1; k < b->nins; k++) {
                if (ir_reads(f, &b->ins[k], v))
                    u = k;
                if (first == b->nins && ir_reads(f, &b->ins[k], d))
                    first = k;
            }
            if (u < 0 || first <= u)
                continue;
            /* the first place after u, up to d's first reading, that
               parts no two instructions the lowering makes one */
            prev = u;
            for (p = u + 1; p <= first; p++) {
                IRIns *x = &b->ins[prev], *y;
                for (k = p; k < b->nins && (b->ins[k].op == IR_NOP || b->ins[k].op == IR_CONST); k++)
                    ;
                y = k < b->nins ? &b->ins[k] : NULL;
                if (y ? !((x->dst && ir_reads(f, y, x->dst) == 1) || (x->op == IR_MUL && y->op == IR_UMULH) || xs_divrem_pair(x, y))
                      : !(x->dst && ir_end_reads(f, b, x->dst)
                          && (b->term == IRT_CBR || (b->term == IRT_BR && f->b[b->succ[0].to].ibr == IRB_DISPATCH))))
                    break;
                if (p < b->nins && b->ins[p].op != IR_NOP && b->ins[p].op != IR_CONST)
                    prev = p;
            }
            if (p > first)
                continue;
            /* in to index p - 1, those between down one */
            t = *in;
            memmove(b->ins + j, b->ins + j + 1, (p - 1 - j) * sizeof *b->ins);
            b->ins[p - 1] = t;
            for (k = j; k < p; k++)
                if (b->ins[k].dst)
                    f->v[b->ins[k].dst].idx = k;
            moved[d] = 1;
            n++;
            j--; /* (the instruction now here) */
        }
    }
    pecc_free(kill);
    pecc_free(out);
    pecc_free(live);
    pecc_free(cidx);
    pecc_free(moved);
    return n;
}

/* the blocks in the order perm (perm[new] = old): edges, predecessors and
   values' blocks follow */
static void ir_permute(IRFunc *f, const int *perm)
{
    int nb = f->nblocks, i, j;
    int *inv = pecc_malloc(nb * sizeof *inv);
    IRBlock *nbk = pecc_malloc(nb * sizeof *nbk);
    for (i = 0; i < nb; i++)
        inv[perm[i]] = i, nbk[i] = f->b[perm[i]];
    for (i = 0; i < nb; i++) {
        IRBlock *b = &nbk[i];
        if (b->term == IRT_BR || b->term == IRT_CBR)
            b->succ[0].to = inv[b->succ[0].to];
        if (b->term == IRT_CBR)
            b->succ[1].to = inv[b->succ[1].to];
        if (b->hint > 0 && b->hint <= nb)
            b->hint = inv[b->hint - 1] + 1;
        for (j = 0; j < b->npred; j++)
            b->pred[j] = inv[b->pred[j]];
    }
    for (i = 0; i < f->nvals; i++)
        if (f->v[i].block >= 0 && f->v[i].block < nb)
            f->v[i].block = inv[f->v[i].block];
    pecc_free(f->b);
    f->b = nbk, f->ablocks = nb;
    pecc_free(inv);
}

/* IR.9: where the cold part of the order perm (perm[new] = old; NULL: the
   blocks' own) begins, in the new numbering: the blocks at the end that
   never ran, when they are at least XS_COLD_INS instructions; 0: none */
#define XS_COLD_INS 8
static int ir_pgo_cold(IRFunc *f, int *perm, const uint64_t *bc)
{
    int nb = f->nblocks, c = nb, i, j, n = 0;
    while (c > 1 && bc[perm ? perm[c - 1] : c - 1] == 0)
        c--;
    /* a computed goto's blocks stay in the function's own section
       (xs_dispatch: the dispatch block, its chain and the labels'
       landings, which are where the labels' addresses go; else the IR
       gives up on the function, QuickJS-ng's JS_CallInternal with the
       opcodes a profile never saw): those that never ran first among
       the blocks that never ran (their order kept), the cold part after
       them; with the blocks' own order, after the last of them */
    if (perm) {
        int *rest = pecc_malloc((nb - c + 1) * sizeof *rest), nr = 0, at = c;
        for (i = c; i < nb; i++)
            if (f->b[perm[i]].ibr)
                perm[at++] = perm[i];
            else
                rest[nr++] = perm[i];
        memcpy(perm + at, rest, nr * sizeof *rest);
        pecc_free(rest);
        c = at;
    } else
        for (i = c; i < nb; i++)
            if (f->b[i].ibr)
                c = i + 1;
    for (i = c; i < nb; i++) {
        IRBlock *b = &f->b[perm ? perm[i] : i];
        for (j = 0; j < b->nins; j++)
            n += b->ins[j].op != IR_NOP;
        n += b->term != IRT_NONE;
    }
    return c < nb && n >= XS_COLD_INS ? c : 0;
}

/* -fopt-check (PECC-RELIABILITY.md CR1): the lowered code
   [func_ind, ind) read again; a spill slot (gran bytes each, below the
   lifted frame) that some instruction reads and none writes is an
   internal error: a value's definition was lost (the browser's crash:
   one slot read 16 times, never written). A memory operand whose
   direction the decoder does not say (VEX, SSE stores, lea: the address
   taken) counts as a write, so the check never errs the other way; code
   the decoder does not know ends the check */
static void xs_check_slots(XLow *W, IRFunc *f, int gran)
{
    int n = W->nslots, lo = W->vbase, i, k;
    unsigned char *rd, *wr, *real;
    XDec d;
    if (n <= 0)
        return;
    rd = pecc_mallocz(n), wr = pecc_mallocz(n), real = pecc_mallocz(n);
    /* the slots that hold a defined value at some time (a slot only
       undefined values were given, an entry register's nobody set, may
       be loaded and never stored: their bits do not matter) */
    {
        /* undefined: made by undef, or a block parameter every edge gives
           an undefined value (xmm registers' entry values nothing set,
           carried around a loop): the largest such set */
        unsigned char *und = pecc_mallocz(f->nvals + 1), *reach = pecc_mallocz(f->nblocks + 1);
        int *stack = pecc_malloc((f->nblocks + 1) * sizeof *stack), sp = 0;
        int b, e, a, changed = 1;
        /* (code nothing reaches never runs: a value it defines, an entry
           register the lifter starts it with, is never there to be stored,
           and its reads do not matter) */
        reach[0] = 1, stack[sp++] = 0;
        while (sp) {
            int bi = stack[--sp], last;
            IRBlock *bb = &f->b[bi];
            for (e = 0; e < (bb->term == IRT_CBR ? 2 : bb->term == IRT_BR ? 1 : 0); e++)
                if (!reach[bb->succ[e].to])
                    reach[bb->succ[e].to] = 1, stack[sp++] = bb->succ[e].to;
            /* (a block that ends in a call the IR takes to never return:
               should the call return after all, the code that follows it is
               run, so the block after it counts as reached; the browser's
               crash was a call wrongly taken so) */
            for (last = bb->nins - 1; last >= 0 && bb->ins[last].op == IR_NOP; last--)
                ;
            if (bb->term == IRT_STOP && last >= 0 && bb->ins[last].op == IR_CALL && bi + 1 < f->nblocks
                && !reach[bi + 1])
                reach[bi + 1] = 1, stack[sp++] = bi + 1;
        }
        pecc_free(stack);
        for (i = 1; i < f->nvals; i++) {
            IRIns *dv = ir_def(f, i);
            int vb = f->v[i].block;
            if ((dv && dv->op == IR_UNDEF) || vb < 0 || vb >= f->nblocks || !reach[vb])
                und[i] = 1;
        }
        for (b = 0; b < f->nblocks; b++)
            for (a = 0; a < f->b[b].nparam; a++)
                und[f->b[b].param[a]] = 1;
        while (changed) {
            changed = 0;
            for (b = 0; b < f->nblocks; b++) {
                IRBlock *bb = &f->b[b];
                if (!reach[b])
                    continue;
                for (e = 0; e < (bb->term == IRT_CBR ? 2 : bb->term == IRT_BR ? 1 : 0); e++) {
                    IREdge *ed = &bb->succ[e];
                    for (a = 0; a < ed->nargs && a < f->b[ed->to].nparam; a++) {
                        int p = f->b[ed->to].param[a], v = ir_res(f, ed->args[a]);
                        if (und[p] && v && !und[v])
                            und[p] = 0, changed = 1;
                    }
                }
            }
        }
        for (i = 1; i < f->nvals; i++) {
            int l = W->loc[i];
            if (l < XL_SLOT || l >= XL_IMM || l - XL_SLOT >= n || f->v[i].replaced)
                continue;
            if (!und[i])
                real[l - XL_SLOT] = 1;
        }
        pecc_free(und), pecc_free(reach);
    }
    d.p = cur_text_section->data + func_ind, d.base = func_ind, d.end = ind, d.pos = 11;
    while (d.pos < ind - func_ind) {
        XIns x;
        XOp *ops[3];
        xd_insn(&d, &x);
        if (x.kind == XI_BAD)
            goto done;
        ops[0] = &x.d, ops[1] = &x.s, ops[2] = &x.s2;
        for (k = 0; k < 3; k++) {
            XOp *o = ops[k];
            int64_t off;
            int s, w;
            if (o->kind != XO_MEM || o->base != XR_RBP || o->index >= 0 || o->rip)
                continue;
            off = -o->disp;
            if (off <= lo || off > lo + (int64_t)gran * n)
                continue;
            s = (int)((off - lo - 1) / gran);
            /* the direction: a destination written (and read by the ALU
               forms), a source read; lea and the forms the decoder does
               not tell apart count as written */
            if (x.kind == XI_LEA || x.kind == XI_VEX || x.kind == XI_MOVQ_XST || x.kind == XI_MOVSF_ST
                || x.kind == XI_XCHG || x.kind == XI_MOVS || x.kind == XI_STOS)
                w = 1;
            else if (x.kind == XI_EVEX) {
                XForm o;
                w = xf_get(&o, x.vrow) && o.dst == 'M';
            } else
                w = k == 0;
            if (w)
                wr[s] = 1;
            if (!w || (k == 0 && x.kind != XI_MOV && x.kind != XI_SETCC && x.kind != XI_POP && x.kind != XI_EVEX))
                rd[s] = 1;
        }
    }
    for (i = 0; i < n; i++)
        if (rd[i] && !wr[i] && real[i])
            pecc_error("internal compiler error: -fopt-check: %s: the spill slot at -%#x(%%rbp) is read and "
                       "never written", funcname, lo + gran * (i + 1));
done:
    pecc_free(rd), pecc_free(wr), pecc_free(real);
}

/* IR.9: the function's cold part (W->cold on, xs_emits' blocks, lowered
   last: from the first's start to ind) moved to .text.unlikely (with
   -ffunction-sections .text.unlikely.NAME), a local function NAME.cold
   there, with an unwinding entry of its own; the jumps between the two
   parts, the same-section references the cold part makes and its
   relocations moved with it. The block fixups done here (all of them);
   the function then ends where the cold part began. 0: nothing to move
   (the fixups not done) */
static int xs_split_cold(XLow *W, const char *name, int rel_start, int dump)
{
    IRFunc *f = W->f;
    Section *ts = cur_text_section, *cs = NULL;
    int at = -1, i, n, off, csym, tsym;
    size_t r0, nr, k;
    char *cname;
    for (i = W->cold; i < f->nblocks && at < 0; i++)
        if (xs_emits(f, i))
            at = W->blk_at[i];
    if (at < 0 || at >= ind)
        return 0;
    n = ind - at;
    if (pecc_state->function_sections)
        cs = own_section(pecc_state, ".text.unlikely", SHT_PROGBITS, SHF_ALLOC | SHF_EXECINSTR, name);
    else {
        for (i = 1; i < pecc_state->nb_sections && !cs; i++)
            if (!strcmp(pecc_state->sections[i]->name, ".text.unlikely"))
                cs = pecc_state->sections[i];
        if (!cs)
            cs = new_section(pecc_state, ".text.unlikely", SHT_PROGBITS, SHF_ALLOC | SHF_EXECINSTR);
    }
    off = (int)section_add(cs, n, 16);
    cname = pecc_malloc(strlen(name) + 6);
    sprintf(cname, "%s.cold", name);
    csym = put_elf_sym(symtab_section, off, n, ELFW(ST_INFO)(STB_LOCAL, STT_FUNC), 0, cs->sh_num, cname);
    pecc_free(cname);
    tsym = put_elf_sym(symtab_section, 0, 0, ELFW(ST_INFO)(STB_LOCAL, STT_SECTION), 0, ts->sh_num, NULL);
    /* the cold part's relocations go with it */
    if (ts->reloc) {
        ElfW_Rel *rel = (ElfW_Rel *)ts->reloc->data;
        r0 = rel_start / sizeof *rel, nr = ts->reloc->data_offset / sizeof *rel;
        for (k = i = r0; k < nr; k++) {
            ElfW_Rel r = rel[k];
            if ((int)r.r_offset >= at && (int)r.r_offset < ind) {
                put_elf_reloca(symtab_section, cs, r.r_offset - at + off, ELFW(R_TYPE)(r.r_info),
                               ELFW(R_SYM)(r.r_info), r.r_addend);
                rel = (ElfW_Rel *)ts->reloc->data;
            } else
                rel[i++] = r;
        }
        ts->reloc->data_offset = (size_t)i * sizeof *rel;
    }
    /* same-section references from the cold part: relocated against the
       section (A: the target less 4 and what follows the field) */
    for (k = 0; k < (size_t)W->nsect; k++) {
        int p = W->sect[k];
        if (p >= at && p < ind)
            put_elf_reloca(symtab_section, cs, p - at + off, R_X86_64_PC32, tsym,
                           (int)read32le(ts->data + p) + p);
    }
    /* the blocks' jumps: within a part as they are, across by relocations */
    for (k = 0; k < (size_t)W->nfix; k++) {
        int s = W->fix[k].at, d = W->blk_at[W->fix[k].block], sc = s >= at, dc = d >= at;
        if (sc == dc)
            xs_fix_put(ts->data, &W->fix[k], d);
        else if (dc) {
            write32le(ts->data + s, 0);
            put_elf_reloca(symtab_section, ts, s, R_X86_64_PC32, csym, d - at - 4);
        } else {
            write32le(ts->data + s, 0);
            put_elf_reloca(symtab_section, cs, s - at + off, R_X86_64_PC32, tsym, d - 4);
        }
    }
    for (k = 0; k < (size_t)W->nsect; k++)
        if (W->sect[k] >= at && W->sect[k] < ind)
            write32le(ts->data + W->sect[k], 0);
    xs_jtab_put(W, at, csym, tsym);
    memcpy(cs->data + off, ts->data + at, n);
    pecc_debug_frame_cold(pecc_state, cs, off, n);
    if (dump)
        fprintf(stderr, "ir: %s: cold part: %d bytes from +0x%x to %s.cold\n", name, n, at - W->base, name);
    ind = at;
    return 1;
}

/* The values of registers no argument arrives in, undefined. pecc's code
   reads a callee-saved register before writing it only to save it for the
   return, which the lowering keeps by itself (W.saved), and an xmm
   register no parameter arrives in never; any other such read is of a C
   variable not set on that path (a register variable, OPTI_REGVARS, that
   a goto passes by: the variables of an interpreter's loop, around its
   dispatch). Kept, such a value lives from the entry through every join
   to its reads: a slot or a register for the whole function, stored at
   its start (QuickJS-ng's JS_CallInternal: rbx, r12-r15 stored twice,
   xmm0 and xmm1 copied to xmm2 and xmm3 at the entry and after calls).
   The inliner treats a callee's the same (xk_inline) */
static void xl_entry_undef(IRFunc *f)
{
    IRBlock *b = &f->b[0];
    int j, nsse = func_var ? 8 : gfunc_nsse;
    for (j = 0; j < b->nins; j++) {
        IRIns *in = &b->ins[j];
        int v = (int)in->imm;
        if (in->op != IR_ENTRY)
            continue;
        /* (preserve_none: parameters in r12-r15, gfunc_pn_mask) */
        if (gfunc_pn && v >= 12 && v <= 15 && (gfunc_pn_mask >> v & 1))
            continue;
        if (v == 3 || (v >= 12 && v <= 15) || (v >= XV_X + nsse && v < XV_X + 16))
            in->op = IR_UNDEF, in->imm = 0;
        else if (v >= XV_X && v < XV_X + 8 && (gfunc_ymm >> (v - XV_X) & 1))
            in->w = gfunc_ymm >> (16 + v - XV_X) & 1 ? 512 : 256; /* (a parameter in a ymm or zmm register: the whole of it) */
    }
}

/* -fopt-irleaf: whether the function, as allocated, needs no frame: it
   calls nothing (no call, no vector loop, which may push rbx), has no
   frame objects, slots or saved registers, never moves the stack pointer
   and never addresses by rbp (a parameter on the stack, the frame's
   address); then no push %rbp, mov %rsp, %rbp and leave, its return
   address at (%rsp) throughout (gcc's leaves under
   -fno-omit-frame-pointer) */
static int xs_noframe(XLow *W, IRFunc *f, int vbase)
{
    int i, j;
    if (vbase || W->nslots || (W->saved & 0xffff) || xa_nspl)
        return 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            if (in->op == IR_NOP)
                continue;
            if (in->op == IR_CALL || in->op == IR_VLOOP || in->op == IR_SPADJ || in->op == IR_SPSET
                || in->m.kind == IRA_FP || in->m.kind == IRA_SP)
                return 0;
        }
    return 1;
}

/* OPTI_IRWRAP: whether the entry block can run before the frame is set
   up (shrink-wrapping, gcc's -fshrink-wrap): it ends in a test whose one
   way only returns (reached by nothing else, its results in caller-saved
   registers or constants) and whose other way is the next block, reached
   by nothing else, which then sets the frame up; the entry block's own
   work plain integer operations on caller-saved registers, no call and
   no frame (no slot, no callee-saved register, no address by rbp or
   rsp). Then W->wrap_s is that next block, W->wrap_r the return */
static int xs_is_saved_reg(int r)
{
    return r == 3 || r == 5 || (r >= 12 && r < 16);
}

static int xs_wrap_ok_loc(XLow *W, int v)
{
    int l, k;
    if (!v)
        return 1;
    for (k = 0; k < W->nwdef; k++)
        if (W->wdef[k] == ir_res(W->f, v))
            return 1; /* (read from the register it came in: xs_wrap) */
    l = W->loc[ir_res(W->f, v)];
    if (l >= XL_IMM)
        return 1;
    return l >= 0 && l < 16 && !xs_is_saved_reg(l) && !(xa_nalt && xa_alt[ir_res(W->f, v)] >= 0);
}

static void xs_wrap(XLow *W)
{
    IRFunc *f = W->f;
    IRBlock *b;
    int j, k, r = -1, s = -1, e = 0, q, scr = 0;
    W->wrap_s = W->wrap_r = W->wrap_e = -1, W->nwdef = 0;
    /* (the entry's test: after the blocks that only go on to the next,
       each reached by nothing else) */
    while (e + 1 < f->nblocks && f->b[e].term == IRT_BR && f->b[e].succ[0].to == e + 1 && f->b[e + 1].npred == 1
           && !f->b[e].succ[0].nargs && !f->b[e].ibr)
        e++;
    b = &f->b[e];
    if (W->noframe || W->pn || b->term != IRT_CBR || b->ibr || f->nblocks < e + 3 || W->disp >= 0)
        return;
    for (k = 0; k < 2; k++) {
        /* (the return: a block that only returns, or one that only jumps to
           one, its edge's moves then the return) */
        int t = b->succ[k].to;
        IRBlock *tb = &f->b[t];
        if (b->succ[k].nargs || tb->npred != 1)
            continue;
        if (ir_only_ret(f, t))
            r = t, s = b->succ[1 - k].to;
        else if (tb->term == IRT_BR && !tb->nparam && ir_only_ret(f, tb->succ[0].to)) {
            int ok = 1;
            for (q = 0; q < tb->nins; q++)
                ok &= tb->ins[q].op == IR_NOP || tb->ins[q].op == IR_CONST;
            for (q = 0; q < tb->succ[0].nargs && ok; q++)
                ok = xs_wrap_ok_loc(W, tb->succ[0].args[q]);
            if (ok)
                r = t, s = b->succ[1 - k].to;
        }
    }
    if (r < 0 || s <= e || f->b[s].npred != 1 || b->succ[0].to == b->succ[1].to
        || f->b[s].nparam || (W->cold && (r >= W->cold || s >= W->cold)) || (W->jof && W->jof[e]))
        return;
    for (k = 0; k < 4; k++) {
        int t = f->b[r].term == IRT_BR ? f->b[r].succ[0].to : r, v = ir_res(f, f->b[t].ret[k]);
        /* (a parameter of the return block: the argument, checked above) */
        if (v && f->v[v].kind == 1 && f->v[v].block == t && t != r)
            continue;
        if (!xs_wrap_ok_loc(W, v))
            return;
    }
    if (!xs_wrap_ok_loc(W, b->cond))
        return;
    for (q = 0; q <= e; q++)
    for (j = 0; j < f->b[q].nins; j++) {
        IRIns *in = &f->b[q].ins[j];
        switch (in->op) {
        case IR_NOP: case IR_LINE:
            continue;
        case IR_CONST: case IR_ENTRY: case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR:
        case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_NEG: case IR_NOT: case IR_SEXT: case IR_ZEXT:
        case IR_ICMP: case IR_SELECT: case IR_LOAD: case IR_STORE: case IR_ADDR:
            break;
        default:
            return;
        }
        if (in->w > 64 || (in->t != IRT_I64 && in->t != IRT_VOID) || in->vol
            || in->m.kind == IRA_FP || in->m.kind == IRA_SP || in->m.kind == IRA_TLS)
            return;
        if (in->op == IR_ENTRY && in->dst && !xs_wrap_ok_loc(W, in->dst)) {
            /* (a value the entry brings in an argument register kept in a
               callee-saved register or a slot: moved there after the
               frame, read where it came in before, when nothing before
               writes that register; rcx and rdx, the lowering's scratch,
               only before plain tests, loads and constants, below) */
            if (W->nwdef == 6 || in->imm > 9 || in->imm == 0 || in->imm == 3 || in->imm == 4 || in->imm == 5
                || (xa_nalt && xa_alt[in->dst] >= 0))
                return;
            if (in->imm == 1 || in->imm == 2)
                scr = 1;
            W->wdef[W->nwdef++] = in->dst;
            continue;
        }
        if (in->dst && !xs_wrap_ok_loc(W, in->dst))
            return;
        if (!xs_wrap_ok_loc(W, in->a) || !xs_wrap_ok_loc(W, in->b) || !xs_wrap_ok_loc(W, in->m.base)
            || !xs_wrap_ok_loc(W, in->m.index))
            return;
    }
    for (k = 0; k < W->nwdef; k++) {
        int v = W->wdef[k], reg = (int)ir_def(f, v)->imm;
        for (q = 0; q <= e; q++)
            for (j = 0; j < f->b[q].nins; j++) {
                IRIns *in = &f->b[q].ins[j];
                int d = in->dst ? ir_res(f, in->dst) : 0;
                if (in->op == IR_NOP || in->op == IR_LINE)
                    continue;
                /* (the test's compare, fused into its jump, writes no register) */
                if (d && d != v && W->loc[d] == reg
                    && !(in->op == IR_ICMP && d == ir_res(f, b->cond) && W->uses && W->uses[d] == 1))
                    return;
                if (scr && in->op != IR_CONST && in->op != IR_ENTRY && in->op != IR_ICMP && in->op != IR_LOAD
                    && in->op != IR_ADDR)
                    return;
            }
    }
    W->wrap_s = s, W->wrap_r = r, W->wrap_e = e;
    /* (until the frame, each read where it came in) */
    for (k = 0; k < W->nwdef; k++)
        W->wdef_loc[k] = W->loc[W->wdef[k]], W->loc[W->wdef[k]] = (int)ir_def(f, W->wdef[k])->imm;
}

/* the registers the function was entered with into their values' places,
   at once: those xs_wrap left for after the frame (late), or the others */
static void xs_entry_moves(XLow *W, int late)
{
    IRFunc *f = W->f;
    XMov *em = pecc_malloc((2 * f->b[0].nins + 1) * sizeof *em);
    int j, k, nem = 0;
    for (j = 0; j < f->b[0].nins; j++) {
        IRIns *in = &f->b[0].ins[j];
        int d = 0;
        if (in->op != IR_ENTRY || !in->dst)
            continue;
        for (k = 0; k < W->nwdef && W->wrap_s >= 0; k++)
            d |= W->wdef[k] == in->dst;
        if (d != late)
            continue;
        em[nem].s = (int)in->imm, em[nem].n = xs_vnar(W, in->dst), em[nem++].d = W->loc[in->dst];
        /* (and its register on the way in: xa_alt_regions) */
        if (xa_nalt && xa_alt[in->dst] >= 0 && xa_alt[in->dst] != in->imm)
            em[nem].s = (int)in->imm, em[nem].n = 0, em[nem++].d = xa_alt[in->dst];
    }
    xs_pmove_n(W, em, nem);
    pecc_free(em);
}

/* the prologue: push %rbp; mov %rsp, %rbp; the frame; the callee-saved
   registers the code writes, kept */
static void xs_prologue(XLow *W)
{
    int k;
    g(0x55), g(0x48), g(0x89), g(0xe5);
    if (W->frame) /* (none: rsp stays 16-aligned after the push, leave restores it) */
        g(0x48), g(0x81), g(0xec), gen_le32(W->frame);
    for (k = 0; k < 16; k++)
        if (W->save_at[k])
            xs_rbp(1, 0x89, 1, k, W->save_at[k]);
}

/* ---- OPTI_IRDISPATCH: a computed goto's own jump (xs_dispatch) ----

   An interpreter's handler ends in goto *table[*pc++]: the opcode's
   load, the table entry's load and the jump. Each such block makes its
   own indirect jump (xs_ijmp), which the processor predicts by its own
   address. Two things more:

   * the table entry read by the jump itself: jmp *(table, index, 8) in
     place of mov (table, index, 8), %r; jmp *%r (xs_disp_load: the
     block's last instruction that makes code is that load, the jump its
     one reader; xs_ijmp_mem);
   * a jump to a small block that ends in a computed goto (two ways of a
     handler that join before the dispatch) is that block's copy, with a
     jump of its own (xs_tail_ok, xs_tail_copy), as gcc's
     -freorder-blocks copies computed gotos (its
     max-goto-duplication-insns 8). */

/* the instructions (that make code) of a block a jump to it may be a copy of */
#define XS_TAIL_MAX 6

/* whether block n is a label's landing that makes no code and only goes
   on (one of several labels on one handler: case A: case B:; its edge may
   move values: xs_land_none) */
static int ir_land_empty(IRFunc *f, int n)
{
    IRBlock *b = &f->b[n];
    int j;
    if (b->ibr != IRB_LANDING || b->term != IRT_BR || b->nparam || f->b[b->succ[0].to].ibr)
        return 0;
    for (j = 0; j < b->nins; j++)
        if (b->ins[j].op != IR_NOP && b->ins[j].op != IR_CONST && b->ins[j].op != IR_UNDEF && b->ins[j].op != IR_LINE)
            return 0;
    return 1;
}

/* OPTI_IRDISPATCH: each such landing right before the block it goes on
   to (both in the hot part: cold, its first block, 0 none), so that every
   label of a handler is the handler's own address (the lowering's next):
   the layout by counts left one of them there and the others a jmp each,
   run at every dispatch of their opcodes (QuickJS-ng's push_0 to push_6,
   call0 to call2, eq, strict_eq: 35 of 270) */
static void ir_land_order(IRFunc *f, int cold)
{
    int nb = f->nblocks, i, j, n = 0, same = 1;
    int *perm = pecc_malloc(nb * sizeof *perm);
    char *mv = pecc_mallocz(nb);
    for (i = 1; i < nb; i++)
        mv[i] = ir_land_empty(f, i) && !(cold && (i >= cold || f->b[i].succ[0].to >= cold));
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (mv[i])
            continue;
        for (j = 0; j < b->npred; j++) {
            int p = b->pred[j];
            if (mv[p] == 1 && f->b[p].succ[0].to == i)
                mv[p] = 2, same &= p == n, perm[n++] = p;
        }
        same &= i == n, perm[n++] = i;
    }
    if (!same && n == nb)
        ir_permute(f, perm);
    pecc_free(perm);
    pecc_free(mv);
}

/* what follows instruction in's code at half-position W->hp (made: its
   result was made there): a value in a register too (xa_alt_regions) into
   its slot, those in caller-saved registers again after a call, and what
   r11 holds for the next (xs_mem) */
static void xs_ins_end(XLow *W, IRIns *in, int made, const int *altc, int naltc)
{
    IRFunc *f = W->f;
    if (xa_nalt && in->dst && in->op != IR_ENTRY && made && xa_alt[in->dst] >= 0
        && xa_alt_s[in->dst] == W->hp && !xa_alt_nost[in->dst]) {
        /* (made in its register: into its slot too; a mov from a
           general register, the flags as they were) */
        int at0 = ind;
        xs_move(W, xa_alt[in->dst], W->loc[in->dst]);
        if (xa_alt[in->dst] < 16 && W->zfat == at0)
            W->zfat = ind;
        if (xa_alt[in->dst] < 16 && W->cfat == at0)
            W->cfat = ind;
        if (xa_alt[in->dst] < 16 && W->ccat == at0)
            W->ccat = ind;
    }
    if (xa_nalt && (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VLOOP)
        && !xs_memv_on(f, in)) {
        /* (a value in a caller-saved register read after the
           call: loaded again from its slot) */
        int q, v;
        for (q = 0; q < naltc; q++)
            if (v = altc[q], xa_alt[v] >= 0 && xa_alt_s[v] < W->hp && W->hp < xa_alt_e[v])
                xs_move(W, W->loc[v], xa_alt[v]);
    }
    /* (what r11 holds for the next: xs_mem) */
    if (W->r11other || in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET
        || in->op == IR_VLOOP || (in->dst && (xs_loc(W, in->dst) == 11
                                              || ir_res(f, in->dst) == W->r11v)))
        W->r11c = 0;
    else if (W->r11load)
        W->r11c = 1, W->r11v = W->r11load;
}

/* the load of block b's computed goto when the jump can read it: b's last
   instruction that makes code, a load of 64 bits whose one reader is the
   edge to the dispatch block, as the target; else NULL */
static IRIns *xs_disp_load(XLow *W, IRBlock *b)
{
    IRFunc *f = W->f;
    IRIns *l;
    int j;
    /* (a label's landing, its handler's code with it, is a block as any) */
    if (!W->ldisp || W->disp < 0 || W->disp_k < 0 || b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN
        || b->term != IRT_BR || b->succ[0].to != W->disp || W->disp_k >= b->succ[0].nargs)
        return NULL;
    for (j = b->nins - 1; j >= 0 && (b->ins[j].op == IR_NOP || b->ins[j].op == IR_CONST); j--)
        ;
    if (j < 0)
        return NULL;
    l = &b->ins[j];
    if (l->op != IR_LOAD || l->w != 64 || l->t != IRT_I64 || l->vol || l->m.kind == IRA_TLS || !l->dst
        || ir_res(f, b->succ[0].args[W->disp_k]) != l->dst || W->uses[l->dst] != 1
        || (W->sfuse && W->sfuse[l->dst]) || (W->mfuse && W->mfuse[l->dst]) || (W->efuse && W->efuse[l->dst]))
        return NULL;
    return l;
}

/* whether the jump of block b can read load l (xs_disp_load), at l's
   half-position: the edge's other moves, made before the jump, write
   neither the address's values nor the registers it is made in (r11 for
   a base not in a register, r10 for such an index: a parameter there
   would be lost, whether its move is one or not) */
static int xs_disp_load_ok(XLow *W, IRBlock *b, IRIns *l)
{
    IREdge *e = &b->succ[0];
    XMov *m = pecc_malloc((e->nargs + 1) * sizeof *m);
    int B = l->m.kind == IRA_VAL ? xs_loc(W, l->m.base) : -2, I = l->m.index ? xs_loc(W, l->m.index) : -2;
    int r11 = l->m.kind == IRA_VAL && !(B >= 0 && B < 16), r10 = l->m.index && !(I >= 0 && I < 16);
    int k, ok = 1;
    xs_edge_list(W, e, m);
    for (k = 0; k < e->nargs && ok; k++) {
        if (k == W->disp_k)
            continue;
        if ((r11 && m[k].d == 11) || (r10 && m[k].d == 10))
            ok = 0;
        if (m[k].s == m[k].d || m[k].s < 0 || m[k].d < 0)
            continue;
        /* (a move may go through r10; one of a cycle through another's place) */
        if (m[k].d == B || m[k].d == I || B == 10 || B == 11 || I == 10 || I == 11)
            ok = 0;
    }
    pecc_free(m);
    return ok;
}

/* block b's computed goto through load l (xs_disp_load_ok; hpl: l's
   half-position, where its address's values are in their places): the
   edge's moves but the target's, then jmp *m */
static void xs_ijmp_mem(XLow *W, IRBlock *b, IRIns *l, int hpl)
{
    IREdge *e = &b->succ[0];
    XMov *m = pecc_malloc((e->nargs + 1) * sizeof *m);
    int hp = W->hp;
    xs_edge_list(W, e, m);
    m[W->disp_k].s = m[W->disp_k].d = -1;
    xs_pmove_n(W, m, e->nargs);
    pecc_free(m);
    W->hp = hpl;
    W->r11c = 0, W->r11other = 0;
    xs_mem(W, l, 0, 0xff, 1, 0, 4, 0, 0);      /* jmp *m */
    W->hp = hp;
    W->uncond_end = ind;
}

/* whether block n is a landing that makes no code at all: ir_land_empty,
   its edge's moves none (at its end's position), no padding before it */
static int xs_land_none(XLow *W, int n, const int *bpos)
{
    IRBlock *b = &W->f->b[n];
    int hp = W->hp, r;
    if (!ir_land_empty(W->f, n) || (W->pad && W->pad[n]))
        return 0;
    W->hp = 2 * (bpos[n] + 2 + 2 * b->nins);
    r = xs_edge_none(W, &b->succ[0]);
    W->hp = hp;
    return r;
}

/* whether a jump to block t is better the copy of what it runs: t, or t
   after up to XS_TAIL_HOPS blocks that only go on (a join's parameters
   moved, then the next join), ends in a computed goto; together at most
   XS_TAIL_MAX instructions that make code, none a call */
#define XS_TAIL_HOPS 4
static int xs_tail_ok(XLow *W, int t)
{
    IRFunc *f = W->f;
    int j, n = 0, hops;
    if (!W->ldisp || W->disp < 0 || W->wrap_s >= 0 || t == W->disp)
        return 0;
    for (hops = 0; hops < XS_TAIL_HOPS && t != W->disp; hops++, t = f->b[t].succ[0].to) {
        IRBlock *b = &f->b[t];
        if (b->ibr || b->term != IRT_BR || (W->jof && W->jof[t]))
            return 0;
        for (j = 0; j < b->nins; j++)
            switch (b->ins[j].op) {
            case IR_NOP: case IR_CONST: case IR_UNDEF: case IR_LINE:
                break;
            case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR: case IR_SHL: case IR_LSHR: case IR_ASHR:
            case IR_NEG: case IR_NOT: case IR_SEXT: case IR_ZEXT: case IR_LOAD: case IR_STORE: case IR_ADDR:
                if (b->ins[j].t == IRT_V || ++n > XS_TAIL_MAX)
                    return 0;
                break;
            default:
                return 0;
            }
    }
    return t == W->disp;
}

/* the code of block t and of those it goes on to, up to their computed
   goto (xs_tail_ok), again, at the end of a block that jumps to t (the
   edge's moves made): each block's instructions at their own
   half-positions (bpos: the blocks' first; the registers the lowering
   uses marked there: need), its edge's moves, the last one's jump */
static void xs_tail_copy(XLow *W, int t, const int *bpos, unsigned char *need, const int *altc, int naltc)
{
    IRFunc *f = W->f;
    int hp = W->hp;
    for (;; t = f->b[t].succ[0].to) {
        IRBlock *b = &f->b[t];
        IRIns *jl = xs_disp_load(W, b);
        int j, k, lp = -1, pos = bpos[t] + 2;
        W->r11c = 0;
        W->zfv = W->cfv = W->ofv = W->ccv = W->cma = 0;
        for (k = 0; xa_nalt && k < b->nparam; k++)
            if (xa_alt[b->param[k]] >= 0)
                xs_move(W, W->loc[b->param[k]], xa_alt[b->param[k]]);
        for (j = 0; j < b->nins; j++, pos += 2) {
            IRIns *in = &b->ins[j];
            int made = 1;
            W->r11other = 0, W->r11load = 0;
            W->hp = 2 * pos;
            if (in == jl && xs_disp_load_ok(W, b, in))
                lp = pos, made = 0;
            else
                xs_ins(W, in);
            xs_ins_end(W, in, made, altc, naltc);
            need[pos / 2] |= W->scr, W->scr = 0;
        }
        W->hp = 2 * pos;
        if (lp >= 0) {
            xs_ijmp_mem(W, b, jl, 2 * lp);
            need[lp / 2] |= W->scr;
        } else
            xs_edge(W, &b->succ[0]);
        need[pos / 2] |= W->scr, W->scr = 0;
        if (b->succ[0].to == W->disp) {
            if (lp < 0)
                xs_ijmp(W);
            break;
        }
    }
    W->hp = hp;
}

/* a jump to block t that ends a block's code (pos: that block's end's
   position): the copy of what t runs where xs_tail_ok, else the jmp */
static void xs_jmp_tail(XLow *W, int t, int pos, const int *bpos, unsigned char *need, const int *altc, int naltc)
{
    if (!xs_tail_ok(W, t)) {
        xs_jmp_block(W, -1, t);
        return;
    }
    need[pos / 2] |= W->scr, W->scr = 0;
    xs_tail_copy(W, t, bpos, need, altc, naltc);
}

/* ir_function's work. heat: IR.9's counts the passes go by (NULL: none);
   made: where, with a profile for this function and no heat, the heat
   its counts give goes, the function then left as it was and 2 returned:
   ir_function runs it again with them */
static int ir_function1(Sym *sym, int rel_start, int dump, IRHeat *heat, IRHeat **made)
{
    XLift L = { 0 };
    XLow W = { 0 };
    XDec d;
    IRFunc *f;
    int i, j, k, ok, len, ains = 0, *leader, *first = NULL, *last = NULL, *order = NULL, retmask = 15;
    int *uses = NULL, redo = 0;
    struct xl_flags *flend = NULL; /* IR.18: each block's flags at its end (lifting) */
    int nlab = ir_nlbls, nijmp = 0, *land = NULL, disp = -1;
    unsigned char *copy;

    len = ind - func_ind;
    if (len < 12 || nocode_wanted) {
        pecc_debug_ir_end(pecc_state);
        return 0;
    }
    copy = pecc_malloc(len);
    memcpy(copy, cur_text_section->data + func_ind, len);
    L.f = f = ir_new();
    xa_irsel = pecc_opt(pecc_state, OPTI_IRSEL);
    xv_ncst = 0, xw_ncst = 0;
    xj_nmade = 0;
    xa_irloops = pecc_opt(pecc_state, OPTI_IRLOOPS);
    xa_irrange = pecc_opt(pecc_state, OPTI_IRRANGE);
    xa_irjoin = pecc_opt(pecc_state, OPTI_IRJOIN);
    xa_irjtab = pecc_opt(pecc_state, OPTI_IRJTAB);
    ir_chain_table = xa_irjtab ? xj_in_table : NULL;
    ir_join_is_oob = xjn_is_oob, ir_join_table = xjn_table;
    xa_irvex = pecc_opt(pecc_state, OPTI_IRVEX) && (vec_isa & ISA_AVX) && !pecc_state->nosse;
    xa_irmemv = pecc_opt(pecc_state, OPTI_IRMEMV) && !pecc_state->nosse;
    xa_irstr = pecc_opt(pecc_state, OPTI_IRSTR);
    ir_split_on = pecc_opt(pecc_state, OPTI_IRSPLIT);
    ir_induct_on = pecc_opt(pecc_state, OPTI_IRINDUCT);
    f->heat = heat;
    if (pecc_opt(pecc_state, OPTI_IRBORROW))
        memcpy(f->borrow, ir_pc_borrow, sizeof f->borrow);
    for (i = 0; i < 16; i++)
        f->borrows |= f->borrow[i] == 1 || f->borrow[i] == 2;
    /* OPTI_IRCALLERS: what its calls give (a static function), and the
       calls this making records (none yet) */
    xc_pend_drop();
    ir_call_want = xc_want, ir_call_put = xc_put;
    ir_ret_get = xc_pass >= 2 && pecc_opt(pecc_state, OPTI_IRRETURNS) ? xc_ret_get : NULL;
    if (xc_pass >= 2 && (sym->type.t & VT_STATIC) && pecc_opt(pecc_state, OPTI_IRCALLERS))
        f->callf = xc_facts(get_tok_str(sym->v, NULL));
    L.base = func_ind, L.end = ind, L.code = copy;
    ir_vars(f, XV_N);
    for (i = 0; i < 16; i++)
        f->var_t[XV_X + i] = IRT_F64;
    xl_rels(&L, rel_start);

    /* the prologue: push %rbp; mov %rsp, %rbp; sub $frame, %rsp */
    if (memcmp(copy, "\x55\x48\x89\xe5\x48\x81\xec", 7)) {
        ir_fail(f, "prologue");
        goto out;
    }
    L.frame = read32le(copy + 7);
    /* IR.22: each object's scope one that ended ok (xl_scope_eff), and so
       each such scope's parent */
    for (i = 0; i < ir_nregions; i++)
        if (ir_regions[i].scope > 0)
            ir_regions[i].scope = xl_scope_eff(ir_regions[i].scope);
    for (i = 1; i < ir_nscopes; i++)
        ir_scope_up[i] = xl_scope_eff(ir_scope_up[i]);
    if (L.frame < 0 || (L.frame & 15)) {
        ir_fail(f, "frame size");
        goto out;
    }
    /* what the return keeps: rax 1, rdx 2, xmm0 4, xmm1 8, by the type */
    retmask = gfunc_retmask(&func_vt);

    /* decode everything after it */
    d.p = copy, d.base = func_ind, d.end = ind, d.pos = 11;
    while (d.pos < len && !f->fail) {
        XIns x;
        int at = d.pos;
        xd_insn(&d, &x);
        if (x.kind == XI_BAD) {
            static char why[80];
            snprintf(why, sizeof why, "an instruction the decoder does not know: %02x %02x %02x %02x",
                     copy[at], at + 1 < len ? copy[at + 1] : 0,
                     at + 2 < len ? copy[at + 2] : 0, at + 3 < len ? copy[at + 3] : 0);
            ir_fail(f, why);
            break;
        }
        IR_GROW(L.ins, L.nins, ains);
        L.ins[L.nins++] = x;
    }
    /* a musttail jump (x86_64-gen.c's gfunc_call: leave, jmp f or jmp
       *%r11) is a call that ends its block (IR_CONV_TAIL) */
    for (i = 0; i < L.nins && !f->fail; i++) {
        XIns *x = &L.ins[i];
        if (x->kind != XI_JMP)
            continue;
        for (j = 0; j < ir_ncalls; j++)
            if (ir_calls[j].sec == cur_text_section && ir_calls[j].end == x->at + x->len
                && (ir_calls[j].conv & IR_CONV_TAIL)) {
                x->kind = XI_CALL, x->tail = 1;
                break;
            }
    }
    if (pecc_state->self_check && !f->fail)
        xl_check_notes(&L);
    /* the VEX instructions that are scalar ones too (xd_vex_scalar): in a
       function with no other VEX vector instruction, the scalar ones */
    if (!f->fail) {
        int nalt = 0, vec = 0;
        for (i = 0; i < L.nins; i++)
            vec |= L.ins[i].kind == XI_EVEX;
        for (i = 0; i < L.nins && !vec; i++)
            if (L.ins[i].kind == XI_VEX && L.ins[i].vcls != XW_MOVD_TO && L.ins[i].vcls != XW_MOVD_FROM
                && L.ins[i].vcls != XW_VZU) {
                XDec d2 = d;
                XIns y;
                d2.pos = L.ins[i].at - d.base;
                xd_vlegacy = 1;
                xd_insn(&d2, &y);
                xd_vlegacy = 0;
                if (y.kind == XI_BAD || y.kind == XI_VEX || y.len != L.ins[i].len)
                    vec = 1;
                else
                    nalt++;
            }
        if (nalt && !vec)
            for (i = 0; i < L.nins; i++)
                if (L.ins[i].kind == XI_VEX && L.ins[i].vcls != XW_MOVD_TO && L.ins[i].vcls != XW_MOVD_FROM
                    && L.ins[i].vcls != XW_VZU) {
                    XDec d2 = d;
                    d2.pos = L.ins[i].at - d.base;
                    xd_vlegacy = 1;
                    xd_insn(&d2, &L.ins[i]);
                    xd_vlegacy = 0;
                }
    }
    /* IR.15: vector instructions: the xmm variables are whole registers */
    xa_x32 = xa_irvex && (vec_isa & ISA_AVX512F) && (vec_isa & ISA_AVX512VL);
    ir_vop_hoist = xa_x32 && xa_irsel ? xk_hoist : NULL;
    for (i = 0; i < L.nins && !f->vmode; i++)
        if (L.ins[i].kind == XI_EVEX || (L.ins[i].kind == XI_VEX && L.ins[i].vcls != XW_MOVD_TO
                                         && L.ins[i].vcls != XW_MOVD_FROM && L.ins[i].vcls != XW_VZU)) {
            if (!xa_irvex) {
                ir_fail(f, "vector instructions (-fopt-irvex off)");
                goto out;
            }
            f->vmode = 1;
            for (j = 0; j < 16; j++)
                f->var_t[XV_X + j] = IRT_V;
            for (j = 0; j < 8; j++)
                f->var_t[XV_K + j] = IRT_K;
        }
    if (f->fail)
        goto out;
    for (i = 0; i < L.nins; i++)
        if (L.ins[i].kind == XI_LEAVE && (i + 1 >= L.nins || (L.ins[i + 1].kind != XI_RET && !L.ins[i + 1].tail))) {
            ir_fail(f, "leave not right before ret");
            goto out;
        }

    /* blocks: block 0 is the entry, with no code of its own (entered once,
       its values are the registers the function was entered with); then
       one where code is jumped to, and after each jump and return */
    leader = pecc_mallocz((len + 1) * sizeof *leader);
    L.blk_of = pecc_malloc((len + 1) * sizeof *L.blk_of);
    for (i = 0; i <= len; i++)
        L.blk_of[i] = -1;
    leader[11] = 1;
    for (i = 0; i < L.nins; i++) {
        XIns *x = &L.ins[i];
        if (x->kind == XI_JMP && x->sub)
            nijmp++; /* a computed goto: to a label whose address is taken */
        else if (x->kind == XI_JMP || x->kind == XI_JCC) {
            if (x->target < func_ind + 11 || x->target >= ind) {
                ir_fail(f, "a jump out of the function");
                break;
            }
            if (x->rel_at && xl_rel_at(&L, x->rel_at)) {
                ir_fail(f, "a jump with a relocation"); /* (goto *&&label) */
                break;
            }
            leader[x->target - func_ind] = 1;
        }
        if ((x->kind == XI_JMP || x->kind == XI_JCC || x->kind == XI_RET || x->tail || xl_noret(x)) && i + 1 < L.nins)
            leader[L.ins[i + 1].at - func_ind] = 1;
    }
    /* computed gotos (xl_dispatch): each label whose address is taken
       begins a block */
    if (!f->fail && (nlab || nijmp) && !(nlab && nijmp))
        ir_fail(f, nlab ? "a label's address without a computed goto" : "a computed goto without a label's address");
    for (k = 0; k < nlab && !f->fail; k++) {
        int o = ir_lbls[k]->jind - func_ind;
        if (o < 11 || o >= len)
            ir_fail(f, "a label's address outside the function");
        else
            leader[o] = 1;
    }
    /* a jump into the middle of an instruction */
    for (i = 0, j = 0; i < len && !f->fail; i++)
        if (leader[i]) {
            while (j < L.nins && L.ins[j].at - func_ind < i)
                j++;
            if (j >= L.nins || L.ins[j].at - func_ind != i)
                ir_fail(f, "a jump into an instruction");
        }
    if (f->fail) {
        pecc_free(leader);
        goto out;
    }
    ir_block(f, func_ind + 11); /* block 0: the entry */
    if (nlab)
        land = pecc_malloc(nlab * sizeof *land);
    for (i = 0; i < len; i++)
        if (leader[i]) {
            /* a label's landing block right before its code (xl_dispatch) */
            for (k = 0; k < nlab; k++)
                if (ir_lbls[k]->jind - func_ind == i) {
                    land[k] = ir_block(f, func_ind + i);
                    f->b[land[k]].ibr = IRB_LANDING, f->b[land[k]].lbl = k;
                }
            L.blk_of[i] = ir_block(f, func_ind + i);
        }
    pecc_free(leader);
    if (nlab) {
        /* the dispatch block and its chain, after every other */
        int at = 0;
        for (i = 0; i < L.nins && !at; i++)
            if (L.ins[i].kind == XI_JMP && L.ins[i].sub)
                at = L.ins[i].at;
        disp = ir_block(f, at);
        f->b[disp].ibr = IRB_DISPATCH;
        for (k = 1; k < nlab; k++) {
            int c = ir_block(f, at);
            f->b[c].ibr = IRB_CHAIN;
        }
    }

    /* each block's first and last instruction, its end and successors */
    first = pecc_malloc(f->nblocks * sizeof *first);
    last = pecc_malloc(f->nblocks * sizeof *last);
    for (i = 0; i < f->nblocks; i++)
        first[i] = last[i] = -1; /* (the entry and xl_dispatch's blocks: no code) */
    {
        int bcur = -1;
        for (i = 0; i < L.nins; i++) {
            int bb = L.blk_of[L.ins[i].at - func_ind];
            if (bb >= 0) {
                bcur = bb;
                first[bb] = i;
            }
            last[bcur] = i;
        }
    }
    f->b[0].term = IRT_BR;
    f->b[0].succ[0].to = 1;
    f->b[0].term_orig = func_ind + 11;
    for (i = 1; i < f->nblocks && !f->fail; i++) {
        IRBlock *b = &f->b[i];
        XIns *x;
        int next;
        if (b->ibr) {
            /* xl_dispatch: a landing goes to its label's code; the chain
               compares the target with label k (the dispatch block's k
               is 0), to k's landing if equal, else to the next; the last
               goes to the last label's landing */
            b->term_orig = b->start;
            if (b->ibr == IRB_LANDING) {
                b->term = IRT_BR;
                b->succ[0].to = xl_blk(&L, ir_lbls[b->lbl]->jind);
            } else {
                k = i - disp;
                b->lbl = k;
                if (k == nlab - 1) {
                    b->term = IRT_BR;
                    b->succ[0].to = land[k];
                } else {
                    b->term = IRT_CBR;
                    b->succ[0].to = land[k];
                    b->succ[1].to = i + 1;
                }
            }
            continue;
        }
        x = &L.ins[last[i]];
        next = last[i] + 1 < L.nins ? L.blk_of[L.ins[last[i] + 1].at - func_ind] : -1;
        b->term_orig = x->at;
        if (x->kind == XI_JMP && x->sub) {
            b->term = IRT_BR;
            b->succ[0].to = disp;
        } else if (x->kind == XI_JMP) {
            b->term = IRT_BR;
            b->succ[0].to = xl_blk(&L, x->target);
        } else if (x->kind == XI_JCC) {
            b->term = IRT_CBR;
            b->succ[0].to = xl_blk(&L, x->target);
            b->succ[1].to = next;
            if (next < 0)
                ir_fail(f, "a conditional jump at the end");
            /* OPTI_IRHINT: the way __builtin_expect made likely */
            for (k = 0; k < ir_nhints; k++)
                if (ir_hints[k].sec == cur_text_section && ir_hints[k].end == x->at + x->len) {
                    b->hint = 1 + (ir_hints[k].taken ? b->succ[0].to : b->succ[1].to);
                    break;
                }
        } else if (x->kind == XI_RET) {
            b->term = IRT_RET;
            b->term_orig = L.ins[last[i] - 1].at; /* the leave */
            if (last[i] == first[i])
                ir_fail(f, "a return without leave");
        } else if (x->kind == XI_CALL && (next < 0 || x->tail || xl_noret(x))) {
            /* the code ends with a call that never returns (pecc puts
               nothing after a noreturn call): nothing after it either;
               one the front says never returns (ir_call_noret) ends its
               block too: what follows it comes from elsewhere */
            b->term = IRT_STOP;
        } else {
            b->term = IRT_BR;
            b->succ[0].to = next;
            if (next < 0)
                ir_fail(f, "code runs off the end");
        }
    }
    if (f->fail)
        goto out;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        if (b->term == IRT_BR)
            ir_add_pred(f, b->succ[0].to, i);
        else if (b->term == IRT_CBR) {
            ir_add_pred(f, b->succ[0].to, i);
            ir_add_pred(f, b->succ[1].to, i);
        }
    }

    /* lift the blocks in address order; a block is sealed once all its
       predecessors are lifted (the entry has none) */
    order = pecc_mallocz(f->nblocks * sizeof *order);
    flend = pecc_mallocz(f->nblocks * sizeof *flend);
    L.fl.kind = XF_NONE, L.fl.lost = "the entry";
    for (i = 0; i < f->nblocks && !f->fail; i++) {
        IRBlock *b = &f->b[i];
        L.bi = i;
        L.sp = 0;
        L.spv = 0;
        L.kset = 0;
        /* the flags and the rdx facts carry into a block entered only from
           the one lifted just before it (pecc's jp, then jne: one ucomis
           read twice); any other block starts without them. IR.18: the
           flags also into a block whose one predecessor was lifted
           earlier, as that block left them (the front's test, jmp to a
           jne another condition shares: a jcc read the flags after a
           jump, and compute_element, try_entries, pseudo_class stayed out
           of the IR); its values are that block's, which dominates */
        if (!(i > 1 && b->npred == 1 && b->pred[0] == i - 1)) {
            if (i > 1 && b->npred == 1 && b->pred[0] > 0 && b->pred[0] < i && flend[b->pred[0]].lost != NULL)
                L.fl = flend[b->pred[0]];
            else
                L.fl.kind = XF_NONE, L.fl.lost = "a block's start";
            L.rdx_sx = L.rdx_zero = 0;
        }
        if (order[i] == b->npred)
            ir_seal(f, i);
        if (first[i] >= 0)
            for (j = first[i]; j <= last[i] && !f->fail; j++) {
                XIns *x = &L.ins[j];
                if (x->kind == XI_JMP || x->kind == XI_JCC || x->kind == XI_RET
                    || x->kind == XI_LEAVE)
                    continue;
                xl_insn(&L, x);
            }
        if (f->fail)
            break;
        flend[i] = L.fl;    /* (the flags it leaves: IR.18's carry above) */
        if (!flend[i].lost)
            flend[i].lost = "-";    /* (lost marks a block lifted) */
        if (L.sp != 0 && b->term != IRT_STOP) {
            ir_fail(f, "the stack moves across blocks");
            break;
        }
        L.orig = b->term_orig;
        if (b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN) {
            if (b->term == IRT_CBR)
                b->cond = xl_dispatch(&L, b->lbl);
        } else if (last[i] >= 0 && L.ins[last[i]].kind == XI_JMP && L.ins[last[i]].sub) {
            /* a computed goto: its target to the dispatch block */
            XIns *x = &L.ins[last[i]];
            if (x->s.kind == XO_REG && (x->s.reg == XR_RSP || x->s.reg == XR_RBP))
                ir_fail(f, "a jump through rsp or rbp");
            else
                xl_wr(&L, XV_IBR, xl_src(&L, x, &x->s, 8));
        } else if (b->term == IRT_CBR)
            b->cond = xl_cond(&L, L.ins[last[i]].cc);
        else if (b->term == IRT_RET) {
            /* the registers the function's type returns in */
            b->nret = 4;
            b->ret = pecc_malloc(4 * sizeof *b->ret);
            b->ret[0] = retmask & 1 ? xl_rd(&L, 0) : 0;
            b->ret[1] = retmask & 2 ? xl_rd(&L, 2) : 0;
            b->ret[2] = retmask & 4 ? xl_rd(&L, XV_X + 0) : 0;
            b->ret[3] = retmask & 8 ? xl_rd(&L, XV_X + 1) : 0;
        }
        b->filled = 1;
        /* successors whose predecessors are now all lifted */
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int s = b->succ[k].to;
            order[s]++;
            if (order[s] == f->b[s].npred && f->b[s].filled && !f->b[s].sealed)
                ir_seal(f, s);
        }
    }
    for (i = 0; i < f->nblocks && !f->fail; i++)
        if (!f->b[i].sealed)
            ir_fail(f, "a block never sealed");
    if (f->fail)
        goto out;
    xl_entry_undef(f);
    if (f->vmode) {
        xv_check(f);
        xv_moves(f);
    }
    xl_vcheck(f, "the lifter");
    ir_verify(f);
    if (f->fail)
        goto out;
    /* IR.2: frame memory reached only by name becomes values (not in a
       variadic function: its register save area is one object the
       prologue gives several regions, read through va_arg's pointer).
       First a small memcpy's load and store, their addresses folded, so
       the objects it copies are reached by name */
    ir_copies(f);
    ir_fold_consts(f); /* (the size a constant, not the lifter's copy of one) */
    if (xa_irmemv && ir_memv(f)) {
        ir_fold_addr(f);
        ir_dce(f);
    }
    ir_atomic_args(f);
    if (ir_small_memcpy(f) + ir_small_memset(f)) {
        ir_fold_addr(f);
        ir_dce(f);
    }
    if (ir_store_widen(f))
        ir_memfwd(f);
    if (!func_var)
        ir_promote(f, ir_regions, ir_nregions, ir_keeps, ir_nkeeps, xl_dead);
    xl_vcheck(f, "ir_promote");
    ir_verify(f);
    if (f->fail)
        goto out;
    /* the lifter's copies, parameters every edge gives one value, values
       nothing reads */
    for (k = 0; k < 4 && xl_passes(f, k); k++)
        ;
    /* IR.5: loops of a few constant rounds unrolled, then the frame (an
       array indexed by the counter may now be values) and the passes */
    if (ir_unroll(f)) {
        int r;
        xl_vcheck(f, "ir_unroll");
        ir_verify(f);
        if (f->fail)
            goto out;
        for (r = 0; r < 2; r++) {
            /* (the passes first: the counter's constants into the
               addresses, then the frame) */
            if (r && !func_var)
                ir_promote(f, ir_regions, ir_nregions, ir_keeps, ir_nkeeps, xl_dead);
            for (k = 0; k < 4 && xl_passes(f, k); k++)
                ;
        }
    }
    /* calls of static functions kept as IR: copied in, then the passes,
       the frame and the passes again (an array passed by address: its
       accesses folded to the frame, its address gone, it may be values) */
    {
        int grown[4] = { 0, 0, 0, 0 }, r;
        for (j = 0; j < 3 && xk_inline(f, grown, &L.frame); j++) {
            xl_vcheck(f, "xk_inline");
            ir_verify(f);
            if (f->fail)
                goto out;
            for (r = 0; r < 2; r++) {
                if (r && !func_var)
                    ir_promote(f, ir_regions, ir_nregions, ir_keeps, ir_nkeeps, xl_dead);
                for (k = 0; k < 4 && xl_passes(f, k); k++)
                    ;
            }
        }
    }
    /* IR.7: loops that can be, vectorized (the last change to the IR) */
    xv_loops(f);
    xl_vcheck(f, "xv_loops");
    /* IR.6: products of a counter strength-reduced in the loops left scalar */
    if (xa_irloops && ir_strength(f)) {
        ir_cse(f);
        ir_dce(f);
    }
    xl_vcheck(f, "ir_strength");
    /* (irsel) the masks of shift counts gone, after every pass that changes
       the IR (ir_shift_unmask) */
    if (xa_irsel && ir_shift_unmask(f)) {
        xl_vcheck(f, "ir_shift_unmask");
        ir_dce(f);
        xl_vcheck(f, "ir_dce");
    }
    if (xa_irsel && xk_late(f))
        xl_vcheck(f, "xk_late");
    ir_verify_ex(f, 1);
    if (f->fail)
        goto out;
    /* the frame without what became values */
    xl_frame_compact(f, &L.frame);
    xl_vcheck(f, "xl_frame_compact");
    /* a sum made before its operand's last reading moved past it (after
       every pass: none moves it back) */
    if (pecc_opt(pecc_state, OPTI_IRSINK) && pecc_opt(pecc_state, OPTI_IRREGS) && ir_sink(f)) {
        xl_vcheck(f, "ir_sink");
        ir_verify_ex(f, 1);
        if (f->fail)
            goto out;
    }

    /* OPTI_IRCALLERS: the calls of static functions as they are written */
    if (xc_pass) {
        xc_record_call = 1;
        ir_call_record(f, NULL);
        /* OPTI_IRRETURNS: what a static function returning a 64-bit
           integer returns (as written: its kept IR, inlined, needs none) */
        if (pecc_opt(pecc_state, OPTI_IRRETURNS) && (sym->type.t & VT_STATIC)
            && (sym->type.ref->type.t & VT_BTYPE) == VT_LLONG) {
            xc_pret_name = pecc_strdup(get_tok_str(sym->v, NULL));
            xc_pret_on = ir_ret_record(f, &xc_pret) ? 1 : 2;
        }
    }

    /* ---- lowering ---- */
    {
        int saved_ind = ind, nsave = 0, tries = 0, nhalf = 0, wpr, npos = 0, P, pgo_done = 0, *altc = NULL, naltc = 0, aaltc = 0, *bpos;
        /* IR.9: this function's part of -fopt-profile=FILE */
        const PfFunc *pgo = pecc_opt_on(pecc_state, OPTI_IRPROFILE) ? pecc_profile_func(pecc_state, get_tok_str(sym->v, NULL))
                                                                     : NULL;
        uint64_t *blk, *occs = NULL;
        unsigned char *need;
        W.f = f;
        W.base = func_ind, W.oldlen = len;
        xa_irregs = pecc_opt(pecc_state, OPTI_IRREGS);
        W.lshort = pecc_opt(pecc_state, OPTI_IRSHORT);
        W.lpad = pecc_opt(pecc_state, OPTI_IRLAYOUT);
        W.lleaf = pecc_opt(pecc_state, OPTI_IRLEAF);
        W.lret = pecc_opt(pecc_state, OPTI_IRRET);
        W.ldisp = pecc_opt(pecc_state, OPTI_IRDISPATCH);
        W.lwrap = pecc_opt(pecc_state, OPTI_IRWRAP);
        W.lay = W.lshort || W.lpad;
        /* (xs_move: whole ymm registers only where a value is wider than
           128 bits) */
        xs_ret_ymm = gfunc_ret_ymm(&func_vt);
        xe_bad = 0;
        xs_v128 = f->vmode && xa_irvex && !xs_ret_ymm;
        xs_zmm = 0;
        for (i = 0; i < f->nblocks && f->vmode && !xs_zmm; i++)
            for (j = 0; j < f->b[i].nins; j++)
                xs_zmm |= f->b[i].ins[j].op != IR_NOP && f->b[i].ins[j].w == 512;
        xs_slot = xs_zmm ? 64 : f->vmode ? 32 : 8;
        for (i = 0; i < f->nblocks && xs_v128; i++)
            for (j = 0; j < f->b[i].nins; j++)
                if (f->b[i].ins[j].w > 128 || f->b[i].ins[j].op == IR_VLOOP)
                    xs_v128 = 0;
        /* OPTI_IRHINT without a profile (and in a profile's first making,
           the code as without one, which its offsets are of): the guesses
           (ir_guess), the ways made unlikely that move values split off
           (ir_hint_split), the entry's test's way on (ir_wrap_split), and
           the blocks in the order the hints and guesses give (OPTI_IRORDER:
           ir_static_counts' chains), before the allocation, which goes by
           them (IRBlock.unlikely: IR.13's calls in cold blocks) */
        if ((!pgo || !heat) && !f->fail && pecc_opt(pecc_state, OPTI_IRHINT)) {
            uint64_t *hbc;
            int *perm;
            if (pecc_opt(pecc_state, OPTI_IRGUESS))
                ir_guess(f);
            ir_hint_split(f);
            if (pecc_opt(pecc_state, OPTI_IRWRAP))
                ir_wrap_split(f);
            hbc = pecc_malloc(f->nblocks * sizeof *hbc);
            perm = ir_hint_order(f, hbc);
            if (pecc_opt(pecc_state, OPTI_IRORDER)) {
                /* (the hints' order only for the counts) */
                uint64_t *sbc = pecc_malloc(f->nblocks * sizeof *sbc), *sec = pecc_malloc(2 * f->nblocks * sizeof *sec);
                int hinted = 0;
                for (i = 0; i < f->nblocks; i++)
                    hinted |= f->b[i].hint > 0;
                ir_static_counts(f, sbc, sec, hbc, hinted);
                pecc_free(perm);
                perm = ir_pgo_order(f, sbc, sec);
                if (!perm) {
                    perm = pecc_malloc(f->nblocks * sizeof *perm);
                    for (i = 0; i < f->nblocks; i++)
                        perm[i] = i;
                }
                memcpy(hbc, sbc, f->nblocks * sizeof *hbc);
                pecc_free(sbc), pecc_free(sec);
            }
            if (perm) {
                W.cold = ir_pgo_cold(f, perm, hbc);
                ir_permute(f, perm);
                ir_verify_ex(f, 1);
                pecc_free(perm);
            }
            pecc_free(hbc);
            if (!pgo)
                pgo_done = 1;   /* (with a profile: this the code as without one, which its offsets are of; laid out by it below) */
        }
        if (!f->fail && ir_nlbls && pecc_opt(pecc_state, OPTI_IRDISPATCH)) {
            ir_land_order(f, W.cold);
            ir_verify_ex(f, 1);
        }
        if (dump)
            ir_print(stderr, f, get_tok_str(sym->v, NULL)); /* (in the order the lowering takes) */
        /* r10, r11, rax, rcx, rdx, xmm0, xmm1 for values too: lowered,
           then where the lowering used one while a value lives in it,
           blocked and allocated again (below; xs_scr) */
        for (i = 0; i < f->nblocks; i++)
            npos += 2 + 2 * f->b[i].nins + 2;
        wpr = (2 * npos + 2 + 63) / 64;
        blk = pecc_mallocz((size_t)XS_NSCR * wpr * sizeof *blk);
        need = pecc_mallocz(npos / 2 + 1);
        bpos = pecc_malloc((f->nblocks + 1) * sizeof *bpos);
    again:
        nsave = 0;
        W.x15 = 0;
        W.loc = xa_alloc(f, &W.nslots, &W.saved, tries < 7 ? blk : NULL, &occs, &nhalf);
        xs_narrow_vals(f);
        W.hp = -1;
        if (dump) {
            /* where each value is: r0-r15, x0-x15, a slot's rbp offset, a constant */
            for (i = 1; i < f->nvals; i++)
                if (W.loc[i] >= 0 && !f->v[i].replaced)
                    fprintf(stderr, "  v%d @ %s%d\n", i, W.loc[i] < 16 ? "r" : XL_ISX(W.loc[i]) ? "x" : XL_ISK(W.loc[i]) ? "k" : W.loc[i] < XL_IMM ? "fp" : "const",
                            W.loc[i] < 16 ? W.loc[i] : XL_ISX(W.loc[i]) ? W.loc[i] - XL_X : XL_ISK(W.loc[i]) ? W.loc[i] - XL_K
                            : W.loc[i] < XL_IMM ? -(L.frame + 8 * (W.loc[i] - XL_SLOT + 1)) : 0);
        }
        W.vbase = L.frame;
        /* the callee-saved registers the code writes: saved by the
           prologue (not by a preserve_none function, which keeps none),
           and around each call of a preserve_none function, which keeps
           none either (pnsave_at) */
        W.pn = gfunc_pn;
        {
            /* (a function that calls a preserve_none one keeps its
               caller's rbx and r12-r15 though its code writes none: the
               callee does) */
            int pncall = 0;
            for (i = 0; i < f->nblocks && !pncall; i++)
                for (j = 0; j < f->b[i].nins; j++)
                    if (f->b[i].ins[j].op == IR_CALL && f->b[i].ins[j].conv == IR_CONV_PN)
                        pncall = 1;
            for (k = 0; k < 16; k++) {
                int used = W.saved >> k & 1 && (k == 3 || k >= 12);
                W.save_at[k] = W.pnsave_at[k] = 0;
                if (!W.pn && (used || (pncall && (k == 3 || k >= 12))))
                    W.save_at[k] = -(W.vbase + xs_slot * W.nslots + 8 * ++nsave);
                if (pncall && used)
                    W.pnsave_at[k] = -(W.vbase + xs_slot * W.nslots + 8 * ++nsave);
            }
        }
        W.frame = (W.vbase + xs_slot * W.nslots + 8 * nsave + 15) & -16;
        W.blk_at = pecc_malloc(f->nblocks * sizeof *W.blk_at);
        W.dead = pecc_mallocz(f->nblocks + 1);
        W.uncond_end = W.fuse_at = -1;
        W.nvl = 0;
        W.cbr_jcc = pecc_malloc(f->nblocks * sizeof *W.cbr_jcc);
        W.cbr_k = pecc_mallocz(f->nblocks);
        for (i = 0; i < f->nblocks; i++)
            W.cbr_jcc[i] = -1;
        W.new_of = pecc_malloc((len + 1) * sizeof *W.new_of);
        for (i = 0; i <= len; i++)
            W.new_of[i] = -1;

        /* the old relocations go: the new code makes its own */
        if (cur_text_section->reloc)
            cur_text_section->reloc->data_offset = rel_start;
        ind = func_ind;
        uses = pecc_mallocz(f->nvals * sizeof *uses);
        ir_count_uses(f, uses);
        W.uses = uses;
        pecc_free(W.sfuse), W.sfuse = NULL;
        pecc_free(W.bmi), W.bmi = NULL;
        if (xa_irsel) {
            /* IR.3: movbe, a load byte-swapped or a byte swap stored */
            W.sfuse = pecc_mallocz(f->nvals + 1);
            W.bmi = pecc_mallocz(f->nvals + 1);
            if (vec_isa & ISA_BMI1) {
                /* blsr, blsmsk, blsi, bzhi (xs_bmi): the and or xor one
                   instruction, its other operand's code none */
                for (i = 0; i < f->nblocks; i++)
                    for (j = 0; j < f->b[i].nins; j++) {
                        int x, n, t, s, kind = xs_bmi(f, &f->b[i].ins[j], uses, &x, &n, &t, &s);
                        if (!kind || W.sfuse[t] || (s && W.sfuse[s]))
                            continue;
                        W.bmi[f->b[i].ins[j].dst] = kind;
                        W.sfuse[t] = 4;
                        if (s)
                            W.sfuse[s] = 4;
                    }
                /* (BMI2) a mul of 64 bits and, next, the umulh of the same
                   operands: one mulx at the mul */
                for (i = 0; i < f->nblocks && (vec_isa & ISA_BMI2); i++)
                    for (j = 0; j < f->b[i].nins; j++) {
                        IRIns *x = &f->b[i].ins[j], *y;
                        int xa, xb;
                        if (x->op != IR_MUL || x->w != 64 || !x->dst || x->t != IRT_I64 || W.bmi[x->dst])
                            continue;
                        y = xs_next_ins(f, i, j);
                        xa = ir_res(f, x->a), xb = ir_res(f, x->b);
                        if (y && y->op == IR_UMULH && y->w == 64 && y->dst && !W.sfuse[y->dst]
                            && ((ir_res(f, y->a) == xa && ir_res(f, y->b) == xb)
                                || (ir_res(f, y->a) == xb && ir_res(f, y->b) == xa)))
                            W.bmi[x->dst] = XB_MULX, W.sfuse[y->dst] = 4;
                    }
            }
            /* a quotient and, next, the remainder of the same operands (or
               the remainder first): one div at the first, both results
               stored there (the second's operands are the first's, still
               live; its place is free or one of theirs, as xs_mulx's) */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *y;
                    if (!x->dst || x->t != IRT_I64 || W.bmi[x->dst] || W.sfuse[x->dst])
                        continue;
                    y = xs_next_ins(f, i, j);
                    if (!y || !xs_divrem_pair(x, y) || !y->dst || y->t != IRT_I64 || W.bmi[y->dst] || W.sfuse[y->dst]
                        || ir_res(f, y->a) != ir_res(f, x->a) || ir_res(f, y->b) != ir_res(f, x->b))
                        continue;
                    W.bmi[x->dst] = XB_DIVREM, W.sfuse[y->dst] = 4;
                }
            /* an add of 32 or 64 bits, next s <u a (a an operand of s =
               a + b), the add's carry (xs_addf, xs_cmp); that read once,
               by an add right after: adc (xs_adc) */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *y, *z;
                    int o, h;
                    if (x->op != IR_ADD || (x->w != 32 && x->w != 64) || !x->dst || x->t != IRT_I64
                        || W.bmi[x->dst] || W.sfuse[x->dst])
                        continue;
                    y = xs_next_ins(f, i, j);
                    if (!y || y->op != IR_ICMP || y->cc != IRC_ULT || y->w != x->w || !y->dst
                        || ir_res(f, y->a) != x->dst || W.sfuse[y->dst] || W.bmi[y->dst]
                        || (ir_res(f, y->b) != ir_res(f, x->a) && ir_res(f, y->b) != ir_res(f, x->b)))
                        continue;
                    W.bmi[x->dst] = XB_ADDF;
                    z = xs_next_ins(f, i, (int)(y - f->b[i].ins));
                    if (xs_adc2_find(f, W.bmi, W.sfuse, uses, i, x, y, z))
                        continue;
                    if (!z || z->op != IR_ADD || (z->w != 32 && z->w != 64) || !z->dst || z->t != IRT_I64
                        || uses[y->dst] != 1 || W.bmi[z->dst] || W.sfuse[z->dst])
                        continue;
                    o = ir_res(f, z->a) == y->dst ? ir_res(f, z->b) : ir_res(f, z->b) == y->dst ? ir_res(f, z->a) : -1;
                    h = o;
                    if (h <= 0 || h == y->dst || f->v[h].t != IRT_I64)
                        continue;
                    W.bmi[z->dst] = XB_ADC, W.sfuse[y->dst] = 4;
                }
            /* a sub of 32 or 64 bits whose operands the next instruction
               compares (its borrow, a's order against b): sub, then no cmp
               (xs_subf); the borrow read once, by (x - y) - c after x - y
               read only there: sbb (xs_adc2) */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *y, *z;
                    if (x->op != IR_SUB || (x->w != 32 && x->w != 64) || !x->dst || x->t != IRT_I64
                        || W.bmi[x->dst] || W.sfuse[x->dst])
                        continue;
                    y = xs_next_ins(f, i, j);
                    if (!y || y->op != IR_ICMP || y->w != x->w || !y->dst || W.sfuse[y->dst] || W.bmi[y->dst]
                        || ir_res(f, y->a) != ir_res(f, x->a) || ir_res(f, y->b) != ir_res(f, x->b))
                        continue;
                    W.bmi[x->dst] = XB_SUBF;
                    z = xs_next_ins(f, i, (int)(y - f->b[i].ins));
                    if (y->cc != IRC_ULT || xs_adc2_find(f, W.bmi, W.sfuse, uses, i, x, y, z))
                        continue;
                    /* h - (a <u b): sbb $0 (xs_adc) */
                    if (z && z->op == IR_SUB && z->w == x->w && z->dst && z->t == IRT_I64 && uses[y->dst] == 1
                        && ir_res(f, z->b) == y->dst && ir_res(f, z->a) != y->dst && !W.bmi[z->dst] && !W.sfuse[z->dst])
                        W.bmi[z->dst] = XB_ADC, W.sfuse[y->dst] = 4;
                }
            /* a 16-bit byte swap loaded or stored (xs_movbe16): the load
               or zext.16, bswap.32, lshr.32 by 16 (and store.16), each the
               next instruction of the one before and read only by it */
            for (i = 0; i < f->nblocks && (vec_isa & ISA_MOVBE); i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *u = x, *v, *st;
                    int64_t k;
                    if (!x->dst || uses[x->dst] != 1 || W.sfuse[x->dst] || W.bmi[x->dst])
                        continue;
                    if ((x->op == IR_LOAD && x->w == 16 && !x->vol && x->t == IRT_I64 && x->m.kind != IRA_TLS
                         && x->m.kind != IRA_NONE) || (x->op == IR_ZEXT && x->w == 16))
                        u = xs_next_ins(f, i, j);
                    if (!u || u->op != IR_BSWAP || u->w != 32 || !u->dst || uses[u->dst] != 1 || W.sfuse[u->dst]
                        || W.bmi[u->dst] || (u != x && ir_res(f, u->a) != x->dst))
                        continue;
                    v = xs_next_ins(f, i, (int)(u - f->b[i].ins));
                    if (!v || v->op != IR_LSHR || v->w != 32 || !v->dst || ir_res(f, v->a) != u->dst
                        || !ir_constv(f, v->b, &k) || k != 16 || W.sfuse[v->dst] || W.bmi[v->dst])
                        continue;
                    if (x->op == IR_LOAD) {
                        W.sfuse[x->dst] = 1, W.sfuse[u->dst] = 4, W.bmi[v->dst] = XB_MOVBE16;
                        continue;
                    }
                    st = xs_next_ins(f, i, (int)(v - f->b[i].ins));
                    if (uses[v->dst] != 1 || !st || st->op != IR_STORE || st->w != 16 || st->vol
                        || ir_res(f, st->a) != v->dst || st->m.kind == IRA_TLS || st->m.kind == IRA_NONE)
                        continue;
                    if (x->op == IR_ZEXT)
                        W.sfuse[x->dst] = 4;
                    W.sfuse[u->dst] = 4, W.sfuse[v->dst] = 6;
                }
            /* an add's or sub's overflow (xs_ovf_shape) right after it,
               its xors and and read only there: add or sub, seto */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j];
                    int s, v[3], k, q, ok = 1;
                    if (!x->dst || W.bmi[x->dst] || W.sfuse[x->dst] || !xs_ovf_shape(f, x, &s, v)
                        || f->v[s].block != i || W.bmi[s] || W.sfuse[s])
                        continue;
                    for (k = 0; k < 3; k++)
                        if (uses[v[k]] != 1 || W.bmi[v[k]] || W.sfuse[v[k]] || f->v[v[k]].block != i)
                            ok = 0;
                    for (q = f->v[s].idx + 1; ok && q < j; q++) {
                        IRIns *y = &f->b[i].ins[q];
                        if (y->op == IR_NOP || y->op == IR_CONST)
                            continue;
                        if (!y->dst || (y->dst != v[0] && y->dst != v[1] && y->dst != v[2]))
                            ok = 0;
                    }
                    if (!ok)
                        continue;
                    W.bmi[s] = ir_def(f, s)->op == IR_ADD ? XB_ADDF : XB_SUBF;
                    for (k = 0; k < 3; k++)
                        W.sfuse[v[k]] = 4;
                    W.bmi[x->dst] = XB_OVF;
                }
            /* a floating select that is a min or a max (xs_fsel); its
               fcmp, read there alone, no code */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j];
                    int t, fo, w, kind = x->dst ? xs_fsel(f, x, &t, &fo, &w) : 0, c;
                    if (!kind || W.bmi[x->dst] || W.sfuse[x->dst])
                        continue;
                    W.bmi[x->dst] = kind;
                    c = ir_res(f, x->a);
                    if (uses[c] == 1 && !W.bmi[c])
                        W.sfuse[c] = 4;
                }
            /* a floating value's bits changed by masks (xs_fbit): the
               tree's values no code, the root's bitcast makes it in xmm */
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j];
                    int nodes[XFB_MAX], nn, k, ok = 1;
                    if (!x->dst || W.bmi[x->dst] || W.sfuse[x->dst] || !xs_fbit(f, x, uses, nodes, &nn))
                        continue;
                    for (k = 0; k < nn; k++)
                        if (W.bmi[nodes[k]] || W.sfuse[nodes[k]])
                            ok = 0;
                    if (!ok)
                        continue;
                    W.bmi[x->dst] = XB_FBIT;
                    for (k = 0; k < nn; k++)
                        W.sfuse[nodes[k]] = 4;
                }
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *u;
                    int q;
                    if (!x->dst || uses[x->dst] != 1 || (x->w != 32 && x->w != 64) || x->t != IRT_I64)
                        continue;
                    if (!(x->op == IR_LOAD && !x->vol && x->m.kind != IRA_TLS) && x->op != IR_BSWAP && !(x->op == IR_NOT || (x->op == IR_XOR && xs_allones(f, x))))
                        continue;
                    for (q = j + 1; q < f->b[i].nins && f->b[i].ins[q].op == IR_NOP; q++)
                        ;
                    if (q == f->b[i].nins)
                        continue;
                    u = &f->b[i].ins[q];
                    if (!(vec_isa & ISA_MOVBE) && !(x->op == IR_NOT || (x->op == IR_XOR && xs_allones(f, x))))
                        continue;
                    if (x->op == IR_LOAD && u->op == IR_BSWAP && u->w == x->w && ir_res(f, u->a) == x->dst)
                        W.sfuse[x->dst] = 1;
                    else if (x->op == IR_BSWAP && !W.sfuse[ir_res(f, x->a)] && u->op == IR_STORE && u->w == x->w && !u->vol
                             && ir_res(f, u->a) == x->dst && u->m.kind != IRA_TLS
                             && ir_res(f, u->m.base) != x->dst && ir_res(f, u->m.index) != x->dst)
                        W.sfuse[x->dst] = 2;
                    else if ((x->op == IR_NOT || (x->op == IR_XOR && xs_allones(f, x))) && (vec_isa & ISA_BMI1) && u->op == IR_AND && u->w == x->w
                             && (ir_res(f, u->a) == x->dst) != (ir_res(f, u->b) == x->dst) && !W.sfuse[x->dst]
                             && !(W.bmi && u->dst && W.bmi[u->dst]))
                        W.sfuse[x->dst] = 3;   /* andn */
                }
        }
        pecc_free(W.mfuse), W.mfuse = NULL;
        pecc_free(W.mop), W.mop = NULL;
        if (xa_irsel)
            xs_mfuse_find(&W, uses);
        pecc_free(W.efuse), W.efuse = NULL;
        if (xa_irsel) {
            /* a load read once, by the next instruction, an extension from
               the load's width: one movsx (movzx, mov) from memory */
            W.efuse = pecc_mallocz(f->nvals + 1);
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j], *u;
                    int q;
                    if (x->op != IR_LOAD || !x->dst || x->vol || x->t != IRT_I64 || uses[x->dst] != 1
                        || (x->w != 8 && x->w != 16 && x->w != 32) || x->m.kind == IRA_TLS
                        || (W.sfuse && W.sfuse[x->dst]) || (W.mfuse && W.mfuse[x->dst]))
                        continue;
                    for (q = j + 1; q < f->b[i].nins && f->b[i].ins[q].op == IR_NOP; q++)
                        ;
                    if (q == f->b[i].nins)
                        continue;
                    u = &f->b[i].ins[q];
                    if ((u->op == IR_SEXT || u->op == IR_ZEXT) && u->w == x->w && u->dst && ir_res(f, u->a) == x->dst)
                        W.efuse[x->dst] = u->op == IR_SEXT ? 2 : 1;
                }
        }
        if (f->vmode) {
            /* IR.15: a vector load read once, by the next instruction (a
               vector one with a memory operand there, of the load's width):
               that instruction reads the memory */
            pecc_free(W.vfuse);
            W.vfuse = pecc_mallocz(f->nvals + 1);
            for (i = 0; i < f->nblocks; i++)
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *ld = &f->b[i].ins[j], *u;
                    int q, cl;
                    if (ld->op != IR_LOAD || (ld->t != IRT_V && ld->t != IRT_F64) || ld->vol || uses[ld->dst] != 1
                        || ld->m.kind == IRA_TLS)
                        continue;
                    for (q = j + 1; q < f->b[i].nins && f->b[i].ins[q].op == IR_NOP; q++)
                        ;
                    if (q == f->b[i].nins)
                        continue;
                    u = &f->b[i].ins[q];
                    cl = (int)(u->imm >> 14 & 31);
                    if (u->op == IR_VOP && (cl == XW_BIN || cl == XW_UN || cl == XW_E) && ir_res(f, u->b) == ld->dst
                        && !xv_regonly((int)(u->imm >> 8 & 3), (int)(u->imm & 255), (int)(u->imm >> 10 & 3))
                        && ir_res(f, u->a) != ld->dst && ir_res(f, u->c) != ld->dst
                        && (cl == XW_E ? xe_memop(f, u, ld) : ld->t == IRT_V ? ld->w == ((u->imm >> 12 & 1) ? 256 : 128)
                            /* (one element: a broadcast's, xl_vex) */
                            : cl == XW_UN && ld->w == xv_bcast1((int)(u->imm >> 8 & 3), (int)(u->imm & 255), (int)(u->imm >> 10 & 3))))
                        W.vfuse[ld->dst] = 1;
                }
        }
        xs_dispatch(&W, uses);
        xs_jtab_find(&W, uses);
        W.noframe = W.lleaf && xs_noframe(&W, f, L.frame);
        W.wrap_s = W.wrap_r = W.wrap_e = -1;
        if (W.lwrap)
            xs_wrap(&W);
        /* the frame and the callee-saved registers the code writes, kept
           (OPTI_IRWRAP: by the block xs_wrap chose instead); then the
           registers the function was entered with into their values'
           places, at once */
        if (W.noframe)
            ;
        else if (W.wrap_s < 0)
            xs_prologue(&W);
        for (i = 0; i < 11; i++)
            W.new_of[i] = func_ind + (W.noframe || W.wrap_s >= 0 ? 0 : W.frame || i < 4 ? i : 4);
        xs_entry_moves(&W, 0);
        W.seluses = pecc_mallocz(f->nvals * sizeof *W.seluses);
        for (i = 0; i < f->nblocks; i++)
            for (j = 0; j < f->b[i].nins; j++) {
                IRIns *ci = xs_sel_icmp(f, &f->b[i].ins[j]);
                if (ci)
                    W.seluses[ci->dst]++;
            }
        /* (no second register for a value no instruction makes: what the
           next reads in place) */
        naltc = 0;
        for (i = 1; xa_nalt && i < f->nvals; i++) {
            if (xa_alt[i] >= 0 && ((W.sfuse && W.sfuse[i]) || (W.efuse && W.efuse[i]) || (W.vfuse && W.vfuse[i]) || W.seluses[i]
                                   || (W.mfuse && W.mfuse[i])))
                xa_alt[i] = -1;
            if (xa_alt[i] >= 0 && xa_alt[i] != 3 && xa_alt[i] < 12) {
                /* (those in caller-saved registers: loaded again after calls) */
                IR_GROW(altc, naltc, aaltc);
                altc[naltc++] = i;
            }
        }
        P = 0, W.scr = 0;
        /* (OPTI_IRDISPATCH: the dispatch block's own jump only where a
           conditional branch goes to it: every other block that goes
           there makes its own) */
        W.disp_own = 1;
        if (W.ldisp && W.disp >= 0)
            for (W.disp_own = 0, k = 0; k < f->b[W.disp].npred; k++)
                W.disp_own |= f->b[f->b[W.disp].pred[k]].term != IRT_BR;
        /* (each block's first position: xs_tail_copy) */
        for (i = 0, k = 0; i < f->nblocks; i++)
            bpos[i] = k, k += 2 + 2 * f->b[i].nins + 2;
        for (i = 0; i < f->nblocks && !f->fail; i++) {
            IRBlock *b = &f->b[i];
            IRIns *fused = NULL, *btx, *bta, *ijl;
            int n0, n1, bt_cc = 0, ijp = -1;
            int next = i + 1, cc = 5, cmk;
            /* the block code falls into: the next that emits any */
            while (next < f->nblocks && (!xs_emits(f, next) || (next == W.disp && !W.disp_own)))
                next++;
            /* (OPTI_IRDISPATCH: through the landings that make no code and
               go on to the block after them, ir_land_order: into that block) */
            if (W.ldisp && next < f->nblocks && xs_land_none(&W, next, bpos)) {
                int t = f->b[next].succ[0].to, n = next;
                while (n < f->nblocks && n != t
                       && (!xs_emits(f, n) || (xs_land_none(&W, n, bpos) && f->b[n].succ[0].to == t)))
                    n++;
                if (n == t)
                    next = t;
            }
            if (W.cold && i < W.cold && next >= W.cold)
                next = f->nblocks;  /* (the cold part goes elsewhere: nothing falls into it) */
            /* IR.11: nothing falls in after a jmp or ret; the padding
               xs_layout chose, before the block's label */
            W.dead[i] = W.uncond_end == ind;
            if (W.pad && W.pad[i])
                xs_nops(W.pad[i]);
            W.fuse_at = -1, W.cur = i;
            W.r11c = 0; /* (a block may be jumped to) */
            W.zfv = W.cfv = W.ofv = W.ccv = 0;  /* (and the flags are not known) */
            /* (but for the comparison of the block that fell in here, when
               no other does and the function has no jump table, whose jumps skip
               blocks) */
            if (!(b->npred == 1 && !b->ibr && !W.njt && W.cmat == ind))
                W.cma = 0;
            W.blk_at[i] = ind;
            if (i == W.wrap_s) {
                xs_prologue(&W); /* (OPTI_IRWRAP: its frame here, xs_wrap) */
                xs_entry_moves(&W, 1);
            }
            P += 2; /* (the block's start: xa_alloc's positions) */
            if (W.jof && W.jof[i] < 0) {
                /* a link of a chain made a jump through a table at its
                   head (xs_jtab_jump): no code */
                P += 2 * b->nins;
                need[P / 2] |= W.scr, W.scr = 0, P += 2;
                continue;
            }
            if (b->ibr == IRB_CHAIN || b->ibr == IRB_DISPATCH) {
                /* xs_dispatch: the chain is one indirect jump, made here
                   and at the end of each block that branches here */
                if (b->ibr == IRB_DISPATCH && W.disp_own)
                    xs_ijmp(&W);
                P += 2 * b->nins;
                need[P / 2] |= W.scr, W.scr = 0, P += 2;
                continue;
            }
            /* its parameters in registers too (xa_alt_regions): from
               their slots, where the edges put them */
            for (k = 0; xa_nalt && k < b->nparam; k++)
                if (xa_alt[b->param[k]] >= 0)
                    xs_move(&W, W.loc[b->param[k]], xa_alt[b->param[k]]);
            /* a comparison only the branch reads, the block's last
               instruction: made at the branch, its flags jumped on */
            if (b->term == IRT_CBR) {
                for (j = b->nins - 1; j >= 0 && b->ins[j].op == IR_NOP; j--)
                    ;
                /* (oeq and une: two jumps, on ZF and on PF; when neither
                   edge moves values: v != v of a NaN test was ucomiss,
                   setne, setp, or, movzbl, test, jne) */
                if (j >= 0 && ((b->ins[j].op == IR_ICMP && b->ins[j].w >= 32)
                               || (b->ins[j].op == IR_FCMP && b->ins[j].cc != IRF_OEQ && b->ins[j].cc != IRF_UNE)
                               || (b->ins[j].op == IR_FCMP && xs_edge_none(&W, &b->succ[0])
                                   && xs_edge_none(&W, &b->succ[1])))
                    && b->ins[j].dst == ir_res(f, b->cond) && uses[b->ins[j].dst] == 1)
                    fused = &b->ins[j];
                if (j >= 0 && xk_flag(&b->ins[j]) && xa_x32 && b->ins[j].dst == ir_res(f, b->cond) && uses[b->ins[j].dst] == 1)
                    fused = &b->ins[j]; /* (kortest) */
            }
            /* IR.19: ((m >> t) & 1) == 0 or != 0, the block's last three
               instructions (ir_cmp_chain's bit test), each read once: bt
               t, m at the shift, the branch on the carry */
            btx = bta = NULL;
            ijl = xs_disp_load(&W, b);
            if (fused && fused->op == IR_ICMP && fused->w == 64 && (fused->cc == IRC_EQ || fused->cc == IRC_NE)
                && !(W.jof && W.jof[i] > 0)) {
                int ja = (int)(fused - b->ins) - 1, jx;
                int64_t z1, o1;
                while (ja >= 0 && b->ins[ja].op == IR_NOP)
                    ja--;
                jx = ja - 1;
                while (jx >= 0 && b->ins[jx].op == IR_NOP)
                    jx--;
                if (jx >= 0 && ir_constv(f, fused->b, &z1) && z1 == 0
                    && b->ins[ja].op == IR_AND && b->ins[ja].w == 64 && b->ins[ja].t == IRT_I64
                    && ir_res(f, fused->a) == b->ins[ja].dst && uses[b->ins[ja].dst] == 1
                    && ir_constv(f, b->ins[ja].b, &o1) && o1 == 1
                    && b->ins[jx].op == IR_LSHR && b->ins[jx].w == 64 && b->ins[jx].t == IRT_I64
                    && ir_res(f, b->ins[ja].a) == b->ins[jx].dst && uses[b->ins[jx].dst] == 1) {
                    btx = &b->ins[jx], bta = &b->ins[ja];
                    bt_cc = fused->cc == IRC_NE ? 0x2 : 0x3; /* (carry: jb; none: jae) */
                }
            }
            for (j = 0; j < b->nins && !f->fail; j++) {
                IRIns *in = &b->ins[j];
                int o = in->orig - func_ind;
                if (o >= 0 && o < len && W.new_of[o] < 0)
                    W.new_of[o] = ind;
                W.r11other = 0, W.r11load = 0;
                W.hp = 2 * P;
                if (in == btx) {
                    /* bt %t, %m (IR.19): the bit's flag for the branch */
                    int tv = ir_res(f, in->b), mv = ir_res(f, in->a);
                    int T = xs_loc(&W, tv), M = xs_loc(&W, mv);
                    if (!(T >= 0 && T < 16)) {
                        xs_scr(&W, 10);
                        xs_ld(&W, tv, 10);
                        T = 10;
                    }
                    if (!(M >= 0 && M < 16)) {
                        xs_scr(&W, 11);
                        xs_ld(&W, mv, 11);
                        W.r11other = 1;
                        M = 11;
                    }
                    xs_rr(0, 0xa30f, 2, 1, T, M);
                } else if (in == ijl && xs_disp_load_ok(&W, b, in))
                    ijp = P;    /* (OPTI_IRDISPATCH: read by the block's jump, xs_ijmp_mem) */
                else if (in != fused && in != bta)
                    xs_ins(&W, in);
                xs_ins_end(&W, in, in != fused && !(in == ijl && ijp >= 0), altc, naltc);
                need[P / 2] |= W.scr, W.scr = 0, P += 2;
            }
            {
                int o = b->term_orig - func_ind;
                if (o >= 0 && o < len && W.new_of[o] < 0)
                    W.new_of[o] = ind;
            }
            W.hp = 2 * P;
            switch (b->term) {
            case IRT_BR:
                if (b->succ[0].to != W.disp
                    && (i == W.wrap_r || (b->succ[0].to != next && xs_ret_dup(&W, b->succ[0].to)))) {
                    /* (OPTI_IRRET, OPTI_IRWRAP: the return here, the
                       results from the edge's arguments) */
                    xs_ret(&W, &f->b[b->succ[0].to], &b->succ[0], i == W.wrap_r);
                    break;
                }
                if (ijp >= 0) {
                    /* (the registers its address is made in: marked where
                       the load was too, the address's values live there) */
                    xs_ijmp_mem(&W, b, ijl, 2 * ijp);
                    need[ijp / 2] |= W.scr;
                    break;
                }
                xs_edge(&W, &b->succ[0]);
                if (b->succ[0].to == W.disp)
                    xs_ijmp(&W); /* (a computed goto: its own jump, xs_dispatch) */
                else if (b->succ[0].to != next)
                    xs_jmp_tail(&W, b->succ[0].to, P, bpos, need, altc, naltc); /* (OPTI_IRDISPATCH: or a small block's copy, its own jump) */
                break;
            case IRT_CBR:
                if (W.jof && W.jof[i] > 0) {
                    xs_jtab_jump(&W, i);
                    break;
                }
                if (fused && fused->op == IR_FCMP && (fused->cc == IRF_OEQ || fused->cc == IRF_UNE)) {
                    /* une: jne T; jp T (unordered: ZF and PF set); oeq: jp
                       F; je T. With T next: jp T; je F, or jp F; jne F */
                    int t0 = b->succ[0].to, t1 = b->succ[1].to, une = fused->cc == IRF_UNE;
                    xs_fcmp(&W, fused);
                    if (t0 == next) {
                        xs_jmp_block(&W, 0xa, une ? t0 : t1);          /* jp */
                        xs_jmp_block(&W, une ? 0x4 : 0x5, t1);         /* je / jne F */
                    } else {
                        if (une) {
                            xs_jmp_block(&W, 0x5, t0);                 /* jne T */
                            xs_jmp_block(&W, 0xa, t0);                 /* jp T */
                        } else {
                            xs_jmp_block(&W, 0xa, t1);                 /* jp F */
                            xs_jmp_block(&W, 0x4, t0);                 /* je T */
                        }
                        if (t1 != next)
                            xs_jmp_tail(&W, t1, P, bpos, need, altc, naltc);
                    }
                    break;
                }
                if (btx) {
                    cc = bt_cc; /* (bt's carry, IR.19) */
                } else if (fused && fused->op == IR_FCMP) {
                    cc = xs_fcmp(&W, fused);
                } else if (fused && W.bmi && W.bmi[fused->dst] == XB_OVF) {
                    int s, v[3];
                    if (!xs_ovf_shape(f, fused, &s, v) || W.ofv != s || W.ofat != ind)
                        ir_fail(f, "lowering: the overflow lost (jo)");
                    cc = fused->cc == IRC_SLT ? 0 : 1;  /* (jo, jno: the add's or sub's flags) */
                } else if (fused && fused->op == IR_VOP) {
                    W.fuse_at = ind;
                    cc = xe_flags(&W, fused);
                } else if (fused) {
                    W.fuse_at = ind;    /* (IR.11: the compare and the jcc fuse) */
                    xs_cmp(&W, fused);
                    cc = xs_icc[fused->cc];
                } else if (W.ccv && ir_res(f, b->cond) == W.ccv && W.ccat == ind) {
                    cc = W.ccx; /* (the flags its setcc read, still there) */
                } else {
                    int C = xs_loc(&W, b->cond);
                    if (C < 0 || C >= 16) {
                        xs_ld(&W, ir_res(f, b->cond), 0);
                        C = 0;
                    }
                    W.fuse_at = ind;
                    xs_rr(0, 0x85, 1, 1, C, C);     /* test %c, %c */
                }
                n0 = xs_edge_none(&W, &b->succ[0]), n1 = xs_edge_none(&W, &b->succ[1]);
                cmk = xa_irsel && W.cma && W.cmat == ind;   /* (the flags are a comparison's, xs_cmp) */
                /* IR.9: where the jcc is and where it goes (the profile's offsets) */
                W.cbr_jcc[i] = ind - func_ind;
                W.cbr_k[i] = n0 && !(n1 && b->succ[0].to == next) ? 0 : 1;
                if (n0 && n1 && b->succ[0].to == next) {
                    xs_jmp_block(&W, cc ^ 1, b->succ[1].to);
                    if (cmk)
                        W.cmat = ind;   /* (a jcc changes no flag) */
                } else if (n0) {
                    xs_jmp_block(&W, cc, b->succ[0].to);
                    if (cmk && n1)
                        W.cmat = ind;
                    if (!n1)
                        xs_edge(&W, &b->succ[1]);
                    if (b->succ[1].to != next)
                        xs_jmp_tail(&W, b->succ[1].to, P, bpos, need, altc, naltc);
                } else if (n1) {
                    xs_jmp_block(&W, cc ^ 1, b->succ[1].to);
                    xs_edge(&W, &b->succ[0]);
                    if (b->succ[0].to != next)
                        xs_jmp_tail(&W, b->succ[0].to, P, bpos, need, altc, naltc);
                } else {
                    int skip;
                    g(0x0f); g(0x80 + (cc ^ 1)); skip = ind; gen_le32(0); /* not taken: over */
                    xs_edge(&W, &b->succ[0]);
                    xs_jmp_tail(&W, b->succ[0].to, P, bpos, need, altc, naltc);
                    write32le(cur_text_section->data + skip, ind - (skip + 4));
                    xs_edge(&W, &b->succ[1]);
                    if (b->succ[1].to != next)
                        xs_jmp_tail(&W, b->succ[1].to, P, bpos, need, altc, naltc);
                }
                break;
            case IRT_STOP:
                break;
            case IRT_RET:
                xs_ret(&W, b, NULL, i == W.wrap_r);
                break;
            default:
                ir_fail(f, "lowering: a block's end");
            }
            need[P / 2] |= W.scr, W.scr = 0, P += 2;
            /* (a landing without code: its label's address is the next
               block's, which a computed goto enters: not dead, IR.11) */
            if (W.ldisp && b->ibr == IRB_LANDING && ind == W.blk_at[i])
                W.uncond_end = -1;
            /* (OPTI_IRWRAP: after the entry's test, every block is reached
               through the frame's: the values xs_wrap moves there in their
               places) */
            if (i == W.wrap_e)
                for (k = 0; k < W.nwdef; k++)
                    W.loc[W.wdef[k]] = W.wdef_loc[k];
        }
        if (xe_bad)
            ir_fail(f, "lowering: xmm16-31 in an instruction without an EVEX form");
        if (!f->fail && tries < 7) {
            /* a scratch register used by the lowering where a value lives
               in it? then every place the lowering used one is blocked
               for it (they mostly stay such places) and the function is
               allocated again: 4 times, then without rax, rcx, rdx, xmm0
               and xmm1 3 times, then without r10 and r11 too */
            int q, r, clash = W.x15 != 0;
            if (W.x15 & 2)
                memset(blk + (size_t)5 * wpr, 0xff, (size_t)wpr * sizeof *blk);
            for (q = 0; 2 * q < npos && !clash; q++)
                for (r = 0; r < XS_NSCR; r++) {
                    int h = 4 * q;
                    /* (a value there: occupied, not by the blocks themselves) */
                    uint64_t *o = occs + (size_t)r * wpr, *bl = blk + (size_t)r * wpr;
                    if ((need[q] >> r & 1) && h + 1 < 64 * wpr
                        && (((o[h >> 6] & ~bl[h >> 6]) >> (h & 63) & 1)
                            || ((o[(h + 1) >> 6] & ~bl[(h + 1) >> 6]) >> ((h + 1) & 63) & 1)))
                        clash = 1;
                }
            if (clash) {
                for (q = 0; 2 * q < npos; q++)
                    for (r = 0; r < XS_NSCR; r++) {
                        int h = 4 * q;
                        uint64_t *bl = blk + (size_t)r * wpr;
                        if (!(need[q] >> r & 1) || h + 1 >= 64 * wpr)
                            continue;
                        bl[h >> 6] |= (uint64_t)1 << (h & 63);
                        bl[(h + 1) >> 6] |= (uint64_t)1 << ((h + 1) & 63);
                    }
                tries++;
                if (tries == 4) {
                    memset(blk + (size_t)2 * wpr, 0xff, (size_t)3 * wpr * sizeof *blk);
                    memset(blk + (size_t)6 * wpr, 0xff, (size_t)2 * wpr * sizeof *blk);  /* (xmm0, xmm1) */
                }
                pecc_free(W.loc), W.loc = NULL;
                pecc_free(W.blk_at), W.blk_at = NULL;
                pecc_free(W.dead), W.dead = NULL;
                pecc_free(W.jshort), W.jshort = NULL;
                pecc_free(W.pad), W.pad = NULL;
                pecc_free(W.vpad), W.vpad = NULL;
                W.laid = W.njshort = W.nvpad = 0;
                pecc_free(W.cbr_jcc), W.cbr_jcc = NULL;
                pecc_free(W.cbr_k), W.cbr_k = NULL;
                pecc_free(W.new_of), W.new_of = NULL;
                pecc_free(uses), uses = NULL;
                pecc_free(W.seluses), W.seluses = NULL;
                pecc_free(occs), occs = NULL;
                W.nfix = W.nsect = 0;
                memset(need, 0, npos / 2 + 1);
                goto again;
            }
        }
        /* IR.11: short jumps and loop heads placed (xs_layout), then the
           same code made again with them */
        if (!f->fail && !W.laid && W.lay) {
            W.laid = 1;
            if (xs_layout(&W, f)) {
                pecc_free(W.loc), W.loc = NULL;
                pecc_free(W.blk_at), W.blk_at = NULL;
                pecc_free(W.dead), W.dead = NULL;
                pecc_free(W.cbr_jcc), W.cbr_jcc = NULL;
                pecc_free(W.cbr_k), W.cbr_k = NULL;
                pecc_free(W.new_of), W.new_of = NULL;
                pecc_free(uses), uses = NULL;
                pecc_free(W.seluses), W.seluses = NULL;
                pecc_free(occs), occs = NULL;
                W.nfix = W.nsect = 0;
                memset(need, 0, npos / 2 + 1);
                goto again;
            }
        }
        /* IR.9: lowered as without a profile; the profile's counts by
           this code's offsets kept by the lifted code's (the heat) and
           the function made again with them: the passes go by it and the
           blocks are laid out by the counts it gives, lowered again */
        if (!f->fail && (pgo || pecc_opt(pecc_state, OPTI_IRHINT)) && !pgo_done) {
            uint64_t *bc = pecc_malloc(f->nblocks * sizeof *bc), *ec = pecc_malloc(2 * f->nblocks * sizeof *ec), tot;
            int *perm = NULL, fits, cold = 0;
            pgo_done = 1;
            if (!pgo) {
                /* OPTI_IRHINT: what __builtin_expect said, as counts */
                perm = ir_hint_order(f, bc);
                cold = perm ? ir_pgo_cold(f, perm, bc) : 0;
                fits = 0, tot = 0;
            } else if (heat) {
                ir_heat_counts(f, bc, ec, &tot);
                fits = 1;
            } else
                fits = ir_pgo_counts(f, &W, pgo, ind - func_ind, bc, ec, &tot);
            if (fits && tot >= PGO_MIN && !heat && made) {
                *made = ir_heat_make(f, &W, pgo, bc, ec, func_ind, len);
                if (dump)
                    fprintf(stderr, "ir: %s: profile: %llu counts by the code as without one; made again by them\n",
                            get_tok_str(sym->v, NULL), (unsigned long long)tot);
                pecc_free(bc), pecc_free(ec);
                pecc_free(blk), pecc_free(need), pecc_free(occs), pecc_free(altc), pecc_free(bpos);
                ind = saved_ind;
                memcpy(cur_text_section->data + func_ind, copy, len);
                xl_rels_back(&L, rel_start);
                redo = 1;
                goto out;
            }
            if (fits && tot >= PGO_MIN) {
                perm = ir_pgo_order(f, bc, ec);
                /* the blocks that never ran, last, to .text.unlikely */
                cold = ir_pgo_cold(f, perm, bc);
                if (!perm && cold) {
                    perm = pecc_malloc(f->nblocks * sizeof *perm);
                    for (i = 0; i < f->nblocks; i++)
                        perm[i] = i;
                }
            } else if (dump)
                fprintf(stderr, "ir: %s: the profile does not fit, or too few counts: as it was\n",
                        get_tok_str(sym->v, NULL));
            if (perm && dump) {
                fprintf(stderr, "ir: %s: profile: %llu counts; blocks (count) in their new order:",
                        get_tok_str(sym->v, NULL), (unsigned long long)tot);
                for (i = 0; i < f->nblocks; i++)
                    fprintf(stderr, " b%d(%llu)", perm[i], (unsigned long long)bc[perm[i]]);
                fprintf(stderr, "\n");
            }
            if (perm && pecc_opt(pecc_state, pgo ? OPTI_IRPROFILE : OPTI_IRHINT)) {
                ir_permute(f, perm);
                if (ir_nlbls && pecc_opt(pecc_state, OPTI_IRDISPATCH))
                    ir_land_order(f, cold);
                ir_verify_ex(f, 1);
                if (!f->fail) {
                    pecc_free(perm), pecc_free(bc), pecc_free(ec);
                    W.cold = cold;
                    tries = 0;
                    memset(blk, 0, (size_t)XS_NSCR * wpr * sizeof *blk);
                    pecc_free(W.loc), W.loc = NULL;
                    pecc_free(W.blk_at), W.blk_at = NULL;
                    pecc_free(W.dead), W.dead = NULL;
                    pecc_free(W.jshort), W.jshort = NULL;
                    pecc_free(W.pad), W.pad = NULL;
                    pecc_free(W.vpad), W.vpad = NULL;
                    W.laid = W.njshort = W.nvpad = 0;
                    pecc_free(W.cbr_jcc), W.cbr_jcc = NULL;
                    pecc_free(W.cbr_k), W.cbr_k = NULL;
                    pecc_free(W.new_of), W.new_of = NULL;
                    pecc_free(uses), uses = NULL;
                    pecc_free(W.seluses), W.seluses = NULL;
                    pecc_free(occs), occs = NULL;
                    W.nfix = W.nsect = 0;
                    memset(need, 0, npos / 2 + 1);
                    goto again;
                }
            }
            pecc_free(perm), pecc_free(bc), pecc_free(ec);
        }
        pecc_free(blk);
        pecc_free(need), pecc_free(altc), pecc_free(bpos);
        pecc_free(occs);
        if (f->fail) {
            /* the old code back */
            ind = saved_ind;
            memcpy(cur_text_section->data + func_ind, copy, len);
            xl_rels_back(&L, rel_start);
            goto out;
        }
        if (dump) {
            /* where each block's code begins in the function (IR.9's
               profiles are by these offsets; a block without code: '-') */
            fprintf(stderr, "ir: %s: blocks at:", get_tok_str(sym->v, NULL));
            for (i = 0; i < f->nblocks; i++)
                if (xs_emits(f, i))
                    fprintf(stderr, " b%d+0x%x", i, W.blk_at[i] - func_ind);
                else
                    fprintf(stderr, " b%d-", i);
            fprintf(stderr, "\n");
        }
        xs_thread_jumps(&W);
        /* IR.11: a rel8 xs_layout predicted wrongly: the code as it was
           (no wrong jump is ever written) */
        for (i = 0; i < W.nfix; i++)
            if (W.fix[i].sz == 1) {
                int r = W.blk_at[W.fix[i].block] - (W.fix[i].at + 1);
                if (r < -128 || r > 127 || (W.cold && (W.fix[i].block >= W.cold)))
                    break;
            }
        if (i < W.nfix) {
            ir_fail(f, "lowering: a short jump out of reach");
            ind = saved_ind;
            memcpy(cur_text_section->data + func_ind, copy, len);
            xl_rels_back(&L, rel_start);
            goto out;
        }
        /* xs_dispatch: the labels' addresses, the landings', in the
           function's own section */
        for (i = 0; i < ir_nlbls && !(W.cold && W.land[i] >= W.cold); i++)
            ;
        if (i < ir_nlbls) {
            ir_fail(f, "lowering: a label's landing in the cold part");
            ind = saved_ind;
            memcpy(cur_text_section->data + func_ind, copy, len);
            xl_rels_back(&L, rel_start);
            goto out;
        }
        for (i = 0; i < ir_nlbls; i++)
            ir_lbls[i]->jind = W.blk_at[W.land[i]];
        ir_noframe = W.noframe; /* (the CFI: its cold part's too) */
        /* (OPTI_IRWRAP: where the frame is set up, the return without it) */
        ir_wrap_pro = ir_wrap_r0 = ir_wrap_r1 = 0;
        if (W.wrap_s >= 0)
            ir_wrap_pro = W.blk_at[W.wrap_s] - func_ind, ir_wrap_r0 = W.blk_at[W.wrap_r] - func_ind,
            ir_wrap_r1 = W.wrap_at + 1 - func_ind;
        if (!(W.cold && xs_split_cold(&W, get_tok_str(sym->v, NULL), rel_start, dump))) {
            for (i = 0; i < W.nfix; i++)
                xs_fix_put(cur_text_section->data, &W.fix[i], W.blk_at[W.fix[i].block]);
            if (W.njt)
                xs_jtab_put(&W, -1, 0, put_elf_sym(symtab_section, 0, 0, ELFW(ST_INFO)(STB_LOCAL, STT_SECTION), 0,
                                                   cur_text_section->sh_num, NULL));
            if (pecc_state->self_check)
                xs_check_slots(&W, f, xs_slot);
        }
        /* an old offset without code of its own maps to the next one's;
           one whose code went to the cold part, to the function's end
           (the cold part has no line rows) */
        W.new_of[len] = ind;
        for (i = len - 1; i >= 0; i--)
            if (W.new_of[i] > ind)
                W.new_of[i] = ind;
            else if (W.new_of[i] < 0)
                W.new_of[i] = W.new_of[i + 1];
        pecc_debug_ir_replay(pecc_state, ir_map_cb, &W);
        ir_rewritten = 1;
    }
out:
    pecc_free(W.land);
    pecc_free(W.vfuse);
    pecc_free(W.sfuse);
    pecc_free(W.bmi);
    xs_jtab_free(&W);
    pecc_free(W.efuse);
    pecc_free(W.mfuse);
    pecc_free(W.mop);
    pecc_free(land);
    pecc_free(W.cbr_jcc);
    pecc_free(W.cbr_k);
    ok = !f->fail && !redo;
    f->heat = NULL; /* (the caller's; a kept function is copied into others) */
    if (!ok && !redo && dump)
        fprintf(stderr, "ir: %s: left as it was: %s\n", get_tok_str(sym->v, NULL), f->why);
    pecc_free(W.blk_at);
    pecc_free(W.dead);
    pecc_free(W.jshort);
    pecc_free(W.pad);
    pecc_free(W.vpad);
    pecc_free(W.vl);
    pecc_free(W.loc);
    pecc_free(W.seluses);
    pecc_free(uses);
    pecc_free(W.fix);
    pecc_free(W.sect);
    pecc_free(W.new_of);
    pecc_free(L.rel);
    pecc_free(L.ins);
    pecc_free(L.blk_of);
    pecc_free(first);
    pecc_free(last);
    pecc_free(order);
    pecc_free(flend);
    pecc_free(copy);
    /* a static function written again is kept for inlining (xk_keep), its
       shifts' counts masked again (ir_shift_remask) */
    if (ok)
        ir_shift_remask(f);
    xv_left_why = ok ? NULL : f->why; /* (a constant or a static buffer: read after the free) */
    if (!(ok && xk_keep(f, sym, dump, L.frame)))
        ir_free(f);
    if (pecc_state->vec_dump) {
        /* (-fopt-vec-dump: a function left as it was keeps no vector loop;
           its line says why, whether or not the vectorizer saw it) */
        if (!redo && ok)
            fwrite(xv_dbuf, 1, xv_dlen, stderr);
        else if (!redo)
            fprintf(stderr, "vec: %s %s left as it was: %s\n",
                    xv_srcname(), get_tok_str(sym->v, NULL), xv_left_why ? xv_left_why : "?");
        xv_dlen = 0;
    }
    if (redo)
        return 2;
    if (!ok)
        pecc_debug_ir_end(pecc_state);
    return ok;
}

ST_FUNC int ir_function(Sym *sym, int rel_start, int dump)
{
    IRHeat *heat = NULL;
    /* (the front's frame objects and kept ranges as the code has them: the
       first making's frame sharing, IR.22, moves them to the frame it
       made, and the profile's second making lifts the code as it was. With
       the moved ones every frame access there lay outside them, so no
       local became a value: QuickJS-ng's JS_CallInternal built with a
       profile kept its locals in 8 KiB of frame, 22 % more instructions) */
    int nreg = ir_nregions, nkeep = ir_nkeeps;
    struct ir_region *reg = nreg ? pecc_malloc(nreg * sizeof *reg) : NULL;
    struct ir_region *keep = nkeep ? pecc_malloc(nkeep * sizeof *keep) : NULL;
    int r;
    if (nreg)
        memcpy(reg, ir_regions, nreg * sizeof *reg);
    if (nkeep)
        memcpy(keep, ir_keeps, nkeep * sizeof *keep);
    r = ir_function1(sym, rel_start, dump, NULL, &heat);
    if (r == 2) {
        if (nreg)
            memcpy(ir_regions, reg, nreg * sizeof *reg);
        if (nkeep)
            memcpy(ir_keeps, keep, nkeep * sizeof *keep);
        ir_nregions = nreg, ir_nkeeps = nkeep;
        r = ir_function1(sym, rel_start, dump, heat, NULL);
        ir_heat_free(heat);
    }
    pecc_free(reg), pecc_free(keep);
    /* (OPTI_IRCALLERS: its calls are those recorded only when the IR
       wrote it; else the code as it was calls, unrecorded) */
    if (r == 1)
        xc_pend_commit();
    else
        xc_pend_drop();
    /* IR.11: a function the IR left as it was (inline asm, intrinsics'
       VEX code, ...) placed at 32 bytes in its own section, so that where
       its loops fall does not move with the functions before it */
    if (!r && pecc_opt(pecc_state, OPTI_IRLAYOUT) && pecc_state->function_sections && ind - func_ind >= 32
        && cur_text_section->sh_addralign < 32)
        cur_text_section->sh_addralign = 32;
    return r;
}
