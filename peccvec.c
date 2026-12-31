/* PECC: GCC's vector types */
/* Track pecc/vec: the front end's
   part of GCC's vector extension, included by peccgen.c.

   A vector type is VT_VECTOR, its type.ref a Sym holding the element type
   (type) and the count (c), made once per file for each pair (vec_make).

   Values. A vector the back end takes in a register in the current
   function (gen_vec_size_ok: x86_64 8 and 16 bytes with SSE, 32 in a
   function whose target has AVX2; arm64 8 and 16 bytes)
   is a value as a float is: an lvalue, or in a vector register (RC_FLOAT),
   never a constant. Any other vector (a 32-byte vector in an SSE2
   function, every vector under -mgeneral-regs-only) is an lvalue in
   memory, assigned, passed and returned as a struct of its size is
   (VEC_MEM). Its operations then work on its halves (or theirs) when the
   back end takes those in registers (vec_split), else element by element.

   Operations. Each one asks the back end first (gen_vec_*); when it cannot
   (no such instruction: 8-bit shifts, integer division, ...) the
   operation is done element by element on copies in the frame
   (vec_lanes), with the scalar operations C has for the element type:
   the reference the back end's instructions are tested against. */

ST_DATA vec_isa_t vec_isa;
ST_DATA int vec_ymm;
ST_DATA int vec_of_bi;

/* the vector types of this file: one Sym per element type and count */
static Sym **vec_types;
static int vec_ntypes;

static void vec_begin_file(void)
{
    vec_isa = vec_isa_of(0);
    vec_of_bi = 0; /* (an error ended the last one) */
}

/* the extensions of the code of a function with target(...)'s func_isa:
   the build's and its own, only those of general registers under
   -mgeneral-regs-only */
ST_FUNC vec_isa_t vec_isa_of(vec_isa_t func_isa)
{
    vec_isa_t isa = pecc_state->isa | func_isa;
#ifdef PECC_TARGET_X86_64
    if (pecc_state->nosse)
        isa &= ISA_SCALAR;
#endif
    return isa;
}

static void vec_end_file(void)
{
    int i;
    for (i = 0; i < vec_ntypes; i++)
        pecc_free(vec_types[i]);
    pecc_free(vec_types);
    vec_types = NULL, vec_ntypes = 0;
}

/* the element types a vector may have */
static int vec_elem_ok(int t)
{
    int bt = t & VT_BTYPE;
    if (IS_BITINT(t) || (t & (VT_ARRAY | VT_VLA | VT_BITFIELD)))
        return 0;
    return bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG
        || bt == VT_FLOAT || bt == VT_DOUBLE;
}

/* res: a vector of n elements of type elem (unqualified) */
ST_FUNC void vec_make(CType *res, CType *elem, int n)
{
    int t = elem->t & (VT_BTYPE | VT_UNSIGNED | VT_LONG | VT_DEFSIGN), i;
    Sym *s;

    if ((t & VT_BTYPE) != VT_BYTE)
        t &= ~VT_DEFSIGN;
    for (i = 0; i < vec_ntypes; i++) {
        s = vec_types[i];
        if (s->type.t == t && s->c == n)
            goto found;
    }
    s = pecc_mallocz(sizeof (Sym));
    s->v = SYM_FIELD;
    s->type.t = t;
    s->c = n;
    dynarray_add(&vec_types, &vec_ntypes, s);
found:
    res->t = VT_VECTOR;
    res->ref = s;
}

/* a vector type like type, n elements of type et */
static void vec_make_t(CType *res, int et, int n)
{
    CType e;
    e.t = et, e.ref = NULL;
    vec_make(res, &e, n);
}

static int vec_esize(CType *vt)
{
    int a;
    return type_size(VEC_ELEM(vt), &a);
}

/* the mask type of a comparison of vectors of type vt: signed integers of
   the element's size */
static void vec_mask_type(CType *res, CType *vt)
{
    static const int it[9] = { 0, VT_BYTE | VT_DEFSIGN, VT_SHORT, 0, VT_INT, 0, 0, 0, VT_LLONG };
    vec_make_t(res, it[vec_esize(vt)], VEC_COUNT(vt));
}

ST_FUNC int vec_in_reg(CType *type)
{
    int a;
    return gen_vec_size_ok(type_size(type, &a));
}

/* __attribute__((vector_size(N))) applies to the type, or to what a
   pointer points to, or to a function's result (GCC: the base type) */
static void vec_attr(CType *type, AttributeDef *ad)
{
    int size = ad->vector_size, es, a, keep;
    CType elem;

    ad->vector_size = 0;
    if ((type->t & VT_BTYPE) == VT_FUNC)
        type = &type->ref->type;
    if (IS_ENUM(type->t))
        pecc_error("vector_size of an enum type");
    if (!vec_elem_ok(type->t))
        pecc_error("invalid vector type for attribute 'vector_size'");
    keep = type->t & (VT_STORAGE | VT_QUAL);
    elem = *type;
    elem.t &= ~(VT_STORAGE | VT_QUAL);
    es = type_size(&elem, &a);
    if (size < es || size % es || (size & (size - 1)) || size > 64)
        pecc_error("vector_size(%d) of an element of %d bytes: a power of two from the element's size to 64", size, es);
    vec_make(type, &elem, size / es);
    type->t |= keep;
}

/* two vector types whose values convert to each other without a cast:
   the same count and element type, signedness aside */
static int vec_convertible(CType *a, CType *b)
{
    /* (a scalar has no element type: never read it) */
    if (!IS_VECTOR(a->t) || !IS_VECTOR(b->t) || VEC_COUNT(a) != VEC_COUNT(b))
        return 0;
    return (VEC_ELEM(a)->t & VT_BTYPE) == (VEC_ELEM(b)->t & VT_BTYPE);
}

/* the same type: count and element type (for compare_types) */
static int vec_same(CType *a, CType *b)
{
    int ea = VEC_ELEM(a)->t, eb = VEC_ELEM(b)->t;
    if (VEC_COUNT(a) != VEC_COUNT(b))
        return 0;
    if ((ea & VT_BTYPE) != VT_BYTE)
        ea &= ~VT_DEFSIGN, eb &= ~VT_DEFSIGN;
    return ea == eb;
}

/* a fresh slot in the frame for a vector of type vt (vector accesses are
   unaligned: 16 bytes of alignment at most) */
static int vec_tmp(CType *vt)
{
    int a, size = type_size(vt, &a);
    if (a > 16)
        a = 16;
    loc = (loc - size) & -a;
    return loc;
}

/* vtop, a vector in a register, into memory: an lvalue */
static void vec_to_mem(void)
{
    CType t;
    int l;

    if (vtop->r & VT_LVAL)
        return;
    t = vtop->type;
    t.t &= ~(VT_QUAL | VT_STORAGE);
    l = vec_tmp(&t);
    vset(&t, VT_LOCAL | VT_LVAL, l);
    vswap();
    vstore();
    vpop();
    vset(&t, VT_LOCAL | VT_LVAL, l);
}

/* vtop, a vector, as an lvalue at a fixed offset in the frame that no
   later spill takes (r2 VT_CONST: not one of get_temp_local_var's), so
   its elements are vset()s away while code runs between them */
