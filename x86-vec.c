/* x86_64 VEX and EVEX encodings for the PECC assembler */
/* Included by x86-asm.c. AVX, AVX2, FMA3, F16C, BMI1/2, VAES and
   VPCLMULQDQ in VEX, and a subset of AVX-512 in EVEX: the instructions
   are rows of x86_64-vec.h, which says how a row reads; this file
   parses the operands (with EVEX's {%k}, {z} and {1toN}), finds the
   first row they fit and encodes it as gas does by default
   (tests/vec checks
   every row against gas byte for byte). */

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

typedef struct VecOps {
    Operand op[VEC_MAX_OPS];
    int bcst[VEC_MAX_OPS];  /* {1toN}: N */
    int nb;
    int mask, zero;         /* {%kN} and {z} on the last operand */
    int seg;                /* segment prefix */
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
    int i, sz, vl = 0, hsz = 0, need_evex = 0;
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
            default:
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

    /* VEX unless only EVEX has what is used */
    if (vl == 512 || vo->mask || vo->zero)
        need_evex = 1;
    if (need_evex && !(flags & VF_EVEX))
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
    l = e->vl == 512 ? 2 : e->vl == 256;

    if (vo->seg)
        g(vo->seg);
    if (rm && (rm->type & OP_EA32))
        g(0x67);
    if (e->evex) {
        g(0x62);
        g(!(reg & 8) << 7 | !x << 6 | !b << 5 | !(reg & 16) << 4 | map);
        g(e->w << 7 | (~vvvv & 15) << 3 | 4 | pp);
        g(vo->zero << 7 | l << 5 | !!e->bc << 4 | !vhi << 3 | vo->mask);
    } else if (map == 1 && !e->w && !x && !b) {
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

/* the operands of a vector instruction, with their decorators */
static void vec_parse(PECCState *s1, VecOps *vo)
{
    Operand *pop;
    Operand k;
    const char *p;
    int n;

    memset(vo, 0, sizeof *vo);
    for (;;) {
        if (tok == ';' || tok == TOK_LINEFEED)
            break;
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

/* the instruction if opcode names a vector one, else 0 */
static int asm_vec_opcode(PECCState *s1, int opcode)
{
    const char *name = get_tok_str(opcode, NULL), *row;
    const VecInsn *vi;
    VecOps vo;
    VecEnc e;
    char base[32];
    int k, force_g = 0;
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
        if (k < 0 || !(vec_insns[vec_order[k]].flags & VF_WG))
            return 0;
        force_g = name[len - 1] == 'l' ? 32 : 64;
    }
    vec_parse(s1, &vo);
    row = vec_insns[vec_order[k]].name;
    for (; k < VEC_N && !strcmp(vec_insns[vec_order[k]].name, row); k++) {
        vi = &vec_insns[vec_order[k]];
        if (!vec_match(vi, &vo, force_g, &e))
            continue;
        if (!e.evex && (vi->flags & VF_SW) && !(vo.op[e.m].type & OP_EA)
            && vo.op[e.m].reg >= 8 && vo.op[e.r].reg < 8) {
            /* only rm needs VEX's third byte: the other direction has
               two, as gas */
            vi++;
            if (!vec_match(vi, &vo, force_g, &e) || e.evex)
                pecc_internal_error("vector table: swapped row");
        }
        if (e.m >= 0 && (vo.op[e.m].type & OP_VSIB)) {
            /* a gather faults (#UD) on these: gas warns too */
            int idx = vo.op[e.m].reg2;
            int dst = e.r == vo.nb - 1 ? vo.op[e.r].reg : -1;
            if (e.v >= 0 && (vo.op[e.v].reg == dst || vo.op[e.v].reg == idx
                             || dst == idx))
                pecc_warning("mask, index, and destination registers should be distinct");
            else if (dst == idx)
                pecc_warning("index and destination registers should be distinct");
        }
        vec_emit(vi, &vo, &e);
        return 1;
    }
    pecc_error("bad operand with opcode '%s'", name);
    return 1;
}
