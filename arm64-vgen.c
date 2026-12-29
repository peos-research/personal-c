/* A64 code generator for PECC: GCC's vector types */
/* Track pecc/vec: the arm64 code of
   peccvec.c's vectors, included at the end of arm64-gen.c.

   AdvSIMD (NEON) is AArch64's baseline: vectors of 8 bytes live in the d
   and of 16 in the q halves of v0-v7, pecc's float registers; v16-v31,
   which pecc never gives out, are the scratch of instruction sequences.
   Larger vectors are kept in memory and computed by halves (peccvec.c).
   Loads and stores are ldr/str of d and q (unaligned accesses are
   allowed). ABI (AAPCS64): a vector of 8 or 16 bytes is a short vector,
   passed and returned in a V register; a larger one is passed by
   reference and returned through x8, as GCC does. */

ST_FUNC int gen_vec_size_ok(int size)
{
    return size == 8 || size == 16;
}

ST_FUNC int gen_vec_abi_reg(CType *type)
{
    int a, size = type_size(type, &a);
    return size == 8 || size == 16;
}

/* load(), store(): the ldr/str size of a vector, d or q */
static int av_sz(SValue *sv)
{
    int a;
    return type_size(&sv->type, &a) == 16 ? 4 : 3;
}

static int av_es(CType *t)
{
    int a;
    return type_size(&t->ref->type, &a);
}

static int av_q(CType *t)
{
    int a;
    return type_size(t, &a) == 16;
}

static int av_fp(CType *t)
{
    return is_float(t->ref->type.t);
}

/* one element of 8 bytes in a d register: AdvSIMD's vector forms have
   none (element by element, peccvec.c) */
static int av_one64(CType *t)
{
    return av_es(t) == 8 && !av_q(t);
}

static int av_log2(int es)
{
    return es == 1 ? 0 : es == 2 ? 1 : es == 4 ? 2 : 3;
}

/* the V register number of a pecc register, or of a scratch one (v16+) */
#define VR(r) ((r) >= TREG_F(0) ? fltr(r) : (r))
#define VS(n) (16 + (n))

/* three registers of the same arrangement: 0 Q U 01110 size 1 Rm op 1 Rn Rd */
static void av3(int q, int u, int size, int opc, int d, int n, int m)
{
    o(0x0e200400 | q << 30 | u << 29 | size << 22 | m << 16 | opc << 11 | n << 5 | d);
}

/* two registers, miscellaneous: 0 Q U 01110 size 10000 op 10 Rn Rd */
static void av2(int q, int u, int size, int opc, int d, int n)
{
    o(0x0e200800 | q << 30 | u << 29 | size << 22 | opc << 12 | n << 5 | d);
}

/* mov vd.16b, vn.16b */
static void av_mov(int d, int n)
{
    if (d != n)
        o(0x4ea01c00 | n << 16 | n << 5 | d);
}

/* both operands in registers, the left one's the result: their numbers */
static void av_regs2(int *r, int *fr)
{
    gv2(RC_FLOAT, RC_FLOAT);
    *r = fltr(vtop[-1].r);
    *fr = fltr(vtop->r);
}

/* vd = 16 bytes of read-only data (a scratch register) */
static void av_const(int d, const unsigned char *bytes)
{
    Section *sec;
    unsigned long off;
    Sym *sym;
    CType t;

    if (nocode_wanted)
        return;
    sec = merge_section(pecc_state, 16, 0); /* OPTI_MERGE */
    off = section_add(sec, 16, 16);
    memcpy(sec->data + off, bytes, 16);
    t.t = VT_INT, t.ref = NULL;
    sym = get_sym_ref(&t, sec, off, 16);
    arm64_sym(30, sym, 0);
    arm64_ldrv(4, d, 30, 0);
}