static void vec_stable(void)
{
    CType t;
    int l;

    if (vtop->r == (VT_LOCAL | VT_LVAL)
        && vtop->r2 == VT_CONST
#ifdef PECC_REGVARS
        && !RV_IS(vtop->c.i)
#endif
        )
        return;
    t = vtop->type;
    t.t &= ~(VT_QUAL | VT_STORAGE);
    l = vec_tmp(&t);
    vset(&t, VT_LOCAL | VT_LVAL, l);
    vswap();
    vstore();
    vpop();
    vset(&t, VT_LOCAL | VT_LVAL, l);
}

/* element by element: the operands (nops vectors of type ot, the last at
   vtop) give a vector of type rt, element i being op applied to element i
   of each. op: a binary operator of C, a comparison (the element -1 for
   true, 0 for false), '-' or '~' with one operand, 'c' a conversion to
   rt's element type, 'm' a copy (rt holds ot's lanes: shuffles use
   vec_lane_copy instead) */
static void vec_lanes(int op, CType *rt, CType *ot, int nops)
{
    CType *et = VEC_ELEM(ot), *ret = VEC_ELEM(rt);
    int n = VEC_COUNT(rt), es = vec_esize(ot), rs = vec_esize(rt);
    int off[2], i, r, k;

    for (k = nops; --k >= 0;) {
        vec_stable();
        off[k] = vtop->c.i;
        vpop();
    }
    r = vec_tmp(rt);
    for (i = 0; i < n; i++) {
        vset(ret, VT_LOCAL | VT_LVAL, r + i * rs);
        for (k = 0; k < nops; k++)
            vset(et, VT_LOCAL | VT_LVAL, off[k] + i * es);
        if (op == 'c') {
            gen_cast(ret);
        } else if (nops == 1) {
            if (op == '~') {
                vpushi(-1);
                gen_op('^');
            } else if (is_float(et->t)) {
                gen_opif(TOK_NEG);
            } else {
                vpushi(0);
                vswap();
                gen_op('-');
            }
        } else {
            gen_op(op);
            if (TOK_ISCOND(op)) {
                vpushi(0);
                vswap();
                gen_op('-');
            }
        }
        vstore();
        vpop();
    }
    vset(rt, VT_LOCAL | VT_LVAL, r);
}

/* vtop, a scalar, as a vector of type vt: each element the scalar
   converted to the element type */
static void vec_splat(CType *vt)
{
    CType *et = VEC_ELEM(vt);
    int n = VEC_COUNT(vt), es = vec_esize(vt), i, r;

    if (IS_VECTOR(vtop->type.t))
        pecc_error("a vector where a scalar is expected");
    if (!is_float(vtop->type.t) && !is_integer_btype(vtop->type.t & VT_BTYPE))
        pecc_error("invalid operand for a vector operation");
    gen_cast(et);
    if (gen_vec_splat(vt))
        return;
    gv(RC_TYPE(et->t));
    r = vec_tmp(vt);
    for (i = 0; i < n; i++) {
        vset(et, VT_LOCAL | VT_LVAL, r + i * es);
        vpushv(vtop - 1);
        vstore();
        vpop();
    }
    vpop();
    vset(vt, VT_LOCAL | VT_LVAL, r);
}

/* a vector literal of n copies of one variable (str: its tokens from
   '{', vec_const_literal's): the object stored from the variable splat
   once (gen_vec_splat: vpbroadcastd, vbroadcastss), not element by
   element. Not a volatile variable, read once here. 1: done, the
   object's lvalue on the stack, the literal's tokens ended; 0: nothing
   done */
static int vec_splat_literal(CType *type, AttributeDef *ad, TokenString *str, int n)
{
    int id, k = 0;
    Sym *s;

    macro_ptr = str->str;
    next(); /* '{' */
    next();
    id = tok;
    if (id < TOK_UIDENT)
        return 0;
    while (tok == id) {
        k++;
        next();
        if (tok != ',')
            break;
        next();
    }
    s = sym_find(id);
    if (tok != '}' || k != n || !s || (s->type.t & (VT_VOLATILE | VT_ARRAY))
        || (!is_float(s->type.t) && !is_integer_btype(s->type.t & VT_BTYPE)))
        return 0;
    decl_initializer_alloc(type, ad, VT_LOCAL | VT_LVAL, 0, 0, 0);
    vdup();
    macro_ptr = str->str;
    next(); /* '{' */
    next();
    expr_eq();
    vec_splat(type);
    vstore();
    vpop();
    end_macro();
    next();
    return 1;
}

/* a vector of type vt in memory whose halves (or their halves) the back
   end takes in registers, or in a register that has no instructions for its
   elements (bytes and words of a zmm one with AVX512F alone): an operation
   on it is one on each half */
static int vec_split_ok(CType *vt)
{
    int a, s = type_size(vt, &a);
    if (vec_in_reg(vt))
        return gen_vec_halves(vt);
    if (VEC_COUNT(vt) < 2)
        return 0;
    for (s /= 2; s >= 8; s /= 2)
        if (gen_vec_size_ok(s))
            return 1;
    return 0;
}

static void vec_gen_op(int op);
static void vec_unary(int op);

/* op on each half of the vectors of type vt (vtop[-1] and vtop, or
   vtop[0] alone: nops 1), or of vtop[-1] and the scalar vtop (scalar):
   the halves' results put together, of type rt */
static void vec_split(int op, CType *rt, CType *vt, int nops, int scalar)
{
    CType h, rh, st;
    int a, size = type_size(vt, &a), rsize = type_size(rt, &a);
    int n = VEC_COUNT(vt), off[2], k, i, r;

    vec_make(&h, VEC_ELEM(vt), n / 2);
    vec_make(&rh, VEC_ELEM(rt), n / 2);
    if (scalar) {
        /* the scalar in a slot of its own */
        st = vtop->type;
        st.t &= ~(VT_QUAL | VT_STORAGE | VT_STRUCT_MASK);
        loc = (loc - 8) & -8;
        off[1] = loc;
        vset(&st, VT_LOCAL | VT_LVAL, off[1]);
        vswap();
        vstore();
        vpop();
        vec_stable();
        off[0] = vtop->c.i;
        vpop();
    } else {
        for (k = nops; --k >= 0;) {
            vec_stable();
            off[k] = vtop->c.i;
            vpop();
        }
    }
    r = vec_tmp(rt);
    for (i = 0; i < 2; i++) {
        vset(&rh, VT_LOCAL | VT_LVAL, r + i * rsize / 2);
        vset(&h, VT_LOCAL | VT_LVAL, off[0] + i * size / 2);
        if (scalar)
            vset(&st, VT_LOCAL | VT_LVAL, off[1]);
        else if (nops == 2)
            vset(&h, VT_LOCAL | VT_LVAL, off[1] + i * size / 2);
        if (nops == 2)
            vec_gen_op(op);
        else
            vec_unary(op);
        vstore();
        vpop();
    }
    vset(rt, VT_LOCAL | VT_LVAL, r);
}

/* gen_op() of vectors: vtop[-1] op vtop[0], at least one a vector, the
   other a vector of the same shape or a scalar (converted to the element
   type and taken for each element; a shift's count stays an int) */
