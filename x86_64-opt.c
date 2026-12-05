/* x86-64 code generator for PECC: the optimizations of phase TO  */
/* Included at the end of x86_64-gen.c, whose helpers it uses. Every
   optimization asks pecc_opt() (peccopt.c) once per decision where code is
   generated, and the code without it is the -O0 code, byte for byte. Each
   says in a comment why it keeps the program's meaning (TO.7.1 item 1).

   OPTI_REGS  rsi, rdi, r8, r9 and r10 for expressions (one decision per
              function), and the peepholes: xor for a zero, test for a
              comparison with zero, a nop for a jump to the next instruction
   OPTI_ADDR  base + index * scale + offset as the address of a load or
              store (a[i], p->f), and lea for pointer + integer */

/* The same address again (base[index] twice in an expression, a[i] =
   a[i] + 1): when the base and the index are the same variables as the last
   base[index] made, which is still on the value stack in its registers, and
   nothing was written to memory since (no store, struct copy or call:
   opt_mem_gen), the variables hold what they held, so the registers hold
   their values still and are used again instead of loading them anew. A
   variable: a local or a global, not volatile (each access to it stays), or
   the address of an array (it does not change). Its registers can be the
   last one's only while an entry with that base and index is on the stack:
   they were free when it was made, and only copies of it use them since,
   or a newer base[index], which replaces opt_last. */
static unsigned opt_mem_gen;

struct opt_var { unsigned short r; int t; int64_t c; Sym *sym; };

static struct {
    int valid, shift, rb, ri;
    unsigned gen;
    struct opt_var base, index;
} opt_last;

static int is_int_btype(int bt)
{
    return bt == VT_BYTE || bt == VT_BOOL || bt == VT_SHORT
        || bt == VT_INT || bt == VT_LLONG;
}