ST_FUNC int gen_vec_op(int op, CType *type)
{
    int q = av_q(type), es = av_es(type), sz = av_log2(es), r, fr, fp = av_fp(type);

    if (!vec_in_reg(type) || av_one64(type))
        return 0;
    if (fp) {
        int s = es == 8;
        switch (op) {
        case '+': case '-': case '*': case '/': break;
        default: return 0;
        }
        av_regs2(&r, &fr);
        if (op == '+')
            av3(q, 0, s, 0x1a, r, r, fr);           /* fadd */
        else if (op == '-')
            av3(q, 0, 2 | s, 0x1a, r, r, fr);       /* fsub */
        else if (op == '*')
            av3(q, 1, s, 0x1b, r, r, fr);           /* fmul */
        else
            av3(q, 1, s, 0x1f, r, r, fr);           /* fdiv */
        vtop--;
        return 1;
    }
    switch (op) {
    case '+': case '-': case '&': case '|': case '^':
        break;
    case '*':
        if (es == 8)
            return 0;
        break;
    case TOK_SHL: case TOK_SHR: case TOK_SAR:
        break;
    default:
        return 0;
    }
    av_regs2(&r, &fr);
    switch (op) {
    case '+': av3(q, 0, sz, 0x10, r, r, fr); break; /* add */
    case '-': av3(q, 1, sz, 0x10, r, r, fr); break; /* sub */
    case '*': av3(q, 0, sz, 0x13, r, r, fr); break; /* mul */
    case '&': av3(q, 0, 0, 0x03, r, r, fr); break;  /* and */
    case '|': av3(q, 0, 2, 0x03, r, r, fr); break;  /* orr */
    case '^': av3(q, 1, 0, 0x03, r, r, fr); break;  /* eor */
    case TOK_SHL:
        av3(q, 1, sz, 0x08, r, r, fr);              /* ushl */
        break;
    default:
        /* right: by the negated counts (sshl, ushl shift right by a
           negative count) */
        av2(q, 1, sz, 0x0b, VS(0), fr);             /* neg */
        av3(q, op == TOK_SHR, sz, 0x08, r, r, VS(0));
        break;
    }
    vtop--;
    return 1;
}

/* a vector shifted by an int (vtop): every element by the same count */
ST_FUNC int gen_vec_shift(int op, CType *type)
{
    int q = av_q(type), es = av_es(type), sz = av_log2(es), w = es * 8, r, c, x;

    if (!vec_in_reg(type) || av_fp(type) || av_one64(type))
        return 0;
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
        c = vtop->c.i;
        if (c < 0)
            return 0;
        vpop();
        r = fltr(gv(RC_FLOAT));
        if (c == 0)
            return 1;
        if (op == TOK_SHL) {
            if (c >= w)
                av3(q, 1, 0, 0x03, r, r, r);         /* eor: 0 */
            else
                o(0x0f005400 | q << 30 | (w + c) << 16 | r << 5 | r); /* shl */
        } else {
            if (c > w)
                c = w;
            if (op == TOK_SAR && c == w)
                c = w - 1;
            if (c == w)
                av3(q, 1, 0, 0x03, r, r, r);         /* eor: 0 */
            else
                o(0x0f000400 | q << 30 | (op == TOK_SHR) << 29 | (2 * w - c) << 16 | r << 5 | r);
                /* sshr, ushr */
        }
        return 1;
    }
    /* by a register: dup the count, then by the vector of counts */
    gv(RC_INT);
    vswap();
    r = fltr(gv(RC_FLOAT));
    vswap();
    x = intr(vtop->r);
    if (op != TOK_SHL)
        o(0x4b0003e0 | x << 16 | x);                /* neg w(x), w(x) */
    o(0x0e000c00 | q << 30 | (1 << sz) << 16 | x << 5 | VS(0) | (es == 8 ? 1u << 30 : 0)); /* dup */
    av3(q, op != TOK_SAR, sz, 0x08, r, r, VS(0));    /* ushl, sshl */
    vtop--;
    return 1;
}