static void vec_gen_op(int op)
{
    CType vt, mt;
    int i1 = IS_VECTOR(vtop[-1].type.t), i2 = IS_VECTOR(vtop->type.t);
    int shift = op == TOK_SHL || op == TOK_SAR || op == TOK_SHR;
    int cmp = TOK_ISCOND(op), fl, uop = op;

    if (i1 && i2) {
        if (!vec_convertible(&vtop[-1].type, &vtop->type))
            pecc_error("invalid operands to binary operation: vectors of different types");
        vt = vtop[-1].type;
    } else if (i1) {
        vt = vtop[-1].type;
    } else {
        vt = vtop->type;
        vswap();
        vec_splat(&vt);
        vswap();
        i1 = 1, i2 = 1;
    }
    vt.t = VT_VECTOR;
    fl = is_float(VEC_ELEM(&vt)->t);
    switch (op) {
    case '+': case '-': case '*': case '/':
        break;
    case '%': case '&': case '|': case '^': case TOK_SHL: case TOK_SAR: case TOK_SHR:
        if (fl)
            pecc_error("invalid operands to binary operation: a vector of floating point type");
        break;
    default:
        if (!cmp)
            pecc_error("invalid operation on a vector");
    }
    if (vec_split_ok(&vt)) {
        /* by halves */
        if (shift && !i2 && !is_integer_btype(vtop->type.t & VT_BTYPE))
            pecc_error("a vector shifted by a non-integer");
        if (cmp)
            vec_mask_type(&mt, &vt);
        vec_split(op, cmp ? &mt : &vt, &vt, 2, !i2);
        return;
    }
    if (VEC_ELEM(&vt)->t & VT_UNSIGNED) {
        if (op == TOK_SAR) uop = TOK_SHR;
        else if (op == '/') uop = TOK_UDIV;
        else if (op == '%') uop = TOK_UMOD;
        else if (op == TOK_LT) uop = TOK_ULT;
        else if (op == TOK_GT) uop = TOK_UGT;
        else if (op == TOK_LE) uop = TOK_ULE;
        else if (op == TOK_GE) uop = TOK_UGE;
    }
    if (!i2) {
        if (shift) {
            if (!is_integer_btype(vtop->type.t & VT_BTYPE))
                pecc_error("a vector shifted by a non-integer");
            gen_cast_s(VT_INT);
            if (gen_vec_shift(uop, &vt))
                return;
        }
        vec_splat(&vt);
    } else {
        /* both vectors: the right one as the left one's type (signedness) */
        vtop->type = vt;
    }
    vtop[-1].type = vt;
    if (cmp) {
        vec_mask_type(&mt, &vt);
        if (gen_vec_cmp(uop, &vt)) {
            vtop->type = mt;
            return;
        }
        vec_lanes(op, &mt, &vt, 2);
    } else {
        if (gen_vec_op(uop, &vt))
            return;
        vec_lanes(op, &vt, &vt, 2);
    }
}

/* unary '-' and '~' of the vector vtop ('+' is nothing) */
static void vec_unary(int op)
{
    CType vt = vtop->type;
    vt.t = VT_VECTOR;
    if (op == '+')
        return;
    if (op == '~' && is_float(VEC_ELEM(&vt)->t))
        pecc_error("wrong type argument to bit-complement");
    vtop->type = vt;
    if (vec_split_ok(&vt)) {
        vec_split(op, &vt, &vt, 1, 0);
        return;
    }
    if (gen_vec_unop(op, &vt))
        return;
    vec_lanes(op, &vt, &vt, 1);
}

/* gen_cast() with a vector on either side */
static void vec_cast(CType *dt)
{
    CType st = vtop->type, t = *dt;
    int ss, ds, a;

    t.t &= ~(VT_QUAL | VT_STORAGE);
    if ((t.t & VT_BTYPE) == VT_VOID) {
        vread_volatile();
        vpop();
        vpushi(0);
        vtop->type.t = VT_VOID;
        return;
    }
    ss = type_size(&st, &a);
    ds = type_size(&t, &a);
    if (IS_VECTOR(st.t) && IS_VECTOR(t.t)) {
        if (ss != ds)
            pecc_error("cannot convert a vector of %d bytes to one of %d", ss, ds);
        vtop->type = t;
        return;
    }
    if (IS_VECTOR(st.t)) {
        /* to an integer of its size (GCC): its bytes */
        if (!is_integer_btype(t.t & VT_BTYPE) || ss != ds)
            pecc_error("cannot convert a vector to a scalar of another size");
        vec_to_mem();
        vtop->type = t;
        gv(RC_INT);
        return;
    }
    /* an integer of the vector's size to the vector: its bytes */
    if (!is_integer_btype(st.t & VT_BTYPE) || ss != ds)
        pecc_error("cannot convert a scalar to a vector of another size");
    {
        int l = vec_tmp(&t);
        st.t &= ~(VT_QUAL | VT_STORAGE);
        vset(&st, VT_LOCAL | VT_LVAL, l);
        vswap();
        vstore();
        vpop();
        vset(&t, VT_LOCAL | VT_LVAL, l);
    }
}

