/* x86-64 code generator for PECC: GCC's vector types */
/* Track pecc/vec: the x86_64 code
   of peccvec.c's vectors, included at the end of x86_64-gen.c.

   Vectors of 8 and 16 bytes live in xmm0-xmm7 (pecc's float registers)
   unless -mgeneral-regs-only: then none does, and peccvec.c keeps them in
   memory and computes element by element with general registers. Every
   memory access is an unaligned move (movdqu, movups, movq): a vector
   lvalue may be anywhere (a packed struct, __m128i_u, a frame slot), and
   SSE's other memory operands must be 16-byte aligned, so the operations
   below are register to register. The baseline is SSE2; SSSE3, SSE4.1 and
   SSE4.2 instructions are used in functions whose target has them
   (vec_isa).

   ABI (System V psABI): a vector of 8 or 16 bytes is of class SSE and
   passed and returned in one xmm register; one of 32 bytes in one ymm
   register in a function whose target has AVX2 (SSE, then SSEUP), else
   in memory (GCC: AVX); one of 64 bytes in memory. */

/* the size of an element type */
static int btype_size_x(int bt)
{
    return bt == VT_BYTE ? 1 : bt == VT_SHORT ? 2 : bt == VT_INT || bt == VT_FLOAT ? 4 : 8;
}

/* 8 and 16 bytes with SSE; 32 in a function whose target has AVX2 (ymm);
   wider ones by halves (peccvec.c) */
ST_FUNC int gen_vec_size_ok(int size)
{
    return !pecc_state->nosse
        && (size == 8 || size == 16 || (size == 32 && (vec_isa & ISA_AVX2)));
}

/* as GCC: 8 and 16 bytes in an xmm register; 32 in a ymm one in a
   function whose target has AVX2 (the caller's for a call), else in
   memory; 64 in memory (a zmm register would be AVX-512F's). GCC takes
   AVX for the ymm register; pecc keeps a 32-byte vector in a register
   only with AVX2 (gen_vec_size_ok), so with AVX alone it is in memory */
ST_FUNC int gen_vec_abi_reg(CType *type)
{
    int a, size = type_size(type, &a);
    return !pecc_state->nosse
        && (size == 8 || size == 16 || (size == 32 && (vec_isa & ISA_AVX2)));
}

static int vg_is_fp(CType *type)
{
    return is_float(type->ref->type.t);
}

static int vg_es(CType *type)
{
    int a;
    return type_size(&type->ref->type, &a);
}

static int vg_bytes(CType *type)
{
    int a;
    return type_size(type, &a);
}

/* The encoding of the instructions of the current operation (vg_mode):
   -1 SSE's; in a function whose target has AVX all are VEX's, 0 of 128
   bits, 1 of 256 (VEX.L) */
static int vg_l = -1;

static void vg_mode(CType *type)
{
    vg_l = (vec_isa & ISA_AVX) ? vg_bytes(type) == 32 : -1;
}

/* a VEX prefix: map 0f, 0f38 or 0f3a; pfx 66, f3, f2 or 0; W; vvvv a
   vector register (-1: none), reg ModRM.reg's register, b REX.B of the
   rm one */
static void vg_vex(int map, int pfx, int w, int vvvv, int reg, int b)
{
    int pp = pfx == 0x66 ? 1 : pfx == 0xf3 ? 2 : pfx == 0xf2 ? 3 : 0;
    int m = map == 0x38 ? 2 : map == 0x3a ? 3 : 1;
    int v = (vvvv < 0 ? 0 : REG_VALUE(vvvv)) ^ 15, r = REX_BASE(reg) ^ 1;
    if (vg_l > 0)
        vec_ymm = 1;
    if (m == 1 && !w && !b) {
        g(0xc5);
        g(r << 7 | v << 3 | vg_l << 2 | pp);
    } else {
        g(0xc4);
        g(r << 7 | 1 << 6 | (b ^ 1) << 5 | m);
        g(w << 7 | v << 3 | vg_l << 2 | pp);
    }
}

/* the operand classes of an instruction on registers, for VEX's vvvv:
   two sources (the destination the first, as SSE has it), one source
   (vvvv unused), a shift by an immediate (vvvv the destination) */
enum { VC_BIN, VC_UN, VC_SHI };

/* an instruction on registers: SSE's [66|f2|f3] [REX] 0f [38|3a] op
   ModRM(reg, rm), or VEX's; w: REX.W/VEX.W (a 64-bit general register) */
static void vx_c(int cls, int pfx, int map, int op, int reg, int rm, int w)
{
    int rex = w << 3 | REX_BASE(reg) << 2 | REX_BASE(rm);
    if (vg_l >= 0) {
        vg_vex(map, pfx, w, cls == VC_BIN ? reg : cls == VC_SHI ? rm : -1, reg, REX_BASE(rm));
    } else {
        if (pfx)
            g(pfx);
        if (rex)
            g(0x40 | rex);
        g(0x0f);
        if (map)
            g(map);
    }
    g(op);
    g(0xc0 | REG_VALUE(reg) << 3 | REG_VALUE(rm));
}

static void vx(int pfx, int map, int op, int reg, int rm)
{
    vx_c(VC_BIN, pfx, map, op, reg, rm, 0);
}

static void vxu(int pfx, int map, int op, int reg, int rm)
{
    vx_c(VC_UN, pfx, map, op, reg, rm, 0);
}

/* the same and an immediate */
static void vxi(int pfx, int map, int op, int reg, int rm, int imm)
{
    vx(pfx, map, op, reg, rm);
    g(imm);
}

static void vxui(int pfx, int map, int op, int reg, int rm, int imm)
{
    vxu(pfx, map, op, reg, rm);
    g(imm);
}

/* shift by an immediate: 66 0f op /n ib */
static void vshi(int op, int n, int r, int imm)
{
    vx_c(VC_SHI, 0x66, 0, op, n, r, 0);
    g(imm);
}

/* movd, movq between a general and a vector register (VEX.L 0) */
static void vmovd(int op, int x, int gr, int w)
{
    int l = vg_l;
    if (vg_l > 0)
        vg_l = 0;
    vx_c(VC_UN, 0x66, 0, op, x, gr, w);
    vg_l = l;
}

#define V_MOVDQA(d, s)  vxu(0x66, 0, 0x6f, d, s)
#define V_PXOR(d, s)    vx(0x66, 0, 0xef, d, s)
#define V_PAND(d, s)    vx(0x66, 0, 0xdb, d, s)
#define V_POR(d, s)     vx(0x66, 0, 0xeb, d, s)
#define V_ONES(d)       vx(0x66, 0, 0x76, d, d)     /* pcmpeqd: all bits */
#define V_PSHUFD(d, s, i) vxui(0x66, 0, 0x70, d, s, i)

/* load(), store() of a vector (SSE): the move between a register and
   memory (gen_modrm's opcode: the bytes from the low one) */
static int vg_mov_opc(CType *type, int st)
{
    int size = vg_bytes(type);
    if (size == 8)
        return st ? 0xd60f66 : 0x7e0ff3;  /* movq */
    if (vg_is_fp(type))
        return st ? 0x110f : 0x100f;      /* movups */
    return st ? 0x7f0ff3 : 0x6f0ff3;      /* movdqu */
}

/* whether load() and store() take the move from vg_mem (VEX): a vector of
   32 bytes, or of 16 in a function whose target has AVX */
static int vg_vexmem(CType *type)
{
    int size = vg_bytes(type);
    return size == 32 || (size == 16 && (vec_isa & ISA_AVX));
}

/* load() (st 0), store() (st 1) of a vector by VEX: vmovdqu or vmovups
   between register r and the lvalue (fr, fc: as load() and store() made
   them); a frame slot directly, any other address through r11 (lea) */
static void vg_mem(int r, int fr, SValue *sv, int fc, int st)
{
    int fp = vg_is_fp(&sv->type), l = vg_l;
    int pfx = fp ? 0 : 0xf3, op = fp ? (st ? 0x11 : 0x10) : (st ? 0x7f : 0x6f);

    vg_l = vg_bytes(&sv->type) == 32;
    if ((fr & (VT_VALMASK | VT_SYM | VT_ADDRX)) == VT_LOCAL) {
#ifdef PECC_REGVARS
        if (RV_IS(fc))
            rv_no_memory();
#endif
        vg_vex(0x0f, pfx, 0, -1, r, 0);
        g(op);
        if (fc == (signed char)fc) {
            g(0x45 | REG_VALUE(r) << 3);
            g(fc);
        } else {
            g(0x85 | REG_VALUE(r) << 3);
            gen_le32(fc);
        }
    } else if (!(fr & VT_ADDRX) && (fr & VT_VALMASK) < 16
               && REG_VALUE(fr) != 4 && REG_VALUE(fr) != 5) {
        /* an address in a register (not rsp, rbp, r12, r13: no SIB, no
           displacement): (%reg) */
        vg_vex(0x0f, pfx, 0, -1, r, REX_BASE(fr & VT_VALMASK));
        g(op);
        g(REG_VALUE(r) << 3 | REG_VALUE(fr));
    } else {
        if (fr & VT_ADDRX)
            gen_modrm_addrx(0x8d, 1, TREG_R11, sv, 0);
        else
            gen_modrm_impl(0x8d, 1, TREG_R11, fr, sv->sym, fc);
        vg_vex(0x0f, pfx, 0, -1, r, 1);
        g(op);
        g(0x03 | REG_VALUE(r) << 3); /* (%r11) */
    }
    vg_l = l;
}

/* load(): a vector register to another; vmovdqa of 256 bits in a function
   whose target has AVX2 (its value may be a ymm one), else movaps */
static void vg_move(int r, int v)
{
    if (vec_isa & ISA_AVX2) {
        int l = vg_l;
        vg_l = 1;
        vxu(0x66, 0, 0x6f, r, v);
        vg_l = l;
    } else {
        orex(0, REG_VALUE(v), REG_VALUE(r), 0x280f); /* movaps (VEX at AVX: sse_vex) */
        o(0xc0 + REG_VALUE(v) + REG_VALUE(r) * 8);
    }
}

/* a scratch vector register for an instruction sequence: none of avoid's
   (a mask of xmm0-7), preferably one no value on the value stack holds
   (else that value is saved); xmm7 and xmm6 first, which pecc gives only to
   arguments */
static int vg_scratch(int *avoid)
{
    static const unsigned char order[8] = { 7, 6, 5, 4, 3, 2, 1, 0 };
    SValue *p;
    int i, r, used;

    for (i = 0; i < 8; i++) {
        r = order[i];
        if (*avoid & (1 << r))
            continue;
        used = 0;
        for (p = vstack_first(); p <= vtop; p++)
            if ((p->r & VT_VALMASK) == TREG_XMM0 + r || p->r2 == TREG_XMM0 + r)
                used = 1;
        if (!used)
            goto found;
    }
    for (i = 0; i < 8; i++) {
        r = order[i];
        if (!(*avoid & (1 << r)))
            break;
    }
    save_reg(TREG_XMM0 + r);
found:
    *avoid |= 1 << r;
    return TREG_XMM0 + r;
}

static int vmask(int r)
{
    return 1 << (r - TREG_XMM0);
}

/* xmm r from 16 bytes of read-only data; in a 256-bit operation both
   halves of ymm r (vbroadcasti128) */
static void vg_const(int r, const unsigned char *bytes)
{
    Section *sec;
    unsigned long off;
    Sym *sym;
    CType t;

    if (nocode_wanted)
        return; /* (no data either: OPTI_REGVARS' pass 1) */
    sec = merge_section(pecc_state, 16, 0); /* OPTI_MERGE */
    off = section_add(sec, 16, 16);
    memcpy(sec->data + off, bytes, 16);
    t.t = VT_INT, t.ref = NULL;
    sym = get_sym_ref(&t, sec, off, 16);
    if (vg_l >= 0) {
        /* vbroadcasti128, vmovdqu */
        vg_vex(vg_l ? 0x38 : 0x0f, vg_l ? 0x66 : 0xf3, 0, -1, r, 0);
        g(vg_l ? 0x5a : 0x6f);
        g(0x05 | REG_VALUE(r) << 3);
        gen_addrpc32(VT_CONST | VT_SYM, sym, 0);
    } else {
        gen_modrm_impl(0x6f0ff3, 0, REG_VALUE(r), VT_CONST | VT_SYM, sym, 0); /* movdqu */
    }
}

/* ymm r from 32 bytes of read-only data (vmovdqu; a 256-bit operation) */
static void vg_const32(int r, const unsigned char *bytes)
{
    Section *sec;
    unsigned long off;
    Sym *sym;
    CType t;

    if (nocode_wanted)
        return;
    sec = merge_section(pecc_state, 32, 0); /* OPTI_MERGE */
    off = section_add(sec, 32, 32);
    memcpy(sec->data + off, bytes, 32);
    t.t = VT_INT, t.ref = NULL;
    sym = get_sym_ref(&t, sec, off, 32);
    vg_vex(0x0f, 0xf3, 0, -1, r, 0);
    g(0x6f);
    g(0x05 | REG_VALUE(r) << 3);
    gen_addrpc32(VT_CONST | VT_SYM, sym, 0);
}

/* xmm r: each element of es bytes the value v */
static void vg_const_splat(int r, int es, uint64_t v)
{
    unsigned char b[16];
    int i;
    for (i = 0; i < 16; i++)
        b[i] = v >> (i % es * 8);
    vg_const(r, b);
}

/* both operands in registers, the left one's the result: its register */
static void vg_regs2(int *r, int *fr)
{
    gv2(RC_FLOAT, RC_FLOAT);
    *r = vtop[-1].r;
    *fr = vtop->r;
}

/* the integer multiply of elements of es bytes: r = r * fr (each low
   half of the product) */