ST_FUNC int gen_vec_cmp(int op, CType *type)
{
    int q = av_q(type), es = av_es(type), sz = av_log2(es), r, fr, x, inv = 0, u = 0, opc;

    if (!vec_in_reg(type) || av_one64(type))
        return 0;
    av_regs2(&r, &fr);
    if (av_fp(type)) {
        int s = es == 8;
        switch (op) {
        case TOK_EQ: av3(q, 0, s, 0x1c, r, r, fr); break;           /* fcmeq */
        case TOK_NE: av3(q, 0, s, 0x1c, r, r, fr); inv = 1; break;
        case TOK_GT: av3(q, 1, 2 | s, 0x1c, r, r, fr); break;       /* fcmgt */
        case TOK_GE: av3(q, 1, s, 0x1c, r, r, fr); break;           /* fcmge */
        case TOK_LT: av3(q, 1, 2 | s, 0x1c, r, fr, r); break;
        case TOK_LE: av3(q, 1, s, 0x1c, r, fr, r); break;
        default: return 0;
        }
    } else {
        int swap = 0;
        switch (op) {
        case TOK_EQ: opc = 0x11, u = 1; break;                      /* cmeq */
        case TOK_NE: opc = 0x11, u = 1, inv = 1; break;
        case TOK_GT: opc = 0x06; break;                             /* cmgt */
        case TOK_GE: opc = 0x07; break;                             /* cmge */
        case TOK_LT: opc = 0x06, swap = 1; break;
        case TOK_LE: opc = 0x07, swap = 1; break;
        case TOK_UGT: opc = 0x06, u = 1; break;                     /* cmhi */
        case TOK_UGE: opc = 0x07, u = 1; break;                     /* cmhs */
        case TOK_ULT: opc = 0x06, u = 1, swap = 1; break;
        case TOK_ULE: opc = 0x07, u = 1, swap = 1; break;
        default: return 0;
        }
        if (swap)
            av3(q, u, sz, opc, r, fr, r);
        else
            av3(q, u, sz, opc, r, r, fr);
    }
    if (inv)
        av2(q, 1, 0, 0x05, r, r);                   /* not */
    (void)x;
    vtop--;
    return 1;
}

ST_FUNC int gen_vec_unop(int op, CType *type)
{
    int q = av_q(type), es = av_es(type), r;

    if (!vec_in_reg(type) || av_one64(type))
        return 0;
    r = fltr(gv(RC_FLOAT));
    if (op == '~')
        av2(q, 1, 0, 0x05, r, r);                   /* not */
    else if (av_fp(type))
        av2(q, 1, 2 | (es == 8), 0x0f, r, r);       /* fneg */
    else
        av2(q, 1, av_log2(es), 0x0b, r, r);         /* neg */
    return 1;
}

ST_FUNC int gen_vec_splat(CType *type)
{
    int q = av_q(type), es = av_es(type), r, x;

    if (!vec_in_reg(type) || av_one64(type))
        return 0;
    if (av_fp(type)) {
        r = fltr(gv(RC_FLOAT));
        /* dup vd.4s, vn.s[0] / vd.2d, vn.d[0] */
        o(0x0e000400 | q << 30 | (es == 4 ? 4 : 8) << 16 | r << 5 | r);
        vtop->type = *type;
        return 1;
    }
    x = intr(gv(RC_INT));
    r = get_reg(RC_FLOAT);
    o(0x0e000c00 | q << 30 | (es == 1 ? 1 : es == 2 ? 2 : es == 4 ? 4 : 8) << 16
      | x << 5 | fltr(r));                          /* dup vd.T, w(x)/x(x) */
    vtop->r = r;
    vtop->type = *type;
    return 1;
}

ST_FUNC int gen_vec_extract(int i)
{
    CType t = vtop->type, *et = &t.ref->type;
    int es = av_es(&t), r, d, sz = av_log2(es), imm5;

    if (!vec_in_reg(&t) || (vtop->r & VT_LVAL) || (vtop->r & VT_VALMASK) >= VT_CONST)
        return 0;
    r = fltr(vtop->r & VT_VALMASK);
    imm5 = (i << (sz + 1) | 1 << sz) & 31;
    if (is_float(et->t)) {
        if (i) {
            d = get_reg(RC_FLOAT); /* (r itself if it saved r: the same) */
            o(0x5e000400 | imm5 << 16 | r << 5 | fltr(d)); /* dup s/d(d), vn.T[i] */
            vtop->r = d;
        }
        vtop->type = *et;
        return 1;
    }
    d = get_reg(RC_INT);
    if (es >= 4 || (et->t & VT_UNSIGNED))
        o(0x0e003c00 | (es == 8) << 30 | imm5 << 16 | r << 5 | intr(d)); /* umov */
    else
        o(0x0e002c00 | imm5 << 16 | r << 5 | intr(d)); /* smov w(d), vn.b/h[i] */
    vtop->r = d;
    vtop->type = *et;
    return 1;
}