/* v[i], v a vector at vtop[0], the '[' read: the element as an lvalue */
static void vec_subscript(void)
{
    CType et;
    int q = vtop->type.t & VT_QUAL;

    gexpr();
    if (!is_integer_btype(vtop->type.t & VT_BTYPE))
        pecc_error("a vector's index must be an integer");
    /* a constant index of a vector in a register: the element straight
       from it, when the back end can */
    if ((vtop->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST
        && !(vtop[-1].r & VT_LVAL)
        && (unsigned long long)vtop->c.i < (unsigned long long)VEC_COUNT(&vtop[-1].type)) {
        int i = vtop->c.i;
        vpop();
        if (gen_vec_extract(i))
            return;
        vpushi(i);
    }
    et = *VEC_ELEM(&vtop[-1].type);
    et.t |= q;
    vswap();
    vec_to_mem();
    gaddrof();
    mk_pointer(&et);
    vtop->type = et;
    vswap();
    gen_op('+');
    indir();
}

/* __builtin_shufflevector(a, b, i0, i1, ...): a vector of a's element
   type, element k being element ik of a (ik < n) or of b (ik - n); -1:
   any value */
static void vec_shufflevector(void)
{
    CType vt, rt;
    int idx[64], n, k = 0, es, i, r, off[2], j;

    next();
    skip('(');
    expr_eq();
    skip(',');
    expr_eq();
    if (!IS_VECTOR(vtop->type.t) || !vec_convertible(&vtop[-1].type, &vtop->type))
        pecc_error("__builtin_shufflevector: two vectors of the same type");
    vt = vtop[-1].type;
    vt.t = VT_VECTOR;
    vtop->type = vt;
    n = VEC_COUNT(&vt);
    while (tok == ',') {
        next();
        if (k == 64)
            pecc_error("__builtin_shufflevector: too many indexes");
        idx[k] = expr_const();
        if (idx[k] < -1 || idx[k] >= 2 * n)
            pecc_error("__builtin_shufflevector: index %d out of range", idx[k]);
        k++;
    }
    skip(')');
    if (k == 0 || (k & (k - 1)))
        pecc_error("__builtin_shufflevector: the number of indexes must be a power of two");
    vec_make(&rt, VEC_ELEM(&vt), k);
    if (gen_vec_shuffle(&vt, &rt, idx))
        return;
    es = vec_esize(&vt);
    for (j = 2; --j >= 0;) {
        vec_stable();
        off[j] = vtop->c.i;
        vpop();
    }
    r = vec_tmp(&rt);
    for (i = 0; i < k; i++) {
        if (idx[i] < 0)
            continue;
        vset(VEC_ELEM(&vt), VT_LOCAL | VT_LVAL, r + i * es);
        vset(VEC_ELEM(&vt), VT_LOCAL | VT_LVAL, off[idx[i] >= n] + (idx[i] % n) * es);
        vstore();
        vpop();
    }
    vset(&rt, VT_LOCAL | VT_LVAL, r);
}

/* __builtin_convertvector(v, type): each element converted as C converts
   a scalar */
static void vec_convertvector(void)
{
    CType rt, vt;
    AttributeDef ad;
    int n;

    next();
    skip('(');
    expr_eq();
    skip(',');
    if (!parse_btype(&rt, &ad, 0))
        expect("type");
    type_decl(&rt, &ad, &n, TYPE_ABSTRACT);
    skip(')');
    vt = vtop->type;
    rt.t &= ~(VT_QUAL | VT_STORAGE);
    vt.t &= ~(VT_QUAL | VT_STORAGE);
    if (!IS_VECTOR(vt.t) || !IS_VECTOR(rt.t) || VEC_COUNT(&vt) != VEC_COUNT(&rt))
        pecc_error("__builtin_convertvector: vectors of the same number of elements");
    vtop->type = vt;
    if (gen_vec_convert(&rt))
        return;
    vec_lanes('c', &rt, &vt, 1);
}

/* the instruction set names of -m options and target("..."); 0: unknown */
static const struct { const char *name; vec_isa_t isa; } vec_isa_names[] = {
    { "sse", 0 }, { "sse2", 0 }, { "mmx", 0 }, { "fxsr", 0 }, { "sse3", ISA_SSE3 },
    { "ssse3", ISA_SSE3 | ISA_SSSE3 },
    { "sse4.1", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 },
    { "sse4.2", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT },
    { "sse4", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT },
    { "avx", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX },
    { "avx2", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX | ISA_AVX2 },
    { "fma", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX | ISA_FMA },
    { "f16c", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX | ISA_F16C },
    { "avx512f", ISA_V3 | ISA_AVX512F },
    { "avx512bw", ISA_V3 | ISA_AVX512F | ISA_AVX512BW },
    { "avx512vl", ISA_V3 | ISA_AVX512F | ISA_AVX512VL },
    { "avx512dq", ISA_V3 | ISA_AVX512F | ISA_AVX512DQ },
    { "avx512cd", ISA_V3 | ISA_AVX512F | ISA_AVX512CD },
    { "avx512vnni", ISA_V3 | ISA_AVX512F | ISA_AVX512VNNI },
    { "avx512vbmi", ISA_V3 | ISA_AVX512F | ISA_AVX512BW | ISA_AVX512VBMI },
    { "avx512vbmi2", ISA_V3 | ISA_AVX512F | ISA_AVX512BW | ISA_AVX512VBMI2 },
    { "avx512ifma", ISA_V3 | ISA_AVX512F | ISA_AVX512IFMA },
    { "avx512bitalg", ISA_V3 | ISA_AVX512F | ISA_AVX512BW | ISA_AVX512BITALG },
    { "avx512vpopcntdq", ISA_V3 | ISA_AVX512F | ISA_AVX512VPOPCNTDQ },
    { "avx512bf16", ISA_V3 | ISA_AVX512F | ISA_AVX512BW | ISA_AVX512BF16 },
    { "avx512vp2intersect", ISA_V3 | ISA_AVX512F | ISA_AVX512DQ | ISA_AVX512VP2INTERSECT },
    { "gfni", ISA_GFNI },
    { "vaes", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX | ISA_VAES },
    { "vpclmulqdq", ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_CRC32 | ISA_POPCNT | ISA_XSAVE | ISA_AVX
                    | ISA_PCLMUL | ISA_VPCLMULQDQ },
    { "popcnt", ISA_POPCNT }, { "bmi", ISA_BMI1 }, { "bmi2", ISA_BMI2 },
    { "lzcnt", ISA_LZCNT }, { "abm", ISA_LZCNT | ISA_POPCNT }, { "movbe", ISA_MOVBE },
    { "pclmul", ISA_PCLMUL },
    { "xsave", ISA_XSAVE }, { "cx16", ISA_CX16 }, { "crc32", ISA_CRC32 }, { "sahf", ISA_SAHF },
    { "x86-64", 0 }, { "x86-64-v2", ISA_V2 }, { "x86-64-v3", ISA_V3 }, { "x86-64-v4", ISA_V4 },
    { NULL, 0 }
};

/* "avx2,fma" (a target attribute's string, or one -m option's name) into
   *isa; 0 for a name pecc does not know */
ST_FUNC int vec_isa_parse(const char *s, vec_isa_t *isa)
{
    char buf[32];
    int i, n;

#ifndef PECC_TARGET_X86_64
    return 0; /* (x86_64's names only) */
#endif

    while (*s) {
        for (n = 0; s[n] && s[n] != ','; n++)
            ;
        if (n >= (int)sizeof buf)
            return 0;
        memcpy(buf, s, n), buf[n] = 0;
        s += n + (s[n] == ',');
        if (!strncmp(buf, "arch=", 5))
            memmove(buf, buf + 5, n - 4);
        for (i = 0; vec_isa_names[i].name; i++)
            if (!strcmp(buf, vec_isa_names[i].name))
                break;
        if (!vec_isa_names[i].name)
            return 0;
        *isa |= vec_isa_names[i].isa;
    }
    return 1;
}

/* -march=CPU: gcc's names of x86-64 CPUs, by the extensions pecc knows
   of each (gcc's others, as aes, rdrnd, adx and avx512fp16, are not pecc's) */
#define ISA_WIDE (ISA_GFNI | ISA_VAES | ISA_VPCLMULQDQ)
#define ISA_ICELAKE (ISA_V4 | ISA_PCLMUL | ISA_WIDE | ISA_AVX512VNNI | ISA_AVX512VBMI | ISA_AVX512VBMI2 \
                     | ISA_AVX512IFMA | ISA_AVX512BITALG | ISA_AVX512VPOPCNTDQ)
