/* x86_64 VEX and EVEX encodings for the PECC assembler */
/* Included by x86-asm.c. The instructions are rows of x86_64-vec.h, which
   says how a row reads; this file parses the operands (with EVEX's {%k},
   {z}, {1toN}, {sae} and {rn-sae}) and the pseudo-prefixes ({evex}),
   finds the first row they fit and encodes it as gas does (tests/vec
   checks every row against gas byte for byte). */

#include "x86_64-vec.h"

typedef struct VecInsn {
    const char *name, *spec;
    uint32_t flags;
    uint8_t opc, ext, tup, esz;
} VecInsn;

static const VecInsn vec_insns[] = {
#define VEC(n, s, f, o, e, t, z) { n, s, f, o, e, t, z },
#include "x86_64-vec.h"
#undef VEC
};

#define VEC_N ((int)(sizeof(vec_insns) / sizeof(vec_insns[0])))
#define VEC_MAX_OPS 5

/* the rows by name, each name's in table order */
static uint16_t vec_order[VEC_N];
static int vec_sorted;

enum { ER_SAE = 1, ER_RC }; /* + 0 nearest, 1 down, 2 up, 3 zero */
enum { ENC_VEX = 1, ENC_VEX3, ENC_EVEX };
/* the pseudo-prefix of the instruction that follows it (asm_opcode) */
static int asm_enc;

typedef struct VecOps {
    Operand op[VEC_MAX_OPS];
    int bcst[VEC_MAX_OPS];  /* {1toN}: N */
    int nb;
    int mask, zero;         /* {%kN} and {z} on the last operand */
    int seg;                /* segment prefix */
    int er;                 /* {sae} (ER_SAE) or ER_RC + the rounding mode */
    int er_at;              /* the operand it stands before */
    int enc;                /* pseudo-prefix: ENC_xxx, 0 none */
} VecOps;

typedef struct VecEnc {
    int r, v, m, s, imm;    /* the operand in each role, -1: none */
    int vl;                 /* vector length in bits, 0: scalar (LIG) */
    int evex, w, bc;
    int gsize;              /* 32 or 64: the g operands' size */
} VecEnc;

static int vec_order_cmp(const void *a, const void *b)
{
    int i = *(const uint16_t *)a, j = *(const uint16_t *)b;
    int c = strcmp(vec_insns[i].name, vec_insns[j].name);
    return c ? c : i - j;
}

/* row i, or 0 past the last */
ST_FUNC int vec_form(int i, VecForm *o)
{
    const VecInsn *v = &vec_insns[i];
    if (i < 0 || i >= VEC_N)
        return 0;
    o->spec = v->spec, o->flags = v->flags, o->opc = v->opc, o->ext = v->ext, o->tup = v->tup, o->esz = v->esz;
    return 1;
}

/* the first row of an encoding, or -1: EVEX (evex 1) or VEX, map (1 0f, 2
   0f38, 3 0f3a), pp (0 none, 1 66, 2 f3, 3 f2), W, the opcode, ModRM.reg
   (dig: a row without a reg operand has its /digit) and whether rm is
   memory (mem) */
ST_FUNC int vec_form_find(int evex, int map, int pp, int w, int opc, int dig, int mem)
{
    unsigned want = pp | map << 2, enc = evex ? VF_EVEX : VF_VEX, w1 = evex ? VF_EW1 : VF_VW1;
    int i;
    for (i = 0; i < VEC_N; i++) {
        const VecInsn *v = &vec_insns[i];
        const char *p;
        int hasr = 0, m = 0;
        if (v->opc != opc || (v->flags & (VF_PP | VF_MAP)) != want || !(v->flags & enc) || (v->flags & VF_XI)
            || (!(v->flags & VF_WG) && !(v->flags & w1) != !w))
            continue;
        for (p = v->spec; *p; p++) {
            if (*p == 'R')
                hasr = 1;
            if (*p == 'M' || *p == 'm' || *p == 'r' || *p == 'X')
                m = *p;
            if (*p != 'I' && *p != ',')
                p++;
        }
        if ((!hasr && v->ext != dig) || (m == 'm' && !mem) || (m == 'X' && !mem) || (m == 'r' && mem))
            continue;
        return i;
    }
    return -1;
}