ST_FUNC int gen_vec_convert(CType *rt)
{
    CType *st = &vtop->type;
    int sq = av_q(st), rq = av_q(rt), se = av_es(st), re = av_es(rt);
    int sf = av_fp(st), rf = av_fp(rt), r, su = !sf && (VEC_ELEM(st)->t & VT_UNSIGNED);
    int ru = !rf && (VEC_ELEM(rt)->t & VT_UNSIGNED);

    if (!vec_in_reg(st) || !vec_in_reg(rt) || (se == 8 && !sq) || (re == 8 && !rq))
        return 0;
    if (!sf && !rf && se == re) {
        gv(RC_FLOAT);
        vtop->type = *rt;
        return 1;
    }
    r = fltr(gv(RC_FLOAT));
    if (se == re && sq == rq) {
        /* scvtf, ucvtf, fcvtzs, fcvtzu (same size) */
        if (!sf)
            av2(sq, su, se == 8, 0x1d, r, r);
        else
            av2(sq, ru, 2 | (se == 8), 0x1b, r, r);
    } else if (re == 2 * se && !sq && rq && !sf && !rf) {
        /* sxtl, uxtl: sshll/ushll #0 */
        o(0x0f00a400 | su << 29 | (8 * se) << 16 | r << 5 | r);
    } else if (se == 2 * re && sq && !rq && !sf && !rf) {
        av2(0, 0, av_log2(re), 0x12, r, r);         /* xtn */
    } else if (sf && rf && re == 8 && se == 4 && !sq && rq) {
        av2(0, 0, 1, 0x17, r, r);                   /* fcvtl */
    } else if (sf && rf && re == 4 && se == 8 && sq && !rq) {
        av2(0, 0, 1, 0x16, r, r);                   /* fcvtn */
    } else if (!sf && rf && se == 4 && re == 8 && !sq && rq) {
        o(0x0f00a400 | su << 29 | 32 << 16 | r << 5 | r); /* sxtl/uxtl .2d */
        av2(1, su, 1, 0x1d, r, r);                  /* scvtf/ucvtf .2d */
    } else if (sf && !rf && se == 8 && re == 4 && sq && !rq) {
        av2(1, ru, 3, 0x1b, r, r);                  /* fcvtzs/fcvtzu .2d */
        av2(0, 0, 2, 0x12, r, r);                   /* xtn .2s */
    } else {
        /* (gv() done: the value is in a register, element by element
           from there) */
        return 0;
    }
    vtop->type = *rt;
    return 1;
}

/* idx[i] is pat[i] or -1 for each i */
static int av_match(int *idx, const int *pat, int k)
{
    int i;
    for (i = 0; i < k; i++)
        if (idx[i] >= 0 && idx[i] != pat[i])
            return 0;
    return 1;
}