static const struct { const char *name; vec_isa_t isa; } vec_arch_names[] = {
    { "k8", 0 }, { "opteron", 0 }, { "athlon64", 0 }, { "nocona", ISA_SSE3 },
    { "k8-sse3", ISA_SSE3 }, { "core2", ISA_SSE3 | ISA_SSSE3 | ISA_CX16 | ISA_SAHF },
    { "bonnell", ISA_SSE3 | ISA_SSSE3 | ISA_CX16 | ISA_SAHF | ISA_MOVBE },
    { "atom", ISA_SSE3 | ISA_SSSE3 | ISA_CX16 | ISA_SAHF | ISA_MOVBE },
    { "nehalem", ISA_V2 }, { "corei7", ISA_V2 }, { "westmere", ISA_V2 | ISA_PCLMUL },
    { "silvermont", ISA_V2 | ISA_PCLMUL | ISA_MOVBE },
    { "sandybridge", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE },
    { "corei7-avx", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE },
    { "ivybridge", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_F16C },
    { "core-avx-i", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_F16C },
    { "haswell", ISA_V3 | ISA_PCLMUL }, { "core-avx2", ISA_V3 | ISA_PCLMUL },
    { "broadwell", ISA_V3 | ISA_PCLMUL }, { "skylake", ISA_V3 | ISA_PCLMUL },
    { "alderlake", ISA_V3 | ISA_PCLMUL | ISA_WIDE }, { "raptorlake", ISA_V3 | ISA_PCLMUL | ISA_WIDE },
    { "meteorlake", ISA_V3 | ISA_PCLMUL | ISA_WIDE }, { "arrowlake", ISA_V3 | ISA_PCLMUL | ISA_WIDE },
    { "gracemont", ISA_V3 | ISA_PCLMUL | ISA_WIDE },
    { "skylake-avx512", ISA_V4 | ISA_PCLMUL },
    { "cascadelake", ISA_V4 | ISA_PCLMUL | ISA_AVX512VNNI },
    { "cooperlake", ISA_V4 | ISA_PCLMUL | ISA_AVX512VNNI | ISA_AVX512BF16 },
    { "cannonlake", ISA_V4 | ISA_PCLMUL | ISA_AVX512VBMI | ISA_AVX512IFMA },
    { "icelake-client", ISA_ICELAKE }, { "icelake-server", ISA_ICELAKE },
    { "tigerlake", ISA_ICELAKE | ISA_AVX512VP2INTERSECT }, { "rocketlake", ISA_ICELAKE },
    { "sapphirerapids", ISA_ICELAKE | ISA_AVX512BF16 }, { "emeraldrapids", ISA_ICELAKE | ISA_AVX512BF16 },
    { "graniterapids", ISA_ICELAKE | ISA_AVX512BF16 },
    { "amdfam10", ISA_SSE3 | ISA_CX16 | ISA_SAHF | ISA_POPCNT | ISA_LZCNT },
    { "barcelona", ISA_SSE3 | ISA_CX16 | ISA_SAHF | ISA_POPCNT | ISA_LZCNT },
    { "btver2", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_F16C | ISA_BMI1 | ISA_LZCNT | ISA_MOVBE },
    { "bdver1", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_LZCNT },
    { "bdver2", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_LZCNT | ISA_F16C | ISA_FMA | ISA_BMI1 },
    { "bdver3", ISA_V2 | ISA_PCLMUL | ISA_AVX | ISA_XSAVE | ISA_LZCNT | ISA_F16C | ISA_FMA | ISA_BMI1 },
    { "bdver4", ISA_V3 | ISA_PCLMUL }, { "znver1", ISA_V3 | ISA_PCLMUL },
    { "znver2", ISA_V3 | ISA_PCLMUL }, { "znver3", ISA_V3 | ISA_PCLMUL | ISA_VAES | ISA_VPCLMULQDQ },
    { "znver4", ISA_ICELAKE | ISA_AVX512BF16 },
    { "znver5", ISA_ICELAKE | ISA_AVX512BF16 | ISA_AVX512VP2INTERSECT },
    { NULL, 0 }
};

/* -mno-NAME: what turning NAME's extension off takes with it (gcc's:
   an extension goes with those that need it) */
static vec_isa_t vec_isa_off(vec_isa_t isa)
{
    static const vec_isa_t needs[][2] = {
        { ISA_SSSE3, ISA_SSE3 }, { ISA_SSE41, ISA_SSSE3 }, { ISA_SSE42, ISA_SSE41 },
        { ISA_CRC32, ISA_SSE42 }, { ISA_AVX, ISA_SSE42 }, { ISA_AVX, ISA_XSAVE }, { ISA_AVX2, ISA_AVX }, { ISA_FMA, ISA_AVX },
        { ISA_F16C, ISA_AVX }, { ISA_AVX512F, ISA_AVX2 }, { ISA_AVX512F, ISA_FMA },
        { ISA_AVX512F, ISA_F16C }, { ISA_AVX512BW, ISA_AVX512F }, { ISA_AVX512VL, ISA_AVX512F },
        { ISA_AVX512DQ, ISA_AVX512F }, { ISA_AVX512CD, ISA_AVX512F },
        { ISA_AVX512VNNI, ISA_AVX512F }, { ISA_AVX512VBMI, ISA_AVX512BW }, { ISA_AVX512VBMI2, ISA_AVX512BW },
        { ISA_AVX512IFMA, ISA_AVX512F }, { ISA_AVX512BITALG, ISA_AVX512BW }, { ISA_AVX512VPOPCNTDQ, ISA_AVX512F },
        { ISA_AVX512BF16, ISA_AVX512BW }, { ISA_AVX512VP2INTERSECT, ISA_AVX512DQ },
        { ISA_VAES, ISA_AVX }, { ISA_VPCLMULQDQ, ISA_AVX }, { ISA_VPCLMULQDQ, ISA_PCLMUL } };
    int i, again = 1;
    while (again)
        for (again = 0, i = 0; i < (int)(sizeof needs / sizeof *needs); i++)
            if ((isa & needs[i][1]) && !(isa & needs[i][0]))
                isa |= needs[i][0], again = 1;
    return isa;
}

/* vec_isa_names[i]'s own bits: not those of the extensions it needs */
static vec_isa_t vec_isa_own(int i)
{
    int j;
    vec_isa_t m, own = vec_isa_names[i].isa;
    for (j = 0; vec_isa_names[j].name; j++) {
        m = vec_isa_names[j].isa;
        if (m && (m & vec_isa_names[i].isa) == m && m != vec_isa_names[i].isa
            && strncmp(vec_isa_names[j].name, "x86-64", 6))
            own &= ~m;
    }
    return own; /* (abm: none, gcc's -mno-abm keeps lzcnt and popcnt) */
}

/* the x86-64 -m options of extensions (PECCState's isa, isa_m, isa_no):
   -march=LEVEL, CPU or native sets the level, -mNAME adds an extension
   (and those it needs), -mno-NAME takes it away (and those that need
   it), whatever their order; 1 when done, 0 for another option, -1 for
   an error (reported) */
ST_FUNC int vec_isa_option(PECCState *s, const char *opt)
{
#ifdef PECC_TARGET_X86_64
    int i;
    vec_isa_t x = 0, own;
    /* (-mno-NAME: it and those that need it in isa_no, its own bits in
       isa_neg; -mNAME after it: as if it had not been, but for what
       other -mno- options turned off) */
    if (!strncmp(opt, "arch=", 5)) {
        opt += 5;
        if (!strcmp(opt, "native"))
            x = vec_isa_native();
        else if (strncmp(opt, "x86-64", 6) || !vec_isa_parse(opt, &x)) {
            for (i = 0; vec_arch_names[i].name; i++)
                if (!strcmp(opt, vec_arch_names[i].name))
                    break;
            if (!vec_arch_names[i].name) {
                pecc_enter_state(s); /* (options: no state yet) */
                pecc_error_noabort("-march=%s: not a CPU pecc knows (x86-64, x86-64-v2, "
                                   "x86-64-v3, x86-64-v4, native, gcc's CPU names)", opt);
                return -1;
            }
            x = vec_arch_names[i].isa;
        }
        s->isa_arch = x;
        goto done;
    }
    if (!strncmp(opt, "no-", 3)) {
        for (i = 0; vec_isa_names[i].name; i++)
            if (!strcmp(opt + 3, vec_isa_names[i].name))
                break;
        if (!vec_isa_names[i].name || !strcmp(opt + 3, "sse"))
            return 0; /* (-mno-sse: -mgeneral-regs-only's flag) */
        if (!strncmp(opt + 3, "x86-64", 6))
            return 0;
        if (!vec_isa_names[i].isa) {
            pecc_enter_state(s);
            pecc_error_noabort("-m%s: not supported (every x86-64 level has %s)", opt, opt + 3);
            return -1;
        }
        own = vec_isa_own(i);
        s->isa_neg |= own;
        x = vec_isa_off(own);
        s->isa_no |= x;
        s->isa_m &= ~x;
        goto done;
    }
    if (vec_isa_parse(opt, &x)) {
        if (!x) /* -msse2, -mmmx, -mfxsr: every level's (-msse: a flag) */
            return strcmp(opt, "sse") && strcmp(opt, "x86-64");
        for (i = 0; vec_isa_names[i].name; i++) /* (gcc's: -mno-NAME -mNAME is -mNAME) */
            if (!strcmp(opt, vec_isa_names[i].name) && (s->isa_neg & (own = vec_isa_own(i)))) {
                s->isa_neg &= ~own;
                s->isa_no &= vec_isa_off(s->isa_neg);
            }
        s->isa_m |= x;
        s->isa_no &= ~x;
        goto done;
    }
    return 0;
done:
    s->isa = (s->isa_arch | s->isa_m) & ~s->isa_no;
    return 1;
#else
    (void)s, (void)opt;
#endif
    return 0;
}