static int vg_mul(int es, int r, int fr)
{
    int avoid = vmask(r) | vmask(fr), t1, t2;

    if (es == 2) {
        vx(0x66, 0, 0xd5, r, fr); /* pmullw */
    } else if (es == 4 && (vec_isa & ISA_SSE41)) {
        vx(0x66, 0x38, 0x40, r, fr); /* pmulld */
    } else if (es == 4) {
        t1 = vg_scratch(&avoid), t2 = vg_scratch(&avoid);
        V_MOVDQA(t1, r);
        V_MOVDQA(t2, fr);
        vx(0x66, 0, 0xf4, r, fr);       /* pmuludq: elements 0 and 2 */
        vshi(0x73, 2, t1, 32);          /* psrlq $32 */
        vshi(0x73, 2, t2, 32);
        vx(0x66, 0, 0xf4, t1, t2);      /* elements 1 and 3 */
        V_PSHUFD(r, r, 0x08);
        V_PSHUFD(t1, t1, 0x08);
        vx(0x66, 0, 0x62, r, t1);       /* punpckldq */
    } else if (es == 1) {
        t1 = vg_scratch(&avoid), t2 = vg_scratch(&avoid);
        V_MOVDQA(t1, r);
        V_MOVDQA(t2, fr);
        vx(0x66, 0, 0xd5, r, fr);       /* even bytes in the low bytes */
        vshi(0x71, 2, t1, 8);           /* psrlw $8 */
        vshi(0x71, 2, t2, 8);
        vx(0x66, 0, 0xd5, t1, t2);
        vshi(0x71, 6, t1, 8);           /* psllw $8: odd bytes */
        V_ONES(t2);
        vshi(0x71, 2, t2, 8);           /* 0x00ff */
        V_PAND(r, t2);
        V_POR(r, t1);
    } else {
        /* 64 bits: lo*lo + ((hi*lo + lo*hi) << 32) */
        t1 = vg_scratch(&avoid), t2 = vg_scratch(&avoid);
        V_MOVDQA(t1, r);
        vshi(0x73, 2, t1, 32);
        vx(0x66, 0, 0xf4, t1, fr);      /* a.hi * b.lo */
        V_MOVDQA(t2, fr);
        vshi(0x73, 2, t2, 32);
        vx(0x66, 0, 0xf4, t2, r);       /* b.hi * a.lo */
        vx(0x66, 0, 0xd4, t1, t2);      /* paddq */
        vshi(0x73, 6, t1, 32);          /* psllq $32 */
        vx(0x66, 0, 0xf4, r, fr);
        vx(0x66, 0, 0xd4, r, t1);
    }
    return 1;
}

ST_FUNC int gen_vec_op(int op, CType *type)
{
    int es = vg_es(type), opc = -1, pfx = 0x66, r, fr;

    if (!vec_in_reg(type))
        return 0;
    vg_mode(type);
    if (vg_is_fp(type)) {
        switch (op) {
        case '+': opc = 0x58; break;
        case '-': opc = 0x5c; break;
        case '*': opc = 0x59; break;
        case '/': opc = 0x5e; break;
        default: return 0;
        }
        if (es == 4)
            pfx = 0;
    } else {
        switch (op) {
        case '+': opc = es == 1 ? 0xfc : es == 2 ? 0xfd : es == 4 ? 0xfe : 0xd4; break;
        case '-': opc = es == 1 ? 0xf8 : es == 2 ? 0xf9 : es == 4 ? 0xfa : 0xfb; break;
        case '&': opc = 0xdb; break;
        case '|': opc = 0xeb; break;
        case '^': opc = 0xef; break;
        case '*':
            vg_regs2(&r, &fr);
            vg_mul(es, r, fr);
            vtop--;
            return 1;
        case TOK_SHL: case TOK_SHR: case TOK_SAR:
            /* by a vector: AVX2's vpsllv, vpsrlv, vpsrav (d, q; no vpsravq) */
            if (!(vec_isa & ISA_AVX2) || es < 4 || (es == 8 && op == TOK_SAR))
                return 0;
            vg_regs2(&r, &fr);
            vx_c(VC_BIN, 0x66, 0x38, op == TOK_SHL ? 0x47 : op == TOK_SHR ? 0x45 : 0x46,
                 r, fr, es == 8);
            vtop--;
            return 1;
        default:
            return 0; /* division: element by element */
        }
    }
    vg_regs2(&r, &fr);
    vx(pfx, 0, opc, r, fr);
    vtop--;
    return 1;
}

/* a vector shifted by an int (vtop): every element by the same count */
ST_FUNC int gen_vec_shift(int op, CType *type)
{
    static const unsigned char opx[3][3] = {
        /* sll, srl, sra by xmm (w, d, q) */
        { 0xf1, 0xf2, 0xf3 }, { 0xd1, 0xd2, 0xd3 }, { 0xe1, 0xe2, 0 } };
    int es = vg_es(type), k, s, r, x, avoid, c, w = es * 8;

    if (!vec_in_reg(type) || vg_is_fp(type))
        return 0;
    vg_mode(type);
    k = op == TOK_SHL ? 0 : op == TOK_SHR ? 1 : 2;
    s = es == 2 ? 0 : es == 4 ? 1 : es == 8 ? 2 : -1;
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
        c = vtop->c.i;
        if (c < 0)
            return 0;
        if (es == 1) {
            /* bytes: the word shift, the bits of the neighbour masked
               off; an arithmetic one as (x ^ 0x80) >> c minus 0x80 >> c */
            int avoid2, t;
            if (c > 8)
                c = 8;
            if (k == 2 && c > 7)
                c = 7; /* (the sign in every bit, as a count of 8 or more) */
            vpop();
            r = gv(RC_FLOAT);
            avoid2 = vmask(r);
            t = vg_scratch(&avoid2);
            if (k == 2) {
                vg_const_splat(t, 1, 0x80);
                V_PXOR(r, t);
            }
            vshi(0x71, k == 0 ? 6 : 2, r, c);
            vg_const_splat(t, 1, k == 0 ? (0xff << c) & 0xff : 0xff >> c);
            V_PAND(r, t);
            if (k == 2) {
                vg_const_splat(t, 1, 0x80 >> c);
                vx(0x66, 0, 0xf8, r, t); /* psubb */
            }
            return 1;
        }
        if (k == 2 && es == 8)
            return 0;
        if (c >= w)
            c = k == 2 ? w - 1 : w;
        vpop();
        r = gv(RC_FLOAT);
        vshi(0x71 + s, k == 0 ? 6 : k == 1 ? 2 : 4, r, c);
        return 1;
    }
    if (s < 0 || !opx[k][s])
        return 0;
    /* the count from a general register: movd, then the shift by xmm */
    gv(RC_INT);
    vswap();
    r = gv(RC_FLOAT);
    vswap();
    avoid = vmask(r);
    x = vg_scratch(&avoid);
    vmovd(0x6e, x, vtop->r, 0);
    vx(0x66, 0, opx[k][s], r, x);
    vtop--;
    return 1;
}

/* r = ~r */
static void vg_not(int r, int *avoid)
{
    int t = vg_scratch(avoid);
    V_ONES(t);
    V_PXOR(r, t);
}

/* r ^= the sign bit of each element (to compare unsigned as signed) */
static void vg_flip(int r, int es, int t)
{
    vg_const_splat(t, es, (uint64_t)1 << (es * 8 - 1));
    V_PXOR(r, t);
}

ST_FUNC int gen_vec_cmp(int op, CType *type)
{
    int es = vg_es(type), r, fr, x, avoid, inv = 0, swap = 0, t;

    if (!vec_in_reg(type))
        return 0;
    vg_mode(type);
    if (vg_is_fp(type)) {
        int pred;
        switch (op) {
        case TOK_EQ: pred = 0; break;
        case TOK_NE: pred = 4; break;
        case TOK_LT: pred = 1; break;
        case TOK_LE: pred = 2; break;
        case TOK_GT: pred = 1, swap = 1; break;
        case TOK_GE: pred = 2, swap = 1; break;
        default: return 0;
        }
        vg_regs2(&r, &fr);
        if (swap)
            x = r, r = fr, fr = x;
        vxi(es == 8 ? 0x66 : 0, 0, 0xc2, r, fr, pred); /* cmpps, cmppd */
        vtop--;
        vtop->r = r;
        return 1;
    }
    switch (op) {
    case TOK_EQ: break;
    case TOK_NE: inv = 1; break;
    case TOK_GT: case TOK_UGT: break;
    case TOK_LT: case TOK_ULT: swap = 1; break;
    case TOK_LE: case TOK_ULE: inv = 1; break;
    case TOK_GE: case TOK_UGE: inv = 1, swap = 1; break;
    default: return 0;
    }
    if (es == 8 && op != TOK_EQ && op != TOK_NE && !(vec_isa & ISA_SSE42))
        return 0;
    vg_regs2(&r, &fr);
    avoid = vmask(r) | vmask(fr);
    if (op == TOK_UGT || op == TOK_ULT || op == TOK_ULE || op == TOK_UGE) {
        t = vg_scratch(&avoid);
        vg_flip(r, es, t);
        vg_flip(fr, es, t);
    }
    if (swap)
        x = r, r = fr, fr = x;
    if (op == TOK_EQ || op == TOK_NE) {
        if (es == 8 && (vec_isa & ISA_SSE41)) {
            vx(0x66, 0x38, 0x29, r, fr);    /* pcmpeqq */
        } else if (es == 8) {
            vx(0x66, 0, 0x76, r, fr);       /* pcmpeqd, then both halves */
            t = vg_scratch(&avoid);
            V_PSHUFD(t, r, 0xb1);
            V_PAND(r, t);
        } else {
            vx(0x66, 0, es == 1 ? 0x74 : es == 2 ? 0x75 : 0x76, r, fr);
        }
    } else if (es == 8) {
        vx(0x66, 0x38, 0x37, r, fr);        /* pcmpgtq */
    } else {
        vx(0x66, 0, es == 1 ? 0x64 : es == 2 ? 0x65 : 0x66, r, fr);
    }
    if (inv)
        vg_not(r, &avoid);
    vtop--;
    vtop->r = r;
    return 1;
}

ST_FUNC int gen_vec_unop(int op, CType *type)
{
    int es = vg_es(type), r, t, avoid;

    if (!vec_in_reg(type))
        return 0;
    vg_mode(type);
    r = gv(RC_FLOAT);
    avoid = vmask(r);
    if (op == '~') {
        vg_not(r, &avoid);
    } else if (vg_is_fp(type)) {
        /* the sign bits flipped (-0.0 for 0.0, as C's minus) */
        t = vg_scratch(&avoid);
        V_ONES(t);
        vshi(es == 4 ? 0x72 : 0x73, 6, t, es * 8 - 1);
        vx(es == 4 ? 0 : 0x66, 0, 0x57, r, t); /* xorps, xorpd */
    } else {
        /* -r = ~r - -1, in place */
        t = vg_scratch(&avoid);
        V_ONES(t);
        V_PXOR(r, t);
        vx(0x66, 0, es == 1 ? 0xf8 : es == 2 ? 0xf9 : es == 4 ? 0xfa : 0xfb, r, t);
    }
    return 1;
}

/* vtop, a scalar of the element type, in each element */
ST_FUNC int gen_vec_splat(CType *type)
{
    int es = vg_es(type), r, x;

    if (!vec_in_reg(type))
        return 0;
    vg_mode(type);
    if (vg_is_fp(type) && (vec_isa & ISA_AVX2) && (es == 4 || vg_l)) {
        r = gv(RC_FLOAT);
        vxu(0x66, 0x38, es == 4 ? 0x18 : 0x19, r, r); /* vbroadcastss, vbroadcastsd */
        vtop->type = *type;
        return 1;
    }
    if (vg_is_fp(type)) {
        r = gv(RC_FLOAT);
        if (es == 4)
            vxi(0, 0, 0xc6, r, r, 0);   /* shufps $0 */
        else
            vx(0x66, 0, 0x14, r, r);    /* unpcklpd */
        vtop->type = *type;
        return 1;
    }
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST && vtop->c.i == 0) {
        x = get_reg(RC_FLOAT);
        V_PXOR(x, x);
        vtop->r = x;
        vtop->type = *type;
        return 1;
    }
    r = gv(RC_INT);
    x = get_reg(RC_FLOAT);
    vmovd(0x6e, x, r, es == 8);         /* movd, movq */
    if (vec_isa & ISA_AVX2) {
        /* vpbroadcastb, w, d, q */
        vxu(0x66, 0x38, es == 1 ? 0x78 : es == 2 ? 0x79 : es == 4 ? 0x58 : 0x59, x, x);
        vtop->r = x;
        vtop->type = *type;
        return 1;
    }
    if (es == 1)
        vx(0x66, 0, 0x60, x, x);        /* punpcklbw */
    if (es <= 2)
        vxui(0xf2, 0, 0x70, x, x, 0);   /* pshuflw $0 */
    if (es == 8)
        vx(0x66, 0, 0x6c, x, x);        /* punpcklqdq */
    else
        V_PSHUFD(x, x, 0);
    vtop->r = x;
    vtop->type = *type;
    return 1;
}

/* vtop[i], vtop a vector in a register: the scalar */
ST_FUNC int gen_vec_extract(int i)
{
    CType t = vtop->type, *et = &t.ref->type;
    int es = vg_es(&t), r, d, avoid, x;

    if (!vec_in_reg(&t) || (vtop->r & VT_LVAL) || (vtop->r & VT_VALMASK) >= VT_CONST)
        return 0;
    r = vtop->r & VT_VALMASK;
    avoid = vmask(r);
    vg_mode(&t);
    if (vg_l > 0) {
        /* of 32 bytes: in the high half, that half (vextracti128); then
           as one of 16 */
        if (i >= 16 / es) {
            x = vg_scratch(&avoid);
            vx_c(VC_UN, 0x66, 0x3a, 0x39, r, x, 0);
            g(1);
            r = x;
            i -= 16 / es;
            if (is_float(et->t) && !i)
                vtop->r = r;
        }
        vg_l = 0;
    }
    if (is_float(et->t)) {
        if (i) {
            x = get_reg(RC_FLOAT); /* (r itself if it saved r: in place) */
            V_PSHUFD(x, r, es == 4 ? i : 0xee);
            vtop->r = x;
        }
        vtop->type = *et;
        return 1;
    }
    d = get_reg(RC_INT);
    if (es >= 4) {
        if (i) {
            x = vg_scratch(&avoid);
            V_PSHUFD(x, r, es == 4 ? i : 0xee);
            r = x;
        }
        vmovd(0x7e, r, d, es == 8);     /* movd, movq to the general register */
    } else {
        vxui(0x66, 0, 0xc5, d, r, es == 2 ? i : i >> 1); /* pextrw */
        if (es == 1 && (i & 1)) {
            orex(0, d, 0, 0xc1);                     /* shr $8 */
            o(0xe8 | REG_VALUE(d));
            g(8);
        }
        /* extended as a load of the type extends it */
        orex1(0, d, d, 0x0f, es == 1 && opt_byte_rex(d));
        o((es == 1 ? 0xb6 : 0xb7) + ((et->t & VT_UNSIGNED) ? 0 : 8));
        o(0xc0 | REG_VALUE(d) << 3 | REG_VALUE(d));
    }
    vtop->r = d;
    vtop->type = *et;
    return 1;
}