ST_FUNC int gen_vec_shuffle(CType *vt, CType *rt, int *idx)
{
    int n = VEC_COUNT(vt), k = VEC_COUNT(rt), es = av_es(vt), sz = av_log2(es);
    int vq = av_q(vt), rq = av_q(rt), r, fr, i, opc = -1;
    int pat[16], two = 0;
    unsigned char m[16];

    if (!vec_in_reg(vt) || !vec_in_reg(rt) || k > 16)
        return 0;
    for (i = 0; i < k; i++)
        if (idx[i] >= n)
            two = 1;
    if (!vq && rq && k == 2 * n) {
        /* two halves joined: ins vd.d[1], vm.d[0] */
        for (i = 0; i < k; i++)
            pat[i] = i;
        if (!av_match(idx, pat, k))
            return 0;
        av_regs2(&r, &fr);
        o(0x6e180400 | fr << 5 | r);
        vtop--;
        vtop->type = *rt;
        return 1;
    }
    if (vq && !rq && k * 2 == n) {
        /* a half */
        for (i = 0; i < k; i++)
            pat[i] = i;
        if (av_match(idx, pat, k)) {
            vpop();
            gv(RC_FLOAT);
            vtop->type = *rt;
            return 1;
        }
        for (i = 0; i < k; i++)
            pat[i] = i + k;
        if (av_match(idx, pat, k)) {
            vpop();
            r = fltr(gv(RC_FLOAT));
            o(0x5e180400 | r << 5 | r);             /* dup d(r), vn.d[1] */
            vtop->type = *rt;
            return 1;
        }
        return 0;
    }
    if (vq != rq || k != n)
        return 0;
    /* zip1, zip2, uzp1, uzp2, trn1, trn2 */
    for (i = 0; i < k; i++)
        pat[i] = (i & 1) ? n + i / 2 : i / 2;
    if (av_match(idx, pat, k))
        opc = 3;
    for (i = 0; i < k && opc < 0; i++)
        pat[i] = ((i & 1) ? n + i / 2 : i / 2) + n / 2;
    if (opc < 0 && av_match(idx, pat, k))
        opc = 7;
    for (i = 0; i < k && opc < 0; i++)
        pat[i] = 2 * i;
    if (opc < 0 && av_match(idx, pat, k))
        opc = 1;
    for (i = 0; i < k && opc < 0; i++)
        pat[i] = 2 * i + 1;
    if (opc < 0 && av_match(idx, pat, k))
        opc = 5;
    for (i = 0; i < k && opc < 0; i++)
        pat[i] = (i & 1) ? n + i - 1 : i;
    if (opc < 0 && av_match(idx, pat, k))
        opc = 2;
    for (i = 0; i < k && opc < 0; i++)
        pat[i] = (i & 1) ? n + i : i + 1;
    if (opc < 0 && av_match(idx, pat, k))
        opc = 6;
    if (opc >= 0 && !(es == 8 && !vq)) {
        av_regs2(&r, &fr);
        o(0x0e000800 | vq << 30 | sz << 22 | fr << 16 | opc << 12 | r << 5 | r);
        vtop--;
        vtop->type = *rt;
        return 1;
    }
    /* tbl with the indexes as bytes: one table (a) or two (a, b in v16,
       v17); an index -1 any (0) */
    for (i = 0; i < (vq ? 16 : 8); i++)
        m[i] = idx[i / es] < 0 ? 0xff : (idx[i / es] % n) * es + i % es
            + (idx[i / es] >= n ? 16 : 0);
    for (; i < 16; i++)
        m[i] = 0xff;
    av_regs2(&r, &fr);
    if (two) {
        av_mov(VS(0), r);
        av_mov(VS(1), fr);
        if (!vq) {
            /* d registers: the table's halves (b at 16 above) */
            o(0x6e180400 | VS(1) << 5 | VS(0));     /* ins v16.d[1], v17.d[0] */
            for (i = 0; i < 16; i++)
                if (m[i] != 0xff && m[i] >= 16)
                    m[i] -= 8;
        }
        av_const(VS(2), m);
        o(0x0e000000 | vq << 30 | VS(2) << 16 | (vq ? 1 : 0) << 13 | VS(0) << 5 | r);
        /* tbl vd, {v16(, v17)}, v18 */
    } else {
        av_const(VS(2), m);
        o(0x0e000000 | vq << 30 | VS(2) << 16 | r << 5 | r); /* tbl vd, {vn}, v18 */
    }
    vtop--;
    vtop->type = *rt;
    return 1;
}

/* ---- __builtin_neon_* ------------------------------------------------------ */

/* the operations arm_neon.h needs that C has no operator for */
enum { N_MISC, N_THREE, N_SPLAT };

struct av_bi {
    const char *name, *sig;
    unsigned char kind, q, u, size, opc;
};