/* The x86-64 level an object built for x86-64-v2 or above needs, as the
   psABI's GNU property GNU_PROPERTY_X86_ISA_1_NEEDED (GCC's -mneeded):
   a .note.gnu.property note whose bit 1 << (level - 1) is set. Linkers
   OR the objects' bits; the loader (glibc's, pecc' kernel) refuses
   a program that needs a level the CPU lacks. */
ST_FUNC void vec_isa_note(PECCState *s1)
{
#ifdef PECC_TARGET_X86_64
    vec_isa_t isa = s1->isa;
    int level;
    Section *sec;
    unsigned char *p;
    level = (isa & ISA_V4) == ISA_V4 ? 4 : (isa & ISA_V3) == ISA_V3 ? 3
          : (isa & ISA_V2) == ISA_V2 ? 2 : 1;
    if (level < 2 || s1->output_type != PECC_OUTPUT_OBJ)
        return;
    sec = new_section(s1, ".note.gnu.property", SHT_NOTE, SHF_ALLOC);
    sec->sh_addralign = 8;
    p = section_ptr_add(sec, 32);
    write32le(p, 4);                    /* namesz: "GNU" */
    write32le(p + 4, 16);               /* descsz */
    write32le(p + 8, 5);                /* NT_GNU_PROPERTY_TYPE_0 */
    memcpy(p + 12, "GNU", 4);
    write32le(p + 16, 0xc0008002);      /* GNU_PROPERTY_X86_ISA_1_NEEDED */
    write32le(p + 20, 4);               /* pr_datasz */
    write32le(p + 24, 1u << (level - 1)); /* GNU_PROPERTY_X86_ISA_1_V2 ... V4 */
    write32le(p + 28, 0);               /* (to 8 bytes) */
#else
    (void)s1;
#endif
}

/* -march=native: the level of the CPU pecc runs on (CPUID, and XGETBV
   for the registers the system saves) and the extensions pecc knows
   beyond it, the baseline elsewhere */
ST_FUNC vec_isa_t vec_isa_native(void)
{
#if defined __x86_64__
    unsigned a, b, c, d, c1, b7 = 0, c7 = 0, d7 = 0, a71 = 0, xcr0 = 0, xd, ext = 0;
    vec_isa_t isa = 0;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c1), "=d"(d) : "a"(1), "c"(0));
    if (c1 & (1u << 27))
        __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=a"(xcr0), "=d"(xd) : "c"(0)); /* xgetbv */
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    if (a >= 7) {
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b7), "=c"(c7), "=d"(d7) : "a"(7), "c"(0));
        if (a >= 1)
            __asm__ volatile("cpuid" : "=a"(a71), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(1));
    }
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000u), "c"(0));
    if (a >= 0x80000001u)
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(ext), "=d"(d) : "a"(0x80000001u), "c"(0));
    /* v2: SSE3, SSSE3, SSE4.1, SSE4.2, POPCNT, CMPXCHG16B */
    if ((c1 & 0x00982201u) != 0x00982201u)
        return 0;
    isa = ISA_V2;
    /* v3: AVX, AVX2, BMI1, BMI2, FMA, F16C, LZCNT, MOVBE, the OS saving ymm */
    if ((c1 & 0x30401000u) != 0x30401000u || (b7 & 0x128u) != 0x128u || !(ext & 0x20u)
        || (xcr0 & 6) != 6)
        return isa;
    isa = ISA_V3 | (c1 & 2 ? ISA_PCLMUL : 0) | (c7 & 1u << 8 ? ISA_GFNI : 0) | (c7 & 1u << 9 ? ISA_VAES : 0)
        | ((c1 & 2) && (c7 & 1u << 10) ? ISA_VPCLMULQDQ : 0);
    /* v4: AVX512F, BW, CD, DQ, VL, the OS saving zmm and the masks */
    if ((b7 & 0xd0030000u) == 0xd0030000u && (xcr0 & 0xe6) == 0xe6)
        isa |= ISA_V4 | (b7 & 1u << 21 ? ISA_AVX512IFMA : 0) | (c7 & 1u << 1 ? ISA_AVX512VBMI : 0)
            | (c7 & 1u << 6 ? ISA_AVX512VBMI2 : 0) | (c7 & 1u << 11 ? ISA_AVX512VNNI : 0)
            | (c7 & 1u << 12 ? ISA_AVX512BITALG : 0) | (c7 & 1u << 14 ? ISA_AVX512VPOPCNTDQ : 0)
            | (d7 & 1u << 8 ? ISA_AVX512VP2INTERSECT : 0) | (a71 & 1u << 5 ? ISA_AVX512BF16 : 0);
    return isa;
#else
    return 0;
#endif
}

#if CONFIG_PECC_CPU_LEVEL
/* the highest x86-64 level within isa, none of the extensions beyond it */
ST_FUNC vec_isa_t vec_isa_level(vec_isa_t isa)
{
    return (isa & ISA_V4) == ISA_V4 ? ISA_V4 : (isa & ISA_V3) == ISA_V3 ? ISA_V3
        : (isa & ISA_V2) == ISA_V2 ? ISA_V2 : 0;
}
#endif

/* __attribute__((target("..."))): the string read, the function's ISA */
static void vec_attr_target(AttributeDef *ad)
{
    CString *cs;
    vec_isa_t isa = 0;

    skip('(');
    cs = parse_mult_str("target(\"...\")");
    if (!vec_isa_parse(cs->data, &isa))
        pecc_error("target(\"%s\"): unknown or unsupported", (char *)cs->data);
    ad->f.func_isa |= isa;
    skip(')');
}

/* __attribute__((target_clones("avx2", "default"))) */
static void vec_attr_clones(AttributeDef *ad)
{
    CString *cs;
    vec_isa_t isa;
    int def = 0;

    skip('(');
    ad->clones = 0;
    for (;;) {
        cs = parse_mult_str("target_clones(\"...\", ...)");
        if (!strcmp(cs->data, "default")) {
            def = 1;
        } else {
            isa = 0;
            if (!vec_isa_parse(cs->data, &isa) || !isa)
                pecc_error("target_clones(\"%s\"): unknown or unsupported", (char *)cs->data);
            if (ad->clones == 7)
                pecc_error("target_clones: too many targets");
            ad->clone_isa[ad->clones++] = isa;
        }
        if (tok != ',')
            break;
        next();
    }
    skip(')');
    if (!def)
        pecc_error("target_clones: \"default\" is needed");
}

/* a builtin's signature letter as a type: vectors of 16 bytes (q char, h
   short, s int, d long long, f float, g double), the same of 32 bytes in
   capitals, of 8 bytes after '8', of 64 after '6' (size); scalars i int,
   u unsigned int, l long long, U unsigned long long, b unsigned char, t
   unsigned short (masks), x float, y double, p void *, v void (a result
   only); I is an immediate, R and E rounding operands, W before the vector
   a masked instruction merges into (vec_builtin) */