ST_FUNC int gen_vec_convert(CType *rt)
{
    CType *st = &vtop->type;
    int ss = vg_bytes(st), rs = vg_bytes(rt), se = vg_es(st), re = vg_es(rt);
    int sf = vg_is_fp(st), rf = vg_is_fp(rt), r;

    if (!vec_in_reg(st) || !vec_in_reg(rt))
        return 0;
    vg_mode(ss > rs ? st : rt);
    if (!sf && !rf && se == re) {
        r = gv(RC_FLOAT);
        vtop->type = *rt;
        return 1;
    }
    /* int32 <-> float, int32 (8 bytes) <-> double */
    if (sf == rf || !((se == 4 && re == 4 && ss == rs)
                      || (se == 4 && re == 8 && ss == 8 && rs == 16)
                      || (se == 8 && re == 4 && ss == 16 && rs == 8)))
        return 0;
    if (!sf && se == 4 && (VEC_ELEM(st)->t & VT_UNSIGNED))
        return 0; /* unsigned to float: element by element */
    if (rf == 0 && (VEC_ELEM(rt)->t & VT_UNSIGNED))
        return 0;
    r = gv(RC_FLOAT);
    if (!sf && se == 4 && re == 4)
        vxu(0, 0, 0x5b, r, r);         /* cvtdq2ps */
    else if (sf && se == 4 && re == 4)
        vxu(0xf3, 0, 0x5b, r, r);      /* cvttps2dq */
    else if (!sf && se == 4 && re == 8)
        vxu(0xf3, 0, 0xe6, r, r);      /* cvtdq2pd */
    else if (sf && se == 8 && re == 4)
        vxu(0x66, 0, 0xe6, r, r);      /* cvttpd2dq */
    vtop->type = *rt;
    return 1;
}

/* the immediate of pshufd for these four indexes (each 0-3, -1 any) */
static int vg_imm4(int *idx, int base)
{
    int i, imm = 0;
    for (i = 0; i < 4; i++)
        imm |= ((idx[i] < 0 ? i : idx[i] - base) & 3) << (2 * i);
    return imm;
}

/* idx[0..k) all from a (0..n-1) or b (n..2n-1), -1 any: 1 a, 2 b, 3 both */
static int vg_sources(int *idx, int k, int n)
{
    int i, m = 0;
    for (i = 0; i < k; i++)
        if (idx[i] >= 0)
            m |= idx[i] < n ? 1 : 2;
    return m;
}

/* idx[i] is pat[i] or -1 for each i, with b's indexes as given */
static int vg_match(int *idx, const int *pat, int k)
{
    int i;
    for (i = 0; i < k; i++)
        if (idx[i] >= 0 && idx[i] != pat[i])
            return 0;
    return 1;
}

enum { SH_NONE, SH_RETYPE, SH_HIGH, SH_PSHUFD, SH_PSHUFLHW, SH_PSHUFB1,
       SH_JOIN, SH_UNPCK, SH_SHUFPS, SH_PSHUFB2, SH_BLEND, SH_VPERMQ, SH_VPERMD };

ST_FUNC int gen_vec_shuffle(CType *vt, CType *rt, int *idx0)
{
    int n = VEC_COUNT(vt), k = VEC_COUNT(rt), es = vg_es(vt);
    int vs = vg_bytes(vt), rs = vg_bytes(rt), src, r, fr, x, i, avoid;
    int idx[16], pat[16], i4[4], kind = SH_NONE, swap = 0, opc = 0, imm = 0;
    int lo, hi, bswap = 0;
    unsigned char m[16], m2[16], m32[32];

    if (!vec_in_reg(vt) || !vec_in_reg(rt) || k > 16)
        return 0;
    vg_mode(vs > rs ? vt : rt);
    memcpy(idx, idx0, k * sizeof *idx);
    src = vg_sources(idx, k, n);
    if (src == 2) {
        /* b's only: as if from a, the operands swapped */
        for (i = 0; i < k; i++)
            idx[i] = idx[i] < 0 ? -1 : idx[i] - n;
        swap = 1;
        src = 1;
    }
    for (i = 0; i < k; i++)
        pat[i] = i;
    if (vs == rs && src == 3 && es >= 2 && (vs == 16 || (vec_isa & ISA_AVX2))) {
        /* each element its own place's of a or b: a blend, vpblendd of
           dwords (AVX2), pblendw of words (SSE4.1) */
        int ok = 1, u = es >= 4 && (vec_isa & ISA_AVX2) ? 4 : 2;
        for (i = 0; i < k; i++)
            if (idx[i] >= 0 && idx[i] != i && idx[i] != n + i)
                ok = 0;
        if (ok && (u == 4 || (vs == 16 && (vec_isa & ISA_SSE41)))) {
            for (i = 0; i < k; i++)
                if (idx[i] >= n)
                    imm |= ((1 << es / u) - 1) << (i * es / u);
            kind = SH_BLEND, opc = u == 4 ? 0x02 : 0x0e;
        }
    } else if (vs == 32 && rs == 32 && src <= 1 && es >= 4 && (vec_isa & ISA_AVX2)) {
        /* one 256-bit vector's elements: vpermq or vpermpd of 8-byte ones,
           vpshufd of 4-byte ones that keep to their 128-bit half (the
           same in each), else vpermd or vpermps by a constant */
        if (es == 8) {
            kind = SH_VPERMQ, imm = vg_imm4(idx, 0), opc = vg_is_fp(vt) ? 0x01 : 0x00;
        } else {
            int ok = 1;
            for (i = 0; i < 4; i++) {
                int a = idx[i], b = idx[i + 4];
                if ((a >= 4) || (b >= 0 && b < 4) || (a >= 0 && b >= 0 && b - 4 != a))
                    ok = 0;
                i4[i] = a >= 0 ? a : b >= 0 ? b - 4 : -1;
            }
            if (ok) {
                kind = SH_PSHUFD, imm = vg_imm4(i4, 0);
            } else {
                for (i = 0; i < 32; i++)
                    m32[i] = i % 4 ? 0 : idx[i / 4] < 0 ? i / 4 : idx[i / 4];
                kind = SH_VPERMD, opc = vg_is_fp(vt) ? 0x16 : 0x36;
            }
        }
    }
    if (kind)
        ;
    else if (vs == 8 && rs == 16 && k == 2 * n) {
        if (vg_match(idx, pat, k))
            kind = SH_JOIN;                 /* two halves joined */
    } else if (vs != 16) {
        ;
    } else if (src <= 1 && rs == 8) {
        if (vg_match(idx, pat, k))
            kind = SH_RETYPE;               /* the low half */
        for (i = 0; i < k; i++)
            pat[i] = i + k;
        if (vg_match(idx, pat, k))
            kind = SH_HIGH;                 /* the high half */
    } else if (src <= 1 && rs == 16) {
        if (es >= 4) {
            for (i = 0; i < 4; i++)
                i4[i] = es == 4 ? idx[i] : idx[i / 2] < 0 ? -1 : idx[i / 2] * 2 + (i & 1);
            kind = SH_PSHUFD, imm = vg_imm4(i4, 0);
        } else {
            lo = hi = es == 2;
            for (i = 0; i < 4 && es == 2; i++) {
                if (idx[i] >= 4)
                    lo = 0;
                if (idx[i + 4] >= 0 && idx[i + 4] < 4)
                    hi = 0;
            }
            if (lo && hi) {
                kind = SH_PSHUFLHW;
            } else if (vec_isa & ISA_SSSE3) {
                for (i = 0; i < 16; i++)
                    m[i] = idx[i / es] < 0 ? 0x80 : idx[i / es] * es + i % es;
                kind = SH_PSHUFB1;
            }
        }
    } else if (rs == 16) {
        for (i = 0; i < k; i++)
            pat[i] = (i & 1) ? n + i / 2 : i / 2;
        if (vg_match(idx, pat, k))
            kind = SH_UNPCK, opc = es == 1 ? 0x60 : es == 2 ? 0x61 : es == 4 ? 0x62 : 0x6c;
        for (i = 0; i < k; i++)
            pat[i] += k / 2;
        if (!kind && vg_match(idx, pat, k))
            kind = SH_UNPCK, opc = es == 1 ? 0x68 : es == 2 ? 0x69 : es == 4 ? 0x6a : 0x6d;
        if (!kind && es >= 4) {
            /* shufps: two elements of the first operand, then two of the
               second (in pairs for 8-byte elements) */
            for (i = 0; i < 4; i++)
                i4[i] = es == 4 ? idx[i] : idx[i / 2] < 0 ? -1
                    : (idx[i / 2] >= 2 ? 4 : 0) + (idx[i / 2] & 1) * 2 + (i & 1);
            lo = i4[0] < 4 && i4[1] < 4;
            hi = (i4[2] < 0 || i4[2] >= 4) && (i4[3] < 0 || i4[3] >= 4);
            if (!(lo && hi)) {
                lo = (i4[0] < 0 || i4[0] >= 4) && (i4[1] < 0 || i4[1] >= 4);
                hi = i4[2] < 4 && i4[3] < 4;
                bswap = 1;
            }
            if (lo && hi) {
                for (i = 0; i < 4; i++)
                    i4[i] = i4[i] < 0 ? -1 : i4[i] & 3;
                kind = SH_SHUFPS, imm = vg_imm4(i4, 0);
            }
        }
        if (!kind && (vec_isa & ISA_SSSE3)) {
            for (i = 0; i < 16; i++) {
                int j = idx[i / es];
                m[i] = j < 0 || j >= n ? 0x80 : j * es + i % es;
                m2[i] = j < n ? 0x80 : (j - n) * es + i % es;
            }
            kind = SH_PSHUFB2;
        }
    }
    if (kind == SH_NONE)
        return 0;

    if (swap)
        vswap();
    switch (kind) {
    case SH_VPERMQ:
    case SH_VPERMD:
        vpop();
        r = gv(RC_FLOAT);
        avoid = vmask(r);
        if (kind == SH_VPERMQ) {
            vx_c(VC_UN, 0x66, 0x3a, opc, r, r, 1);                  /* vpermq, vpermpd */
            g(imm);
        } else {
            x = vg_scratch(&avoid);
            vg_const32(x, m32);
            vx(0x66, 0x38, opc, x, r);                              /* vpermd, vpermps */
            vtop->r = x;
        }
        break;
    case SH_RETYPE:
    case SH_HIGH:
    case SH_PSHUFD:
    case SH_PSHUFLHW:
    case SH_PSHUFB1:
        vpop();
        r = gv(RC_FLOAT);
        avoid = vmask(r);
        if (kind == SH_HIGH)
            V_PSHUFD(r, r, 0xee);
        else if (kind == SH_PSHUFD)
            V_PSHUFD(r, r, imm);
        else if (kind == SH_PSHUFLHW) {
            if (!vg_match(idx, (const int[]){ 0, 1, 2, 3 }, 4))
                vxui(0xf2, 0, 0x70, r, r, vg_imm4(idx, 0));    /* pshuflw */
            if (!vg_match(idx + 4, (const int[]){ 4, 5, 6, 7 }, 4))
                vxui(0xf3, 0, 0x70, r, r, vg_imm4(idx + 4, 4)); /* pshufhw */
        } else if (kind == SH_PSHUFB1) {
            x = vg_scratch(&avoid);
            vg_const(x, m);
            vx(0x66, 0x38, 0x00, r, x);                         /* pshufb */
        }
        break;
    default:
        vg_regs2(&r, &fr);
        avoid = vmask(r) | vmask(fr);
        if (kind == SH_JOIN) {
            vx(0x66, 0, 0x6c, r, fr);                           /* punpcklqdq */
        } else if (kind == SH_UNPCK) {
            vx(0x66, 0, opc, r, fr);
        } else if (kind == SH_BLEND) {
            vxi(0x66, 0x3a, opc, r, fr, imm);                   /* vpblendd, pblendw */
        } else if (kind == SH_SHUFPS) {
            if (bswap)
                x = r, r = fr, fr = x;
            vxi(0, 0, 0xc6, r, fr, imm);                        /* shufps */
        } else {
            x = vg_scratch(&avoid);
            vg_const(x, m);
            vx(0x66, 0x38, 0x00, r, x);
            vg_const(x, m2);
            vx(0x66, 0x38, 0x00, fr, x);
            V_POR(r, fr);
        }
        vtop--;
        vtop->r = r;
        break;
    }
    vtop->type = *rt;
    return 1;
}

/* ---- __builtin_ia32_* ---------------------------------------------------- */