/* the position in vec_order of the first row of name, or -1 */
static int vec_find(const char *name)
{
    int lo = 0, hi = VEC_N, mid;

    if (!vec_sorted) {
        for (mid = 0; mid < VEC_N; mid++)
            vec_order[mid] = mid;
        qsort(vec_order, VEC_N, sizeof vec_order[0], vec_order_cmp);
        vec_sorted = 1;
    }
    while (lo < hi) {
        mid = (lo + hi) / 2;
        if (strcmp(vec_insns[vec_order[mid]].name, name) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < VEC_N && !strcmp(vec_insns[vec_order[lo]].name, name))
        return lo;
    return -1;
}

static int vec_bits(uint32_t type)
{
    if (type & OP_EA)
        return 0;
    if (type & OP_SSE)
        return 128;
    if (type & OP_YMM)
        return 256;
    if (type & OP_ZMM)
        return 512;
    return 0;
}

/* a vector of sz bits as kind k: v sets or checks VL, h the half */
static int vec_size_kind(char k, int sz, int *vl, int *hsz)
{
    switch (k) {
    case 'v':
        if (*vl && sz != *vl)
            return 0;
        *vl = sz;
        return 1;
    case 'h':
        if (*hsz && sz != *hsz)
            return 0;
        *hsz = sz;
        return 1;
    case 'x': return sz == 128;
    case 'y': return sz == 256;
    case 'z': return sz == 512;
    }
    return 0;
}

/* do the operands fit row vi? Fills e */
static int vec_match(const VecInsn *vi, VecOps *vo, int force_g, VecEnc *e)
{
    const char *p = vi->spec;
    uint32_t flags = vi->flags, lmask = flags & VF_LMASK, t;
    int i, sz, vl = 0, hsz = 0, need_evex = vo->enc == ENC_EVEX, er_at = 0;
    char role, kind;
    Operand *op;

    e->r = e->v = e->m = e->s = e->imm = -1;
    e->gsize = force_g;
    e->bc = 0;
    for (i = 0; *p; i++) {
        role = *p++;
        kind = role == 'I' ? 0 : *p++;
        if (*p == ',')
            p++;
        if (i >= vo->nb)
            return 0;
        op = &vo->op[i];
        t = op->type;
        if (role == 'I') {
            if (!(t & (OP_IM8 | OP_IM8S)))
                return 0;
            e->imm = i;
            er_at = i + 1;
            continue;
        }
        if (role == 'X') {
            /* VSIB: the index's size is the kind's */
            if (!(t & OP_VSIB) || vo->bcst[i])
                return 0;
            sz = (t & OP_VSIBX) ? 128 : (t & OP_VSIBY) ? 256 : 512;
            if (!vec_size_kind(kind, sz, &vl, &hsz))
                return 0;
            if (op->reg2 >= 16 || sz == 512)
                need_evex = 1;
        } else if (t & OP_EA) {
            if ((role != 'M' && role != 'm') || (t & OP_VSIB))
                return 0;
            if (vo->bcst[i]) {
                if (vi->tup != T_FV && vi->tup != T_HV)
                    return 0;
                e->bc = vo->bcst[i];
                need_evex = 1;
            }
        } else {
            if (role == 'm' || vo->bcst[i])
                return 0;
            switch (kind) {
            case 'v': case 'h': case 'x': case 'y': case 'z':
                if (!(sz = vec_bits(t)) || !vec_size_kind(kind, sz, &vl, &hsz))
                    return 0;
                break;
            case 'g':
                sz = (t & OP_REG32) ? 32 : (t & OP_REG64) ? 64 : 0;
                if (!sz || (e->gsize && sz != e->gsize))
                    return 0;
                e->gsize = sz;
                if (role == 'M' && !i)
                    er_at = 1; /* vcvtsi2sd %rax, {rn-sae}, ... */
                break;
            case 'd':
                if (!(t & OP_REG32) || (force_g && force_g != 32))
                    return 0;
                break;
            case 'Q':
                if (!(t & OP_REG64) || (force_g && force_g != 64))
                    return 0;
                break;
            case 'k':
                if (!(t & OP_KREG))
                    return 0;
                break;
            default:            /* cover: an internal check: every kind of the table is above */
                pecc_internal_error("vector table: kind");
            }
            if (vec_bits(t) && (op->reg >= 16 || (t & OP_ZMM)))
                need_evex = 1;
        }
        switch (role) {
        case 'R': e->r = i; break;
        case 'V': e->v = i; break;
        case 'S': e->s = i; break;
        default: e->m = i; break; /* M, m, r, X */
        }
    }
    if (i != vo->nb)
        return 0;

    /* the vector length */
    if (!vl) {
        if (e->bc)
            vl = e->bc * vi->esz * (vi->tup == T_HV ? 16 : 8);
        else if (hsz == 256)
            vl = 512; /* vcvtpd2ps (%rax), %ymm1 */
        else if (lmask && !(lmask & (lmask - 1)))
            vl = lmask == VF_L128 ? 128 : lmask == VF_L256 ? 256 : 512;
        else if (lmask)
            return 0; /* a memory operand's length is not known */
    }
    if (lmask) {
        if (!(lmask & (vl == 128 ? VF_L128 : vl == 256 ? VF_L256 :
                       vl == 512 ? VF_L512 : 0)))
            return 0;
    } else if (vl)
        return 0;
    if (hsz && hsz != (vl > 256 ? vl / 2 : 128))
        return 0;
    if (e->bc && e->bc * vi->esz * (vi->tup == T_HV ? 16 : 8) != vl)
        return 0;
    e->vl = vl;

    if (vo->er) {
        /* {sae}, {rn-sae}: register forms of 512 bits and scalar ones */
        t = flags & VF_ER;
        if ((vo->er == ER_SAE) != (t == VF_SAE) || !t || vo->er_at != er_at
            || (e->m >= 0 && (vo->op[e->m].type & OP_EA)) || (lmask && vl != 512)
            || (t == VF_RCQ && e->gsize != 64))
            return 0;
        need_evex = 1;
    }

    /* VEX unless only EVEX has what is used, or as {vex} and {evex} say */
    if (vl == 512 || vo->mask || vo->zero)
        need_evex = 1;
    if (!(flags & VF_EVEX) ? need_evex
        : (need_evex || !(flags & VF_VEX)) && vo->enc && vo->enc != ENC_EVEX)
        return 0;
    e->evex = need_evex || !(flags & VF_VEX);
    if (e->evex) {
        if (e->s >= 0)
            return 0;
        if ((vo->mask || vo->zero) && (flags & VF_NK))
            return 0;
        if ((flags & VF_KREQ) && (!vo->mask || vo->zero))
            return 0;
        if (vo->zero) {
            /* zeroing needs a mask, and a vector register to zero */
            t = vo->op[vo->nb - 1].type;
            if (!vo->mask || !vec_bits(t))
                return 0;
        }
    }
    if (flags & VF_WG)
        e->w = e->gsize == 64;
    else
        e->w = !!(flags & (e->evex ? VF_EW1 : VF_VW1));
    return 1;
}

/* ModRM, SIB and displacement; with EVEX a disp8 counts n bytes. Returns
   the end of a symbol's pc-relative displacement, or 0 */
static int vec_modrm(int reg, Operand *op, int n)
{
    int base = op->reg, index = op->reg2, mod, rm, d8 = 0;
    int64_t d;

    reg &= 7;
    if (!(op->type & OP_EA)) {
        g(0xc0 | reg << 3 | (op->reg & 7));
        return 0;
    }
    if (base == -2) {
        /* rip-relative: N(%rip) is the displacement N */
        g(0x05 | reg << 3);
        if (!op->e.sym) {
            gen_le32(op->e.v);
            return 0;
        }
        gen_addrpc32(VT_SYM, op->e.sym, op->e.v);
        return ind;
    }
    if (index == 4 && !(op->type & OP_VSIB))
        pecc_error("%%rsp cannot be an index register");
    if (base == -1 && index == -1) {
        /* absolute: SIB without base or index */
        g(0x04 | reg << 3);
        g(0x25);
        gen_expr32(&op->e);
        return 0;
    }
    d = (int64_t)op->e.v;
    if (base == -1)
        mod = 0x00;
    else if (!op->e.sym && d == 0 && (base & 7) != 5)
        mod = 0x00;
    else if (!op->e.sym && d % n == 0 && d / n == (int8_t)(d / n))
        mod = 0x40, d8 = (int)(d / n);
    else
        mod = 0x80;
    rm = (index != -1 || base == -1 || (base & 7) == 4) ? 4 : base & 7;
    g(mod | reg << 3 | rm);
    if (rm == 4)
        g(op->shift << 6 | ((index == -1 ? 4 : index) & 7) << 3
          | (base == -1 ? 5 : base & 7));
    if (mod == 0x40)
        g(d8);
    else if (mod == 0x80 || base == -1)
        gen_expr32(&op->e);
    return 0;
}

/* EVEX's N for a memory operand (Intel SDM vol. 2, tables 2-34, 2-35) */
static int vec_disp8n(const VecInsn *vi, const VecEnc *e)
{
    int full = e->vl / 8;

    switch (vi->tup) {
    case T_FV:   return e->bc ? vi->esz : full;
    case T_HV:   return e->bc ? vi->esz : full / 2;
    case T_FVM:  return full;
    case T_HVM:  return full / 2;
    case T_QVM:  return full / 4;
    case T_OVM:  return full / 8;
    case T_FIX:  return vi->esz;
    case T_FIXG: return e->w ? 8 : 4;
    case T_DUP:  return e->vl == 128 ? 8 : full;
    }
    pecc_internal_error("vector table: no tuple for an EVEX row");
    return 1;
}

static void vec_emit(const VecInsn *vi, VecOps *vo, const VecEnc *e)
{
    uint32_t flags = vi->flags;
    Operand *rm = e->m >= 0 ? &vo->op[e->m] : NULL;
    int pp = flags & VF_PP, map = (flags & VF_MAP) >> 2;
    int reg, vvvv, vhi, b = 0, x = 0, l, pc = 0;

    reg = e->r >= 0 ? vo->op[e->r].reg : (flags & VF_XI) ? 0 : vi->ext;
    vvvv = e->v >= 0 ? vo->op[e->v].reg : 0;
    vhi = vvvv & 16;
    if (rm && (rm->type & OP_EA)) {
        b = rm->reg >= 8;
        x = rm->reg2 >= 0 && (rm->reg2 & 8);
        if (rm->type & OP_VSIB)
            vhi = rm->reg2 & 16; /* EVEX.V' extends a vector index */
    } else if (rm) {
        b = rm->reg >> 3 & 1;
        x = rm->reg >> 4 & 1; /* EVEX: a vector register's bit 4 */
    }
    l = vo->er ? vo->er - (vo->er >= ER_RC ? ER_RC : ER_SAE)
        : e->vl == 512 ? 2 : e->vl == 256;

    if (vo->seg)
        g(vo->seg);
    if (rm && (rm->type & OP_EA32))
        g(0x67);
    if (e->evex) {
        g(0x62);
        g(!(reg & 8) << 7 | !x << 6 | !b << 5 | !(reg & 16) << 4 | map);
        g(e->w << 7 | (~vvvv & 15) << 3 | 4 | pp);
        g(vo->zero << 7 | l << 5 | (e->bc || vo->er) << 4 | !vhi << 3 | vo->mask);
    } else if (map == 1 && !e->w && !x && !b && vo->enc != ENC_VEX3) {
        g(0xc5);
        g(!(reg & 8) << 7 | (~vvvv & 15) << 3 | l << 2 | pp);
    } else {
        g(0xc4);
        g(!(reg & 8) << 7 | !x << 6 | !b << 5 | map);
        g(e->w << 7 | (~vvvv & 15) << 3 | l << 2 | pp);
    }
    g(vi->opc);
    if (rm)
        pc = vec_modrm(reg, rm, e->evex && (rm->type & OP_EA)
                       ? vec_disp8n(vi, e) : 1);
    if (e->s >= 0)
        g(vo->op[e->s].reg << 4);
    else if (e->imm >= 0)
        g(vo->op[e->imm].e.v);
    else if (flags & VF_XI)
        g(vi->ext);
    if (pc)
        asm_pcrel_end(pc);
}

/* {evex}, {vex} or {vex3} before an instruction: for the next one */
ST_FUNC void asm_pseudo_prefix(void)
{
    const char *p;
    int enc = 0;

    while (tok == '{') {
        next();
        p = tok >= TOK_IDENT ? get_tok_str(tok, NULL) : "";
        if (!strcmp(p, "evex"))
            enc = ENC_EVEX;
        else if (!strcmp(p, "vex") || !strcmp(p, "vex2"))
            enc = ENC_VEX;
        else if (!strcmp(p, "vex3"))
            enc = ENC_VEX3;
        else
            expect("{evex}, {vex} or {vex3}");
        next();
        skip('}');
    }
    if (tok < TOK_IDENT)
        expect("an instruction");
    asm_enc = enc;
}

/* {sae} or a rounding mode, an operand of its own, before its '}' */
static int vec_parse_er(void)
{
    const char *p = tok >= TOK_IDENT ? get_tok_str(tok, NULL) : "";
    static const char modes[4][3] = { "rn", "rd", "ru", "rz" };
    int i;

    if (!strcmp(p, "sae")) {
        next();
        return ER_SAE;
    }
    for (i = 0; i < 4; i++) {
        if (!strcmp(p, modes[i])) {
            next();
            skip('-');
            if (tok >= TOK_IDENT && !strcmp(get_tok_str(tok, NULL), "sae")) {
                next();
                return ER_RC + i;
            }
            break;
        }
    }
    expect("{sae}, {rn-sae}, {rd-sae}, {ru-sae} or {rz-sae}");
    return 0;
}

/* the operands of an instruction, with their decorators */
static void vec_parse(PECCState *s1, VecOps *vo)
{
    Operand *pop;
    Operand k;
    const char *p;
    int n;

    memset(vo, 0, sizeof *vo);
    vo->enc = asm_enc;
    asm_enc = 0;
    for (;;) {
        if (tok == ';' || tok == TOK_LINEFEED)
            break;
        if (tok == '{') {
            if (vo->er)
                pecc_error("one {sae} or rounding mode");
            next();
            vo->er = vec_parse_er();
            vo->er_at = vo->nb;
            skip('}');
            skip(',');
        }
        if (vo->nb >= VEC_MAX_OPS)
            pecc_error("incorrect number of operands");
        if (vo->mask || vo->zero)
            pecc_error("{%%k} and {z} go after the last operand");
        pop = &vo->op[vo->nb];
        parse_operand(s1, pop);
        if (tok == ':') {
            if (!(pop->type & OP_SEG) || vo->seg)
                pecc_error("incorrect prefix");
            vo->seg = segment_prefixes[pop->reg];
            next();
            parse_operand(s1, pop);
            if (!(pop->type & OP_EA))
                pecc_error("segment prefix must be followed by memory reference");
        }
        while (tok == '{') {
            next();
            if (tok == '%') {
                parse_operand(s1, &k);
                if (!(k.type & OP_KREG) || !k.reg || vo->mask)
                    pecc_error("one write mask, %%k1-%%k7");
                vo->mask = k.reg;
            } else if (tok >= TOK_IDENT && !strcmp(get_tok_str(tok, NULL), "z")) {
                if (vo->zero)
                    pecc_error("{z} twice");
                vo->zero = 1;
                next();
            } else if (tok == TOK_PPNUM && !strncmp(p = tokc.str.data, "1to", 3)
                       && (n = atoi(p + 3)) >= 2 && n <= 64 && !(n & (n - 1))) {
                if (!(pop->type & OP_EA) || vo->bcst[vo->nb])
                    pecc_error("{1to%d} needs one memory operand", n);
                vo->bcst[vo->nb] = n;
                next();
            } else {
                expect("{%k1-7}, {z} or {1toN}");
            }
            skip('}');
        }
        vo->nb++;
        if (tok != ',')
            break;
        next();
    }
}

/* the instruction if opcode names a VEX or EVEX one, else 0 */
static int asm_vec_opcode(PECCState *s1, int opcode, VecOps *vo)
{
    const char *name = get_tok_str(opcode, NULL), *row;
    const VecInsn *vi;
    VecEnc e;
    char base[32];
    int k, j, force_g = 0;
    size_t len;

    k = vec_find(name);
    if (k < 0) {
        /* a size suffix on an instruction of general registers */
        len = strlen(name);
        if (len < 2 || len >= sizeof base
            || (name[len - 1] != 'l' && name[len - 1] != 'q'))
            return 0;
        memcpy(base, name, len - 1);
        base[len - 1] = '\0';
        k = vec_find(base);
        if (k < 0 || !(vec_insns[vec_order[k]].flags & VF_WG)
            || !(vec_insns[vec_order[k]].flags & (VF_VEX | VF_EVEX)))
            return 0;
        force_g = name[len - 1] == 'l' ? 32 : 64;
    }
    row = vec_insns[vec_order[k]].name;
    /* a legacy-only name is not one */
    for (j = k; j < VEC_N && !strcmp(vec_insns[vec_order[j]].name, row); j++)
        if (vec_insns[vec_order[j]].flags & (VF_VEX | VF_EVEX))
            break;
    if (j == VEC_N || strcmp(vec_insns[vec_order[j]].name, row))
        return 0;
    for (; k < VEC_N && !strcmp(vec_insns[vec_order[k]].name, row); k++) {
        vi = &vec_insns[vec_order[k]];
        if (!(vi->flags & (VF_VEX | VF_EVEX)) || !vec_match(vi, vo, force_g, &e))
            continue;
        if (!e.evex && (vi->flags & VF_SW) && !(vo->op[e.m].type & OP_EA)
            && vo->enc != ENC_VEX3 && vo->op[e.m].reg >= 8 && vo->op[e.r].reg < 8) {
            /* only rm needs VEX's third byte: the other direction has
               two, as gas */
            vi++;
            if (!vec_match(vi, vo, force_g, &e) || e.evex)
                pecc_internal_error("vector table: swapped row");
        }
        if (e.m >= 0 && (vo->op[e.m].type & OP_VSIB)) {
            /* a gather faults (#UD) on these: gas warns too */
            int idx = vo->op[e.m].reg2;
            int dst = e.r == vo->nb - 1 ? vo->op[e.r].reg : -1;
            if (e.v >= 0 && (vo->op[e.v].reg == dst || vo->op[e.v].reg == idx
                             || dst == idx))
                pecc_warning("mask, index, and destination registers should be distinct");
            else if (dst == idx)
                pecc_warning("index and destination registers should be distinct");
        }
        if ((vi->flags & VF_K2) && (vo->op[e.r].reg & 1)) {
            j = vo->op[e.r].reg;
            pecc_warning("operand %d `%%k%d' implicitly denotes `%%k%d' to `%%k%d' group in `%s'",
                         e.r + 1, j, j - 1, j, name);
        }
        asm_pfx_put();
        vec_emit(vi, vo, &e);
        return 1;
    }
    pecc_error("bad operand with opcode '%s'", name);
    return 1;
}

/* ---- legacy SSE and MMX ---- */

/* do the operands fit row vi's legacy form? mmx: its %mm form. Fills e
   (r, m, imm; w: REX.W; vl: an operand of 16 bits) */
static int leg_match(const VecInsn *vi, VecOps *vo, int mmx, int force_g, VecEnc *e)
{
    const char *p = vi->spec;
    uint32_t lmask = vi->flags & VF_LMASK, t;
    int i = 0, sz;
    char role, kind;
    Operand *op;

    if (lmask && !(lmask & VF_L128))
        return 0;
    if (vo->mask || vo->zero || vo->er || vo->enc)
        return 0;
    e->r = e->v = e->m = e->s = e->imm = -1;
    e->gsize = force_g;
    e->vl = 0;
    while (*p) {
        role = *p++;
        kind = role == 'I' ? 0 : *p++;
        if (*p == ',')
            p++;
        if (role == 'V')
            continue; /* the destination */
        if (role == 'S' || role == 'X' || i >= vo->nb || vo->bcst[i])
            return 0;
        op = &vo->op[i];
        t = op->type;
        if (role == 'I') {
            if (!(t & (OP_IM8 | OP_IM8S)))
                return 0;
            e->imm = i++;
            continue;
        }
        if (t & OP_EA) {
            if ((role != 'M' && role != 'm') || (t & OP_VSIB))
                return 0;
        } else {
            if (role == 'm')
                return 0;
            switch (kind) {
            case 'v': case 'h': case 'x':
                if (mmx ? !(t & OP_MMX) : !(t & OP_SSE) || op->reg >= 16)
                    return 0;
                break;
            case 'q':
                if (!(t & OP_MMX))
                    return 0;
                break;
            case 'g':
                sz = (t & OP_REG32) ? 32 : (t & OP_REG64) ? 64 : 0;
                if (!sz || (e->gsize && sz != e->gsize))
                    return 0;
                e->gsize = sz;
                break;
            case 'b':
                if (!(t & OP_REG8))
                    return 0;
                break;
            case 'w':
                if (!(t & OP_REG16))
                    return 0;
                break;
            case 'd':
                if (!(t & OP_REG32) || (force_g && force_g != 32))
                    return 0;
                break;
            case 'Q':
                if (!(t & OP_REG64) || (force_g && force_g != 64))
                    return 0;
                break;
            default:            /* cover: no row with a legacy form has such a kind (y, z, k) */
                return 0;
            }
            if (role == 'Z') {
                if (op->reg)
                    return 0;
                i++;
                continue;
            }
        }
        if (kind == 'w')
            e->vl = 16;
        switch (role) {
        case 'R': e->r = i; break;
        default: e->m = i; break; /* M, m, r */
        }
        i++;
    }
    if (i != vo->nb)
        return 0;
    e->w = (vi->flags & VF_WG) ? e->gsize == 64 : !!(vi->flags & VF_VW1);
    return 1;
}

/* REX's bits for an operand: rm (b) or reg (r) */
static int leg_rex_bits(Operand *op, int is_rm, int *low8, int *high8)
{
    int rex = 0;

    if (op->type & OP_EA) {
        if (op->reg >= 8)
            rex |= 1;
        if (op->reg2 >= 8)
            rex |= 2;
        return rex;
    }
    if (op->reg >= 8)
        rex |= is_rm ? 1 : 4;
    if (op->type & OP_REG8_LOW)
        *low8 = 1;
    else if ((op->type & OP_REG8) && op->reg >= 4 && op->reg < 8)
        *high8 = op->reg;
    return rex;
}

static void leg_emit(const VecInsn *vi, VecOps *vo, int mmx, const VecEnc *e)
{
    uint32_t flags = vi->flags;
    Operand *rm = e->m >= 0 ? &vo->op[e->m] : NULL;
    int pp = flags & VF_PP, map = (flags & VF_MAP) >> 2;
    int reg, rex, low8 = 0, high8 = 0, pc = 0;

    reg = e->r >= 0 ? vo->op[e->r].reg : (flags & VF_XI) ? 0 : vi->ext;
    rex = e->w ? 8 : 0;
    if (e->r >= 0)
        rex |= leg_rex_bits(&vo->op[e->r], 0, &low8, &high8);
    if (rm)
        rex |= leg_rex_bits(rm, 1, &low8, &high8);
    if (low8)
        rex |= 0x40;
    if (rex && high8)
        pecc_error("can't encode register %%%ch when REX prefix is required",
                   "acdb"[high8 - 4]);

    if (vo->seg)
        g(vo->seg);
    if (rm && (rm->type & OP_EA32))
        g(0x67);
    if (e->vl == 16)
        g(0x66);
    asm_pfx_put();
    if (pp && !(mmx && pp == VF_66))
        g(pp == VF_66 ? 0x66 : pp == VF_F3 ? 0xf3 : 0xf2);
    if (rex)
        g(0x40 | rex);
    g(0x0f);
    if (map == 2)
        g(0x38);
    else if (map == 3)
        g(0x3a);
    g(vi->opc);
    if (rm)
        pc = vec_modrm(reg, rm, 1);
    if (e->imm >= 0)
        g(vo->op[e->imm].e.v);
    else if (flags & VF_XI)
        g(vi->ext);
    if (pc)
        asm_pcrel_end(pc);
}

/* rows of name with any of flags, from position k of vec_order: the
   first that fits is encoded; 1 if one was, -1 if the name has rows but
   none fits, 0 if it has none */
static int leg_try(VecOps *vo, const char *name, uint32_t flags, int force_g)
{
    const VecInsn *vi;
    VecEnc e;
    int k, mmx, seen = 0;

    k = vec_find(name);
    if (k < 0)
        return 0;
    for (; k < VEC_N && !strcmp(vec_insns[vec_order[k]].name, name); k++) {
        vi = &vec_insns[vec_order[k]];
        if (!(vi->flags & flags) || (force_g && !(vi->flags & VF_WG)))
            continue;
        seen = 1;
        for (mmx = 0; mmx <= !!(vi->flags & VF_MMX); mmx++) {
            if (!leg_match(vi, vo, mmx, force_g, &e))
                continue;
            leg_emit(vi, vo, mmx, &e);
            return 1;
        }
    }
    return seen ? -1 : 0;
}

/* a legacy SSE or MMX instruction (or crc32, movbe): 1 if encoded, -1
   if the name is one but the operands fit none of its forms, else 0 */
static int asm_leg_opcode(PECCState *s1, int opcode, VecOps *vo)
{
    const char *name = get_tok_str(opcode, NULL);
    char base[40], vname[42];
    size_t len = strlen(name);
    int r, r2, force_g = 0;

    if (len + 1 >= sizeof base)
        return 0;
    for (;;) {
        r = leg_try(vo, name, VF_LEG, force_g);
        if (r > 0)
            return r;
        vname[0] = 'v';
        strcpy(vname + 1, name);
        r2 = leg_try(vo, vname, VF_SSE, force_g);
        if (r2 > 0)
            return r2;
        if (r || r2)
            return -1;
        /* cvtsi2ssl, cvtss2siq: the general register's size */
        if (force_g || len < 2 || (name[len - 1] != 'l' && name[len - 1] != 'q'))
            return 0;
        force_g = name[len - 1] == 'l' ? 32 : 64;
        memcpy(base, name, --len);
        base[len] = '\0';
        name = base;
    }
}