static void vec_sig_type(CType *t, int c, int size)
{
    int et, es;
    t->ref = NULL;
    switch (c | 0x20) {
    case 'q': et = VT_BYTE, es = 1; break;
    case 'h': et = VT_SHORT, es = 2; break;
    case 's': et = VT_INT, es = 4; break;
    case 'd': et = VT_LLONG, es = 8; break;
    case 'f': et = VT_FLOAT, es = 4; break;
    case 'g': et = VT_DOUBLE, es = 8; break;
    default:
        switch (c) {
        case 'i': t->t = VT_INT; break;
        case 'u': t->t = VT_INT | VT_UNSIGNED; break;
        case 'l': t->t = VT_LLONG; break;
        case 'U': t->t = VT_LLONG | VT_UNSIGNED; break;
        case 'b': t->t = VT_BYTE | VT_UNSIGNED; break;
        case 't': t->t = VT_SHORT | VT_UNSIGNED; break;
        case 'x': t->t = VT_FLOAT; break;
        case 'y': t->t = VT_DOUBLE; break;
        case 'p': t->t = VT_VOID; mk_pointer(t); break;
        default: t->t = VT_VOID; break;
        }
        return;
    }
    if (!size)
        size = c < 'a' ? 32 : 16;
    vec_make_t(t, et, size / es);
}

/* a builtin of the back end's instructions, __builtin_ia32_... (x86_64)
   or __builtin_neon_... (arm64), the name's token read: its arguments as
   its signature says (gen_vec_bi_find: "r:aaa", the result's letter, then
   the arguments'), vectors converted bit for bit, scalars as by a cast,
   an immediate a constant 0-255; a rounding operand (R) _MM_FROUND_CUR_DIRECTION
   or a direction with _MM_FROUND_NO_EXC, of an instruction that takes only
   {sae} (E) the first or _MM_FROUND_NO_EXC; the back end makes the code */
static int vec_builtin(int t)
{
    const char *name = get_tok_str(t, NULL), *s, *p;
    char sig[32];
    CType at, rt;
    int i, imm = 0, n = 0, size, a, rnd = -1, wzero = 0, merged, at0;

    if (strncmp(name, "__builtin_ia32_", 15) && strncmp(name, "__builtin_neon_", 15))
        return 0;
    i = gen_vec_bi_find(name, &s);
    if (i < 0)
        pecc_error("unknown builtin '%s'", name);
    pstrcpy(sig, sizeof sig, s); /* (an argument may be a builtin too) */
    skip('(');
    for (p = strchr(sig, ':') + 1; *p; p++) {
        size = 0;
        merged = *p == 'W';
        if (merged)
            p++;
        if (*p == '8' || *p == '6')
            size = *p++ == '8' ? 8 : 64;
        if (n++)
            skip(',');
        if (*p == 'R' || *p == 'E') {
            rnd = expr_const();
            if (rnd != 4 && (*p == 'R' ? rnd < 8 || rnd > 11 : rnd != 8 && rnd != 12))
                pecc_error("%s: the rounding operand %d is not %s", name, rnd,
                           *p == 'R' ? "_MM_FROUND_CUR_DIRECTION or a direction with _MM_FROUND_NO_EXC"
                                     : "_MM_FROUND_CUR_DIRECTION or _MM_FROUND_NO_EXC");
            continue;
        }
        if (*p == 'I') {
            imm = expr_const();
            if (imm < 0 || imm > 255)
                pecc_error("%s: the immediate %d is not 0 to 255", name, imm);
            continue;
        }
        at0 = ind;
        expr_eq();
        vec_sig_type(&at, *p, size);
        if (IS_VECTOR(at.t)) {
            if (!IS_VECTOR(vtop->type.t) || type_size(&vtop->type, &a) != type_size(&at, &a))
                pecc_error("%s: argument %d must be a vector of %d bytes", name, n, type_size(&at, &a));
            vtop->type = at;
            if (merged && gen_vec_bi_zero(at0))
                wzero = 1, vpop();
        } else {
            gen_assign_cast(&at);
        }
    }
    skip(')');
    p = sig;
    size = 0;
    if (*p == '8' || *p == '6')
        size = *p++ == '8' ? 8 : 64;
    vec_sig_type(&rt, *p, size);
    vec_of_bi = 1;
    gen_vec_bi_emit(i, imm, rnd, wzero);
    vtop->type = rt;
    vec_of_bi = 0;
    if (VEC_MEM(&rt)) /* (to where the program has such a vector) */
        vec_of_bi = 1, vec_to_mem(), vec_of_bi = 0;
    return 1;
}

/* ++v, v++ (post), --v, v--: v = v + 1, the value before kept in a copy of
   its own for a post one */
static void vec_inc(int post, int c)
{
    CType t;
    int l;

    vdup();
    if (post) {
        t = vtop->type;
        t.t &= ~(VT_QUAL | VT_STORAGE);
        l = vec_tmp(&t);
        vdup();
        vset(&t, VT_LOCAL | VT_LVAL, l);
        vswap();
        vstore();
        vpop();
        vset(&t, VT_LOCAL | VT_LVAL, l);
        vrotb(3);
        vrotb(3);
    }
    vpushi(c - TOK_MID);
    gen_op('+');
    vstore();
    if (post)
        vpop();
}

/* a local vector's initializer: its bytes at c to zero (an array's are a
   memset call). A vector kept in a register, all of it: stored whole from
   zeros in .rodata, as a vector value is (`__m256i v = {0};` as `v =
   _mm256_setzero_si256();`): written in parts, its object stayed in the
   frame for the whole function, every value stored back and read again
   (Wuffs gives each of its vectors such an initializer). Else in 8-byte
   stores. */
static void vec_putz(CType *type, unsigned long c, int size)
{
    static const int bt[9] = { 0, VT_BYTE, VT_SHORT, 0, VT_INT, 0, 0, 0, VT_LLONG };
    static const unsigned char zeros[64];
    static Section *zsec;   /* the zeros there, while they still are */
    static unsigned long zoff;
    Section *s = rodata_section;
    int i, n, align;

    if (vec_in_reg(type) && size == type_size(type, &align) && size <= 64) {
        n = size > 32 ? 64 : 32;
        if (zsec != s || zoff + n > s->data_offset || memcmp(s->data + zoff, zeros, n))
            zsec = s, zoff = section_add(s, n, n);
        vset(type, VT_LOCAL | VT_LVAL, c);
        vpush_ref(type, s, zoff, size);
        vtop->r |= VT_LVAL;
        vstore();
        vpop();
        return;
    }
    for (i = 0; i < size; i += n) {
        for (n = 8; n > size - i; n >>= 1)
            ;
        vset(&int_type, VT_LOCAL | VT_LVAL, c + i);
        vtop->type.t = bt[n];
        vpush64(bt[n] == VT_LLONG ? VT_LLONG : VT_INT, 0);
        vstore();
        vpop();
    }
}

/* the CPU features (pecc's runtime, lib/cpu.c: its enum
   of CPU features) of __builtin_cpu_supports' names; 0: x86_64 has it;
   isa: the ISA_* bit that has it (true at compile time where the target has it) */