/* how a builtin's instruction takes its operands */
enum {
    K_BIN,      /* dest = arg 0 op arg 1 (xmm, xmm) */
    K_BINI,     /* the same and an immediate */
    K_UN,       /* dest = op arg 0 */
    K_UNI,      /* the same and an immediate */
    K_SHI,      /* arg 0 shifted by an immediate: 66 0f op /ext ib */
    K_TOGPR,    /* a general register from arg 0: ModRM reg the general one */
    K_TOGPRI,   /* the same and an immediate (pextrw) */
    K_TOGPRX,   /* SSE4.1's pextr*, extractps: ModRM rm the general one */
    K_INS,      /* arg 0 with the general arg 1 inserted at an immediate */
    K_BLENDV,   /* dest = arg 0, arg 1, the mask arg 2 in xmm0 */
    K_TEST,     /* ptest: ext 0 ZF, 1 CF, 2 neither */
    K_CVTI,     /* dest = arg 0 with the general arg 1 converted (cvtsi2ss) */
    K_ZERO,     /* a register of zeros (pxor) */
    K_SPLAT,    /* the scalar arg 0 in each element (gen_vec_splat) */
    K_FROMGPR,  /* movd, movq: the general arg 0 in element 0, zeros above */
    K_EXTR,     /* vextracti128: arg 0 in ModRM reg, the result in rm */
    K_TER,      /* FMA: dest = arg 0, vvvv arg 1, rm arg 2 */
    K_BINR,     /* vpermd: dest = arg 0 (rm), vvvv arg 1 */
    K_RETYPE,   /* arg 0 as the result's type, the same register */
    K_ZEXT,     /* arg 0 of 16 bytes as 32, the upper half zero */
    K_DUP128,   /* arg 0 of 16 bytes in both halves of 32 */
    K_RAW,      /* vzeroupper, vzeroall */
    K_MLOAD,    /* vmaskmovps, vpmaskmovd: the elements arg 1 (the mask)
                   selects loaded from the pointer arg 0, zeros elsewhere;
                   the memory of the others is never read */
    K_MSTORE,   /* vmaskmovps, vpmaskmovd to memory: the elements arg 1
                   (the mask) selects of arg 2 stored at the pointer arg 0 */
    K_LOADP,    /* dest = op of the memory at the pointer arg 0 (vbroadcastss,
                   vmovntdqa) */
    K_MASKMOV,  /* maskmovdqu: arg 0's bytes arg 1 selects stored at the
                   pointer arg 2 (in rdi) */
    K_GATHER,   /* vpgatherdd ...: arg 0 the elements the mask (arg 3) leaves,
                   arg 1 the base, arg 2 the indexes, the scale an immediate;
                   the mask in vvvv, which the instruction clears (a copy) */
    K_PCMPSTR,  /* pcmpistri ...: arg 0 in reg, arg 1 in rm (estr: their
                   lengths after each, in eax and edx); ext 0 the index (ecx),
                   1 the mask (xmm0), else the setcc of the flag */
    K_ZEXT64,   /* arg 0's low 8 bytes, zeros above (movq xmm, xmm) */
};

struct vec_bi {
    const char *name, *sig;
    unsigned int isa;
    unsigned char kind, pfx, map, op, ext, w; /* w: VEX.W */
};