#define N(n, s, k, q, u, sz, op) { "__builtin_neon_" n, s, k, q, u, sz, op }
static const struct av_bi av_bis[] = {
    /* saturating narrows (two registers, misc): sqxtn, uqxtn, sqxtun */
    N("sqxtn_s16", "8q:h", N_MISC, 0, 0, 0, 0x14),
    N("sqxtn_s32", "8h:s", N_MISC, 0, 0, 1, 0x14),
    N("sqxtn_s64", "8s:d", N_MISC, 0, 0, 2, 0x14),
    N("uqxtn_u16", "8q:h", N_MISC, 0, 1, 0, 0x14),
    N("uqxtn_u32", "8h:s", N_MISC, 0, 1, 1, 0x14),
    N("uqxtn_u64", "8s:d", N_MISC, 0, 1, 2, 0x14),
    N("sqxtun_s16", "8q:h", N_MISC, 0, 1, 0, 0x12),
    N("sqxtun_s32", "8h:s", N_MISC, 0, 1, 1, 0x12),
    N("sqxtun_s64", "8s:d", N_MISC, 0, 1, 2, 0x12),
    /* pairwise add long: saddlp, uaddlp */
    N("saddlp_s8", "h:q", N_MISC, 1, 0, 0, 0x02),
    N("saddlp_s16", "s:h", N_MISC, 1, 0, 1, 0x02),
    N("saddlp_s32", "d:s", N_MISC, 1, 0, 2, 0x02),
    N("uaddlp_u8", "h:q", N_MISC, 1, 1, 0, 0x02),
    N("uaddlp_u16", "s:h", N_MISC, 1, 1, 1, 0x02),
    N("uaddlp_u32", "d:s", N_MISC, 1, 1, 2, 0x02),
    N("saddlp_s8_64", "8h:8q", N_MISC, 0, 0, 0, 0x02),
    N("saddlp_s16_64", "8s:8h", N_MISC, 0, 0, 1, 0x02),
    N("uaddlp_u8_64", "8h:8q", N_MISC, 0, 1, 0, 0x02),
    N("uaddlp_u16_64", "8s:8h", N_MISC, 0, 1, 1, 0x02),
    /* absolute values */
    N("abs_s8", "q:q", N_MISC, 1, 0, 0, 0x0b),
    N("abs_s16", "h:h", N_MISC, 1, 0, 1, 0x0b),
    N("abs_s32", "s:s", N_MISC, 1, 0, 2, 0x0b),
    N("fabs_f32", "f:f", N_MISC, 1, 0, 2, 0x0f),
    /* three registers: saturating add and sub, halving add, min, max */
    N("sqadd_s8", "q:qq", N_THREE, 1, 0, 0, 0x01),
    N("sqadd_s16", "h:hh", N_THREE, 1, 0, 1, 0x01),
    N("sqadd_s32", "s:ss", N_THREE, 1, 0, 2, 0x01),
    N("uqadd_u8", "q:qq", N_THREE, 1, 1, 0, 0x01),
    N("uqadd_u16", "h:hh", N_THREE, 1, 1, 1, 0x01),
    N("uqadd_u32", "s:ss", N_THREE, 1, 1, 2, 0x01),
    N("sqsub_s8", "q:qq", N_THREE, 1, 0, 0, 0x05),
    N("sqsub_s16", "h:hh", N_THREE, 1, 0, 1, 0x05),
    N("sqsub_s32", "s:ss", N_THREE, 1, 0, 2, 0x05),
    N("uqsub_u8", "q:qq", N_THREE, 1, 1, 0, 0x05),
    N("uqsub_u16", "h:hh", N_THREE, 1, 1, 1, 0x05),
    N("uqsub_u32", "s:ss", N_THREE, 1, 1, 2, 0x05),
    N("urhadd_u8", "q:qq", N_THREE, 1, 1, 0, 0x02),
    N("urhadd_u16", "h:hh", N_THREE, 1, 1, 1, 0x02),
    N("smax_s8", "q:qq", N_THREE, 1, 0, 0, 0x0c),
    N("smax_s16", "h:hh", N_THREE, 1, 0, 1, 0x0c),
    N("smax_s32", "s:ss", N_THREE, 1, 0, 2, 0x0c),
    N("umax_u8", "q:qq", N_THREE, 1, 1, 0, 0x0c),
    N("umax_u16", "h:hh", N_THREE, 1, 1, 1, 0x0c),
    N("umax_u32", "s:ss", N_THREE, 1, 1, 2, 0x0c),
    N("smin_s8", "q:qq", N_THREE, 1, 0, 0, 0x0d),
    N("smin_s16", "h:hh", N_THREE, 1, 0, 1, 0x0d),
    N("smin_s32", "s:ss", N_THREE, 1, 0, 2, 0x0d),
    N("umin_u8", "q:qq", N_THREE, 1, 1, 0, 0x0d),
    N("umin_u16", "h:hh", N_THREE, 1, 1, 1, 0x0d),
    N("umin_u32", "s:ss", N_THREE, 1, 1, 2, 0x0d),
    N("fmax_f32", "f:ff", N_THREE, 1, 0, 0, 0x1e),
    N("fmin_f32", "f:ff", N_THREE, 1, 0, 2, 0x1e),
    N("sqdmulh_s16", "h:hh", N_THREE, 1, 0, 1, 0x16),
    N("sqdmulh_s32", "s:ss", N_THREE, 1, 0, 2, 0x16),
    N("sqrdmulh_s16", "h:hh", N_THREE, 1, 1, 1, 0x16),
    N("sqrdmulh_s32", "s:ss", N_THREE, 1, 1, 2, 0x16),
    N("addp_s8", "q:qq", N_THREE, 1, 0, 0, 0x17),
    N("addp_s16", "h:hh", N_THREE, 1, 0, 1, 0x17),
    N("addp_s32", "s:ss", N_THREE, 1, 0, 2, 0x17),
    /* shifts by a vector of signed counts */
    N("sshl_8", "q:qq", N_THREE, 1, 0, 0, 0x08),
    N("sshl_16", "h:hh", N_THREE, 1, 0, 1, 0x08),
    N("sshl_32", "s:ss", N_THREE, 1, 0, 2, 0x08),
    N("ushl_8", "q:qq", N_THREE, 1, 1, 0, 0x08),
    N("ushl_16", "h:hh", N_THREE, 1, 1, 1, 0x08),
    N("ushl_32", "s:ss", N_THREE, 1, 1, 2, 0x08),
    /* pecc's own, for arm_neon.h: a scalar in each element (dup) */
    N("pecc_dupq_8", "q:i", N_SPLAT, 1, 0, 0, 0),
    N("pecc_dupq_16", "h:i", N_SPLAT, 1, 0, 1, 0),
    N("pecc_dupq_32", "s:i", N_SPLAT, 1, 0, 2, 0),
    N("pecc_dupq_64", "d:l", N_SPLAT, 1, 0, 3, 0),
    N("pecc_dupq_f32", "f:x", N_SPLAT, 1, 0, 2, 1),
    N("pecc_dupq_f64", "g:y", N_SPLAT, 1, 0, 3, 1),
    N("pecc_dup_8", "8q:i", N_SPLAT, 0, 0, 0, 0),
    N("pecc_dup_16", "8h:i", N_SPLAT, 0, 0, 1, 0),
    N("pecc_dup_32", "8s:i", N_SPLAT, 0, 0, 2, 0),
    N("pecc_dup_64", "8d:l", N_SPLAT, 0, 0, 3, 0),
    N("pecc_dup_f32", "8f:x", N_SPLAT, 0, 0, 2, 1),
    N("pecc_dup_f64", "8g:y", N_SPLAT, 0, 0, 3, 1),
};
#undef N