/* whether a value stack entry other than sv uses register r */
static int opt_reg_used(SValue *sv, int r)
{
    SValue *p;
    if (r >= VT_CONST)
        return 0;
    for (p = vstack_first(); p <= vtop; p++)
        if (p != sv && ((p->r & VT_VALMASK) == r || p->r2 == r))
            return 1;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* OPTI_REGS: more registers for expressions */

/* Why it keeps the meaning: rsi, rdi, r8, r9 and r10 are caller-saved, as
   rax, rcx and rdx (the SysV ABI), so in RC_INT they are what those are:
   get_reg() hands out only a register no value stack entry holds,
   save_reg() saves one to the frame when it is needed, and gfunc_call()'s
   save_regs() saves them all before a call. What used them as fixed
   registers is made to see them as such:
   * gfunc_call(): an argument register, once set, stays on the value stack
     until the call (gfunc_arg_keep), so nothing else gets it;
   * gen_struct_copy(): rep movs moves rsi and rdi, other entries holding
     them are saved first;
   * %sil and %dil exist only with a REX prefix (else the same bits are %dh
     and %bh): byte stores, setcc, movzbl and movsbl get one (opt_byte_rex);
   * the instructions that took only rax-rdx get REX.B/REX.R (push,
     movslq, cvtsi2sd, cvttsd2si, sub r,%rsp) and f2/f3 opcodes the REX
     after the prefix (orex1, gen_opf).
   r11 stays out: store() (a symbol through the GOT, an address beyond 32
   bits) and indirect calls use it as their scratch register without asking
   get_reg(). */
static const unsigned char opt_wide_regs[] = {
    TREG_RSI, TREG_RDI, TREG_R8, TREG_R9, TREG_R10
};

static void opt_regs_set(int wide)
{
    int i;
    for (i = 0; i < (int)sizeof opt_wide_regs; i++) {
        if (wide)
            reg_classes[opt_wide_regs[i]] |= RC_INT;
        else
            reg_classes[opt_wide_regs[i]] &= ~RC_INT;
    }
    x86_wide = wide;
}

/* gfunc_prolog(): one decision for the function's code */
static void opt_regs_begin(void)
{
    int wide = 0;
    wide = !nocode_wanted && pecc_opt(pecc_state, OPTI_REGS);
    opt_regs_set(wide);
    opt_last.valid = 0;
}

/* gfunc_epilog(): outside functions, the classes of -O0 */
static void opt_regs_end(void)
{
    opt_regs_set(0);
}

/* whether r as a byte register needs a REX prefix: %sil, %dil (in RC_INT
   only with OPTI_REGS, so -O0's code never changes) */
static int opt_byte_rex(int r)
{
    return x86_wide && r >= 4 && r < 8;
}

/* load(): a constant 0 into an integer register as xor r, r. The register
   gets the same value (a 32-bit operation clears the upper half, as mov
   does); xor also sets the flags, which hold nothing then: a comparison's
   result lives in the flags only on the top of the value stack (VT_CMP),
   and vcheck_cmp() turns it into a register before anything else is pushed
   or moved, so no constant is loaded while the flags are live (the 64-bit
   zero has always been loaded this way). */
static int opt_xor_zero(int r)
{
    if (r >= TREG_XMM0 || nocode_wanted || !pecc_opt(pecc_state, OPTI_REGS))
        return 0;
    orex(0, r, r, 0x31);
    o(0xc0 + REG_VALUE(r) * 9);
    return 1;
}

/* gen_opi(): a comparison with the constant 0 as test r, r: it sets ZF, SF
   and PF from r as cmp $0, r does, and clears CF and OF as cmp does (r - 0
   never borrows or overflows); only AF differs, and no jcc or setcc reads
   it. */
static int opt_test_zero(int ll, int r)
{
    if (nocode_wanted || !pecc_opt(pecc_state, OPTI_REGS))
        return 0;
    orex(ll, r, r, 0x85);
    o(0xc0 + REG_VALUE(r) * 9);
    return 1;
}

/* gsym_addr(): t, the newest jump of a chain, ends at ind and the chain is
   resolved to ind: it jumps to the next instruction, where the CPU goes
   without it (a conditional one too: both ways lead there). A nop of the
   same length takes its place, so every address stays where it is (labels
   and other jumps may already point after it). Returns the rest of the
   chain, or t to resolve as before. */
static int opt_jmp_next(int t)
{
    unsigned char *p = cur_text_section->data + t;
    int next = read32le(p), len;

    if (p[-1] == 0xe9)
        len = 5;    /* jmp rel32 */
    else if (p[-1] >= 0x80 && p[-1] <= 0x8f && p[-2] == 0x0f)
        len = 6;    /* jcc rel32 */
    else
        return t;
    /* the jump is in the code (nocode_wanted may be on: after a jump,
       peccgen.c's CODE_OFF() holds until gsym() returns) */
    if (!pecc_opt(pecc_state, OPTI_REGS))
        return t;
    p += 4 - len;
    if (len == 6)
        *p++ = 0x66;
    p[0] = 0x0f, p[1] = 0x1f, p[2] = 0x44, p[3] = 0, p[4] = 0; /* nopw/nopl 0(%rax,%rax) */
    return next;
}

/* mov s, d (64 bits) */
static void opt_mov64(int d, int s)
{
    orex(1, d, s, 0x89);
    o(0xc0 + REG_VALUE(d) + REG_VALUE(s) * 8);
}

/* gfunc_call() with OPTI_REGS: the argument vtop, in r (and vtop->r2), goes
   to d (and d2). The argument registers are expression registers then, so
   each one, once set, stays on the value stack as a long in that register,
   below the 'below' arguments still to come: get_reg() gives it to nothing
   else, and save_reg() saves it to the frame if it must (gfunc_arg_kept
   loads it back). Returns the number of entries kept (their registers in
   kept[]). */
static int gfunc_arg_keep(int r, int d, int d2, int below, unsigned char *kept)
{
    int r2 = vtop->r2;

    /* whatever else is in d or d2 is saved first */
    save_reg_upstack(d, 1);
    if (d2 >= 0)
        save_reg_upstack(d2, 1);
    if (d2 < 0) {
        if (r != d)
            opt_mov64(d, r);
    } else if (r2 == d) {
        if (r == d2) {
            orex(1, r, r2, 0x87); /* xchg r, r2 */
            o(0xc0 + REG_VALUE(r) + REG_VALUE(r2) * 8);
        } else {
            opt_mov64(d2, r2);
            opt_mov64(d, r);
        }
    } else {
        if (r != d)
            opt_mov64(d, r);
        if (r2 != d2)
            opt_mov64(d2, r2);
    }
    vtop->type.t = VT_LLONG;
    vtop->type.ref = NULL;
    vtop->r = d;
    vtop->r2 = VT_CONST;
    vtop->c.i = 0;
    vtop->sym = NULL;
    kept[0] = d;
    vrott(below + 1);
    if (d2 < 0)
        return 1;
    vpushi(0);
    vtop->type.t = VT_LLONG;
    vtop->r = d2;
    kept[1] = d2;
    vrott(below + 1);
    return 2;
}

/* the n kept argument registers, on the top of the value stack: those saved
   to the frame are loaded back, then they leave the stack */
static void gfunc_arg_kept(unsigned char *kept, int n)
{
    int j;
    for (j = 0; j < n; j++) {
        SValue *p = vtop - (n - 1 - j);
        if ((p->r & VT_VALMASK) != kept[j])
            load(kept[j], p);
    }
    vtop -= n;
}

/* ------------------------------------------------------------------------- */
/* OPTI_ADDR: address modes */

/* An lvalue VT_ADDRX (pecc.h) is at base + index * scale + offset: r's
   register the base, r2 the index (VT_CONST: none), c.i the offset (it fits
   32 bits), the scale's log2 in VT_ADDRX_S1/S2. The base of an element of a
   local array is rbp (OPT_RBP, the frame pointer: no class has it, so no
   value is ever in it, and nothing is computed into it), always with an
   index. Its registers belong to it:
   everything that would see it as an ordinary lvalue turns it into one first
   (gaddrof(): addrx_flatten; save_reg(): addrx_save; gv(): addrx_target),
   and when a register it uses is shared with another entry (a copy made by
   vdup()), nothing is computed into that register in place.

   Why it keeps the meaning: x86-64 address arithmetic is 64-bit and wraps
   as the add and shl pecc emits at -O0 do, so base + index * scale + offset
   is the same address; one load or store through it is the same one access
   as through the register holding it (volatile and atomic accesses stay
   one access each, none is added or removed). */

#define OPT_RBP 5

static int addrx_shift(int r)
{
    return ((r & VT_ADDRX_S1) ? 1 : 0) | ((r & VT_ADDRX_S2) ? 2 : 0);
}

static int addrx_bits(int shift)
{
    return VT_ADDRX | ((shift & 1) ? VT_ADDRX_S1 : 0) | ((shift & 2) ? VT_ADDRX_S2 : 0);
}

/* opcode with sv's address as its memory operand, op_reg in the reg field */
static void gen_modrm_addrx(int opcode, int ll, int op_reg, SValue *sv, int force_rex)
{
    int rb = sv->r & VT_VALMASK, ri = sv->r2, d = (int)sv->c.i;
    int x = ri < VT_CONST, mod, rex;

    rex = 0x40 | ll << 3 | REX_BASE(op_reg) << 2
        | (x ? REX_BASE(ri) : 0) << 1 | REX_BASE(rb);
    if (sse_vex(opcode, ll != 0, REX_BASE(op_reg), x ? REX_BASE(ri) : 0, REX_BASE(rb), op_reg & 15, 0, 0)) {
        /* (its VEX form: sse_vex) */
    } else {
        /* legacy prefixes before the REX */
        while ((opcode & 0xff) == 0x66 || (opcode & 0xff) == 0xf2 || (opcode & 0xff) == 0xf3)
            o(opcode & 0xff), opcode >>= 8;
        if (rex != 0x40 || force_rex)
            o(rex);
        o(opcode);
    }
    if (d == 0 && REG_VALUE(rb) != 5)
        mod = 0x00;
    else if (d == (signed char)d)
        mod = 0x40;
    else
        mod = 0x80;
    if (x || REG_VALUE(rb) == 4) {
        g(mod | REG_VALUE(op_reg) << 3 | 4); /* sib */
        g(addrx_shift(sv->r) << 6 | (x ? REG_VALUE(ri) : 4) << 3 | REG_VALUE(rb));
    } else {
        g(mod | REG_VALUE(op_reg) << 3 | REG_VALUE(rb));
    }
    if (mod == 0x40)
        g(d);
    else if (mod == 0x80)
        gen_le32(d);
}

/* whether no other value stack entry uses sv's registers */
static int addrx_alone(SValue *sv)
{
    return !opt_reg_used(sv, sv->r & VT_VALMASK) && !opt_reg_used(sv, sv->r2);
}

/* gv(): the register to load sv's value into without taking another one: its
   base or index register, when nothing else uses them (the load reads both
   before it writes); -1: get_reg() */
ST_FUNC int addrx_target(SValue *sv, int rc)
{
    int rb = sv->r & VT_VALMASK, ri = sv->r2;
    if (!addrx_alone(sv))
        return -1;
    if (reg_classes[rb] & rc)
        return rb;
    if (ri < VT_CONST && (reg_classes[ri] & rc))
        return ri;
    return -1;
}

/* gaddrof(), gen_opf(): sv (on the value stack) becomes an ordinary lvalue,
   its address in one register: lea into its base register when nothing
   else uses its registers, else into a free one */
ST_FUNC void addrx_flatten(SValue *sv)
{
    int r;
    if (!(sv->r & VT_ADDRX))
        return;
    r = sv->r & VT_VALMASK;
    if (r == OPT_RBP || !(reg_classes[r] & RC_INT))
        r = sv->r2; /* the frame pointer, a register variable's: kept */
    if (addrx_alone(sv) && r < VT_CONST && (reg_classes[r] & RC_INT)) {
        /* r */
    } else {
        r = get_reg(RC_INT);
        if (!(sv->r & VT_ADDRX))
            return; /* get_reg() saved it: an ordinary lvalue now */
    }
    if (sv->r2 < VT_CONST || sv->c.i || r != (sv->r & VT_VALMASK))
        gen_modrm_addrx(0x8d, 1, r, sv, 0); /* lea */
    sv->r = (sv->r & ~(VT_VALMASK | VT_ADDRX_MASK)) | r;
    sv->r2 = VT_CONST;
}

/* save_reg_upstack(): sv's address to the frame at l, every register as it
   was (push, lea, mov, pop: other entries may still use the base) */
ST_FUNC void addrx_save(SValue *sv, int l)
{
    int rb = sv->r & VT_VALMASK;
    if (sv->r2 >= VT_CONST && sv->c.i == 0) {
        gen_modrm64(0x89, rb, VT_LOCAL, NULL, l);
        return;
    }
    if (rb == OPT_RBP)
        rb = sv->r2; /* not the frame pointer: the index register */
    if (x86_wide && pecc_opt_on(pecc_state, OPTI_IR)) {
        /* pecc: under the IR through r11 (no argument's under
           OPTI_REGS, no value's): a push the IR keeps as a store below
           rsp (a musttail jump's dispatch, tbl[*pc], paid three
           instructions for it) */
        gen_modrm_addrx(0x8d, 1, TREG_R11, sv, 0); /* lea */
        gen_modrm64(0x89, TREG_R11, VT_LOCAL, NULL, l);
        return;
    }
    orex(0, rb, 0, 0x50 + REG_VALUE(rb)); /* push */
    gen_modrm_addrx(0x8d, 1, rb, sv, 0); /* lea */
    gen_modrm64(0x89, rb, VT_LOCAL, NULL, l);
    orex(0, rb, 0, 0x58 + REG_VALUE(rb)); /* pop */
}

/* a register value another entry also holds: left to the -O0 code, whose
   in-place add would change both alike */
static int opt_reg_shared(SValue *sv)
{
    int r = sv->r & VT_VALMASK;
    return !(sv->r & VT_LVAL) && r < VT_CONST && opt_reg_used(sv, r);
}

/* the element type of base[index], when it is an lvalue of a known size
   that pecc can address (no array, VLA, function or void) */
static CType *opt_elem_type(SValue *b)
{
    CType *pt;
    int bt;
    if ((b->type.t & VT_BTYPE) != VT_PTR || (b->type.t & VT_VLA))
        return NULL;
    pt = &b->type.ref->type;
    bt = pt->t & VT_BTYPE;
    if ((pt->t & (VT_ARRAY | VT_VLA)) || bt == VT_FUNC || bt == VT_VOID)
        return NULL;
    return pt;
}

static int opt_log2(int size)
{
    return size == 1 ? 0 : size == 2 ? 1 : size == 4 ? 2 : size == 8 ? 3 : -1;
}

static void opt_mem_write(void)
{
    ++opt_mem_gen;
}

static int opt_var_of(SValue *sv, struct opt_var *v)
{
    int r = sv->r;
    if (r != (VT_LOCAL | VT_LVAL) && r != (VT_CONST | VT_SYM | VT_LVAL)
        && r != VT_LOCAL && r != (VT_CONST | VT_SYM))
        return 0;
    if ((sv->type.t & VT_VOLATILE) || (sv->type.t & VT_BITFIELD))
        return 0;
    v->r = r;
    v->t = sv->type.t;
    v->c = sv->c.i;
    v->sym = (r & VT_SYM) ? sv->sym : NULL;
    return 1;
}

static int opt_var_same(struct opt_var *a, struct opt_var *b)
{
    return a->r == b->r && a->t == b->t && a->c == b->c && a->sym == b->sym;
}

/* the last base[index], if b[x] is it again and its registers still hold
   the values */
static int opt_last_again(struct opt_var *vb, struct opt_var *vx, int shift)
{
    SValue *p;
    if (!opt_last.valid || opt_last.gen != opt_mem_gen || opt_last.shift != shift
        || !opt_var_same(&opt_last.base, vb) || !opt_var_same(&opt_last.index, vx))
        return 0;
    for (p = vstack_first(); p <= vtop; p++)
        if ((p->r & VT_ADDRX) && (p->r & VT_VALMASK) == opt_last.rb
            && p->r2 == opt_last.ri && addrx_shift(p->r) == shift)
            return 1;
    return 0;
}

/* an integer index, as gen_op() takes it (no _BitInt, no bitfield) */
static int opt_index_ok(SValue *x)
{
    return is_int_btype(x->type.t & VT_BTYPE) && !IS_BITINT(x->type.t)
        && !(x->type.t & VT_BITFIELD);
}

/* unary()'s base[index], in place of gen_op('+') and indir(): vtop[-1] the
   pointer or array, vtop the index. A constant index becomes the offset,
   when the base is a register (gen_op() folds it into a frame or symbol
   address itself); else the index * size must be a scale (1, 2, 4, 8).
   The index is converted to long as gen_op('*') converts it (the usual
   conversions with the size, a long), and the address arithmetic wraps as
   gen_op()'s does. */
ST_FUNC int gen_index_addrx(void)
{
    SValue *b = vtop - 1, *x = vtop;
    CType *pt;
    int size, align, cst, shift = 0, r, vars, local;
    int64_t disp = 0;
    struct opt_var vb, vx;

    if (nocode_wanted || !(pt = opt_elem_type(b)) || !opt_index_ok(x))
        return 0;
    size = type_size(pt, &align);
    if (size <= 0)
        return 0;
    cst = (x->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST;
    if (cst) {
        uint64_t v = x->c.i;
        if ((b->r & (VT_VALMASK | VT_LVAL)) == VT_LOCAL
            || (b->r & (VT_VALMASK | VT_LVAL)) == VT_CONST)
            return 0;
        /* the index as a long (value64() in peccgen.c) */
        if ((x->type.t & VT_BTYPE) != VT_LLONG)
            v = (x->type.t & VT_UNSIGNED) ? (uint64_t)(uint32_t)v : (uint64_t)(int64_t)(int32_t)v;
        disp = (int64_t)(v * (uint64_t)size);
        if (disp == 0 || disp != (int)disp)
            return 0;
    } else {
        shift = opt_log2(size);
        if (shift < 0)
            return 0;
    }
    if (opt_reg_shared(b) || opt_reg_shared(x))
        return 0;
    if (!pecc_opt(pecc_state, OPTI_ADDR))
        return 0;
    vars = !cst && opt_var_of(b, &vb) && opt_var_of(x, &vx);
    local = (b->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_LOCAL
        && b->c.i == (int)b->c.i;
    if (cst) {
        vtop--;
        r = gv(RC_INT);
        vtop->r2 = VT_CONST;
    } else if (vars && opt_last_again(&vb, &vx, shift)
               && pecc_opt(pecc_state, OPTI_ADDR)) {
        /* the same address again: its registers (the variables are
           not loaded, they have no registers yet) */
        if (local)
            disp = b->c.i;
        vtop--;
        r = opt_last.rb;
        vtop->r2 = opt_last.ri;
    } else {
        gen_cast_s(VT_LLONG);
        if (local) {
            /* a local array: the frame pointer and the array's offset */
            disp = b->c.i;
            r = gv(RC_INT);
            vtop--;
            vtop->r2 = r;
            r = OPT_RBP;
#ifdef PECC_REGVARS
        } else if (rv_regmask && (r = rv_reg_of(b)) >= 0) {
            /* (a block for C90's declarations) */
        {
            /* a register variable as the base, read in place (OPTI_REGVARS:
               a pointer, its register its value): only the index is
               loaded; nothing computes into a base that is in no
               register class (addrx_flatten) */
            int ri = gv(RC_INT);
            vtop--;
            vtop->r2 = ri;
        }
#endif
        } else {
            gv2(RC_INT, RC_INT);
            r = vtop[-1].r & VT_VALMASK;
            vtop--;
            vtop->r2 = vtop[1].r & VT_VALMASK;
        }
        opt_last.valid = vars;
        if (vars) {
            opt_last.gen = opt_mem_gen;
            opt_last.shift = shift;
            opt_last.rb = r;
            opt_last.ri = vtop->r2;
            opt_last.base = vb;
            opt_last.index = vx;
        }
    }
    vtop->r = r | VT_LVAL | addrx_bits(shift);
    vtop->c.i = disp;
    vtop->sym = NULL;
    vtop->type = *pt;
    return 1;
}

/* unary()'s s.f and p->f on an lvalue whose address is in a register: the
   field's offset joins the address (mov off(%r) for add $off, %r; mov (%r)).
   vtop: the struct lvalue; type: the field's. The caller sets the type. */
ST_FUNC int gen_field_addrx(CType *type, int offset)
{
    int r = vtop->r;
    int64_t disp;

    if (nocode_wanted
        || !(r & VT_LVAL) || (r & VT_VALMASK) >= VT_CONST || (r & VT_SYM)
        || (type->t & (VT_ARRAY | VT_VLA | VT_BITFIELD)))
        return 0;
    disp = ((r & VT_ADDRX) ? vtop->c.i : 0) + (int64_t)offset;
    if (disp != (int)disp || (disp == 0 && !(r & VT_ADDRX)))
        return 0;
    if (!pecc_opt(pecc_state, OPTI_ADDR))
        return 0;
    if (!(r & VT_ADDRX)) {
        vtop->r = r | VT_ADDRX;
        vtop->r2 = VT_CONST;
    }
    vtop->c.i = disp;
    vtop->sym = NULL;
    return 1;
}

/* gen_op()'s pointer + integer: lea (base, index, size) for sizes 2, 4 and
   8, in place of shl and add; the index converted as gen_op('*') does, the
   sum wrapping as add does. vtop[-1] the pointer, vtop the integer; the
   caller sets the type. */
ST_FUNC int gen_index_lea(void)
{
    SValue *b = vtop - 1, *x = vtop, a;
    CType *pt;
    int size, align, shift, rb;

    if (nocode_wanted || (b->type.t & VT_BTYPE) != VT_PTR
        || (b->type.t & VT_VLA) || !opt_index_ok(x)
        || (x->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST)
        return 0;
    pt = &b->type.ref->type;
    if (pt->t & VT_VLA)
        return 0;
    size = type_size(pt, &align);
    shift = opt_log2(size);
    if (shift < 1 || opt_reg_shared(b) || opt_reg_shared(x))
        return 0;
    if (!pecc_opt(pecc_state, OPTI_ADDR))
        return 0;
    gen_cast_s(VT_LLONG);
    gv2(RC_INT, RC_INT);
    rb = vtop[-1].r & VT_VALMASK;
    a.r = rb | VT_LVAL | addrx_bits(shift);
    a.r2 = vtop->r & VT_VALMASK;
    a.c.i = 0;
    gen_modrm_addrx(0x8d, 1, rb, &a, 0); /* lea */
    vtop--;
    vtop->r = rb;
    return 1;
}

/* gfunc_call(), before save_regs(): an argument at an address used again
   (base[index] sharing its registers with a value further down the stack,
   which the call saves) is loaded now into a register of its own, so that
   saving the other does not save it too. Loading it earlier changes
   nothing: every argument is evaluated already, and no code runs in between
   (one load, the same one access). Integers and pointers. */
static void opt_args_unshare(int nb_args)
{
    SValue *p, *q, *below = vtop - nb_args;
    int bt, r, shared;

    for (p = below + 1; p <= vtop; p++) {
        bt = p->type.t & VT_BTYPE;
        if (!(p->r & VT_ADDRX) || !(is_int_btype(bt) || bt == VT_PTR)
            || (p->type.t & VT_BITFIELD) || nocode_wanted)
            continue;
        for (shared = 0, q = vstack_first(); q <= below; q++)
            if ((q->r & VT_VALMASK) == (p->r & VT_VALMASK) || q->r2 == (p->r & VT_VALMASK)
                || (p->r2 < VT_CONST && ((q->r & VT_VALMASK) == p->r2 || q->r2 == p->r2)))
                shared = 1;
        if (!shared || !pecc_opt(pecc_state, OPTI_ADDR))
            continue;
        r = get_reg(RC_INT);
        if (!(p->r & VT_ADDRX))
            continue; /* get_reg() saved it */
        load(r, p);
        p->r = r;
        p->r2 = VT_CONST;
    }
}

#ifdef PECC_REGVARS
/* ------------------------------------------------------------------------- */
/* OPTI_REGVARS: locals in callee-saved registers. peccopt.c chooses them
   (its comment says when that keeps the program's meaning); here is what
   a register variable is to the code. Its lvalue is VT_LOCAL | VT_LVAL at
   RV_C(reg), and only load() and store() take it, as a move from or to the
   register:

   load:  the instruction that loads it from memory, with the register as
          the operand: mov, or for a char, bool or short movsbl, movzbl,
          movswl, movzwl, which extend the register's low byte or word as
          they extend the bytes at the variable's address, its low ones (x86
          is little-endian). A narrower type (pecc casts an lvalue by
          changing its type) reads the low part, as from memory.
   store: the whole register is written (32 bits, 64 for a long or a
          pointer); the bytes a store of the variable's type would write
          are its low ones, which every load reads, and no load reads the
          others. A store narrower than the variable writes only part of
          it in memory (pecc takes a cast as an lvalue: (char)x = 0); such
          a variable is never given a register (peccopt.c's rv_store_to).

   rbx and r12-r15 are callee-saved (SysV) and in no register class, so
   expressions, calls and pecc's own scratch uses (r11, rep movs, the
   argument registers) never touch them. The prologue saves those used to
   the frame (movs after gfunc_prolog()'s, before the body: the prologue's
   first bytes are written at the end and have a fixed size) and the
   epilogue loads them back before leave, rbp-relative (alloca and VLAs
   move rsp, not rbp). A parameter given a register is loaded into it from
   its slot after the saves. With unwind tables the frame description says
   where they are saved (pecc_debug_frame_end, rv_cfi). */

static const unsigned char rv_regs[] = { 3 /* rbx */, 12, 13, 14, 15 };
static int rv_slot[16];         /* where each register is saved */
static int rv_fslot[8];         /* OPTI_FPREGS: where xmm8 + k is saved around calls */
static int rv_saved_at;         /* the offset in the function after the saves */

ST_FUNC int rv_target_regs(const unsigned char **regs)
{
    *regs = rv_regs;
    return sizeof rv_regs;
}

/* a register variable used as memory: peccopt.c's pass 1 missed an address
   taken; it is never compiled as one (an error, not wrong code) */
ST_FUNC void rv_no_memory(void)
{
    rv_error("a register variable used as memory");
}

/* what cannot be: an internal error (-fno-opt-regvars compiles it) */
ST_FUNC void rv_error(const char *msg)
{
    pecc_error("internal compiler error: regvars: %s in %s (-fno-opt-regvars)",
              msg, funcname);
}

/* the register of the register variable that lvalue sv is, -1 if none */
ST_FUNC int rv_reg_of(SValue *sv)
{
    int c = (int)sv->c.i, reg;
    if ((sv->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_LOCAL | VT_LVAL) || !RV_IS(c))
        return -1;
    reg = (c - RV_BASE) >> 16;
    if (c != RV_C(reg) || reg >= RV_FP0 + 8 || !(rv_regmask >> reg & 1))
        rv_no_memory(); /* a part of one, or none */
    return reg;
}

/* gen_opi(): the register of vtop, if it is a register variable that an
   ll-wide operation can read in place: what load() would put in a register
   is the register itself, 32 bits of it (int) or 64 (long, pointer); it is
   only read. -1 if not (a char or short is extended by load()) */
static int rv_operand(int ll)
{
    int bt = vtop->type.t & VT_BTYPE;
    if (!rv_regmask || nocode_wanted || (vtop->type.t & VT_BITFIELD)
        || (ll ? !is64_type(bt) : bt != VT_INT))
        return -1;
    return rv_reg_of(vtop);
}

/* OPTI_FPREGS: a move between xmm(8 + k) and register r: an xmm (TREG_XMM0
   up) by movaps (a float) or movapd (a double) of the whole register, an
   integer register by movd or movq (its bits, as a load or store of
   memory would move them); to: into the variable */
static void rv_fmove(int r, int k, int dbl, int to)
{
    if (r >= TREG_XMM0 && r <= TREG_XMM7) {
        int x = r - TREG_XMM0;
        /* movap[sd] src, dst: 0f 28 /r, reg the destination (VEX: sse_vex) */
        if (!sse_vex(dbl ? 0x280f66 : 0x280f, 0, to, 0, !to, to ? 8 + k : x, to ? x : 8 + k, 1)) {
            if (dbl)
                o(0x66);
            o(to ? 0x44 : 0x41); /* REX.R (dst xmm8+) or REX.B (src xmm8+) */
            o(0x280f);
        }
        o(to ? 0xc0 | k << 3 | x : 0xc0 | x << 3 | k);
    } else if (r < 16) {
        /* movd/movq: 66 REX 0f 6e (to the xmm) or 7e (from it), reg the xmm */
        if (!sse_vex(to ? 0x6e0f66 : 0x7e0f66, dbl, 1, 0, r >= 8, 8 + k, r, 1)) {
            o(0x66);
            o(0x44 | (dbl ? 8 : 0) | (r >= 8 ? 1 : 0)); /* REX.R: xmm8+; .W; .B */
            o(to ? 0x6e0f : 0x7e0f);
        }
        o(0xc0 | k << 3 | REG_VALUE(r));
    } else {
        rv_no_memory();
    }
}

/* load(): register variable sv into register r */
static void rv_load(int r, SValue *sv)
{
    int reg = rv_reg_of(sv), ft = sv->type.t & ~(VT_DEFSIGN | VT_QUAL), b, ll = 0;
    int s = ind;

    if (reg >= RV_FP0) {
        int bt = ft & VT_BTYPE;
        if (bt != VT_FLOAT && bt != VT_DOUBLE)
            rv_no_memory(); /* (a cast lvalue of another type) */
        rv_fmove(r, reg - RV_FP0, bt == VT_DOUBLE, 0);
        return;
    }
    if (r >= 16)
        rv_no_memory();
    if ((ft & VT_TYPE) == VT_BYTE || (ft & VT_TYPE) == VT_BOOL)
        b = 0xbe0f;   /* movsbl */
    else if ((ft & VT_TYPE) == (VT_BYTE | VT_UNSIGNED))
        b = 0xb60f;   /* movzbl */
    else if ((ft & VT_TYPE) == VT_SHORT)
        b = 0xbf0f;   /* movswl */
    else if ((ft & VT_TYPE) == (VT_SHORT | VT_UNSIGNED))
        b = 0xb70f;   /* movzwl */
    else if ((ft & VT_BTYPE) == VT_INT || is64_type(ft))
        ll = is64_type(ft), b = 0x8b; /* mov */
    else
        rv_no_memory();
    /* %sil, %dil (OPTI_LEAFREGS) need a REX prefix, else they are %dh,
       %bh */
    orex1(ll, reg, r, b, b != 0x8b && reg >= 4 && reg < 8);
    o(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(reg));
    opt_ld_note(s, r, sv); /* OPTI_INPLACE, OPTI_ROTATE */
}

/* store(): register r into register variable v */
static void rv_store(int r, SValue *v)
{
    int reg = rv_reg_of(v), bt = v->type.t & VT_BTYPE;

    if (reg >= RV_FP0) {
        if (bt != VT_FLOAT && bt != VT_DOUBLE)
            rv_no_memory();
        rv_fmove(r, reg - RV_FP0, bt == VT_DOUBLE, 1);
        return;
    }
    if (r >= 16 || !(bt == VT_BYTE || bt == VT_BOOL || bt == VT_SHORT
                     || bt == VT_INT || is64_type(bt)))
        rv_no_memory();
    opt_fact_kill(reg); /* OPTI_CHECKS: reg written */
    orex(is64_type(bt), reg, r, 0x89); /* mov r, reg */
    o(0xc0 | REG_VALUE(r) << 3 | REG_VALUE(reg));
}

/* peccgen.c's rv_body(), after the prologue and before the body: save the
   registers used, load the parameters given one */
ST_FUNC void rv_prolog(void)
{
    int i, reg, begin = ind;
    Sym *s;
    SValue sv;

    for (i = 0; i < (int)sizeof rv_regs && !gfunc_pn; i++) {
        /* (a preserve_none function keeps none: no save) */
        reg = rv_regs[i];
        if (rv_regmask >> reg & 1) {
            loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8); ir_frame_scalar(loc, NULL);
            rv_slot[reg] = loc;
            gen_modrm64(0x89, reg, VT_LOCAL, NULL, loc); /* mov reg, slot */
        }
    }
    rv_saved_at = ind - func_ind;
    /* OPTI_FPREGS in a function that calls: a slot each */
    for (i = 0; rv_fpsave && i < 8; i++)
        if (rv_regmask >> (RV_FP0 + i) & 1) {
            loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8); ir_frame_scalar(loc, NULL);
            rv_fslot[i] = loc;
        }
    for (i = 0; (s = rv_param(i, &reg)); i++) {
        int bt = s->type.t & VT_BTYPE;
        if (reg >= RV_FP0) {
            int x = rv_arrives_xmm(s->c);
            if (x >= 0 && rv_prolog_end == begin) {
                /* OPTI_FPREGS: from the xmm it arrived in, which no code
                   since the prologue's stores wrote */
                rv_fmove(x, reg - RV_FP0, bt == VT_DOUBLE, 1);
            } else {
                /* movs[sd] slot, xmm(8 + k) (8 + k as an operand register
                   sets REX.R; the prefix before the REX) */
                gen_modrm32(0x10 << 16 | 0x0f << 8 | (bt == VT_DOUBLE ? 0xf2 : 0xf3),
                            8 + reg - RV_FP0, VT_LOCAL, NULL, s->c);
            }
        } else if (reg == rv_target_arrives(s->c) && rv_prolog_end == begin
            && (bt == VT_INT || is64_type(bt))) {
            /* OPTI_LEAFREGS: the register it arrives in, which nothing
               wrote since (the prologue only stored it, no code ran
               between the prologue and here: rv_prolog_end); an int's
               upper half cleared, as a load from its slot leaves it */
            if (bt == VT_INT) {
                orex(0, reg, reg, 0x89); /* mov %e, %e */
                o(0xc0 | REG_VALUE(reg) * 9);
            }
        } else {
            sv.type = s->type;
            sv.r = VT_LOCAL | VT_LVAL;
            sv.r2 = VT_CONST;
            sv.c.i = s->c;
            sv.sym = NULL;
            load(reg, &sv);
        }
        s->c = RV_C(reg);
    }
}

/* OPTI_FPREGS: gfunc_call(), around the call instruction (the arguments
   in their registers, which these moves do not touch): xmm8 + k to its
   slot before (save), from it after; movsd moves the whole 8 bytes a
   double or a float in the low lane needs */
static void rv_fsave(int save)
{
    int k;
    if (!rv_fpsave || nocode_wanted)
        return;
    for (k = 0; k < 8; k++)
        if (rv_regmask >> (RV_FP0 + k) & 1)
            gen_modrm32((save ? 0x11 : 0x10) << 16 | 0x0f << 8 | 0xf2, 8 + k, VT_LOCAL, NULL, rv_fslot[k]);
}

/* pecc: gfunc_call() of a preserve_none function, which keeps no
   register: rbx and r12-r15 to slots of the call's own before it (save),
   back after it; in a preserve_none function, which keeps none for its
   caller either, only those of register variables */
static void rv_pn_save(int save)
{
    static int slot[16];
    int i, reg;
    if (nocode_wanted)
        return;
    for (i = 0; i < (int)sizeof rv_regs; i++) {
        reg = rv_regs[i];
        if (gfunc_pn && !(rv_regmask >> reg & 1))
            continue;
        if (save) {
            loc = (ir_frame_note((loc - 8) & -8, loc), (loc - 8) & -8); ir_frame_scalar(loc, NULL);
            slot[reg] = loc;
            gen_modrm64(0x89, reg, VT_LOCAL, NULL, loc); /* mov reg, slot */
        } else
            gen_modrm64(0x8b, reg, VT_LOCAL, NULL, slot[reg]); /* mov slot, reg */
    }
}

/* gfunc_epilog(), before leave: the saved registers back (a
   preserve_none function saved none: rv_prolog) */
static void rv_epilog(void)
{
    int i, reg;
    if (gfunc_pn)
        return;
    for (i = 0; i < (int)sizeof rv_regs; i++) {
        reg = rv_regs[i];
        if (rv_regmask >> reg & 1)
            gen_modrm64(0x8b, reg, VT_LOCAL, NULL, rv_slot[reg]); /* mov slot, reg */
    }
}

/* peccdbg.c's frame description: the registers saved (a mask, DWARF's
   numbers are pecc's for these), where (offset from rbp), and from which
   offset in the function on; 0 if none */
ST_FUNC unsigned rv_cfi(int *slots, int *at)
{
    int i;
    for (i = 0; i < 16; i++)
        slots[i] = rv_slot[i];
    *at = rv_saved_at;
    if (gfunc_pn)
        return 0; /* (preserve_none: none saved) */
    return rv_regmask & 0xffff & ~rv_target_leaf_mask(); /* (caller-saved, xmm: not saved) */
}

/* DWARF's number of register reg: pecc's but for rcx,
   rdx, rsi, rdi (and rsp, rbp); xmm8 + k (OPTI_FPREGS) is 25 + k */
ST_FUNC int rv_dwarf_reg(int reg)
{
    static const unsigned char dw[8] = { 0, 2, 1, 3, 7, 6, 4, 5 };
    if (reg >= RV_FP0)
        return 25 + reg - RV_FP0;
    return reg < 8 ? dw[reg] : reg;
}

/* ------------------------------------------------------------------------- */
/* OPTI_LEAFREGS: in a function that calls nothing, register variables in
   caller-saved registers too (peccopt.c says when, and why that keeps the
   meaning). Such a register is not saved by the prologue (rv_prolog and
   rv_epilog go through rv_regs only) and is in no register class for the
   function's code (rv_target_leaf; opt_regs_begin() sets the classes again
   for the next function, opt_regs_end() at its end). rax, rcx, rdx and
   r11 stay pecc's: its fixed uses (division, shifts, the return value, rep
   movs's count, store()'s and indirect jumps' scratch register) are of
   those. */

static const unsigned char rv_leaf_regs[] = {
    TREG_RDI, TREG_RSI, TREG_R8, TREG_R9, TREG_R10
};
static int rv_arrive_off[REGN + 8], rv_arrive_reg[REGN + 8], rv_narrive;
/* rv_prolog_end: ind at the end of gfunc_prolog() (x86_64-gen.c) */

ST_FUNC int rv_target_leaf_regs(const unsigned char **regs)
{
    *regs = rv_leaf_regs;
    return sizeof rv_leaf_regs;
}

ST_FUNC unsigned rv_target_leaf_mask(void)
{
    return 1u << TREG_RDI | 1u << TREG_RSI | 1u << TREG_R8 | 1u << TREG_R9
        | 1u << TREG_R10;
}

/* gfunc_prolog(): the parameter stored at frame offset off arrived in
   register reg; off 0: the function begins */
static void rv_arrive(int off, int reg)
{
    if (!off)
        rv_narrive = 0;
    else if (rv_narrive < REGN + 8)
        rv_arrive_off[rv_narrive] = off, rv_arrive_reg[rv_narrive++] = reg;
}

/* OPTI_FPREGS: the xmm register (TREG_XMM0 up) a float parameter at off
   arrives in, -1 if none */
static int rv_arrives_xmm(int off)
{
    int i;
    for (i = 0; i < rv_narrive; i++)
        if (rv_arrive_off[i] == off && rv_arrive_reg[i] >= TREG_XMM0)
            return rv_arrive_reg[i];
    return -1;
}

/* the caller-saved register a parameter given one can keep: the one it
   arrives in (its frame slot at off), -1 if none (on the stack, or rdx,
   rcx: pecc's) */
ST_FUNC int rv_target_arrives(int off)
{
    int i;
    for (i = 0; i < rv_narrive; i++)
        if (rv_arrive_off[i] == off)
            return (rv_target_leaf_mask() >> rv_arrive_reg[i] & 1)
                ? rv_arrive_reg[i] : -1;
    return -1;
}

/* rv_scan_end(): the caller-saved registers in mask hold variables in
   pass 2: out of the register classes, so no expression gets one; what
   asks for one by itself (rep movs, a call's arguments) is not made then
   (rv_call) */
ST_FUNC void rv_target_leaf(unsigned mask)
{
    int i;
    for (i = 0; i < (int)sizeof rv_leaf_regs; i++)
        if (mask >> rv_leaf_regs[i] & 1)
            reg_classes[rv_leaf_regs[i]] &= ~RC_INT;
}
#endif /* PECC_REGVARS */

/* ------------------------------------------------------------------------- */
/* OPTI_INPLACE and OPTI_ROTATE: an update of a register variable as one
   instruction on its register, and a rotate as one instruction.

   pecc generates code as it parses, so both are recognized in the code just
   emitted, from notes of what it is: the last two loads of a register
   variable into a register (opt_ld, from rv_load()) and
   the last two integer operations on a register (opt_op, from gen_opi()),
   each with where its bytes begin and end. When the notes show that the
   code from a load to ind is exactly the shape wanted (each note ending
   where the next begins, the last ending at ind), that code is taken back
   (ind set to where it begins) and the shorter code emitted in its place.

   Taking code back is right only when nothing else refers to its bytes:
   * no label in it or at its end (a jump landing there would land in the
     new code, or past it): every label is marked as it is placed
     (gsym_addr(), gind(): opt_code_mark), and code is taken back only when
     no mark is beyond its first byte (a jump to its first byte finds the
     new code's first instruction there, which begins what the old did);
   * no address of it recorded: the debug line table and lexical blocks
     mark theirs too (peccdbg.c); the code taken back has no relocation
     (moves between registers, operations on registers with registers and
     immediates);
   * no other code in it than what the notes describe: their adjacency says
     so, every byte from the first note's start to ind is one of them.
   After taking code back the notes are forgotten (opt_rec_clear): the
   positions they name may hold other bytes now. Noting generates nothing:
   with both switches off the code is the -O0 code. */

struct opt_ldrec { Section *sec; int s, e, r; SValue sv; };
struct opt_oprec { Section *sec; int s, e, r, ll, kind, opc, src; int64_t c; };

static struct opt_ldrec opt_ld[2];      /* [0] the newest */
static struct opt_oprec opt_op[2];
static struct {
    Section *sec;
    int s, e, end, r, lead;
} opt_cp;                               /* a copy that vpop() may drop */
static Section *opt_mark_sec;
static int opt_mark_ind;                /* the highest label or address mark */

/* OPTI_CHECKS (below, with OPTI_NORETURN): what is known of registers
   on the code's one path since the last label, and the last comparison */
struct opt_fact { int reg, t, ll, op; int64_t c; };
#define OPT_NFACT 16
static struct opt_fact opt_facts[OPT_NFACT], opt_facts_kept[OPT_NFACT], opt_fact_held;
static int opt_nfacts, opt_nfacts_kept;
static struct { Section *sec; int s, e; struct opt_fact f; } opt_cmp;

/* a label: code may come here from elsewhere, nothing is known */
static void opt_fact_label(void)
{
    opt_nfacts = 0;
}

/* register reg written: what was known of it is not */
static void opt_fact_kill(int reg)
{
    int i, j;
    for (i = j = 0; i < opt_nfacts; i++)
        if (opt_facts[i].reg != reg)
            opt_facts[j++] = opt_facts[i];
    opt_nfacts = j;
}

static void opt_rec_clear(void)
{
    ir_notes_cut(cur_text_section, ind); /* (the code taken back: a load noted there is gone) */
    memset(opt_ld, 0, sizeof opt_ld);
    memset(opt_op, 0, sizeof opt_op);
    opt_cp.sec = NULL;
    opt_cmp.sec = NULL;
}

/* gfunc_prolog(): nothing noted yet in this function */
static void opt_inplace_begin(void)
{
    opt_rec_clear();
    opt_fact_label(); /* OPTI_CHECKS: a function's start */
    opt_mark_sec = cur_text_section;
    opt_mark_ind = ind;
}

/* a label placed, or an address recorded (debug information), at pos */
ST_FUNC void opt_code_mark(int pos)
{
    if (opt_mark_sec != cur_text_section) {
        opt_mark_sec = cur_text_section;
        opt_mark_ind = pos;
    } else if (pos > opt_mark_ind)
        opt_mark_ind = pos;
}

/* whether the code from s to ind may be taken back: no mark beyond s */
static int opt_unmarked(int s)
{
    return opt_mark_sec != cur_text_section || opt_mark_ind <= s;
}

/* rv_load(): sv, a register variable (VT_LOCAL | VT_LVAL, nothing else in
   r), was loaded into r by the bytes from s to ind. Only register
   variables: their address is never taken and they are never volatile, so
   every access to one is by its name and two loads with nothing writing it
   between give the same value. (A frame local may be read through a
   volatile lvalue, *(volatile int *)&x, and a cast drops the qualifier
   before load() sees it: two such loads must stay two.) */
static void opt_ld_note(int s, int r, SValue *sv)
{
    if (nocode_wanted || sv->r != (VT_LOCAL | VT_LVAL) || !RV_IS(sv->c.i)
        || (sv->type.t & VT_BITFIELD) || r >= VT_CONST)
        return;
    opt_ld[1] = opt_ld[0];
    opt_ld[0].sec = cur_text_section;
    opt_ld[0].s = s;
    opt_ld[0].e = ind;
    opt_ld[0].r = r;
    opt_ld[0].sv = *sv;
}

/* gen_opi(): the bytes from s to ind are one operation on register r at
   width ll (kind, opc its /digit or ALU code, src the source register, c
   the immediate as given: a shift's count before it is masked) */
static void opt_op_note(int s, int r, int ll, int kind, int opc, int src, int64_t c)
{
    if (nocode_wanted)
        return;
    opt_op[1] = opt_op[0];
    opt_op[0].sec = cur_text_section;
    opt_op[0].s = s;
    opt_op[0].e = ind;
    opt_op[0].r = r;
    opt_op[0].ll = ll;
    opt_op[0].kind = kind;
    opt_op[0].opc = opc;
    opt_op[0].src = src;
    opt_op[0].c = c;
}

/* the operation p again, on register d instead of p->r: gen_opi()'s
   encoding */
static void opt_op_emit(struct opt_oprec *p, int d)
{
    int ll = p->ll, c = (int)p->c;
    opt_fact_kill(d); /* OPTI_CHECKS: d written */
    switch (p->kind) {
    case OPK_ALU_IMM:
        if (c == (signed char)c) {
            orex(ll, d, 0, 0x83);
            o(0xc0 | (p->opc << 3) | REG_VALUE(d));
            g(c);
        } else {
            orex(ll, d, 0, 0x81);
            oad(0xc0 | (p->opc << 3) | REG_VALUE(d), c);
        }
        break;
    case OPK_ALU_REG:
        orex(ll, d, p->src, (p->opc << 3) | 0x01);
        o(0xc0 + REG_VALUE(d) + REG_VALUE(p->src) * 8);
        break;
    case OPK_IMUL:
        orex(ll, p->src, d, 0xaf0f); /* imul src, d */
        o(0xc0 + REG_VALUE(p->src) + REG_VALUE(d) * 8);
        break;
    case OPK_SHIFT_IMM:
        orex(ll, d, 0, 0xc1);
        o(0xc0 | (p->opc << 3) | REG_VALUE(d));
        g(c & (ll ? 63 : 31));
        break;
    case OPK_SHIFT_CL:
        orex(ll, d, 0, 0xd3);
        o(0xc0 | (p->opc << 3) | REG_VALUE(d));
        break;
    case OPK_ROR:
        orex(ll, d, 0, 0xc1);
        o(0xc8 | REG_VALUE(d)); /* ror $c, d */
        g(c);
        break;
    }
}

/* OPTI_ROTATE, gen_opi()'s '|', '^' and '+' at width ll (vtop[-1] op vtop):
   (x >> c) op (x << (w - c)), or the shifts the other way round, as one
   ror.

   The shape, from the notes: the bytes from the first load to ind are
       load x into r1; shr/shl $c1, r1; load x into r2; shl/shr $c2, r2
   one after the other, with vtop[-1] the value in r1 and vtop the value in
   r2, each register in no other value stack entry; x the same register
   variable both times (opt_ld_note: a frame local keeps the shifts), read
   as the same type; both
   operands unsigned int (w 32) or unsigned long (w 64), the shifts at
   width w, one right (shr: an unsigned operand) and one left, their counts
   integer constants as written (before -O0 masks them) with 0 < c1 < w and
   c2 = w - c1.

   Why it keeps the meaning: nothing between the two loads writes x's
   register (only the first shift, which writes r1), so both load the same
   value v; the load again (rv_load, a move between registers) gives it. For
   0 < c < w both shifts are defined (C11 6.5.7; shr and shl compute them),
   v >> c has its bits at w - c - 1 .. 0 and v << (w - c) at w - 1 .. w - c:
   they do not overlap, so |, ^ and + of the two are the same value, which
   is v rotated right by c (by w - c1 for shl $c1 first): one load of x
   into r1 and one ror. Counts of 0, w or any other constant, and variable
   counts keep the shifts (their meaning is -O0's, which a rotate need not
   be). A narrower unsigned x is promoted to int, and a signed x shifts
   right with sar: neither is matched. */
static int opt_rotate(int ll)
{
    struct opt_ldrec *l1 = &opt_ld[1], *l2 = &opt_ld[0];
    struct opt_oprec *o1 = &opt_op[1], *o2 = &opt_op[0];
    int w = ll ? 64 : 32, ut = (ll ? VT_LLONG : VT_INT) | VT_UNSIGNED;
    int r, s, amount;
    int64_t c1;
    SValue sv;

    if (nocode_wanted)
        return 0;
    if ((vtop[-1].type.t & (VT_BTYPE | VT_UNSIGNED | VT_BITFIELD)) != ut
        || (vtop[0].type.t & (VT_BTYPE | VT_UNSIGNED | VT_BITFIELD)) != ut)
        return 0;
    if (l1->sec != cur_text_section || o1->sec != cur_text_section
        || l2->sec != cur_text_section || o2->sec != cur_text_section
        || l1->e != o1->s || o1->e != l2->s || l2->e != o2->s || o2->e != ind)
        return 0;
    r = o1->r;
    if (vtop[-1].r != r || vtop[0].r != o2->r || l1->r != r || l2->r != o2->r
        || r == o2->r || o1->ll != ll || o2->ll != ll
        || o1->kind != OPK_SHIFT_IMM || o2->kind != OPK_SHIFT_IMM
        || !((o1->opc == 5 && o2->opc == 4) || (o1->opc == 4 && o2->opc == 5)))
        return 0;
    c1 = o1->c;
    if (c1 <= 0 || c1 >= w || o2->c != w - c1)
        return 0;
    if (l1->sv.r != l2->sv.r || l1->sv.c.i != l2->sv.c.i
        || l1->sv.type.t != l2->sv.type.t)
        return 0;
    if (opt_reg_used(vtop - 1, r) || opt_reg_used(vtop, o2->r) || !opt_unmarked(l1->s))
        return 0;
    if (!pecc_opt(pecc_state, OPTI_ROTATE))
        return 0;
    amount = o1->opc == 5 ? (int)c1 : w - (int)c1;
    sv = l1->sv;
    ind = l1->s;
    opt_rec_clear();
    load(r, &sv);
    s = ind;
    orex(ll, r, 0, 0xc1);
    o(0xc8 | REG_VALUE(r)); /* ror $amount, r */
    g(amount);
    opt_op_note(s, r, ll, OPK_ROR, 1, -1, amount);
    vtop--;
    return 1;
}

#ifdef PECC_REGVARS
/* OPTI_INPLACE, gen_opi()'s x op y with both operands to load (gv2(), which
   loads x first): x a register variable read as its own type (what
   opt_inplace_store() can take), y not in a register yet, x's lvalue
   below them on the value stack (where it is to be stored). y is loaded
   first and x last, so that the load of x comes right before the
   operation, the shape opt_inplace_store() takes. Why it keeps the
   meaning: neither load has a side effect on the other (y's reads memory
   or computes into a register of RC_INT and may save others to the frame;
   x's moves its register, which is in no class, into another), a volatile
   y is still loaded once, so both get the values they get in -O0's order;
   gv2()'s own other order, and its reload when loading the second saved
   the first. Returns 1 with both loaded (*r, *fr). */
static int opt_inplace_order(int ll, int *r, int *fr)
{
    SValue *x = vtop - 1;
    int bt = x->type.t & VT_BTYPE;

    if (nocode_wanted || !rv_regmask || x->r != (VT_LOCAL | VT_LVAL) || !RV_IS(x->c.i)
        || (x->type.t & VT_BITFIELD)
        || (!(vtop->r & VT_LVAL) && (vtop->r & VT_VALMASK) < VT_CONST)
        || (vtop->r & VT_VALMASK) == VT_CMP || (vtop->r & VT_VALMASK) == VT_JMP
        || (vtop->r & VT_VALMASK) == VT_JMPI)
        return 0;
    if (ll ? !is64_type(bt) : (bt != VT_INT && bt != VT_SHORT && bt != VT_BYTE))
        return 0;
    /* only where the result is likely stored back (x op= y, x = x op y:
       x's lvalue below the operands): elsewhere the other order would only
       move the result into another register */
    if (x - 1 < vstack_first() || x[-1].r != x->r || x[-1].c.i != x->c.i)
        return 0;
    if (!pecc_opt(pecc_state, OPTI_INPLACE))
        return 0;
    gv(RC_INT);
    vswap();
    gv(RC_INT);
    vswap();
    if ((vtop->r & VT_VALMASK) >= VT_CONST)
        gv(RC_INT); /* the load of x saved it */
    *r = vtop[-1].r;
    *fr = vtop[0].r;
    return 1;
}

/* OPTI_INPLACE, vstore()'s store of register r into lvalue v: x = x op y,
   x op= y, ++x and --x (pecc generates the last three as the first) for a
   register variable x, as op on x's register.

   The shape, from the notes: the bytes from the load to ind are
       load x into r; op src, r
   (then would come the store, mov r into x's register), with r the value
   to store, in no other value stack entry; x's register and type are v's
   (the load of v's type: mov, or for a char or short the movs/movz that
   extends it); the operation at x's width (32 bits for a char, short or
   int, 64 for a long or pointer); op one of add, sub, and, or, xor, imul,
   shl, and for an int, long or pointer also shr, sar and ror (OPTI_ROTATE's);
   src an immediate, %cl, or a register other than r (x's own too: x ^= x).
   No _Bool (its store converts first), no bitfield.

   Why it keeps the meaning: -O0 computes r = load(x) op src and then
   writes r into x's register. The load is the only code between the point
   where x's register is read and op, so op src on x's register reads the
   same x and the same src (src is not r; no instruction between writes x's
   register or src). For an int, long or pointer x the register is the
   variable, its whole 32 or 64 bits (rv_store writes the whole register, a
   32-bit write clearing the upper half as a 32-bit op does), and its load is
   a plain mov: op on the register gives -O0's value exactly. For a char or
   short only the low 8 or 16 bits are x (every load, rv_load, extends them;
   nothing else reads the register: rv_operand takes only an int, long or
   pointer), and the low bits of add, sub, and, or, xor, imul and shl depend
   only on the low bits of their operands, so they come out as -O0's,
   whatever the upper bits; shr, sar and ror do not, and are not done in
   place for them. The expression's value, r, is then x's register loaded as
   x's type (the move -O0's load is): for an int, long or pointer the value
   -O0's r holds; for a char or short the same value extended, where -O0's
   r holds it unextended with VT_MUSTCAST, which vstore() still sets, so
   every use casts it first and sees the same value. The copy may be
   dropped again when the value is not used (opt_inplace_pop). */
ST_FUNC int opt_inplace_store(int r, SValue *v)
{
    struct opt_ldrec *l = &opt_ld[0];
    struct opt_oprec op = opt_op[0];
    int reg, bt, ll, exact, s;

    if (nocode_wanted || !rv_regmask || v->r != (VT_LOCAL | VT_LVAL)
        || !RV_IS(v->c.i) || (v->type.t & VT_BITFIELD) || r >= VT_CONST)
        return 0;
    bt = v->type.t & VT_BTYPE;
    if (bt != VT_BYTE && bt != VT_SHORT && bt != VT_INT && bt != VT_LLONG && bt != VT_PTR)
        return 0;
    ll = is64_type(bt);
    exact = bt == VT_INT || ll;
    if (op.sec != cur_text_section || op.e != ind || op.r != r || op.ll != ll
        || l->sec != cur_text_section || l->e != op.s || l->r != r
        || l->sv.c.i != v->c.i
        || (l->sv.type.t & (VT_BTYPE | VT_UNSIGNED)) != (v->type.t & (VT_BTYPE | VT_UNSIGNED)))
        return 0;
    switch (op.kind) {
    case OPK_ALU_IMM:
    case OPK_ALU_REG:
        if (op.opc != 0 && op.opc != 1 && op.opc != 4 && op.opc != 5 && op.opc != 6)
            return 0;
        break;
    case OPK_IMUL:
        break;
    case OPK_SHIFT_IMM:
    case OPK_SHIFT_CL:
        if (op.opc != 4 && !exact)
            return 0;
        break;
    case OPK_ROR:
        if (!exact)
            return 0;
        break;
    default:
        return 0;
    }
    if ((op.kind == OPK_ALU_REG || op.kind == OPK_IMUL) && op.src == r)
        return 0;
    if ((vtop->r & VT_VALMASK) != r || (vtop->r & VT_LVAL) || opt_reg_used(vtop, r)
        || !opt_unmarked(l->s))
        return 0;
    if (!pecc_opt(pecc_state, OPTI_INPLACE))
        return 0;
    reg = rv_reg_of(v);
    ind = l->s;
    opt_rec_clear();
    opt_op_emit(&op, reg);
    opt_mem_write(); /* x changes (OPTI_ADDR's opt_last) */
    s = ind;
    rv_load(r, v);
    opt_cp.sec = cur_text_section;
    opt_cp.s = s;
    opt_cp.e = opt_cp.end = ind;
    opt_cp.r = r;
    opt_cp.lead = 0;
    return 1;
}

/* OPTI_INPLACE, inc(): x++ and x-- (c 1 or -1) for a register variable x
   (vtop, an lvalue): its old value loaded into a register as its type, then
   add $c * size on x's register. The written condition is
   opt_inplace_store()'s for an add of an immediate, with the value the old
   one: -O0 loads x into a register (gv_dup), copies it, adds to the first
   and stores it; the copy is the expression's value. Here the load comes
   first and is the value, then the add on x's register reads x as the load
   did. A char or short: the low bits of the add, as there. A pointer: the
   pointed size a constant (no VLA, void or function), the product fitting
   32 bits as gen_opi()'s immediate does. Not for a const x (vstore()
   reports it), a _Bool (its store converts) or a bitfield. The load may be
   dropped again when the value is not used (opt_inplace_pop). */
ST_FUNC int opt_inplace_inc(int c)
{
    SValue *v = vtop;
    struct opt_oprec op;
    int bt, reg, r, s, e, align;
    int64_t d;

    if (nocode_wanted || !rv_regmask || v->r != (VT_LOCAL | VT_LVAL)
        || !RV_IS(v->c.i) || (v->type.t & (VT_BITFIELD | VT_CONSTANT)))
        return 0;
    bt = v->type.t & VT_BTYPE;
    if (bt == VT_PTR) {
        CType *pt = &v->type.ref->type;
        int pbt = pt->t & VT_BTYPE, size;
        if ((v->type.t & (VT_ARRAY | VT_VLA)) || (pt->t & VT_VLA)
            || pbt == VT_VOID || pbt == VT_FUNC)
            return 0;
        size = type_size(pt, &align);
        if (size <= 0)
            return 0;
        d = (int64_t)c * size;
    } else if (bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG) {
        d = c;
    } else {
        return 0;
    }
    if (d != (int)d)
        return 0;
    if (!pecc_opt(pecc_state, OPTI_INPLACE))
        return 0;
    /* the entries based on x's register keep the address they have
       (rv_unbase, as vstore() does before a store) */
    rv_unbase(v);
    reg = rv_reg_of(v);
    r = get_reg(RC_INT);
    s = ind;
    rv_load(r, v);
    e = ind;
    memset(&op, 0, sizeof op);
    op.kind = OPK_ALU_IMM;
    op.opc = 0; /* add */
    op.ll = is64_type(bt);
    op.c = d;
    opt_op_emit(&op, reg);
    opt_mem_write(); /* x changes (OPTI_ADDR's opt_last) */
    opt_rec_clear();
    vtop->r = r;
    vtop->r2 = VT_CONST;
    vtop->c.i = 0;
    vtop->sym = NULL;
    opt_cp.sec = cur_text_section;
    opt_cp.s = s;
    opt_cp.e = e;
    opt_cp.end = ind;
    opt_cp.r = r;
    opt_cp.lead = 1;
    return 1;
}

/* OPTI_INPLACE, vpop(): the value of an in-place update popped unused
   (x += y; as a statement, a for loop's i++): its copy into a register, the
   last code (for x++ the load before the add, which is the last code), is
   dropped. Why it keeps the meaning: the copy only writes that register,
   which no other value stack entry holds, so nothing reads it (pecc keeps
   every live register value on the value stack); the add after it (x++)
   does not read it, and moved to where the copy began it means the same
   (register and immediate operands, no relocation, and no label or
   recorded address after the copy's first byte). */
ST_FUNC void opt_inplace_pop(void)
{
    unsigned char *d;

    if (opt_cp.sec != cur_text_section || opt_cp.end != ind || nocode_wanted
        || (vtop->r & ~VT_MUSTCAST) != opt_cp.r || opt_reg_used(vtop, opt_cp.r)
        || !opt_unmarked(opt_cp.s))
        return;
    if (!pecc_opt(pecc_state, OPTI_INPLACE))
        return;
    d = cur_text_section->data;
    if (opt_cp.lead)
        memmove(d + opt_cp.s, d + opt_cp.e, opt_cp.end - opt_cp.e);
    ir_notes_cut(cur_text_section, opt_cp.s); /* (the code after it moves) */
    ind -= opt_cp.e - opt_cp.s;
    opt_rec_clear();
}

/* ------------------------------------------------------------------------- */
/* OPTI_INDEX (phase TO step 3): more of
   an element's address in the address mode, with OPTI_ADDR's VT_ADDRX and
   OPTI_REGVARS' registers. peccgen.c's index_fold() reads the index
   base[x], base[x + c] or base[x - c] from its tokens (x a variable, c an
   int constant) and pushes x and c as gexpr() would; field_index() makes
   p->a, an array member of a struct whose address is a register variable,
   pending (gen_field_pending); indir() reads such a pointer in place
   (rv_indir). Each says below why the address is the one -O0 computes.

   What the in-place uses need of the registers (peccopt.c's comment on
   OPTI_REGVARS): a register variable's register holds its value, changed
   only by the stores to it. An entry based on one (VT_ADDRX whose base or
   index is the register) is valid as long as the variable keeps its value:
   a store to the variable first gives every such entry below it on the
   value stack its address in another register (rv_unbase: from vstore(),
   and from OPTI_INPLACE's opt_inplace_inc(), which changes the register
   without vstore(); opt_inplace_store() runs inside vstore(), after it),
   so an lvalue made before the store keeps the address it had, as -O0's
   copy of the pointer keeps it. This holds for step 2's register pointer
   bases too (gen_index_addrx), so rv_unbase runs with OPTI_REGVARS alone. An int loop counter's register (peccopt.c's
   rv_for) is used as a 64-bit index: every write of an int register
   variable is a 32-bit one (rv_store's mov, which clears the upper half),
   and the counter's values are in [lo, hi] with lo >= 0, so the 64 bits are
   its value as a long, (long)x, what gen_cast_s(VT_LLONG) would make. */

/* indir() of a register variable p, a pointer (*p, p->f): the lvalue at the
   address in its register, read in place (VT_ADDRX with that base, no
   index, offset 0) instead of copied into a scratch register; the same
   address, the same one access. Not for an array or a function pointed to
   (no lvalue: their value is the address). */
ST_FUNC int rv_indir(void)
{
    CType *pt;
    int reg;

    if (!rv_regmask || nocode_wanted
        || !pecc_opt_on(pecc_state, OPTI_INDEX)
        || (vtop->type.t & VT_BTYPE) != VT_PTR || (reg = rv_reg_of(vtop)) < 0)
        return 0;
    pt = &vtop->type.ref->type;
    if ((pt->t & (VT_ARRAY | VT_VLA)) || (pt->t & VT_BTYPE) == VT_FUNC)
        return 0;
    if (!pecc_opt(pecc_state, OPTI_INDEX))
        return 0;
    vtop->r = reg | VT_ADDRX;
    vtop->r2 = VT_CONST;
    vtop->c.i = 0;
    vtop->sym = NULL;
    return 1; /* indir() makes it an lvalue */
}

/* vstore() and opt_inplace_inc(), before writing v: if v is a register
   variable, the entries below it based on its register get their addresses
   in other registers (the address before the store, as above). With
   OPTI_REGVARS, whatever else is on: gen_index_addrx() (step 2) also makes
   entries based on a register variable. Such an entry is below a store to
   the same variable only in an expression that reads and writes it
   unsequenced (p[i] = (p = q, 1)), so the code of others does not change. */
ST_FUNC void rv_unbase(SValue *v)
{
    SValue *p;
    int reg;

    if (!rv_regmask || nocode_wanted || (reg = rv_reg_of(v)) < 0)
        return;
    for (p = vstack_first(); p < v; p++)
        if ((p->r & VT_ADDRX) && ((p->r & VT_VALMASK) == reg || p->r2 == reg))
            addrx_flatten(p);
}

/* an element type the address mode takes (a scale): its size's log2, -1 if
   none */
static int opt_elem_shift(CType *pt)
{
    int bt = pt->t & VT_BTYPE, align;
    if ((pt->t & (VT_ARRAY | VT_VLA)) || bt == VT_FUNC || bt == VT_VOID)
        return -1;
    return opt_log2(type_size(pt, &align));
}

/* field_index(): vtop the lvalue of a struct at a register variable's
   address plus an offset (rv_indir, gen_field_addrx: VT_ADDRX, no index),
   its member at offset an array of elements elem, followed by '['. The
   array stays pending: vtop becomes the lvalue of its first element, at
   base + the offset (the caller sets the type), which is the array's
   address, what -O0's gaddrof() and add compute. Only with the base a
   register variable's, which no get_reg() takes, so nothing saves it while
   the index is parsed but save_regs() before a call (index_rest() then
   takes the address saved). */
ST_FUNC int gen_field_pending(int offset, CType *elem)
{
    int r = vtop->r, rb = r & VT_VALMASK;
    int64_t disp;

    if (!rv_regmask || nocode_wanted
        || (r & (VT_LVAL | VT_ADDRX | VT_SYM)) != (VT_LVAL | VT_ADDRX)
        || vtop->r2 != VT_CONST || rb >= 16 || !(rv_regmask >> rb & 1)
        || opt_elem_shift(elem) < 0)
        return 0;
    disp = vtop->c.i + (int64_t)offset;
    if (disp != (int)disp || !pecc_opt(pecc_state, OPTI_INDEX))
        return 0;
    vtop->c.i = disp;
    return 1;
}

/* the pending array b (vtop[-1]) indexed by vtop: base + index * size +
   the array's offset; the index converted to long as gen_op() converts it,
   the sum wrapping as its add does (OPTI_ADDR's reason). 0: b was saved
   (before a call in the index) or the index is not an integer: the caller
   takes -O0's way from the array's address. */
ST_FUNC int gen_index_pending(CType *elem)
{
    SValue *b = vtop - 1, *x = vtop;
    int shift = opt_elem_shift(elem), ri, align;
    int64_t disp = b->c.i;

    if (!(b->r & VT_ADDRX) || !opt_index_ok(x) || shift < 0 || nocode_wanted)
        return 0;
    if ((x->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
        /* a constant index: the displacement (value64()'s long) */
        uint64_t v = x->c.i;
        if ((x->type.t & VT_BTYPE) != VT_LLONG)
            v = (x->type.t & VT_UNSIGNED) ? (uint64_t)(uint32_t)v : (uint64_t)(int64_t)(int32_t)v;
        disp = (int64_t)((uint64_t)disp + v * (uint64_t)type_size(elem, &align));
        if (disp == (int)disp) {
            vtop--;
            vtop->c.i = disp;
            vtop->type = *elem;
            return 1;
        }
    }
    if (opt_reg_shared(x))
        return 0;
    gen_cast_s(VT_LLONG);
    ri = gv(RC_INT); /* (no get_reg() takes b's base: a register variable's) */
    vtop--;
    vtop->r = (b->r & VT_VALMASK) | VT_LVAL | addrx_bits(shift);
    vtop->r2 = ri;
    vtop->type = *elem;
    return 1;
}

/* index_fold(): vtop[-1] (vtop[-2] with op) the base, a pointer, an array
   or a pending array (pelem its element type); then x, an lvalue as
   unary() pushed it, and with op ('+' or '-') the constant c. The address
   base + x * size + c * size, in the address mode, when it is the one -O0
   computes from (x op c) as a long times size plus base:
   * x a long or unsigned long: gen_op() computes x op c in 64 bits,
     wrapping (an unsigned long wraps; a long's add is the same add), and
     so its product with size and the sum with base; the address mode
     computes base + x * size + c * size modulo 2^64 too: the same address.
   * x an int loop counter in a register variable (peccopt.c's rv_for), in
     [lo, hi], lo >= 0, with lo + c >= INT_MIN and hi + c <= INT_MAX: x op
     c does not overflow, so (long)(x op c) = (long)x + c, and the
     register is (long)x (above).
   An int that is not such a counter, an unsigned int (their 32-bit wrap
   is what -O0 computes) and other types keep -O0's code. x's register is
   read in place when it holds x as a long (a long register variable, a
   counter); else x is loaded (one read of it, as -O0's). The base is read
   in place when it is a register variable or the frame (a local array), as
   gen_index_addrx() reads it; else loaded. The same base and x again with
   nothing written since use the registers of the last (opt_last). */
ST_FUNC int gen_index_fold(CType *pelem, int op)
{
    SValue *c = op ? vtop : NULL, *x = vtop - (op != 0), *b = x - 1;
    CType *pt;
    int shift, bt, xreg = -1, rb = -1, lo, hi, vars, align;
    int64_t k = 0, disp;
    struct opt_var vb, vx;

    if (nocode_wanted || !(pt = pelem ? pelem : opt_elem_type(b))
        || (shift = opt_elem_shift(pt)) < 0 || (pelem && !(b->r & VT_ADDRX)))
        return 0;
    /* x: a variable (a local, a register variable, a global) */
    if ((x->r != (VT_LOCAL | VT_LVAL) && x->r != (VT_CONST | VT_SYM | VT_LVAL))
        || (x->type.t & (VT_VOLATILE | VT_BITFIELD)) || IS_BITINT(x->type.t))
        return 0;
    if (c) {
        if ((c->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != VT_CONST
            || (c->type.t & (VT_BTYPE | VT_UNSIGNED)) != VT_INT)
            return 0;
        k = (int)c->c.i;
        if (op == '-')
            k = -k;
    }
    if (rv_regmask && x->r == (VT_LOCAL | VT_LVAL))
        xreg = rv_reg_of(x);
    bt = x->type.t & VT_BTYPE;
    if (bt == VT_LLONG) {
        if (k == 0 && xreg < 0)
            return 0; /* nothing to fold or read in place */
    } else if (!(bt == VT_INT && !(x->type.t & VT_UNSIGNED) && xreg >= 0
                 && rv_range(xreg, &lo, &hi) && lo >= 0
                 && hi + k <= 0x7fffffff && lo + k >= -0x7fffffff - 1)) {
        return 0;
    }
    disp = k * type_size(pt, &align);
    if (pelem) {
        rb = b->r & VT_VALMASK; /* a register variable's (gen_field_pending) */
        disp += b->c.i;
    } else if ((b->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_LOCAL
               && b->c.i == (int)b->c.i) {
        rb = OPT_RBP; /* a local array */
        disp += b->c.i;
    } else if (rv_regmask && (rb = rv_reg_of(b)) >= 0) {
        /* a register variable pointer */
    } else {
        rb = -1;
    }
    if (disp != (int)disp || opt_reg_shared(b) || !pecc_opt(pecc_state, OPTI_INDEX))
        return 0;
    if (c)
        vtop--; /* c: in the displacement */
    vars = !pelem && opt_var_of(b, &vb) && opt_var_of(x, &vx);
    if (vars && (rb < 0 || xreg < 0) && opt_last_again(&vb, &vx, shift)) {
        /* the same base and x again: their registers (OPTI_ADDR's reason;
           the constant is not in them); part of this fold's decision */
        rb = opt_last.rb;
        xreg = opt_last.ri;
        vtop--;
    } else {
        if (rb < 0 && xreg < 0) {
            gen_cast_s(VT_LLONG);
            gv2(RC_INT, RC_INT);
            rb = vtop[-1].r & VT_VALMASK;
            xreg = vtop->r & VT_VALMASK;
            vtop--;
        } else if (rb < 0) {
            vtop--; /* x: in its register */
            rb = gv(RC_INT);
        } else if (xreg < 0) {
            gen_cast_s(VT_LLONG);
            xreg = gv(RC_INT);
            vtop--;
        } else {
            vtop--;
        }
        opt_last.valid = vars;
        if (vars) {
            opt_last.gen = opt_mem_gen;
            opt_last.shift = shift;
            opt_last.rb = rb;
            opt_last.ri = xreg;
            opt_last.base = vb;
            opt_last.index = vx;
        }
    }
    vtop->r = rb | VT_LVAL | addrx_bits(shift);
    vtop->r2 = xreg;
    vtop->c.i = disp;
    vtop->sym = NULL;
    vtop->type = *pt;
    return 1;
}

/* ------------------------------------------------------------------------- */
/* OPTI_NORETURN, OPTI_COLD (peccgen.c's expr_cond_noreturn): the third
   operand f(...) of c ? x : f(...), f noreturn, is generated after x's
   code but runs, at run time, instead of it, from the jump on c. What this
   file remembers of the code before describes the registers after x's
   code: forgotten for f's (opt_last: no register of a base[index] is used
   again in it; the in-place notes), and again after it (f's code may have
   noted its own). With OPTI_COLD f's code is in a section of its own: the
   marks of the function's code (opt_mark_sec, opt_mark_ind) are kept for
   it across, so code before the expression is never taken back over a
   label. */
static Section *opt_else_mark_sec;
static int opt_else_mark_ind;

ST_FUNC void opt_else_begin(int cold)
{
    opt_last.valid = 0;
    opt_rec_clear();
    if (cold) {
        opt_else_mark_sec = opt_mark_sec;
        opt_else_mark_ind = opt_mark_ind;
        /* OPTI_CHECKS: what is known after the jump on c holds again
           after f's code, which is not on that path */
        memcpy(opt_facts_kept, opt_facts, sizeof opt_facts);
        opt_nfacts_kept = opt_nfacts;
    }
}

ST_FUNC void opt_else_end(int cold)
{
    opt_last.valid = 0;
    opt_rec_clear();
    if (cold) {
        opt_mark_sec = opt_else_mark_sec;
        opt_mark_ind = opt_else_mark_ind;
        memcpy(opt_facts, opt_facts_kept, sizeof opt_facts);
        opt_nfacts = opt_nfacts_kept;
    } else
        opt_fact_label();
}

/* OPTI_CHECKS: a check made again (gcc's -ftree-fre and dominator
   optimizations, for the one shape Personal C writes): in

       x = a[r < 16 ? r : pc_oob(...)].max - a[r < 16 ? r : pc_oob(...)].min;
       if (k < x) return a[r < 16 ? r : pc_oob(...)].min;

   the second and third r < 16 are true when the code reaches them: the
   first jumped to pc_oob's call, which does not return, when it was false,
   and nothing between changed r or was a label. pecc sees each condition
   as code: gen_opi() notes a comparison of a register with a constant
   when the code before it is the load of a register variable into that
   register, adjacent (opt_cmp_note: the register variable's register, the
   type it was loaded as, the comparison's width, operator and constant).
   After the jump of c ? x : f(...) with f noreturn and f's code after the
   function (OPTI_COLD: no label on x's path), that comparison is true: a
   fact (opt_check_hold, opt_check_add). A fact is forgotten when:
   * a label is placed (gsym_addr() with a jump to resolve, gind(): case,
     goto and loop labels, the else of an if): code may come from a path
     that did not compare; an asm statement, too (peccgen.c);
   * the register is written: rv_store(), and opt_op_emit() (OPTI_INPLACE's
     operations on it); nothing else writes a register variable's register
     in the body (a call keeps rbx, r12-r15; OPTI_LEAFREGS gives others
     only where no call is made; inline asm's operands never get them);
   * f's code (OPTI_COLD) is in a section of its own and keeps none of its
     own (opt_else_begin, opt_else_end).
   Then the same comparison again, the last code, as the condition of
   another such c ? x : f(...) (opt_check_known): its load and compare are
   taken back (nothing marked after the load: no label, no recorded
   address; adjacent notes: those bytes are the load and the compare
   alone, with no side effect) and the condition is the constant 1, so
   f's call is not generated at all (peccgen.c, condition_3way()). The
   register holds the value it held at the first comparison, so the same
   comparison gives the same result. */

/* gen_opi(): the bytes from s to ind compare register r (width ll) with
   the constant c, op the comparison */
static void opt_cmp_note(int s, int r, int ll, int op, int64_t c)
{
    struct opt_ldrec *l = &opt_ld[0];
    opt_cmp.sec = NULL;
    if (nocode_wanted || l->sec != cur_text_section || l->e != s || l->r != r)
        return;
    opt_cmp.sec = cur_text_section;
    opt_cmp.s = l->s;
    opt_cmp.e = ind;
    opt_cmp.f.reg = rv_reg_of(&l->sv);
    opt_cmp.f.t = l->sv.type.t & (VT_BTYPE | VT_UNSIGNED);
    opt_cmp.f.ll = ll;
    opt_cmp.f.op = op;
    opt_cmp.f.c = c;
}

/* vtop, a comparison (VT_CMP, no jumps), is the one noted, the last code */
static int opt_cmp_last(void)
{
    return opt_cmp.sec == cur_text_section && opt_cmp.e == ind && opt_cmp.f.reg >= 0
        && vtop->r == VT_CMP && !vtop->jtrue && !vtop->jfalse
        && vtop->cmp_op == opt_cmp.f.op;
}

/* the condition of c ? x : f(...): kept, to be a fact after its jump */
ST_FUNC int opt_check_hold(void)
{
    if (!pecc_opt_on(pecc_state, OPTI_CHECKS) || !opt_cmp_last())
        return 0;
    opt_fact_held = opt_cmp.f;
    return 1;
}

ST_FUNC void opt_check_add(void)
{
    if (opt_nfacts == OPT_NFACT)
        memmove(opt_facts, opt_facts + 1, --opt_nfacts * sizeof *opt_facts);
    opt_facts[opt_nfacts++] = opt_fact_held;
}

/* the condition (vtop) known true: its code taken back, 1 */
ST_FUNC int opt_check_known(void)
{
    int i;
    struct opt_fact *f = &opt_cmp.f;

    if (nocode_wanted || !pecc_opt_on(pecc_state, OPTI_CHECKS) || !opt_cmp_last()
        || !opt_unmarked(opt_cmp.s))
        return 0;
    for (i = 0; i < opt_nfacts; i++) {
        struct opt_fact *g = &opt_facts[i];
        if (g->reg == f->reg && g->t == f->t && g->ll == f->ll && g->op == f->op
            && g->c == f->c)
            break;
    }
    if (i == opt_nfacts || !pecc_opt(pecc_state, OPTI_CHECKS))
        return 0;
    ind = opt_cmp.s;
    opt_rec_clear();
    return 1;
}

/* peccgen.c: a label or an asm statement */
ST_FUNC void opt_check_label(void)
{
    opt_fact_label();
}

/* OPTI_SHORTJMP: a loop's conditional jump back (peccgen.c's loop_rotate
   and do-while: gsym_addr(gvtst(0, 0), head)), in two bytes (jcc rel8)
   instead of six when the head is within reach. Taken back and emitted
   again only when, as for OPTI_INPLACE, nothing refers to its bytes:
   * t is the whole chain (its next is 0: one jump; a floating comparison's
     jp is a second one) and the last thing emitted (t == ind - 4): a jcc
     rel32, 0f 8x, whose displacement is the chain's link;
   * no mark beyond its first byte (opt_unmarked: no label placed after it,
     such as a comparison's other chain resolved at its end by gvtst, and
     no address recorded for -g there);
   * it has no relocation (a jump within the function), and nothing else
     holds its position: the chain is resolved here, all of it.
   The jump goes where the long one went (a - (s + 2) is its rel8, the
   same target), on the same condition (0x70 + cc is the short form of
   0f 80 + cc). Else gsym_addr(), as -O0. */
ST_FUNC void gsym_back(int t, int a)
{
    unsigned char *p;
    int s, d;

    if (t && t == ind - 4 && !nocode_wanted && a <= t - 2) {
        p = cur_text_section->data + t;
        s = t - 2;
        d = a - (s + 2);
        if (read32le(p) == 0 && p[-2] == 0x0f && p[-1] >= 0x80 && p[-1] <= 0x8f
            && d >= -128 && opt_unmarked(s) && pecc_opt(pecc_state, OPTI_SHORTJMP)) {
            int cc = p[-1] - 0x80;
            ind = s;
            g(0x70 + cc);
            g(d);
            opt_rec_clear(); /* the notes may name the bytes taken back */
            return;
        }
    }
    gsym_addr(t, a);
}
#endif /* PECC_REGVARS */