#define B(n, s, isa, k, p, m, op, e) { "__builtin_ia32_" n, s, isa, k, p, m, op, e, 0 }
#define BW(n, s, isa, k, p, m, op, e, w) { "__builtin_ia32_" n, s, isa, k, p, m, op, e, w }
static const struct vec_bi vg_bis[] = {
    /* SSE2 integer */
    B("paddsb128", "q:qq", 0, K_BIN, 0x66, 0, 0xec, 0),
    B("paddsw128", "h:hh", 0, K_BIN, 0x66, 0, 0xed, 0),
    B("paddusb128", "q:qq", 0, K_BIN, 0x66, 0, 0xdc, 0),
    B("paddusw128", "h:hh", 0, K_BIN, 0x66, 0, 0xdd, 0),
    B("psubsb128", "q:qq", 0, K_BIN, 0x66, 0, 0xe8, 0),
    B("psubsw128", "h:hh", 0, K_BIN, 0x66, 0, 0xe9, 0),
    B("psubusb128", "q:qq", 0, K_BIN, 0x66, 0, 0xd8, 0),
    B("psubusw128", "h:hh", 0, K_BIN, 0x66, 0, 0xd9, 0),
    B("pmulhw128", "h:hh", 0, K_BIN, 0x66, 0, 0xe5, 0),
    B("pmulhuw128", "h:hh", 0, K_BIN, 0x66, 0, 0xe4, 0),
    B("pmullw128", "h:hh", 0, K_BIN, 0x66, 0, 0xd5, 0),
    B("pmaddwd128", "s:hh", 0, K_BIN, 0x66, 0, 0xf5, 0),
    B("pmuludq128", "d:ss", 0, K_BIN, 0x66, 0, 0xf4, 0),
    B("pavgb128", "q:qq", 0, K_BIN, 0x66, 0, 0xe0, 0),
    B("pavgw128", "h:hh", 0, K_BIN, 0x66, 0, 0xe3, 0),
    B("pmaxsw128", "h:hh", 0, K_BIN, 0x66, 0, 0xee, 0),
    B("pmaxub128", "q:qq", 0, K_BIN, 0x66, 0, 0xde, 0),
    B("pminsw128", "h:hh", 0, K_BIN, 0x66, 0, 0xea, 0),
    B("pminub128", "q:qq", 0, K_BIN, 0x66, 0, 0xda, 0),
    B("psadbw128", "d:qq", 0, K_BIN, 0x66, 0, 0xf6, 0),
    B("packsswb128", "q:hh", 0, K_BIN, 0x66, 0, 0x63, 0),
    B("packssdw128", "h:ss", 0, K_BIN, 0x66, 0, 0x6b, 0),
    B("packuswb128", "q:hh", 0, K_BIN, 0x66, 0, 0x67, 0),
    B("punpcklbw128", "q:qq", 0, K_BIN, 0x66, 0, 0x60, 0),
    B("punpcklwd128", "h:hh", 0, K_BIN, 0x66, 0, 0x61, 0),
    B("punpckldq128", "s:ss", 0, K_BIN, 0x66, 0, 0x62, 0),
    B("punpcklqdq128", "d:dd", 0, K_BIN, 0x66, 0, 0x6c, 0),
    B("punpckhbw128", "q:qq", 0, K_BIN, 0x66, 0, 0x68, 0),
    B("punpckhwd128", "h:hh", 0, K_BIN, 0x66, 0, 0x69, 0),
    B("punpckhdq128", "s:ss", 0, K_BIN, 0x66, 0, 0x6a, 0),
    B("punpckhqdq128", "d:dd", 0, K_BIN, 0x66, 0, 0x6d, 0),
    B("pcmpeqb128", "q:qq", 0, K_BIN, 0x66, 0, 0x74, 0),
    B("pcmpeqw128", "h:hh", 0, K_BIN, 0x66, 0, 0x75, 0),
    B("pcmpeqd128", "s:ss", 0, K_BIN, 0x66, 0, 0x76, 0),
    B("pcmpgtb128", "q:qq", 0, K_BIN, 0x66, 0, 0x64, 0),
    B("pcmpgtw128", "h:hh", 0, K_BIN, 0x66, 0, 0x65, 0),
    B("pcmpgtd128", "s:ss", 0, K_BIN, 0x66, 0, 0x66, 0),
    B("pandn128", "d:dd", 0, K_BIN, 0x66, 0, 0xdf, 0),
    B("psllw128", "h:hh", 0, K_BIN, 0x66, 0, 0xf1, 0),
    B("pslld128", "s:ss", 0, K_BIN, 0x66, 0, 0xf2, 0),
    B("psllq128", "d:dd", 0, K_BIN, 0x66, 0, 0xf3, 0),
    B("psrlw128", "h:hh", 0, K_BIN, 0x66, 0, 0xd1, 0),
    B("psrld128", "s:ss", 0, K_BIN, 0x66, 0, 0xd2, 0),
    B("psrlq128", "d:dd", 0, K_BIN, 0x66, 0, 0xd3, 0),
    B("psraw128", "h:hh", 0, K_BIN, 0x66, 0, 0xe1, 0),
    B("psrad128", "s:ss", 0, K_BIN, 0x66, 0, 0xe2, 0),
    B("psllwi128", "h:hI", 0, K_SHI, 0x66, 0, 0x71, 6),
    B("pslldi128", "s:sI", 0, K_SHI, 0x66, 0, 0x72, 6),
    B("psllqi128", "d:dI", 0, K_SHI, 0x66, 0, 0x73, 6),
    B("psrlwi128", "h:hI", 0, K_SHI, 0x66, 0, 0x71, 2),
    B("psrldi128", "s:sI", 0, K_SHI, 0x66, 0, 0x72, 2),
    B("psrlqi128", "d:dI", 0, K_SHI, 0x66, 0, 0x73, 2),
    B("psrawi128", "h:hI", 0, K_SHI, 0x66, 0, 0x71, 4),
    B("psradi128", "s:sI", 0, K_SHI, 0x66, 0, 0x72, 4),
    B("pslldqi128_byteshift", "d:dI", 0, K_SHI, 0x66, 0, 0x73, 7),
    B("psrldqi128_byteshift", "d:dI", 0, K_SHI, 0x66, 0, 0x73, 3),
    B("pshufd", "s:sI", 0, K_UNI, 0x66, 0, 0x70, 0),
    B("pshuflw", "h:hI", 0, K_UNI, 0xf2, 0, 0x70, 0),
    B("pshufhw", "h:hI", 0, K_UNI, 0xf3, 0, 0x70, 0),
    B("pmovmskb128", "i:q", 0, K_TOGPR, 0x66, 0, 0xd7, 0),
    B("vec_ext_v8hi", "i:hI", 0, K_TOGPRI, 0x66, 0, 0xc5, 0),
    B("vec_set_v8hi", "h:hiI", 0, K_INS, 0x66, 0, 0xc4, 0),
    /* pecc's own, for its headers */
    B("pecc_zero128", "d:", 0, K_ZERO, 0x66, 0, 0xef, 0),
    B("pecc_splat_v16qi", "q:i", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_splat_v8hi", "h:i", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_splat_v4si", "s:i", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_splat_v2di", "d:l", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_splat_v4sf", "f:x", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_splat_v2df", "g:y", 0, K_SPLAT, 0, 0, 0, 0),
    B("pecc_movd", "s:i", 0, K_FROMGPR, 0x66, 0, 0x6e, 0),
    B("pecc_movq", "d:l", 0, K_FROMGPR, 0x66, 0, 0x6e, 1),
    /* MMX on SSE2 (mmintrin.h): an 8-byte vector as 16 bytes, the upper
       half what the register holds (w64) or zero (zx64), and back */
    B("pecc_w64", "d:8d", 0, K_RETYPE, 0, 0, 0, 0),
    B("pecc_zx64", "d:8d", 0, K_ZEXT64, 0, 0, 0, 0),
    B("pecc_lo64", "8d:d", 0, K_RETYPE, 0, 0, 0, 0),
    B("maskmovdqu", "v:qqp", 0, K_MASKMOV, 0x66, 0, 0xf7, 0),
    /* SSE2 floating point */
    B("cvtdq2ps", "f:s", 0, K_UN, 0, 0, 0x5b, 0),
    B("cvtps2dq", "s:f", 0, K_UN, 0x66, 0, 0x5b, 0),
    B("cvttps2dq", "s:f", 0, K_UN, 0xf3, 0, 0x5b, 0),
    B("cvtdq2pd", "g:s", 0, K_UN, 0xf3, 0, 0xe6, 0),
    B("cvtpd2dq", "s:g", 0, K_UN, 0xf2, 0, 0xe6, 0),
    B("cvttpd2dq", "s:g", 0, K_UN, 0x66, 0, 0xe6, 0),
    B("cvtps2pd", "g:f", 0, K_UN, 0, 0, 0x5a, 0),
    B("cvtpd2ps", "f:g", 0, K_UN, 0x66, 0, 0x5a, 0),
    B("cvtss2sd", "g:gf", 0, K_BIN, 0xf3, 0, 0x5a, 0),
    B("cvtsd2ss", "f:fg", 0, K_BIN, 0xf2, 0, 0x5a, 0),
    B("cvtss2si", "i:f", 0, K_TOGPR, 0xf3, 0, 0x2d, 0),
    B("cvttss2si", "i:f", 0, K_TOGPR, 0xf3, 0, 0x2c, 0),
    B("cvtsd2si", "i:g", 0, K_TOGPR, 0xf2, 0, 0x2d, 0),
    B("cvttsd2si", "i:g", 0, K_TOGPR, 0xf2, 0, 0x2c, 0),
    B("cvtss2si64", "l:f", 0, K_TOGPR, 0xf3, 0, 0x2d, 1),
    B("cvttss2si64", "l:f", 0, K_TOGPR, 0xf3, 0, 0x2c, 1),
    B("cvtsd2si64", "l:g", 0, K_TOGPR, 0xf2, 0, 0x2d, 1),
    B("cvttsd2si64", "l:g", 0, K_TOGPR, 0xf2, 0, 0x2c, 1),
    B("cvtsi2ss", "f:fi", 0, K_CVTI, 0xf3, 0, 0x2a, 0),
    B("cvtsi2sd", "g:gi", 0, K_CVTI, 0xf2, 0, 0x2a, 0),
    B("cvtsi642ss", "f:fl", 0, K_CVTI, 0xf3, 0, 0x2a, 1),
    B("cvtsi642sd", "g:gl", 0, K_CVTI, 0xf2, 0, 0x2a, 1),
    B("sqrtps", "f:f", 0, K_UN, 0, 0, 0x51, 0),
    B("sqrtpd", "g:g", 0, K_UN, 0x66, 0, 0x51, 0),
    B("rcpps", "f:f", 0, K_UN, 0, 0, 0x53, 0),
    B("rsqrtps", "f:f", 0, K_UN, 0, 0, 0x52, 0),
    B("sqrtss", "f:f", 0, K_UN, 0xf3, 0, 0x51, 0),
    B("sqrtsd", "g:g", 0, K_UN, 0xf2, 0, 0x51, 0),
    B("rcpss", "f:f", 0, K_UN, 0xf3, 0, 0x53, 0),
    B("rsqrtss", "f:f", 0, K_UN, 0xf3, 0, 0x52, 0),
    B("minps", "f:ff", 0, K_BIN, 0, 0, 0x5d, 0),
    B("maxps", "f:ff", 0, K_BIN, 0, 0, 0x5f, 0),
    B("minpd", "g:gg", 0, K_BIN, 0x66, 0, 0x5d, 0),
    B("maxpd", "g:gg", 0, K_BIN, 0x66, 0, 0x5f, 0),
    B("minss", "f:ff", 0, K_BIN, 0xf3, 0, 0x5d, 0),
    B("maxss", "f:ff", 0, K_BIN, 0xf3, 0, 0x5f, 0),
    B("minsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x5d, 0),
    B("maxsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x5f, 0),
    B("addss", "f:ff", 0, K_BIN, 0xf3, 0, 0x58, 0),
    B("subss", "f:ff", 0, K_BIN, 0xf3, 0, 0x5c, 0),
    B("mulss", "f:ff", 0, K_BIN, 0xf3, 0, 0x59, 0),
    B("divss", "f:ff", 0, K_BIN, 0xf3, 0, 0x5e, 0),
    B("addsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x58, 0),
    B("subsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x5c, 0),
    B("mulsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x59, 0),
    B("divsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x5e, 0),
    B("andps", "f:ff", 0, K_BIN, 0, 0, 0x54, 0),
    B("andnps", "f:ff", 0, K_BIN, 0, 0, 0x55, 0),
    B("orps", "f:ff", 0, K_BIN, 0, 0, 0x56, 0),
    B("xorps", "f:ff", 0, K_BIN, 0, 0, 0x57, 0),
    B("andpd", "g:gg", 0, K_BIN, 0x66, 0, 0x54, 0),
    B("andnpd", "g:gg", 0, K_BIN, 0x66, 0, 0x55, 0),
    B("orpd", "g:gg", 0, K_BIN, 0x66, 0, 0x56, 0),
    B("xorpd", "g:gg", 0, K_BIN, 0x66, 0, 0x57, 0),
    B("unpcklps", "f:ff", 0, K_BIN, 0, 0, 0x14, 0),
    B("unpckhps", "f:ff", 0, K_BIN, 0, 0, 0x15, 0),
    B("unpcklpd", "g:gg", 0, K_BIN, 0x66, 0, 0x14, 0),
    B("unpckhpd", "g:gg", 0, K_BIN, 0x66, 0, 0x15, 0),
    B("movlhps", "f:ff", 0, K_BIN, 0, 0, 0x16, 0),
    B("movhlps", "f:ff", 0, K_BIN, 0, 0, 0x12, 0),
    B("movss", "f:ff", 0, K_BIN, 0xf3, 0, 0x10, 0),
    B("movsd", "g:gg", 0, K_BIN, 0xf2, 0, 0x10, 0),
    B("shufps", "f:ffI", 0, K_BINI, 0, 0, 0xc6, 0),
    B("shufpd", "g:ggI", 0, K_BINI, 0x66, 0, 0xc6, 0),
    B("cmpps", "f:ffI", 0, K_BINI, 0, 0, 0xc2, 0),
    B("cmppd", "g:ggI", 0, K_BINI, 0x66, 0, 0xc2, 0),
    B("cmpss", "f:ffI", 0, K_BINI, 0xf3, 0, 0xc2, 0),
    B("cmpsd", "g:ggI", 0, K_BINI, 0xf2, 0, 0xc2, 0),
    B("movmskps", "i:f", 0, K_TOGPR, 0, 0, 0x50, 0),
    B("movmskpd", "i:g", 0, K_TOGPR, 0x66, 0, 0x50, 0),
    /* SSE3 */
    B("haddps", "f:ff", ISA_SSE3, K_BIN, 0xf2, 0, 0x7c, 0),
    B("hsubps", "f:ff", ISA_SSE3, K_BIN, 0xf2, 0, 0x7d, 0),
    B("haddpd", "g:gg", ISA_SSE3, K_BIN, 0x66, 0, 0x7c, 0),
    B("hsubpd", "g:gg", ISA_SSE3, K_BIN, 0x66, 0, 0x7d, 0),
    B("addsubps", "f:ff", ISA_SSE3, K_BIN, 0xf2, 0, 0xd0, 0),
    B("addsubpd", "g:gg", ISA_SSE3, K_BIN, 0x66, 0, 0xd0, 0),
    B("movshdup", "f:f", ISA_SSE3, K_UN, 0xf3, 0, 0x16, 0),
    B("movsldup", "f:f", ISA_SSE3, K_UN, 0xf3, 0, 0x12, 0),
    /* SSSE3 */
    B("pshufb128", "q:qq", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x00, 0),
    B("phaddw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x01, 0),
    B("phaddd128", "s:ss", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x02, 0),
    B("phaddsw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x03, 0),
    B("pmaddubsw128", "h:qq", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x04, 0),
    B("phsubw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x05, 0),
    B("phsubd128", "s:ss", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x06, 0),
    B("phsubsw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x07, 0),
    B("psignb128", "q:qq", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x08, 0),
    B("psignw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x09, 0),
    B("psignd128", "s:ss", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x0a, 0),
    B("pmulhrsw128", "h:hh", ISA_SSSE3, K_BIN, 0x66, 0x38, 0x0b, 0),
    B("pabsb128", "q:q", ISA_SSSE3, K_UN, 0x66, 0x38, 0x1c, 0),
    B("pabsw128", "h:h", ISA_SSSE3, K_UN, 0x66, 0x38, 0x1d, 0),
    B("pabsd128", "s:s", ISA_SSSE3, K_UN, 0x66, 0x38, 0x1e, 0),
    B("palignr128", "d:ddI", ISA_SSSE3, K_BINI, 0x66, 0x3a, 0x0f, 8), /* (bits, as gcc) */
    /* SSE4.1 */
    B("pblendvb128", "q:qqq", ISA_SSE41, K_BLENDV, 0x66, 0x38, 0x10, 0),
    B("blendvps", "f:fff", ISA_SSE41, K_BLENDV, 0x66, 0x38, 0x14, 0),
    B("blendvpd", "g:ggg", ISA_SSE41, K_BLENDV, 0x66, 0x38, 0x15, 0),
    B("ptestz128", "i:dd", ISA_SSE41, K_TEST, 0x66, 0x38, 0x17, 0),
    B("ptestc128", "i:dd", ISA_SSE41, K_TEST, 0x66, 0x38, 0x17, 1),
    B("ptestnzc128", "i:dd", ISA_SSE41, K_TEST, 0x66, 0x38, 0x17, 2),
    B("pmovsxbw128", "h:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x20, 0),
    B("pmovsxbd128", "s:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x21, 0),
    B("pmovsxbq128", "d:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x22, 0),
    B("pmovsxwd128", "s:h", ISA_SSE41, K_UN, 0x66, 0x38, 0x23, 0),
    B("pmovsxwq128", "d:h", ISA_SSE41, K_UN, 0x66, 0x38, 0x24, 0),
    B("pmovsxdq128", "d:s", ISA_SSE41, K_UN, 0x66, 0x38, 0x25, 0),
    B("pmuldq128", "d:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x28, 0),
    B("pcmpeqq", "d:dd", ISA_SSE41, K_BIN, 0x66, 0x38, 0x29, 0),
    B("packusdw128", "h:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x2b, 0),
    B("pmovzxbw128", "h:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x30, 0),
    B("pmovzxbd128", "s:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x31, 0),
    B("pmovzxbq128", "d:q", ISA_SSE41, K_UN, 0x66, 0x38, 0x32, 0),
    B("pmovzxwd128", "s:h", ISA_SSE41, K_UN, 0x66, 0x38, 0x33, 0),
    B("pmovzxwq128", "d:h", ISA_SSE41, K_UN, 0x66, 0x38, 0x34, 0),
    B("pmovzxdq128", "d:s", ISA_SSE41, K_UN, 0x66, 0x38, 0x35, 0),
    B("pminsb128", "q:qq", ISA_SSE41, K_BIN, 0x66, 0x38, 0x38, 0),
    B("pminsd128", "s:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x39, 0),
    B("pminuw128", "h:hh", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3a, 0),
    B("pminud128", "s:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3b, 0),
    B("pmaxsb128", "q:qq", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3c, 0),
    B("pmaxsd128", "s:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3d, 0),
    B("pmaxuw128", "h:hh", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3e, 0),
    B("pmaxud128", "s:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x3f, 0),
    B("pmulld128", "s:ss", ISA_SSE41, K_BIN, 0x66, 0x38, 0x40, 0),
    B("phminposuw128", "h:h", ISA_SSE41, K_UN, 0x66, 0x38, 0x41, 0),
    B("roundps", "f:fI", ISA_SSE41, K_UNI, 0x66, 0x3a, 0x08, 0),
    B("roundpd", "g:gI", ISA_SSE41, K_UNI, 0x66, 0x3a, 0x09, 0),
    B("roundss", "f:ffI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x0a, 0),
    B("roundsd", "g:ggI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x0b, 0),
    B("blendps", "f:ffI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x0c, 0),
    B("blendpd", "g:ggI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x0d, 0),
    B("pblendw128", "h:hhI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x0e, 0),
    B("vec_ext_v16qi", "i:qI", ISA_SSE41, K_TOGPRX, 0x66, 0x3a, 0x14, 0),
    B("vec_ext_v4si", "i:sI", ISA_SSE41, K_TOGPRX, 0x66, 0x3a, 0x16, 0),
    B("vec_ext_v2di", "l:dI", ISA_SSE41, K_TOGPRX, 0x66, 0x3a, 0x16, 1),
    B("vec_set_v16qi", "q:qiI", ISA_SSE41, K_INS, 0x66, 0x3a, 0x20, 0),
    B("insertps128", "f:ffI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x21, 0),
    B("vec_set_v4si", "s:siI", ISA_SSE41, K_INS, 0x66, 0x3a, 0x22, 0),
    B("vec_set_v2di", "d:dlI", ISA_SSE41, K_INS, 0x66, 0x3a, 0x22, 1),
    B("dpps", "f:ffI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x40, 0),
    B("dppd", "g:ggI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x41, 0),
    B("mpsadbw128", "h:qqI", ISA_SSE41, K_BINI, 0x66, 0x3a, 0x42, 0),
    /* SSE4.2 */
    B("pcmpgtq", "d:dd", ISA_SSE42, K_BIN, 0x66, 0x38, 0x37, 0),
    /* the string compares: the index, the mask, the flags (a: above,
       c: carry, o: overflow, s: sign, z: zero) */
    B("pcmpistri128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0),
    B("pcmpistrm128", "q:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x62, 1),
    B("pcmpistria128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0x97),
    B("pcmpistric128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0x92),
    B("pcmpistrio128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0x90),
    B("pcmpistris128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0x98),
    B("pcmpistriz128", "i:qqI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x63, 0x94),
    B("pcmpestri128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0),
    B("pcmpestrm128", "q:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x60, 1),
    B("pcmpestria128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0x97),
    B("pcmpestric128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0x92),
    B("pcmpestrio128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0x90),
    B("pcmpestris128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0x98),
    B("pcmpestriz128", "i:qiqiI", ISA_SSE42, K_PCMPSTR, 0x66, 0x3a, 0x61, 0x94),
    /* PCLMUL (in no x86-64 level: target("pclmul") or -mpclmul) */
    B("pclmulqdq128", "d:ddI", ISA_PCLMUL, K_BINI, 0x66, 0x3a, 0x44, 0),
    /* AVX, AVX2, FMA (VEX; 256 bits for the 32-byte vectors, capitals) */
    BW("paddsb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xec, 0, 0),
    BW("paddsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xed, 0, 0),
    BW("paddusb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xdc, 0, 0),
    BW("paddusw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xdd, 0, 0),
    BW("psubsb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe8, 0, 0),
    BW("psubsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe9, 0, 0),
    BW("psubusb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd8, 0, 0),
    BW("psubusw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd9, 0, 0),
    BW("pmulhw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe5, 0, 0),
    BW("pmulhuw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe4, 0, 0),
    BW("pmullw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd5, 0, 0),
    BW("pmaddwd256", "S:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf5, 0, 0),
    BW("pmuludq256", "D:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf4, 0, 0),
    BW("pavgb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe0, 0, 0),
    BW("pavgw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe3, 0, 0),
    BW("pmaxsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xee, 0, 0),
    BW("pmaxub256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xde, 0, 0),
    BW("pminsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0xea, 0, 0),
    BW("pminub256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xda, 0, 0),
    BW("psadbw256", "D:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf6, 0, 0),
    BW("packsswb256", "Q:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x63, 0, 0),
    BW("packssdw256", "H:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0x6b, 0, 0),
    BW("packuswb256", "Q:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x67, 0, 0),
    BW("punpcklbw256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0x60, 0, 0),
    BW("punpcklwd256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x61, 0, 0),
    BW("punpckldq256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0x62, 0, 0),
    BW("punpcklqdq256", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x00, 0x6c, 0, 0),
    BW("punpckhbw256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0x68, 0, 0),
    BW("punpckhwd256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x69, 0, 0),
    BW("punpckhdq256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0x6a, 0, 0),
    BW("punpckhqdq256", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x00, 0x6d, 0, 0),
    BW("pandn256", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x00, 0xdf, 0, 0),
    BW("pcmpeqb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0x74, 0, 0),
    BW("pcmpeqw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x75, 0, 0),
    BW("pcmpeqd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0x76, 0, 0),
    BW("pcmpgtb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x00, 0x64, 0, 0),
    BW("pcmpgtw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x00, 0x65, 0, 0),
    BW("pcmpgtd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x00, 0x66, 0, 0),
    BW("psllw256", "H:Hh", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf1, 0, 0),
    BW("pslld256", "S:Ss", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf2, 0, 0),
    BW("psllq256", "D:Dd", ISA_AVX2, K_BIN, 0x66, 0x00, 0xf3, 0, 0),
    BW("psrlw256", "H:Hh", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd1, 0, 0),
    BW("psrld256", "S:Ss", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd2, 0, 0),
    BW("psrlq256", "D:Dd", ISA_AVX2, K_BIN, 0x66, 0x00, 0xd3, 0, 0),
    BW("psraw256", "H:Hh", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe1, 0, 0),
    BW("psrad256", "S:Ss", ISA_AVX2, K_BIN, 0x66, 0x00, 0xe2, 0, 0),
    BW("psllwi256", "H:HI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x71, 6, 0),
    BW("pslldi256", "S:SI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x72, 6, 0),
    BW("psllqi256", "D:DI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x73, 6, 0),
    BW("psrlwi256", "H:HI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x71, 2, 0),
    BW("psrldi256", "S:SI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x72, 2, 0),
    BW("psrlqi256", "D:DI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x73, 2, 0),
    BW("psrawi256", "H:HI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x71, 4, 0),
    BW("psradi256", "S:SI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x72, 4, 0),
    BW("pslldqi256_byteshift", "D:DI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x73, 7, 0),
    BW("psrldqi256_byteshift", "D:DI", ISA_AVX2, K_SHI, 0x66, 0x00, 0x73, 3, 0),
    BW("pshufd256", "S:SI", ISA_AVX2, K_UNI, 0x66, 0x00, 0x70, 0, 0),
    BW("pshuflw256", "H:HI", ISA_AVX2, K_UNI, 0xf2, 0x00, 0x70, 0, 0),
    BW("pshufhw256", "H:HI", ISA_AVX2, K_UNI, 0xf3, 0x00, 0x70, 0, 0),
    BW("pmovmskb256", "i:Q", ISA_AVX2, K_TOGPR, 0x66, 0x00, 0xd7, 0, 0),
    BW("pshufb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x38, 0x00, 0, 0),
    BW("phaddw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x01, 0, 0),
    BW("phaddd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x02, 0, 0),
    BW("phaddsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x03, 0, 0),
    BW("pmaddubsw256", "H:QQ", ISA_AVX2, K_BIN, 0x66, 0x38, 0x04, 0, 0),
    BW("phsubw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x05, 0, 0),
    BW("phsubd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x06, 0, 0),
    BW("phsubsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x07, 0, 0),
    BW("psignb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x38, 0x08, 0, 0),
    BW("psignw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x09, 0, 0),
    BW("psignd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x0a, 0, 0),
    BW("pmulhrsw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x0b, 0, 0),
    BW("pmuldq256", "D:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x28, 0, 0),
    BW("pcmpeqq256", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x38, 0x29, 0, 0),
    BW("packusdw256", "H:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x2b, 0, 0),
    BW("pminsb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x38, 0x38, 0, 0),
    BW("pminsd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x39, 0, 0),
    BW("pminuw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3a, 0, 0),
    BW("pminud256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3b, 0, 0),
    BW("pmaxsb256", "Q:QQ", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3c, 0, 0),
    BW("pmaxsd256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3d, 0, 0),
    BW("pmaxuw256", "H:HH", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3e, 0, 0),
    BW("pmaxud256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x3f, 0, 0),
    BW("pmulld256", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x40, 0, 0),
    BW("pcmpgtq256", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x38, 0x37, 0, 0),
    BW("pabsb256", "Q:Q", ISA_AVX2, K_UN, 0x66, 0x38, 0x1c, 0, 0),
    BW("pabsw256", "H:H", ISA_AVX2, K_UN, 0x66, 0x38, 0x1d, 0, 0),
    BW("pabsd256", "S:S", ISA_AVX2, K_UN, 0x66, 0x38, 0x1e, 0, 0),
    BW("pmovsxbw256", "H:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x20, 0, 0),
    BW("pmovsxbd256", "S:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x21, 0, 0),
    BW("pmovsxbq256", "D:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x22, 0, 0),
    BW("pmovsxwd256", "S:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x23, 0, 0),
    BW("pmovsxwq256", "D:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x24, 0, 0),
    BW("pmovsxdq256", "D:s", ISA_AVX2, K_UN, 0x66, 0x38, 0x25, 0, 0),
    BW("pmovzxbw256", "H:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x30, 0, 0),
    BW("pmovzxbd256", "S:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x31, 0, 0),
    BW("pmovzxbq256", "D:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x32, 0, 0),
    BW("pmovzxwd256", "S:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x33, 0, 0),
    BW("pmovzxwq256", "D:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x34, 0, 0),
    BW("pmovzxdq256", "D:s", ISA_AVX2, K_UN, 0x66, 0x38, 0x35, 0, 0),
    BW("palignr256", "D:DDI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x0f, 8, 0),
    BW("pblendw256", "H:HHI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x0e, 0, 0),
    BW("mpsadbw256", "H:QQI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x42, 0, 0),
    BW("pblendvb256", "Q:QQQ", ISA_AVX2, K_BLENDV, 0x66, 0x38, 0x10, 0, 0),
    BW("ptestz256", "i:DD", ISA_AVX, K_TEST, 0x66, 0x38, 0x17, 0, 0),
    BW("ptestc256", "i:DD", ISA_AVX, K_TEST, 0x66, 0x38, 0x17, 1, 0),
    BW("ptestnzc256", "i:DD", ISA_AVX, K_TEST, 0x66, 0x38, 0x17, 2, 0),
    BW("pblendd256", "S:SSI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x02, 0, 0),
    BW("pblendd128", "s:ssI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x02, 0, 0),
    BW("permvarsi256", "S:SS", ISA_AVX2, K_BINR, 0x66, 0x38, 0x36, 0, 0),
    BW("permvarsf256", "F:FS", ISA_AVX2, K_BINR, 0x66, 0x38, 0x16, 0, 0),
    BW("permdi256", "D:DI", ISA_AVX2, K_UNI, 0x66, 0x3a, 0x00, 0, 1),
    BW("permdf256", "G:GI", ISA_AVX2, K_UNI, 0x66, 0x3a, 0x01, 0, 1),
    BW("permti256", "D:DDI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x46, 0, 0),
    BW("extract128i256", "d:DI", ISA_AVX2, K_EXTR, 0x66, 0x3a, 0x39, 0, 0),
    BW("insert128i256", "D:DdI", ISA_AVX2, K_BINI, 0x66, 0x3a, 0x38, 0, 0),
    BW("psllv8si", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x47, 0, 0),
    BW("psllv4si", "s:ss", ISA_AVX2, K_BIN, 0x66, 0x38, 0x47, 0, 0),
    BW("psllv4di", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x38, 0x47, 0, 1),
    BW("psllv2di", "d:dd", ISA_AVX2, K_BIN, 0x66, 0x38, 0x47, 0, 1),
    BW("psrlv8si", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x45, 0, 0),
    BW("psrlv4si", "s:ss", ISA_AVX2, K_BIN, 0x66, 0x38, 0x45, 0, 0),
    BW("psrlv4di", "D:DD", ISA_AVX2, K_BIN, 0x66, 0x38, 0x45, 0, 1),
    BW("psrlv2di", "d:dd", ISA_AVX2, K_BIN, 0x66, 0x38, 0x45, 0, 1),
    BW("psrav8si", "S:SS", ISA_AVX2, K_BIN, 0x66, 0x38, 0x46, 0, 0),
    BW("psrav4si", "s:ss", ISA_AVX2, K_BIN, 0x66, 0x38, 0x46, 0, 0),
    BW("pbroadcastb256", "Q:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x78, 0, 0),
    BW("pbroadcastw256", "H:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x79, 0, 0),
    BW("pbroadcastd256", "S:s", ISA_AVX2, K_UN, 0x66, 0x38, 0x58, 0, 0),
    BW("pbroadcastq256", "D:d", ISA_AVX2, K_UN, 0x66, 0x38, 0x59, 0, 0),
    BW("pbroadcastb128", "q:q", ISA_AVX2, K_UN, 0x66, 0x38, 0x78, 0, 0),
    BW("pbroadcastw128", "h:h", ISA_AVX2, K_UN, 0x66, 0x38, 0x79, 0, 0),
    BW("pbroadcastd128", "s:s", ISA_AVX2, K_UN, 0x66, 0x38, 0x58, 0, 0),
    BW("pbroadcastq128", "d:d", ISA_AVX2, K_UN, 0x66, 0x38, 0x59, 0, 0),
    BW("vbroadcastss_ps256", "F:f", ISA_AVX2, K_UN, 0x66, 0x38, 0x18, 0, 0),
    BW("vbroadcastsd_pd256", "G:g", ISA_AVX2, K_UN, 0x66, 0x38, 0x19, 0, 0),
    BW("vbroadcastss_ps", "f:f", ISA_AVX2, K_UN, 0x66, 0x38, 0x18, 0, 0),
    BW("pecc_bcast128", "D:d", ISA_AVX2, K_DUP128, 0x66, 0x3a, 0x38, 0, 0),
    BW("addsubps256", "F:FF", ISA_AVX, K_BIN, 0xf2, 0x00, 0xd0, 0, 0),
    BW("addsubpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0xd0, 0, 0),
    BW("haddps256", "F:FF", ISA_AVX, K_BIN, 0xf2, 0x00, 0x7c, 0, 0),
    BW("haddpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x7c, 0, 0),
    BW("hsubps256", "F:FF", ISA_AVX, K_BIN, 0xf2, 0x00, 0x7d, 0, 0),
    BW("hsubpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x7d, 0, 0),
    BW("andps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x54, 0, 0),
    BW("andnps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x55, 0, 0),
    BW("orps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x56, 0, 0),
    BW("xorps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x57, 0, 0),
    BW("andpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x54, 0, 0),
    BW("andnpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x55, 0, 0),
    BW("orpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x56, 0, 0),
    BW("xorpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x57, 0, 0),
    BW("minps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x5d, 0, 0),
    BW("maxps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x5f, 0, 0),
    BW("minpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x5d, 0, 0),
    BW("maxpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x5f, 0, 0),
    BW("unpcklps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x14, 0, 0),
    BW("unpckhps256", "F:FF", ISA_AVX, K_BIN, 0x00, 0x00, 0x15, 0, 0),
    BW("unpcklpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x14, 0, 0),
    BW("unpckhpd256", "G:GG", ISA_AVX, K_BIN, 0x66, 0x00, 0x15, 0, 0),
    BW("shufps256", "F:FFI", ISA_AVX, K_BINI, 0x00, 0x00, 0xc6, 0, 0),
    BW("shufpd256", "G:GGI", ISA_AVX, K_BINI, 0x66, 0x00, 0xc6, 0, 0),
    BW("cmpps256", "F:FFI", ISA_AVX, K_BINI, 0x00, 0x00, 0xc2, 0, 0),
    BW("cmppd256", "G:GGI", ISA_AVX, K_BINI, 0x66, 0x00, 0xc2, 0, 0),
    BW("blendps256", "F:FFI", ISA_AVX, K_BINI, 0x66, 0x3a, 0x0c, 0, 0),
    BW("blendpd256", "G:GGI", ISA_AVX, K_BINI, 0x66, 0x3a, 0x0d, 0, 0),
    BW("dpps256", "F:FFI", ISA_AVX, K_BINI, 0x66, 0x3a, 0x40, 0, 0),
    BW("vperm2f128_ps256", "F:FFI", ISA_AVX, K_BINI, 0x66, 0x3a, 0x06, 0, 0),
    BW("vinsertf128_ps256", "F:FfI", ISA_AVX, K_BINI, 0x66, 0x3a, 0x18, 0, 0),
    BW("vextractf128_ps256", "f:FI", ISA_AVX, K_EXTR, 0x66, 0x3a, 0x19, 0, 0),
    BW("blendvps256", "F:FFF", ISA_AVX, K_BLENDV, 0x66, 0x38, 0x14, 0, 0),
    BW("blendvpd256", "G:GGG", ISA_AVX, K_BLENDV, 0x66, 0x38, 0x15, 0, 0),
    BW("sqrtps256", "F:F", ISA_AVX, K_UN, 0x00, 0x00, 0x51, 0, 0),
    BW("sqrtpd256", "G:G", ISA_AVX, K_UN, 0x66, 0x00, 0x51, 0, 0),
    BW("rcpps256", "F:F", ISA_AVX, K_UN, 0x00, 0x00, 0x53, 0, 0),
    BW("rsqrtps256", "F:F", ISA_AVX, K_UN, 0x00, 0x00, 0x52, 0, 0),
    BW("cvtdq2ps256", "F:S", ISA_AVX, K_UN, 0x00, 0x00, 0x5b, 0, 0),
    BW("cvtps2dq256", "S:F", ISA_AVX, K_UN, 0x66, 0x00, 0x5b, 0, 0),
    BW("cvttps2dq256", "S:F", ISA_AVX, K_UN, 0xf3, 0x00, 0x5b, 0, 0),
    BW("cvtdq2pd256", "G:s", ISA_AVX, K_UN, 0xf3, 0x00, 0xe6, 0, 0),
    BW("cvtpd2dq256", "s:G", ISA_AVX, K_UN, 0xf2, 0x00, 0xe6, 0, 0),
    BW("cvttpd2dq256", "s:G", ISA_AVX, K_UN, 0x66, 0x00, 0xe6, 0, 0),
    BW("cvtps2pd256", "G:f", ISA_AVX, K_UN, 0x00, 0x00, 0x5a, 0, 0),
    BW("cvtpd2ps256", "f:G", ISA_AVX, K_UN, 0x66, 0x00, 0x5a, 0, 0),
    BW("movshdup256", "F:F", ISA_AVX, K_UN, 0xf3, 0x00, 0x16, 0, 0),
    BW("movsldup256", "F:F", ISA_AVX, K_UN, 0xf3, 0x00, 0x12, 0, 0),
    BW("movddup256", "G:G", ISA_AVX, K_UN, 0xf2, 0x00, 0x12, 0, 0),
    BW("roundps256", "F:FI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x08, 0, 0),
    BW("roundpd256", "G:GI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x09, 0, 0),
    BW("vpermilps256", "F:FI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x04, 0, 0),
    BW("vpermilpd256", "G:GI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x05, 0, 0),
    BW("vpermilps", "f:fI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x04, 0, 0),
    BW("vpermilpd", "g:gI", ISA_AVX, K_UNI, 0x66, 0x3a, 0x05, 0, 0),
    BW("movmskps256", "i:F", ISA_AVX, K_TOGPR, 0x00, 0x00, 0x50, 0, 0),
    BW("movmskpd256", "i:G", ISA_AVX, K_TOGPR, 0x66, 0x00, 0x50, 0, 0),
    BW("maskloadps", "f:ps", ISA_AVX, K_MLOAD, 0x66, 0x38, 0x2c, 0, 0),
    BW("maskloadpd", "g:pd", ISA_AVX, K_MLOAD, 0x66, 0x38, 0x2d, 0, 0),
    BW("maskloadps256", "F:pS", ISA_AVX, K_MLOAD, 0x66, 0x38, 0x2c, 0, 0),
    BW("maskloadpd256", "G:pD", ISA_AVX, K_MLOAD, 0x66, 0x38, 0x2d, 0, 0),
    BW("maskloadd", "s:ps", ISA_AVX2, K_MLOAD, 0x66, 0x38, 0x8c, 0, 0),
    BW("maskloadq", "d:pd", ISA_AVX2, K_MLOAD, 0x66, 0x38, 0x8c, 0, 1),
    BW("maskloadd256", "S:pS", ISA_AVX2, K_MLOAD, 0x66, 0x38, 0x8c, 0, 0),
    BW("maskloadq256", "D:pD", ISA_AVX2, K_MLOAD, 0x66, 0x38, 0x8c, 0, 1),
    BW("maskstoreps", "v:psf", ISA_AVX, K_MSTORE, 0x66, 0x38, 0x2e, 0, 0),
    BW("maskstorepd", "v:pdg", ISA_AVX, K_MSTORE, 0x66, 0x38, 0x2f, 0, 0),
    BW("maskstoreps256", "v:pSF", ISA_AVX, K_MSTORE, 0x66, 0x38, 0x2e, 0, 0),
    BW("maskstorepd256", "v:pDG", ISA_AVX, K_MSTORE, 0x66, 0x38, 0x2f, 0, 0),
    BW("maskstored", "v:pss", ISA_AVX2, K_MSTORE, 0x66, 0x38, 0x8e, 0, 0),
    BW("maskstoreq", "v:pdd", ISA_AVX2, K_MSTORE, 0x66, 0x38, 0x8e, 0, 1),
    BW("maskstored256", "v:pSS", ISA_AVX2, K_MSTORE, 0x66, 0x38, 0x8e, 0, 0),
    BW("maskstoreq256", "v:pDD", ISA_AVX2, K_MSTORE, 0x66, 0x38, 0x8e, 0, 1),
    BW("vtestzps", "i:ff", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 0, 0),
    BW("vtestcps", "i:ff", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 1, 0),
    BW("vtestnzcps", "i:ff", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 2, 0),
    BW("vtestzps256", "i:FF", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 0, 0),
    BW("vtestcps256", "i:FF", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 1, 0),
    BW("vtestnzcps256", "i:FF", ISA_AVX, K_TEST, 0x66, 0x38, 0x0e, 2, 0),
    BW("vtestzpd", "i:gg", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 0, 0),
    BW("vtestcpd", "i:gg", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 1, 0),
    BW("vtestnzcpd", "i:gg", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 2, 0),
    BW("vtestzpd256", "i:GG", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 0, 0),
    BW("vtestcpd256", "i:GG", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 1, 0),
    BW("vtestnzcpd256", "i:GG", ISA_AVX, K_TEST, 0x66, 0x38, 0x0f, 2, 0),
    BW("vpermilvarps", "f:fs", ISA_AVX, K_BIN, 0x66, 0x38, 0x0c, 0, 0),
    BW("vpermilvarps256", "F:FS", ISA_AVX, K_BIN, 0x66, 0x38, 0x0c, 0, 0),
    BW("vpermilvarpd", "g:gd", ISA_AVX, K_BIN, 0x66, 0x38, 0x0d, 0, 0),
    BW("vpermilvarpd256", "G:GD", ISA_AVX, K_BIN, 0x66, 0x38, 0x0d, 0, 0),
    /* the predicates 8-31 (AVX's VEX encoding only) */
    BW("pecc_vcmpps", "f:ffI", ISA_AVX, K_BINI, 0x00, 0x00, 0xc2, 0, 0),
    BW("pecc_vcmppd", "g:ggI", ISA_AVX, K_BINI, 0x66, 0x00, 0xc2, 0, 0),
    BW("pecc_vcmpss", "f:ffI", ISA_AVX, K_BINI, 0xf3, 0x00, 0xc2, 0, 0),
    BW("pecc_vcmpsd", "g:ggI", ISA_AVX, K_BINI, 0xf2, 0x00, 0xc2, 0, 0),
    /* from memory: vbroadcastss, vbroadcastsd, vmovntdqa */
    BW("vbroadcastss", "f:p", ISA_AVX, K_LOADP, 0x66, 0x38, 0x18, 0, 0),
    BW("vbroadcastss256", "F:p", ISA_AVX, K_LOADP, 0x66, 0x38, 0x18, 0, 0),
    BW("vbroadcastsd256", "G:p", ISA_AVX, K_LOADP, 0x66, 0x38, 0x19, 0, 0),
    BW("movntdqa256", "D:p", ISA_AVX2, K_LOADP, 0x66, 0x38, 0x2a, 0, 0),
    /* gathers: (source, base, indexes, mask, scale) */
    BW("gathersiv2df", "g:gpsgI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x92, 0, 1),
    BW("gathersiv4df", "G:GpsGI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x92, 0, 1),
    BW("gatherdiv2df", "g:gpdgI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x93, 0, 1),
    BW("gatherdiv4df", "G:GpDGI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x93, 0, 1),
    BW("gathersiv4sf", "f:fpsfI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x92, 0, 0),
    BW("gathersiv8sf", "F:FpSFI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x92, 0, 0),
    BW("gatherdiv4sf", "f:fpdfI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x93, 0, 0),
    BW("gatherdiv4sf256", "f:fpDfI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x93, 0, 0),
    BW("gathersiv2di", "d:dpsdI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x90, 0, 1),
    BW("gathersiv4di", "D:DpsDI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x90, 0, 1),
    BW("gatherdiv2di", "d:dpddI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x91, 0, 1),
    BW("gatherdiv4di", "D:DpDDI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x91, 0, 1),
    BW("gathersiv4si", "s:spssI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x90, 0, 0),
    BW("gathersiv8si", "S:SpSSI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x90, 0, 0),
    BW("gatherdiv4si", "s:spdsI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x91, 0, 0),
    BW("gatherdiv4si256", "s:spDsI", ISA_AVX2, K_GATHER, 0x66, 0x38, 0x91, 0, 0),
    BW("vzeroupper", "v:", ISA_AVX, K_RAW, 0x00, 0x00, 0x77, 0, 0),
    BW("vzeroall", "v:", ISA_AVX, K_RAW, 0x00, 0x00, 0x78, 0, 0),
    BW("vfmaddps", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xa8, 0, 0),
    BW("vfmaddpd", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xa8, 0, 1),
    BW("vfmaddps256", "F:FFF", ISA_FMA, K_TER, 0x66, 0x38, 0xa8, 0, 0),
    BW("vfmaddpd256", "G:GGG", ISA_FMA, K_TER, 0x66, 0x38, 0xa8, 0, 1),
    BW("vfmaddss3", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xa9, 0, 0),
    BW("vfmaddsd3", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xa9, 0, 1),
    BW("vfmsubps", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xaa, 0, 0),
    BW("vfmsubpd", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xaa, 0, 1),
    BW("vfmsubps256", "F:FFF", ISA_FMA, K_TER, 0x66, 0x38, 0xaa, 0, 0),
    BW("vfmsubpd256", "G:GGG", ISA_FMA, K_TER, 0x66, 0x38, 0xaa, 0, 1),
    BW("vfmsubss3", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xab, 0, 0),
    BW("vfmsubsd3", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xab, 0, 1),
    BW("vfnmaddps", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xac, 0, 0),
    BW("vfnmaddpd", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xac, 0, 1),
    BW("vfnmaddps256", "F:FFF", ISA_FMA, K_TER, 0x66, 0x38, 0xac, 0, 0),
    BW("vfnmaddpd256", "G:GGG", ISA_FMA, K_TER, 0x66, 0x38, 0xac, 0, 1),
    BW("vfnmaddss3", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xad, 0, 0),
    BW("vfnmaddsd3", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xad, 0, 1),
    BW("vfnmsubps", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xae, 0, 0),
    BW("vfnmsubpd", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xae, 0, 1),
    BW("vfnmsubps256", "F:FFF", ISA_FMA, K_TER, 0x66, 0x38, 0xae, 0, 0),
    BW("vfnmsubpd256", "G:GGG", ISA_FMA, K_TER, 0x66, 0x38, 0xae, 0, 1),
    BW("vfnmsubss3", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xaf, 0, 0),
    BW("vfnmsubsd3", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xaf, 0, 1),
    BW("vfmaddsubps", "f:fff", ISA_FMA, K_TER, 0x66, 0x38, 0xa6, 0, 0),
    BW("vfmaddsubpd", "g:ggg", ISA_FMA, K_TER, 0x66, 0x38, 0xa6, 0, 1),
    BW("vfmaddsubps256", "F:FFF", ISA_FMA, K_TER, 0x66, 0x38, 0xa6, 0, 0),
    BW("vfmaddsubpd256", "G:GGG", ISA_FMA, K_TER, 0x66, 0x38, 0xa6, 0, 1),
    /* F16C: halves to floats, floats to halves (imm: the rounding) */
    BW("vcvtph2ps", "f:h", ISA_F16C, K_UN, 0x66, 0x38, 0x13, 0, 0),
    BW("vcvtph2ps256", "F:h", ISA_F16C, K_UN, 0x66, 0x38, 0x13, 0, 0),
    BW("vcvtps2ph", "h:fI", ISA_F16C, K_EXTR, 0x66, 0x3a, 0x1d, 0, 0),
    BW("vcvtps2ph256", "h:FI", ISA_F16C, K_EXTR, 0x66, 0x3a, 0x1d, 0, 0),
    BW("pecc_zero256", "D:", ISA_AVX, K_ZERO, 0x66, 0x00, 0xef, 0, 0),
    BW("pecc_splat_v32qi", "Q:i", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_splat_v16hi", "H:i", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_splat_v8si", "S:i", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_splat_v4di", "D:l", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_splat_v8sf", "F:x", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_splat_v4df", "G:y", ISA_AVX2, K_SPLAT, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_lo128", "d:D", ISA_AVX, K_RETYPE, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_any256", "D:d", ISA_AVX, K_RETYPE, 0x00, 0x00, 0x00, 0, 0),
    BW("pecc_zext256", "D:d", ISA_AVX, K_ZEXT, 0x00, 0x00, 0x00, 0, 0),

};
#undef B
#undef BW

ST_FUNC int gen_vec_bi_find(const char *name, const char **sig)
{
    int i;
    for (i = 0; i < (int)(sizeof vg_bis / sizeof vg_bis[0]); i++)
        if (!strcmp(vg_bis[i].name, name)) {
            *sig = vg_bis[i].sig;
            return i;
        }
    return -1;
}

/* __has_builtin of one (peccgen.c's gen_has_builtin): it is there and the
   target has its extensions, as gcc says (none under -mgeneral-regs-only) */
ST_FUNC int gen_vec_bi_has(const char *name)
{
    const char *sig;
    int i = gen_vec_bi_find(name, &sig);
    return i >= 0 && !(vg_bis[i].isa & ~(vec_isa | vec_isa_of(0))) && !pecc_state->nosse;
}

/* the names of the ISA bits, for the message */
static const char *vg_isa_name(int isa)
{
    return isa & ISA_PCLMUL ? "pclmul" : isa & ISA_F16C ? "f16c" : isa & ISA_FMA ? "fma"
        : isa & ISA_AVX2 ? "avx2" : isa & ISA_AVX ? "avx" : isa & ISA_SSE42 ? "sse4.2" : isa & ISA_SSE41 ? "sse4.1"
        : isa & ISA_SSSE3 ? "ssse3" : isa & ISA_SSE3 ? "sse3" : "sse2";
}

/* the three vectors at vtop in registers (*a the lowest) */
static void vg_regs3(int *a, int *b, int *c)
{
    int i;
    for (i = 0; i < 4; i++) {
        vrotb(3);
        gv(RC_FLOAT);
        vrott(3);
        gv2(RC_FLOAT, RC_FLOAT);
        if ((vtop[-2].r & (VT_VALMASK | VT_LVAL)) < VT_CONST
            && (vtop[-1].r & (VT_VALMASK | VT_LVAL)) < VT_CONST
            && (vtop->r & (VT_VALMASK | VT_LVAL)) < VT_CONST)
            break;
    }
    if (i == 4)
        pecc_internal_error("vector registers: three operands");
    *a = vtop[-2].r, *b = vtop[-1].r, *c = vtop->r;
}

/* the n values at vtop in registers of the classes rc (rc[0] the lowest's;
   RC_RAX ... one register): r[i] their registers */
static void vg_regsn(int n, const int *rc, int *r)
{
    int i, k, ok;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < n; k++) {
            vrotb(n);
            gv(rc[k]);
        }
        ok = 1;
        for (k = 0; k < n; k++) {
            SValue *sv = vtop - (n - 1) + k;
            int v = sv->r & (VT_VALMASK | VT_LVAL);
            if (v >= VT_CONST
                || (rc[k] == RC_RAX && v != TREG_RAX) || (rc[k] == RC_RDX && v != TREG_RDX)
                || (rc[k] == RC_RDI && v != TREG_RDI))
                ok = 0;
            r[k] = v;
        }
        if (ok)
            return;
    }
    pecc_internal_error("vector registers: the operands");
}

/* ModRM and SIB of the memory at general register d, reg's field r: [rsp],
   [r12] take a SIB byte, [rbp], [r13] a zero displacement */
static void vg_mrm_ptr(int r, int d)
{
    if (REG_VALUE(d) == 4) {
        g(REG_VALUE(r) << 3 | 4);
        g(0x24);
    } else if (REG_VALUE(d) == 5) {
        g(0x40 | REG_VALUE(r) << 3 | 5);
        g(0);
    } else {
        g(REG_VALUE(r) << 3 | REG_VALUE(d));
    }
}

ST_FUNC void gen_vec_bi_emit(int index, int imm)
{
    const struct vec_bi *b = &vg_bis[index];
    int r, fr, d, c, wide = 0;
    const char *p;

    if (pecc_state->nosse)
        pecc_error("%s: SSE disabled (-mgeneral-regs-only)", b->name);
    if (b->isa & ~vec_isa)
        pecc_error("%s needs __attribute__((target(\"%s\"))) or -m%s",
                  b->name, vg_isa_name(b->isa), vg_isa_name(b->isa));
    for (p = b->sig; *p; p++)
        if (*p >= 'D' && *p <= 'S' && *p != 'I')
            wide = 1;
    /* VEX in a function whose target has AVX, 256 bits for 32-byte vectors */
    vg_l = (vec_isa & ISA_AVX) ? wide : -1;
    switch (b->kind) {
    case K_BIN:
    case K_BINI:
        vg_regs2(&r, &fr);
        vx_c(VC_BIN, b->pfx, b->map, b->op, r, fr, b->w);
        if (b->kind == K_BINI)
            g(b->ext == 8 ? imm >> 3 : imm);
        vtop--;
        break;
    case K_UN:
    case K_UNI:
        r = gv(RC_FLOAT);
        /* VEX's scalar square roots have a second source (the rest) */
        vx_c(b->pfx >= 0xf2 && !b->map && b->op >= 0x51 && b->op <= 0x53 ? VC_BIN : VC_UN,
             b->pfx, b->map, b->op, r, r, b->w);
        if (b->kind == K_UNI)
            g(imm);
        break;
    case K_SHI:
        r = gv(RC_FLOAT);
        vshi(b->op, b->ext, r, imm);
        break;
    case K_TOGPR:
    case K_TOGPRI:
        r = gv(RC_FLOAT);
        d = get_reg(RC_INT);
        vx_c(VC_UN, b->pfx, b->map, b->op, d, r, b->ext);
        if (b->kind == K_TOGPRI)
            g(imm);
        vtop->r = d;
        break;
    case K_TOGPRX:
        r = gv(RC_FLOAT);
        d = get_reg(RC_INT);
        vx_c(VC_UN, b->pfx, b->map, b->op, r, d, b->ext);
        g(imm);
        vtop->r = d;
        break;
    case K_EXTR:
        /* vextracti128: ModRM rm the destination */
        r = gv(RC_FLOAT);
        d = get_reg(RC_FLOAT);
        vx_c(VC_UN, b->pfx, b->map, b->op, r, d, 0);
        g(imm);
        vtop->r = d;
        break;
    case K_INS:
    case K_CVTI:
        gv(RC_INT);
        vswap();
        r = gv(RC_FLOAT);
        vswap();
        vx_c(VC_BIN, b->pfx, b->map, b->op, r, vtop->r, b->ext);
        if (b->kind == K_INS)
            g(imm);
        vtop--;
        break;
    case K_BLENDV:
        if (vg_l >= 0) {
            /* vpblendvb, vblendvps, vblendvpd: the mask in imm8[7:4] */
            vg_regs3(&r, &fr, &c);
            vg_vex(0x3a, 0x66, 0, r, r, 0);
            g(b->op == 0x10 ? 0x4c : b->op == 0x14 ? 0x4a : 0x4b);
            g(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(fr));
            g(REG_VALUE(c) << 4);
            vtop -= 2;
            break;
        }
        /* the operands in xmm1-xmm5, then the mask in xmm0 */
        vrott(3);
        gv2(RC_XMM1 | RC_XMM2 | RC_XMM3 | RC_XMM4 | RC_XMM5,
            RC_XMM1 | RC_XMM2 | RC_XMM3 | RC_XMM4 | RC_XMM5);
        vrotb(3);
        gv(RC_XMM0);
        r = vtop[-2].r, fr = vtop[-1].r;
        vx(b->pfx, b->map, b->op, r, fr);
        vtop -= 2;
        break;
    case K_TER:
        /* FMA, the 213 form: a = b * a + c */
        vg_regs3(&r, &fr, &c);
        vg_vex(b->map, b->pfx, b->w, fr, r, 0);
        g(b->op);
        g(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(c));
        vtop -= 2;
        break;
    case K_BINR:
        /* vpermd, vpermps: the indexes (arg 1) in vvvv, the table in rm */
        vg_regs2(&r, &fr);
        vg_vex(b->map, b->pfx, b->w, fr, r, 0);
        g(b->op);
        g(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(r));
        vtop--;
        break;
    case K_TEST:
        vg_regs2(&r, &fr);
        vx_c(VC_UN, b->pfx, b->map, b->op, r, fr, 0);
        vtop -= 2;
        /* ZF: sete, CF: setb, neither: seta */
        vpushi(0);
        vset_VT_CMP(b->ext == 0 ? TOK_EQ : b->ext == 1 ? TOK_ULT : TOK_UGT);
        break;
    case K_ZERO:
        r = get_reg(RC_FLOAT);
        if (vg_l > 0)
            vx(0, 0, 0x57, r, r); /* vxorps: AVX's */
        else
            V_PXOR(r, r);
        vset(&int_type, r, 0);
        break;
    case K_SPLAT: {
        CType vt, e;
        const char *sig = b->sig;
        int et = (sig[0] | 0x20) == 'q' ? VT_BYTE : (sig[0] | 0x20) == 'h' ? VT_SHORT
            : (sig[0] | 0x20) == 's' ? VT_INT : (sig[0] | 0x20) == 'd' ? VT_LLONG
            : (sig[0] | 0x20) == 'f' ? VT_FLOAT : VT_DOUBLE;
        e.t = et, e.ref = NULL; /* (the argument converted as sig says) */
        vec_make(&vt, &e, (wide ? 32 : 16) / btype_size_x(et));
        if (!gen_vec_splat(&vt))
            pecc_error("%s needs __attribute__((target(\"avx2\")))", b->name);
        break;
    }
    case K_FROMGPR:
        d = gv(RC_INT);
        r = get_reg(RC_FLOAT);
        vmovd(b->op, r, d, b->ext);
        vtop->r = r;
        break;
    case K_RETYPE:
        gv(RC_FLOAT); /* (the other half: that of the register) */
        break;
    case K_ZEXT:
        /* vmovdqa of 128 bits: the upper half zero */
        r = gv(RC_FLOAT);
        vg_l = 0;
        vxu(0x66, 0, 0x6f, r, r);
        break;
    case K_DUP128:
        /* vinserti128 $1: the low half in both */
        r = gv(RC_FLOAT);
        vg_l = 1;
        vx(0x66, 0x3a, 0x38, r, r);
        g(1);
        break;
    case K_MLOAD:
        /* the pointer in a general register (ModRM rm, no index), the mask
           in vvvv and the destination: [rsp], [r12] take a SIB byte,
           [rbp], [r13] a zero displacement */
        gv2(RC_INT, RC_FLOAT);
        d = vtop[-1].r, r = vtop->r;
        vg_vex(b->map, b->pfx, b->w, r, r, REX_BASE(d));
        g(b->op);
        vg_mrm_ptr(r, d);
        vtop--;
        vtop->r = r;
        break;
    case K_MSTORE: {
        static const int rc[3] = { RC_INT, RC_FLOAT, RC_FLOAT };
        int rr[3];
        vg_regsn(3, rc, rr);
        vg_vex(b->map, b->pfx, b->w, rr[1], rr[2], REX_BASE(rr[0]));
        g(b->op);
        vg_mrm_ptr(rr[2], rr[0]);
        vtop -= 3;
        vpushi(0);
        vtop->type.t = VT_VOID;
        break;
    }
    case K_LOADP:
        d = gv(RC_INT);
        r = get_reg(RC_FLOAT);
        vg_vex(b->map, b->pfx, b->w, -1, r, REX_BASE(d));
        g(b->op);
        vg_mrm_ptr(r, d);
        vtop->r = r;
        break;
    case K_MASKMOV: {
        static const int rc[3] = { RC_FLOAT, RC_FLOAT, RC_RDI };
        int rr[3];
        vg_regsn(3, rc, rr);
        vg_l = vg_l >= 0 ? 0 : -1;
        vxu(b->pfx, b->map, b->op, rr[0], rr[1]);
        vtop -= 3;
        vpushi(0);
        vtop->type.t = VT_VOID;
        break;
    }
    case K_GATHER: {
        /* VSIB: ModRM rm 100, SIB scale, the index register, the base */
        static const int rc[4] = { RC_FLOAT, RC_INT, RC_FLOAT, RC_FLOAT };
        int rr[4], avoid, s;
        if (imm != 1 && imm != 2 && imm != 4 && imm != 8)
            pecc_error("%s: the scale %d is not 1, 2, 4 or 8", b->name, imm);
        s = imm == 1 ? 0 : imm == 2 ? 1 : imm == 4 ? 2 : 3;
        vg_regsn(4, rc, rr);
        /* (three different registers, as the instruction needs) */
        avoid = vmask(rr[0]) | vmask(rr[2]) | vmask(rr[3]);
        if (rr[2] == rr[0] || rr[2] == rr[3]) {
            c = vg_scratch(&avoid);
            vg_move(c, rr[2]);
            rr[2] = c;
        }
        if (rr[3] == rr[0]) {
            c = vg_scratch(&avoid);
            vg_move(c, rr[3]);
            rr[3] = c;
        }
        vg_vex(b->map, b->pfx, b->w, rr[3], rr[0], REX_BASE(rr[1]));
        g(b->op);
        if (REG_VALUE(rr[1]) == 5) {
            g(0x44 | REG_VALUE(rr[0]) << 3);
            g(s << 6 | REG_VALUE(rr[2]) << 3 | 5);
            g(0);
        } else {
            g(0x04 | REG_VALUE(rr[0]) << 3);
            g(s << 6 | REG_VALUE(rr[2]) << 3 | REG_VALUE(rr[1]));
        }
        vtop -= 3;
        vtop->r = rr[0];
        break;
    }
    case K_PCMPSTR: {
        /* the instruction writes ecx (the index; the flag forms use
           pcmpistri, pcmpestri) or xmm0 (the mask) */
        static const int rci[2] = { RC_FLOAT, RC_FLOAT };
        static const int rce[4] = { RC_FLOAT, RC_RAX, RC_FLOAT, RC_RDX };
        int rr[4], e = b->op <= 0x61, n = e ? 4 : 2;
        save_reg(b->ext == 1 ? TREG_XMM0 : TREG_RCX);
        vg_regsn(n, e ? rce : rci, rr);
        vg_l = vg_l >= 0 ? 0 : -1;
        vxu(b->pfx, b->map, b->op, rr[0], rr[e ? 2 : 1]);
        g(imm);
        vtop -= n - 1;
        if (b->ext == 0) {
            vtop->r = TREG_RCX;
        } else if (b->ext == 1) {
            vtop->r = TREG_XMM0;
        } else {
            /* setcc d's low byte, movzbl (REX: sil, dil, r8b-r11b); a
               spill get_reg makes is a mov, which keeps the flags */
            d = get_reg(RC_INT);
            if (REX_BASE(d) || REG_VALUE(d) >= 4)
                g(0x40 | REX_BASE(d));
            g(0x0f);
            g(b->ext);
            g(0xc0 | REG_VALUE(d));
            if (REX_BASE(d) || REG_VALUE(d) >= 4)
                g(0x40 | REX_BASE(d) << 2 | REX_BASE(d));
            g(0x0f);
            g(0xb6);
            g(0xc0 | REG_VALUE(d) * 9);
            vtop->r = d;
        }
        break;
    }
    case K_ZEXT64:
        /* movq xmm, xmm: the upper 8 bytes zero */
        r = gv(RC_FLOAT);
        vg_l = vg_l >= 0 ? 0 : -1;
        vxu(0xf3, 0, 0x7e, r, r);
        break;
    case K_RAW:
        o(b->op == 0x77 ? 0x77f8c5 : 0x77fcc5); /* vzeroupper, vzeroall */
        vpushi(0);
        vtop->type.t = VT_VOID;
        break;
    }
}

/* ---- target_clones ------------------------------------------------------- */

/* f, a function with clones (peccvec.c's vec_clones), as

       f:    jmp *ptr(%rip)          ptr: .quad res (data)
       res:  save the argument registers (rdi-r9, rax, xmm0-7)
             for each clone but the default: if __pecc_cpu_mask(its
             features) it, else the next; the default
             ptr = the one chosen (one aligned store: threads that resolve
             at once store the same), the registers back, jmp to it

   so that a call costs one indirect jump once resolved (no ifunc: there
   is no dynamic loader) */
ST_FUNC void gen_vec_dispatch(Sym *f, int n, Sym **clone, unsigned long long *mask)
{
    static const unsigned char gpr[7] = { TREG_RAX, TREG_RDI, TREG_RSI, TREG_RDX,
                                          TREG_RCX, TREG_R8, TREG_R9 };
    Section *ds = data_section;
    unsigned long poff;
    int start, i, jnz[9], jdone[9], saved = nocode_wanted;
    Sym *ptr, *res;

    nocode_wanted = 0;
    /* -fdata-sections: the pointer in .data.<f> (no object has f's name) */
    if (pecc_state->data_sections)
        ds = own_section(pecc_state, ds->name, ds->sh_type, ds->sh_flags,
                         get_tok_str(f->asm_label ? f->asm_label : f->v, NULL));
    cur_text_section = func_text_section(f);
    ind = cur_text_section->data_offset;
    start = ind;
    put_extern_sym(f, cur_text_section, ind, 0);
    poff = section_add(ds, 8, 8);
    ptr = get_sym_ref(&int_type, ds, poff, 8);
    g(0xff), g(0x25);                                   /* jmp *ptr(%rip) */
    gen_addrpc32(VT_CONST | VT_SYM, ptr, 0);
    res = get_sym_ref(&int_type, cur_text_section, ind, 0);
    greloca(ds, res, poff, R_X86_64_64, 0);
    o(0xe5894855);                                      /* push %rbp; mov %rsp,%rbp */
    oad(0xec8148, 192);                                 /* sub $192,%rsp */
    for (i = 0; i < 7; i++)
        gen_modrm64(0x89, gpr[i], VT_LOCAL, NULL, -8 - 8 * i);
    for (i = 0; i < 8; i++)
        gen_modrm_impl(0x7f0ff3, 0, i, VT_LOCAL, NULL, -192 + 16 * i); /* movdqu */
    for (i = 0; i < n; i++) {
        o(0xbf48);                                      /* movabs $mask,%rdi */
        gen_le64(mask[i]);
        oad(0xe8, 0);                                   /* call __pecc_cpu_mask */
        greloca(cur_text_section, external_helper_sym(TOK___pecc_cpu_mask),
                ind - 4, R_X86_64_PLT32, -4);
        o(0xc085);                                      /* test %eax,%eax */
        o(0x850f);                                      /* jnz */
        jnz[i] = ind;
        gen_le32(0);
    }
    for (i = n; i >= 0; i--) {
        if (i < n)
            write32le(cur_text_section->data + jnz[i], ind - jnz[i] - 4);
        o(0x058d48);                                    /* lea clone(%rip),%rax */
        gen_addrpc32(VT_CONST | VT_SYM, clone[i], 0);
        o(0xe9);                                        /* jmp done */
        jdone[i] = ind;
        gen_le32(0);
    }
    for (i = 0; i <= n; i++)
        write32le(cur_text_section->data + jdone[i], ind - jdone[i] - 4);
    o(0x058948);                                        /* mov %rax,ptr(%rip) */
    gen_addrpc32(VT_CONST | VT_SYM, ptr, 0);
    o(0xc38949);                                        /* mov %rax,%r11 */
    for (i = 0; i < 7; i++)
        gen_modrm64(0x8b, gpr[i], VT_LOCAL, NULL, -8 - 8 * i);
    for (i = 0; i < 8; i++)
        gen_modrm_impl(0x6f0ff3, 0, i, VT_LOCAL, NULL, -192 + 16 * i); /* movdqu */
    o(0xc9);                                            /* leave */
    o(0xe3ff41);                                        /* jmp *%r11 */
    elfsym(f)->st_size = ind - start;
    cur_text_section->data_offset = ind;
    cur_text_section = NULL;
    ind = 0;
    nocode_wanted = saved;
}