/* (no __builtin_ia32_*; the names are __builtin_neon_*) */
ST_FUNC int gen_vec_bi_find(const char *name, const char **sig)
{
    int i;
    for (i = 0; i < (int)(sizeof av_bis / sizeof av_bis[0]); i++)
        if (!strcmp(av_bis[i].name, name)) {
            *sig = av_bis[i].sig;
            return i;
        }
    return -1;
}

/* __has_builtin of one (peccgen.c's gen_has_builtin) */
ST_FUNC int gen_vec_bi_has(const char *name)
{
    const char *sig;
    return gen_vec_bi_find(name, &sig) >= 0;
}

ST_FUNC int gen_vec_halves(CType *type)
{
    (void)type;
    return 0;
}

ST_FUNC int gen_vec_bi_zero(int at)
{
    (void)at;
    return 0;
}

ST_FUNC void gen_vec_bi_emit(int index, int imm, int rnd, int wzero)
{
    const struct av_bi *b = &av_bis[index];
    int r, fr;

    if (b->kind == N_SPLAT) {
        /* the element type and count from the row (opc 1: floating) */
        static const int it[4] = { VT_BYTE, VT_SHORT, VT_INT, VT_LLONG };
        CType vt, e;
        e.t = b->opc ? (b->size == 2 ? VT_FLOAT : VT_DOUBLE) : it[b->size];
        e.ref = NULL;
        vec_make(&vt, &e, (b->q ? 16 : 8) >> b->size);
        if (!gen_vec_splat(&vt)) {
            /* one 64-bit element in a d register: the value itself */
            if (b->opc)
                gv(RC_FLOAT);
            else {
                int x = intr(gv(RC_INT)), d = get_reg(RC_FLOAT);
                o(0x9e670000 | x << 5 | fltr(d)); /* fmov d(d), x(x) */
                vtop->r = d;
            }
            vtop->type = vt;
        }
    } else if (b->kind == N_THREE) {
        av_regs2(&r, &fr);
        av3(b->q, b->u, b->size, b->opc, r, r, fr);
        vtop--;
    } else {
        r = fltr(gv(RC_FLOAT));
        av2(b->q, b->u, b->size, b->opc, r, r);
    }
    (void)imm;
}

/* target_clones has no target but "default" here (peccvec.c refuses it) */
ST_FUNC void gen_vec_dispatch(Sym *f, int n, Sym **clone, unsigned long long *mask)
{
}