static const struct { const char *name; int f; vec_isa_t isa; } vec_cpu_names[] = {
    { "sse3", 1, ISA_SSE3 }, { "ssse3", 2, ISA_SSSE3 }, { "sse4.1", 3, ISA_SSE41 },
    { "sse4.2", 4, ISA_SSE42 }, { "popcnt", 5, ISA_POPCNT },
    { "aes", 6 }, { "pclmul", 7, ISA_PCLMUL }, { "rdrnd", 8 }, { "rdseed", 9 }, { "sha", 10 },
    { "adx", 11 }, { "bmi", 12, ISA_BMI1 }, { "bmi2", 13, ISA_BMI2 }, { "gfni", 14, ISA_GFNI },
    { "avx", 15, ISA_AVX }, { "f16c", 16, ISA_F16C }, { "fma", 17, ISA_FMA },
    { "avx2", 18, ISA_AVX2 }, { "vaes", 19, ISA_VAES }, { "vpclmulqdq", 20, ISA_VPCLMULQDQ },
    { "avx512f", 21, ISA_AVX512F }, { "avx512dq", 22, ISA_AVX512DQ }, { "avx512cd", 23, ISA_AVX512CD },
    { "avx512bw", 24, ISA_AVX512BW }, { "avx512vl", 25, ISA_AVX512VL }, { "avx512vnni", 26, ISA_AVX512VNNI },
    { "avx512vbmi", 44, ISA_AVX512VBMI }, { "avx512vbmi2", 45, ISA_AVX512VBMI2 }, { "avx512ifma", 46, ISA_AVX512IFMA },
    { "avx512bitalg", 47, ISA_AVX512BITALG }, { "avx512vpopcntdq", 48, ISA_AVX512VPOPCNTDQ },
    { "avx512bf16", 49, ISA_AVX512BF16 }, { "avx512vp2intersect", 50, ISA_AVX512VP2INTERSECT },
    { "lzcnt", 29, ISA_LZCNT }, { "abm", 29, ISA_LZCNT }, { "movbe", 30, ISA_MOVBE },
    { "cmpxchg16b", 40, ISA_CX16 }, { "lahf_lm", 41, ISA_SAHF }, { "xsave", 42, ISA_XSAVE },
    { "osxsave", 43 },
    /* the levels: each extension, the system saving ymm (v3) and zmm (v4)
       registers (AVX's and AVX-512's bits need it) */
    { "x86-64-v2", -2, ISA_V2 }, { "x86-64-v3", -3, ISA_V3 }, { "x86-64-v4", -4, ISA_V4 },
    { "sse", 0 }, { "sse2", 0 }, { "mmx", 0 }, { "cmov", 0 }, { "x86-64", 0 },
    { NULL, 0 }
};

/* the features (as above) the ISA bits of a target need */
static unsigned long long vec_isa_mask(vec_isa_t isa)
{
    static const unsigned char f[ISA_NBITS] = { 1, 2, 3, 4, 15, 18, 17, 21, 24, 25, 22,
                                                5, 12, 13, 29, 30, 16, 7, 40, 42, 4, 41,
                                                23, 26, 44, 45, 46, 47, 48, 49, 50, 14, 19, 20 };
    unsigned long long m = 0;
    int i;
    for (i = 0; i < ISA_NBITS; i++)
        if (isa >> i & 1)
            m |= 1ull << f[i];
    return m;
}

/* __builtin_cpu_supports("name"): a call of __pecc_cpu_mask (pecc's
   runtime); __builtin_cpu_init(): nothing (the runtime asks the CPU
   itself, once) */
static void vec_cpu_supports(void)
{
    int t = tok, i;
    unsigned long long m;
    CString *cs;

    next();
    skip('(');
    if (t == TOK_builtin_cpu_init) {
        skip(')');
        vpushi(0);
        vtop->type.t = VT_VOID;
        return;
    }
    cs = parse_mult_str("__builtin_cpu_supports(\"...\")");
    skip(')');
    for (i = 0; vec_cpu_names[i].name; i++)
        if (!strcmp(cs->data, vec_cpu_names[i].name))
            break;
    if (!vec_cpu_names[i].name)
        pecc_error("__builtin_cpu_supports(\"%s\"): unknown feature", (char *)cs->data);
#ifndef PECC_TARGET_X86_64
    pecc_error("__builtin_cpu_supports: x86_64 only");
#endif
    /* what the target has (the build's level, the function's) is there */
    if (!vec_cpu_names[i].f
        || (vec_cpu_names[i].isa && (vec_cpu_names[i].isa & vec_isa) == vec_cpu_names[i].isa)) {
        vpushi(1);
        return;
    }
    m = vec_cpu_names[i].f > 0 ? 1ull << vec_cpu_names[i].f : vec_isa_mask(vec_cpu_names[i].isa);
    if (vec_cpu_names[i].f <= -3)
        m |= 1ull << 43;            /* osxsave (libgcc's v3) */
    vpush_helper_func(TOK___pecc_cpu_mask);
    vpush64(VT_LLONG, m);
    gfunc_call(1);
    vpushi(0);
    vtop->r = REG_IRET;
}

/* __attribute__((target_clones("avx2", ..., "default"))) on a function
   definition (sym), its body next: the body compiled once per target, as
   static functions name.clone.N (the default the last, N the number of
   targets), and sym itself a jump through a pointer that first points to
   a resolver (gen_vec_dispatch); 0 if there is no target but the default
   (the function as without the attribute) */
static int vec_clones(Sym *sym, AttributeDef *ad)
{
    TokenString *body, *p;
    Sym *clone[9], *ref;
    unsigned long long mask[9];
    CType ct;
    char buf[256];
    int i, n = ad->clones;
    vec_isa_t isa, last;

    if (!n)
        return 0;
#ifndef PECC_TARGET_X86_64
    pecc_error("target_clones: no target but \"default\" here");
#else
    if (pecc_state->nosse)
        pecc_error("target_clones: SSE disabled (-mgeneral-regs-only)");
#endif
    if (sym->type.ref->f.func_type == FUNC_ELLIPSIS)
        pecc_error("target_clones of a variadic function");
    /* a clone the build's level has (-march=, x86-64-v3 unless asked) is
       what every CPU that runs the program can run: it stands for the
       default, and the clones after it are never chosen; the first one
       such: the function itself, no dispatch */
    for (i = 0; i < n; i++)
        if (!(ad->clone_isa[i] & ~vec_isa_of(sym->type.ref->f.func_isa)))
            break;
    if (i == 0) {
        sym->type.ref->f.func_isa |= ad->clone_isa[0];
        return 0;
    }
    last = i < n ? ad->clone_isa[i] : 0;
    n = i;
    skip_or_save_block(&body);
    unget_tok(0); /* (the token after the body, back after the clones) */
    for (i = 0; i <= n; i++) {
        snprintf(buf, sizeof buf, "%s.clone.%d", get_tok_str(sym->v, NULL), i);
        /* the function's type (its parameters link back to it), its
           target's instructions while the clone is made */
        ref = sym->type.ref;
        ct.t = (sym->type.t & ~(VT_EXTERN | VT_INLINE | VT_STATIC)) | VT_STATIC;
        ct.ref = ref;
        clone[i] = sym_push(tok_alloc_const(buf), &ct, VT_CONST | VT_SYM, 0);
        mask[i] = i < n ? vec_isa_mask(ad->clone_isa[i]) : 0;
        isa = ref->f.func_isa;
        ref->f.func_isa |= i < n ? ad->clone_isa[i] : last;
        p = tok_str_alloc();
        p->str = body->str; /* (alloc 2: end_macro() frees p, not str) */
        begin_macro(p, 2);
        next();
        cur_text_section = func_text_section(clone[i]);
        gen_function(clone[i]);
        end_macro();
        ref->f.func_isa = isa;
    }
    tok_str_free(body);
    gen_vec_dispatch(sym, n, clone, mask);
    next();
    return 1;
}
