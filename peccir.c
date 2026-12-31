/* PECC: the intermediate representation (PECC-IR.md) */
/* A function's code as SSA values over a graph of basic blocks, with block
   parameters in place of phi nodes. The target's lifter (x86_64-ir.c)
   builds it from the code pecc generated for the function, the passes
   rewrite it, the target's lowering emits it again. Nothing here knows a
   target: registers are numbered variables the lifter defines, addresses
   are a base, an index, a scale and a displacement.

   Values are numbered from 1 (0: none). Each instruction defines at most
   one value; a call's results are IR_CALLRES values after it. Integer
   values are 64 bits (IRT_I64): an operation of width w (8, 16, 32, 64)
   works on the low w bits of its operands and gives its result zero-
   extended from w bits, as a 32-bit write to a general register does on
   x86_64 and arm64. Floating values are IRT_F32 or IRT_F64.

   Built while lifting by Braun et al.'s algorithm ("Simple and Efficient
   Construction of Static Single Assignment Form", 2013): each block keeps
   the value each variable has at its end; a read in a block that does not
   define the variable asks its predecessors, through a block parameter
   where there are several; a block is sealed when all its predecessors
   are known, and parameters asked for before that are completed then. */

enum {
    IRT_VOID, IRT_I64, IRT_F32, IRT_F64,
    IRT_V,      /* IR.15: a vector of 128, 256 or 512 bits (an xmm, ymm or zmm register's) */
    IRT_K       /* x86-64-v4: a mask register's 64 bits */
};

enum {
    IR_NOP,
    IR_CONST,       /* imm, with rel: a symbol's address or offset */
    IR_UNDEF,       /* any value */
    IR_ENTRY,       /* variable imm's value when the function is entered */
    /* integer, width w */
    IR_ADD, IR_SUB, IR_MUL, IR_AND, IR_OR, IR_XOR,
    IR_SHL, IR_LSHR, IR_ASHR, IR_ROL, IR_ROR,  /* count taken mod w */
    IR_SDIV, IR_UDIV, IR_SREM, IR_UREM,        /* divisor never 0 here */
    IR_NEG, IR_NOT, IR_BSWAP, IR_POPCNT, IR_LZCNT, IR_TZCNT,
    IR_UMULH,       /* the high 64 bits of the unsigned product a * b (w 64) */
    IR_CRC32,       /* the CRC-32C a (its low 32 bits) taken on by b's low imm bits (8, 16, 32;
                       64 with w 64): 32 bits, zero above (SSE4.2's crc32) */
    IR_BZHI,        /* a with its bits from b's low 8 bits on cleared (b's low 8 bits w or more: a) */
    IR_BEXTR,       /* a's bits from b's bits 0-7 on (w or more: none), as many as b's bits 8-15
                       say (w or more: all) */
    IR_PDEP,        /* a's low bits deposited at the set bits of mask b */
    IR_PEXT,        /* the bits of a at the set bits of mask b, packed low */
    IR_PREFETCH,    /* a hint: the line at address a (imm: prefetchnta, t0, t1, t2), no result */
    IR_SEXT,        /* a's low w bits sign-extended to 64 */
    IR_ZEXT,        /* a's low w bits */
    IR_INSERT,      /* a with its low w bits replaced by b's */
    IR_ICMP,        /* cc: an IRC_ predicate on a, b (w bits): 1 or 0 */
    IR_SELECT,      /* a ? b : c (a nonzero) */
    /* floating, w 32 or 64 */
    IR_FADD, IR_FSUB, IR_FMUL, IR_FDIV, IR_FSQRT,
    IR_FCMP,        /* cc: an IRF_ predicate on a, b: 1 or 0 */
    IR_FROUND,      /* imm: the rounding mode of SSE4.1's round */
    IR_BITCAST,     /* a's bits as type t (w bits) */
    IR_SITOF,       /* integer a (w bits, signed; cc 1: unsigned) to floating, imm bits */
    IR_FTOSI,       /* floating a (w bits) to integer, truncated (cc 1: rounded; 2: to unsigned), imm bits */
    IR_FCVT,        /* floating a (w bits) to the other floating type t */
    /* memory: the address is the instruction's IRAddr */
    IR_LOAD,        /* w bits, zero-extended (integer) or type t */
    IR_STORE,       /* a's low w bits (or its floating bits) */
    IR_ADDR,        /* the address itself */
    IR_SPADJ,       /* the stack pointer moves by imm */
    IR_SPSET,       /* the stack pointer becomes a (a VLA, an over-aligned call's
                       arguments: PECC-IR.md 4); no result */
    IR_MEMCPY,      /* a: dst, b: src, c: count; imm: element size */
    IR_MEMSET,      /* a: dst, b: value, c: count; imm: element size */
    IR_CALL,        /* callee: c (a value) or the rel's symbol; args: the
                       variables' values in aux[] (the target's call) */
    IR_CALLRES,     /* imm: the call's result number k */
    IR_LINE,        /* (unused: lines are kept per instruction) */
    IR_VLOOP,       /* a vector loop (IR.7): f->vprog[imm]; aux the values it reads, its
                       results IR_CALLRES (0 the counter, 1.. the reductions) */
    IR_VOP,         /* IR.15: one VEX instruction of the code, on vectors (the target's
                       encoding in imm; a, b, c its operands, x86_64-ir.c's xv_vop) */
    IR_TRAP,        /* IR.8: the program stops here (ud2); -fopt-range-trap's check that
                       a way ir_range decided is not taken (its block ends in IRT_STOP) */
    IR_VMASK,       /* IR.15: a masked load or store of vectors (vmaskmovps/pd, vpmaskmovd/q,
                       maskmovdqu; the target's encoding in imm): a the mask, b the value
                       stored (none for a load), c the address (a value); a load's value
                       its result, w bits. Only the lanes the mask selects are read or
                       written (the others fault nowhere): no pass takes it for a load or
                       a store; every one takes it as reading and writing any memory */
    IR_OPCOUNT
};

/* integer predicates */
enum { IRC_EQ, IRC_NE, IRC_SLT, IRC_SLE, IRC_SGT, IRC_SGE,
       IRC_ULT, IRC_ULE, IRC_UGT, IRC_UGE, IRC_COUNT };
/* floating predicates: ordered (false when either is NaN) and unordered
   (true when either is NaN) */
enum { IRF_OEQ, IRF_ONE, IRF_OLT, IRF_OLE, IRF_OGT, IRF_OGE,
       IRF_UEQ, IRF_UNE, IRF_ULT, IRF_ULE, IRF_UGT, IRF_UGE,
       IRF_ORD, IRF_UNO, IRF_COUNT };

/* the kind of an address's base */
enum { IRA_NONE, IRA_VAL, IRA_FP, IRA_SP, IRA_SYM, IRA_TLS };

/* a relocation on a constant or a displacement: none when sym is 0 */
typedef struct IRRel {
    int type, sym;      /* the target's relocation type, ELF symbol */
    int64_t addend;
} IRRel;

typedef struct IRAddr {
    unsigned char kind, scale;  /* base kind (IRA_), index scale */
    int base, index;            /* values (IRA_VAL base; index or 0) */
    int64_t disp;
    IRRel rel;                  /* IRA_SYM: the symbol, pc-relative */
} IRAddr;

typedef struct IRIns {
    unsigned short op;
    unsigned short w;       /* width in bits (IR.15: 128, 256 for vectors) */
    unsigned char t;        /* result type (IRT_) */
    unsigned char cc;       /* predicate */
    unsigned char vol;      /* a memory access that must stay as it is */
    unsigned char ro;       /* IR_LOAD of read-only data at a fixed place: pure (ir_pure) */
    unsigned char conv;     /* IR_CALL: IR_CONV_PN (a preserve_none callee: its argument
                               registers, every register written), IR_CONV_TAIL (a
                               musttail jump: its block's end, IRT_STOP) */
    int dst;                /* the value defined, or 0 */
    int a, b, c;
    int k;                  /* IR_VOP, IR_VMASK: the mask register's value (IRT_K), or 0 */
    int64_t imm;
    IRRel rel;
    IRAddr m;
    int naux, *aux;         /* IR_CALL: argument values */
    int orig;               /* the lifted code's offset (lines) */
    int objlo, objhi;       /* IR_LOAD of a struct's member: its object is the
                               bytes [address + objlo, address + objhi), all
                               there (the front's ir_obj_load); objhi 0: unknown */
    int scope;              /* IR_CALL (IR.22): 1 + the scope it is made in
                               (pecc.h's ir_scope_up), 0 unknown */
} IRIns;

enum { IRT_NONE, IRT_BR, IRT_CBR, IRT_RET, IRT_STOP };
enum { IRB_NONE, IRB_DISPATCH, IRB_CHAIN, IRB_LANDING };

typedef struct IREdge {
    int to;                 /* block */
    int nargs, *args;       /* values for the target's parameters */
} IREdge;

typedef struct IRBlock {
    int start;              /* the lifted code's offset where it begins */
    int nins, ains;
    IRIns *ins;
    int nparam, aparam, *param;      /* parameter values */
    int *param_var;                  /* the variable each stands for */
    int term;                        /* IRT_ */
    int cond;                        /* IRT_CBR: the condition's value */
    int nret, *ret;                  /* IRT_RET: values the return keeps */
    IREdge succ[2];                  /* IRT_BR: succ[0]; IRT_CBR: taken, not */
    int npred, apred, *pred;
    int term_orig;
    /* a computed goto (x86_64-ir.c's xl_dispatch): IRB_DISPATCH, the block
       every indirect jump goes to, and IRB_CHAIN, the blocks after it, are
       a chain of comparisons of the target with each label's address,
       each to that label's IRB_LANDING block (lbl: the label's index,
       ir_lbls), where the label's address is; the lowering makes the
       chain one indirect jump. The passes keep the chain and the landings
       as they are */
    unsigned char ibr;
    int lbl;
    /* OPTI_IRHINT: the successor __builtin_expect made likely, + 1 (0: none) */
    int hint;
    unsigned char unlikely;          /* OPTI_IRHINT: reached only by a way a hint made unlikely (ir_hint_order) */
    /* construction */
    unsigned char sealed, filled, visiting;
    int *def;               /* each variable's value at the block's end (nvars) */
    int nincomplete, *incomplete;    /* parameters to complete at seal */
} IRBlock;

typedef struct IRValue {
    unsigned char t;        /* IRT_ */
    unsigned char kind;     /* 0 instruction, 1 block parameter */
    int block, idx;         /* where defined */
    int replaced;           /* a removed parameter: the value it became */
} IRValue;

typedef struct IRFunc {
    int nblocks, ablocks;
    IRBlock *b;
    int nvals, avals;
    IRValue *v;
    int nvars;
    unsigned char *var_t;            /* each variable's type when read */
    int entry_undef;                 /* a value: what a variable not set before has (else IR_ENTRY) */
    int fail;                        /* a reason the function stays as it was */
    unsigned char vmode;             /* IR.15: vector instructions (the xmm variables IRT_V; x86_64's lowering keeps whole registers) */
    unsigned char vzu;               /* IR.15: the code had vzeroupper (the lowering puts it before calls and returns) */
    const char *why;
    void **vprog;                    /* IR_VLOOP's programs (the target's) */
    int nvprog;
    const struct IRHeat *heat;       /* IR.9: a branch profile's counts (ir_heat_block), or NULL */
    unsigned char borrows;           /* IR.8: some borrow[] is 1 or 2 */
    unsigned char borrow[16];        /* IR.8 (OPTI_IRBORROW): per general register, the .pc pointer parameter whose entry value it is: 1 borrow, 2 borrow mut, 3 another (pecc.h's ir_pc_borrow) */
    const struct IRCallFacts *callf; /* IR.8 (OPTI_IRCALLERS): what every call of the function passes, or NULL */
} IRFunc;

/* IR.8 (OPTI_IRCALLERS): what holds of a call's arguments, the six
   general registers in the psABI's order (rdi, rsi, rdx, rcx, r8, r9) as
   the 64-bit numbers they are: k[i][j] > 0, a_i + k[i][j] <= a_j;
   lo[i] <= a_i <= hi[i]. Of a function, what holds at every call of it */
#define IR_CALL_ARGS 6
typedef struct IRCallFacts {
    unsigned char k[IR_CALL_ARGS][IR_CALL_ARGS];
    uint64_t lo[IR_CALL_ARGS], hi[IR_CALL_ARGS];
} IRCallFacts;
/* the general register argument i arrives in */
static const unsigned char ir_call_reg[IR_CALL_ARGS] = { 7, 6, 2, 1, 8, 9 };

/* IR.8 (OPTI_IRRETURNS): what holds of a function's result (rax, a
   64-bit integer) at every return: lo <= r <= hi; k[j] >= 0, r + k[j] <=
   a_j, the j-th argument register as the function was entered */
typedef struct IRRetFacts {
    uint64_t lo, hi;
    signed char k[IR_CALL_ARGS];
} IRRetFacts;
/* the target's: what the callee of call in returns, or NULL */
static const IRRetFacts *(*ir_ret_get)(IRFunc *f, IRIns *in);

/* IR.9 (PECC-IR.md 9): a branch profile's counts, kept by the
   lifted code's offsets, which every pass's instructions carry (orig) and
   which are the same with a profile and without one. The target fills it
   from the function lowered once as without a profile; the passes then
   run again and ask it how often a block ran (ir_heat_block) and how
   often a branch was mispredicted (ir_heat_branch). */
typedef struct IRHeatEdge { int from, to; uint64_t n; } IRHeatEdge;
typedef struct IRHeatJcc { int at; uint64_t runs, missed; } IRHeatJcc;
typedef struct IRHeatBlock { int first, term; uint64_t n; } IRHeatBlock;
typedef struct IRHeat {
    int lo, len;            /* the lifted code: [lo, lo + len) */
    uint64_t *at;           /* how often the block holding offset lo + o ran (the most), IR_HEAT_NONE: none there */
    uint64_t entry, top;    /* how often the function was entered; its hottest block */
    int ne, nj, nb;
    IRHeatEdge *e;          /* each edge's count: from a block's term_orig to one's */
    IRHeatJcc *j;           /* each conditional branch: by its term_orig, how often it ran and mispredicted (taken) */
    IRHeatBlock *b;         /* each block's count by its first instruction's offset and its end's (ir_heat_first) */
} IRHeat;
#define IR_HEAT_NONE ((uint64_t)-1)

static void ir_heat_free(IRHeat *h)
{
    if (!h)
        return;
    pecc_free(h->at), pecc_free(h->e), pecc_free(h->j), pecc_free(h->b), pecc_free(h);
}

/* the offset of block i's first instruction in the lifted code [lo, lo + len), or -1 */
static int ir_heat_first(IRFunc *f, int i, int lo, int len)
{
    IRBlock *b = &f->b[i];
    int j;
    for (j = 0; j < b->nins; j++)
        if (b->ins[j].op != IR_NOP && b->ins[j].orig >= lo && b->ins[j].orig < lo + len)
            return b->ins[j].orig;
    return -1;
}

/* how often offset o's code ran, IR_HEAT_NONE when the profile says nothing of it */
static uint64_t ir_heat_at(const IRHeat *h, int o)
{
    return h && o >= h->lo && o < h->lo + h->len ? h->at[o - h->lo] : IR_HEAT_NONE;
}

/* how often block i ran: the count of the block that began and ended
   where it does, when the function lowered without the heat had one (the
   same block); else the most of its instructions' and its end's (a block
   inlining or if-conversion made of several: one of them ran that often);
   IR_HEAT_NONE without a profile or when nothing of it was in one */
static uint64_t ir_heat_block(IRFunc *f, int i)
{
    const IRHeat *h = f->heat;
    IRBlock *b = &f->b[i];
    uint64_t m = IR_HEAT_NONE, x;
    int j, first, found = 0;
    if (!h)
        return IR_HEAT_NONE;
    first = ir_heat_first(f, i, h->lo, h->len);
    for (j = 0; j < h->nb; j++)
        if (h->b[j].first == first && h->b[j].term == b->term_orig && (!found || h->b[j].n > m))
            m = h->b[j].n, found = 1;
    if (found)
        return m;
    m = ir_heat_at(h, b->term_orig);
    for (j = 0; j < b->nins; j++)
        if ((x = ir_heat_at(h, b->ins[j].orig)) != IR_HEAT_NONE && (m == IR_HEAT_NONE || x > m))
            m = x;
    return m;
}

/* a profile says block i never ran, in a function that ran */
static int ir_heat_cold(IRFunc *f, int i)
{
    return f->heat && ir_heat_block(f, i) == 0;
}

/* a profile says block i runs at least as often as the function is entered */
static int ir_heat_hot(IRFunc *f, int i)
{
    uint64_t c = ir_heat_block(f, i);
    return f->heat && c != IR_HEAT_NONE && c > 0 && c >= f->heat->entry;
}

/* the conditional branch ending at term_orig at: 1 and how often it ran
   and how often it was mispredicted when taken (branch records are of
   taken branches); 0 when the profile has no such branch */
static int ir_heat_branch(IRFunc *f, int at, uint64_t *runs, uint64_t *missed)
{
    int k;
    if (!f->heat)
        return 0;
    for (k = 0; k < f->heat->nj; k++)
        if (f->heat->j[k].at == at) {
            *runs = f->heat->j[k].runs, *missed = f->heat->j[k].missed;
            return 1;
        }
    return 0;
}

#define IR_GROW(p, n, a) do { if ((n) >= (a)) { (a) = (a) ? (a) * 2 : 8; \
    (p) = pecc_realloc((p), (a) * sizeof *(p)); } } while (0)

static const char *const ir_opname[IR_OPCOUNT] = {
    "nop", "const", "undef", "entry",
    "add", "sub", "mul", "and", "or", "xor",
    "shl", "lshr", "ashr", "rol", "ror",
    "sdiv", "udiv", "srem", "urem",
    "neg", "not", "bswap", "popcnt", "lzcnt", "tzcnt", "umulh", "crc32", "bzhi", "bextr", "pdep", "pext", "prefetch",
    "sext", "zext", "insert", "icmp", "select",
    "fadd", "fsub", "fmul", "fdiv", "fsqrt", "fcmp", "fround",
    "bitcast", "sitof", "ftosi", "fcvt",
    "load", "store", "addr", "spadj", "spset", "memcpy", "memset",
    "call", "callres", "line", "vloop", "vop", "trap", "vmask",
};
static const char *const ir_icc[IRC_COUNT] = {
    "eq", "ne", "slt", "sle", "sgt", "sge", "ult", "ule", "ugt", "uge" };
static const char *const ir_fcc[IRF_COUNT] = {
    "oeq", "one", "olt", "ole", "ogt", "oge",
    "ueq", "une", "ult", "ule", "ugt", "uge", "ord", "uno" };

static void ir_fail(IRFunc *f, const char *why)
{
    if (!f->fail) {
        f->fail = 1;
        f->why = why;
    }
}

static IRFunc *ir_new(void)
{
    IRFunc *f = pecc_mallocz(sizeof *f);
    IR_GROW(f->v, f->nvals, f->avals);
    f->nvals = 1; /* value 0 is none */
    memset(&f->v[0], 0, sizeof f->v[0]);
    return f;
}

static void ir_free(IRFunc *f)
{
    int i, j;
    if (!f)
        return;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++)
            pecc_free(b->ins[j].aux);
        pecc_free(b->ins);
        pecc_free(b->param);
        pecc_free(b->param_var);
        pecc_free(b->ret);
        pecc_free(b->succ[0].args);
        pecc_free(b->succ[1].args);
        pecc_free(b->pred);
        pecc_free(b->incomplete);
        pecc_free(b->def);
    }
    pecc_free(f->b);
    pecc_free(f->v);
    pecc_free(f->var_t);
    for (i = 0; i < f->nvprog; i++)
        pecc_free(f->vprog[i]);
    pecc_free(f->vprog);
    pecc_free(f);
}

/* the construction's variables: n of them, each of type IRT_I64 until set;
   every block's values of them forgotten, every block open again (a
   second construction over the same blocks: ir_promote) */
static void ir_vars(IRFunc *f, int n)
{
    int i;
    f->nvars = n;
    f->var_t = pecc_realloc(f->var_t, n + 1);
    memset(f->var_t, IRT_I64, n + 1);
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        b->def = pecc_realloc(b->def, (n + 1) * sizeof *b->def);
        memset(b->def, 0, (n + 1) * sizeof *b->def);
        b->sealed = b->filled = 0;
        b->nincomplete = 0;
    }
}

static int ir_block(IRFunc *f, int start)
{
    IRBlock *b;
    IR_GROW(f->b, f->nblocks, f->ablocks);
    b = &f->b[f->nblocks];
    memset(b, 0, sizeof *b);
    b->start = start;
    b->def = pecc_mallocz((f->nvars + 1) * sizeof *b->def);
    return f->nblocks++;
}

static int ir_value(IRFunc *f, int t, int kind, int block, int idx)
{
    IRValue *v;
    IR_GROW(f->v, f->nvals, f->avals);
    v = &f->v[f->nvals];
    v->t = t, v->kind = kind, v->block = block, v->idx = idx, v->replaced = 0;
    return f->nvals++;
}

/* what every pass does again and again: peccfuzz looks at the time here, to
   end a pecc that does not end */
#ifndef PECC_STEP
#define PECC_STEP() ((void)0)
#endif

/* the value v stands for (a removed parameter's replacement) */
static int ir_res(IRFunc *f, int v)
{
    int r = v, nx;
    PECC_STEP();
    while (r && f->v[r].replaced) {
        PECC_STEP();
        r = f->v[r].replaced;
    }
    /* (the chain straight to its end: the next look is one step; no pass
       takes a replacement back) */
    while (v && (nx = f->v[v].replaced) && nx != r) {
        f->v[v].replaced = r;
        v = nx;
    }
    return r;
}

/* append instruction *in to block bi; its value (if t) defined */
static int ir_emit(IRFunc *f, int bi, IRIns *in)
{
    IRBlock *b = &f->b[bi];
    IR_GROW(b->ins, b->nins, b->ains);
    if (in->t != IRT_VOID)
        in->dst = ir_value(f, in->t, 0, bi, b->nins);
    else
        in->dst = 0;
    b->ins[b->nins] = *in;
    b->nins++;
    return in->dst;
}

static void ir_add_pred(IRFunc *f, int to, int from)
{
    IRBlock *b = &f->b[to];
    IR_GROW(b->pred, b->npred, b->apred);
    b->pred[b->npred++] = from;
}

/* ---- SSA construction (Braun et al.) ---- */

static int ir_read_var(IRFunc *f, int bi, int var);

static void ir_write_var(IRFunc *f, int bi, int var, int val)
{
    f->b[bi].def[var] = val;
}

/* the edge of block p that goes to block to (p's first such edge) */
static IREdge *ir_edge_to(IRFunc *f, int p, int to, int nth)
{
    IRBlock *b = &f->b[p];
    int i, n = 0;
    for (i = 0; i < 2; i++)
        if ((b->term == IRT_BR && i == 0) || b->term == IRT_CBR)
            if (b->succ[i].to == to && n++ == nth)
                return &b->succ[i];
    return NULL;
}

static int ir_new_param(IRFunc *f, int bi, int var)
{
    IRBlock *b = &f->b[bi];
    int v = ir_value(f, f->var_t[var], 1, bi, b->nparam);
    IR_GROW(b->param, b->nparam, b->aparam);
    b->param_var = pecc_realloc(b->param_var, b->aparam * sizeof *b->param_var);
    b->param[b->nparam] = v;
    b->param_var[b->nparam] = var;
    b->nparam++;
    return v;
}

/* the parameter of block bi for variable var gets its arguments: the
   variable's value at each predecessor's end, on each edge into bi */
static void ir_param_args(IRFunc *f, int bi, int k)
{
    IRBlock *b = &f->b[bi];
    int var = b->param_var[k], i, j;
    for (i = 0; i < b->npred; i++) {
        int p = b->pred[i], seen = 0;
        IREdge *e;
        /* a predecessor may reach bi twice (both edges of a CBR) */
        for (j = 0; j < i; j++)
            if (b->pred[j] == p)
                seen++;
        e = ir_edge_to(f, p, bi, seen);
        if (!e) {       /* cover: an internal check */
            ir_fail(f, "edge not found");
            return;
        }
        if (e->nargs != k) {    /* cover: an internal check */
            ir_fail(f, "edge arguments out of order");
            return;
        }
        e->args = pecc_realloc(e->args, (e->nargs + 1) * sizeof *e->args);
        e->args[e->nargs++] = ir_read_var(f, p, var);
    }
}

static int ir_read_var_rec(IRFunc *f, int bi, int var)
{
    IRBlock *b = &f->b[bi];
    int v;
    if (!b->sealed) {
        v = ir_new_param(f, bi, var);
        b->incomplete = pecc_realloc(b->incomplete, (b->nincomplete + 1) * sizeof *b->incomplete);
        b->incomplete[b->nincomplete++] = b->nparam - 1;
    } else if (b->npred == 1 && !b->visiting) {
        /* (visiting: a cycle of single predecessors, code nothing enters,
           gets a parameter below, which ends the search) */
        b->visiting = 1;
        v = ir_read_var(f, b->pred[0], var);
        f->b[bi].visiting = 0;
        b = &f->b[bi];
    } else if (b->npred == 0 && f->entry_undef) {
        /* (a variable of memory: nothing before it was set) */
        v = f->entry_undef;
    } else if (b->npred == 0) {
        /* the entry block: the value it was entered with */
        IRIns in = { 0 };
        in.op = IR_ENTRY, in.t = f->var_t[var], in.imm = var, in.orig = b->start;
        /* entries go first, before anything the block computes */
        IR_GROW(b->ins, b->nins, b->ains);
        memmove(b->ins + 1, b->ins, b->nins * sizeof *b->ins);
        b->nins++;
        in.dst = ir_value(f, in.t, 0, bi, 0);
        b->ins[0] = in;
        for (int i = 1; i < b->nins; i++)
            if (b->ins[i].dst)
                f->v[b->ins[i].dst].idx = i;
        v = in.dst;
    } else {
        /* a parameter first, so a loop reaching back here finds it */
        v = ir_new_param(f, bi, var);
        ir_write_var(f, bi, var, v);
        ir_param_args(f, bi, b->nparam - 1);
    }
    /* (a block's own later write replaces this: def holds its end) */
    if (!b->def[var])
        ir_write_var(f, bi, var, v);
    return v;
}

/* variable var's value at the point reached in block bi (its end while it
   is being filled: the lifter writes as it goes) */
static int ir_read_var(IRFunc *f, int bi, int var)
{
    int v = f->b[bi].def[var];
    if (v)
        return ir_res(f, v);
    return ir_read_var_rec(f, bi, var);
}

/* all predecessors of bi are known: its open parameters get their
   arguments */
static void ir_seal(IRFunc *f, int bi)
{
    IRBlock *b = &f->b[bi];
    int i;
    for (i = 0; i < b->nincomplete; i++)
        ir_param_args(f, bi, b->incomplete[i]);
    b->nincomplete = 0;
    b->sealed = 1;
}

/* ---- frame memory into values (IR.2) ---- */

typedef struct IRPiece {
    int off, w;         /* bytes from the frame pointer, bytes (the widest access) */
    int bad;
    int st, ld;         /* the narrowest store, the widest load (0: none) */
    int fp;             /* a floating access */
    int mixed;          /* accesses of more than one width */
    int fst, ist;       /* a floating store, an integer one */
    int fvar;           /* a floating variable (every store floating) */
    int vec, nvec;      /* IR.15: a vector access; one that is not */
    int split;          /* IR.24: 1 + its cluster's number: a piece of accesses cut at
                           each other's edges (ir_split_pieces) */
    int disj;           /* IR.24: ... or one shape of accesses (offset and width) of a
                           cluster whose shapes never read each other's bytes */
} IRPiece;

/* IR.24: a frame access in the order of the code (ir_split_disjoint) */
typedef struct IRAcc {
    int blk, ld, off, w;
} IRAcc;

/* IR.24 (-fopt-irsplit): ir_promote cuts overlapping accesses into pieces */
static int ir_split_on;

/* IR.8 (-fopt-irinduct): ir_range's loop facts by induction */
static int ir_induct_on;

static int ir_cmp_piece(const void *a, const void *b)
{
    const IRPiece *x = a, *y = b;
    return x->off != y->off ? (x->off < y->off ? -1 : 1) : x->w - y->w;
}

/* the piece of the frame access [off, off + w), or -1 */
static int ir_piece_of(IRPiece *p, int n, int off, int w)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (p[m].off == off && w <= p[m].w)
            return p[m].bad ? -1 : m;
        if (p[m].off < off)
            lo = m + 1;
        else
            hi = m - 1;
    }
    return -1;
}

static int ir_in(int x, int lo, int hi)
{
    return x >= lo && x < hi;
}

/* IR.24: the frame accesses (p[0..np), one an access, sorted by offset and
   width) with each cluster of accesses that overlap one another, which
   ir_promote would keep in memory (more than one offset, or at one offset
   widths that differ with a floating access or a load wider than a store:
   a small struct built field by field and read whole, a struct passed in
   registers stored whole and read by fields, a float stored as 8 bytes
   from xmm and read as 4), cut at every access's start and end: each cut
   a piece of its own (split), which each access the cluster holds covers
   whole or not at all. A cluster is cut only when it lies below the frame
   pointer, has no vector access, every access lies in one region, it is
   at most 64 bytes and 16 pieces, and each piece is 1, 2, 4 or 8 bytes.
   ir_promote then makes each piece a variable, a wider access the pieces
   it covers: a load their bits joined, little-endian (a piece nothing
   stores is undefined: zero), a store each piece its bytes of the value.
   That is what memory does with those bytes, as nothing else reaches them
   (ir_promote's conditions, checked for the pieces after this). A piece's
   fp/fst/ist from every access covering it: fst for a floating store over
   it, ist an integer one. The number of entries in *pp after it */
/* IR.24: whether the accesses to [lo, hi) of the frame (acc, in the code's
   order, block by block) of shapes cls (offset, width; ncls of them) never
   read each other's bytes: on every way to a load, each of its bytes was
   last written by a store of the load's own shape, or by none. Then each
   shape is a variable of its own, as if the bytes were its alone (objects
   of scopes that share frame bytes, OPTI_STACKSHARE: a pointer of one, two
   ints of the next). By bytes, to a fixed point over the blocks: a byte
   holds the shape that last wrote it, none (UNDEF), several (MIXED) or not
   yet known (TOP, a block not reached yet) */
#define IRD_TOP (-2)
#define IRD_UNDEF (-1)
#define IRD_MIXED 100
static int ir_split_meet(int a, int b)
{
    if (a == IRD_TOP || a == IRD_UNDEF)
        return b == IRD_TOP ? a : b;
    if (b == IRD_TOP || b == IRD_UNDEF || a == b)
        return a;
    return IRD_MIXED;
}

static int ir_split_disjoint(IRFunc *f, IRAcc *acc, int nacc, int lo, int hi, const int *cls, int ncls)
{
    int nb = f->nblocks, span = hi - lo, i, j, k, x, changed, ok = 1, rounds = 0;
    signed char *in = pecc_malloc(nb * span), *out = pecc_malloc(nb * span), *cur = pecc_malloc(span);
    int *first = pecc_malloc((nb + 1) * sizeof *first);
    memset(in, IRD_TOP, nb * span);
    memset(out, IRD_TOP, nb * span);
    /* (acc is in block order: each block's accesses from first[b]) */
    for (i = 0, k = 0; i <= nb; i++) {
        while (k < nacc && acc[k].blk < i)
            k++;
        first[i] = k;
    }
    do {
        changed = 0;
        for (i = 0; i < nb; i++) {
            IRBlock *b = &f->b[i];
            if (b->npred == 0)
                memset(cur, IRD_UNDEF, span);
            else {
                memset(cur, IRD_TOP, span);
                for (j = 0; j < b->npred; j++)
                    for (x = 0; x < span; x++)
                        cur[x] = (signed char)ir_split_meet(cur[x], out[b->pred[j] * span + x]);
            }
            memcpy(in + i * span, cur, span);
            for (k = first[i]; k < first[i + 1]; k++) {
                IRAcc *a = &acc[k];
                int c;
                if (a->ld || a->off + a->w <= lo || a->off >= hi)
                    continue;
                for (c = 0; c < ncls && !(cls[2 * c] == a->off && cls[2 * c + 1] == a->w); c++)
                    ;
                for (x = a->off; x < a->off + a->w; x++)
                    cur[x - lo] = (signed char)c;
            }
            if (memcmp(cur, out + i * span, span)) {
                memcpy(out + i * span, cur, span);
                changed = 1;
            }
        }
    } while (changed && ++rounds < 4 * nb + 8);
    if (changed)
        ok = 0;
    /* each load: its bytes its own shape's or nobody's */
    for (i = 0; i < nb && ok; i++) {
        memcpy(cur, in + i * span, span);
        for (k = first[i]; k < first[i + 1] && ok; k++) {
            IRAcc *a = &acc[k];
            int c;
            if (a->off + a->w <= lo || a->off >= hi)
                continue;
            for (c = 0; c < ncls && !(cls[2 * c] == a->off && cls[2 * c + 1] == a->w); c++)
                ;
            for (x = a->off; x < a->off + a->w; x++)
                if (a->ld && cur[x - lo] != c && cur[x - lo] != IRD_UNDEF && cur[x - lo] != IRD_TOP)
                    ok = 0;
                else if (!a->ld)
                    cur[x - lo] = (signed char)c;
        }
    }
    pecc_free(in), pecc_free(out), pecc_free(cur), pecc_free(first);
    return ok;
}

static int ir_split_pieces(IRFunc *f, IRPiece **pp, int np, int *ap, struct ir_region *reg, int nreg,
                           IRAcc *acc, int nacc)
{
    IRPiece *p = *pp, *out = NULL;
    int nout = 0, aout = 0, i, j, k, c1, grp = 0;
    for (i = 0; i < np; i = c1) {
        int lo = p[i].off, hi = p[i].off + p[i].w, need = 0, ok = 1, ncut = 0;
        int cut[34];
        for (c1 = i + 1; c1 < np && p[c1].off < hi; c1++)
            if (p[c1].off + p[c1].w > hi)
                hi = p[c1].off + p[c1].w;
        /* (what ir_promote's merging would refuse) */
        if (p[c1 - 1].off != lo)
            need = 1;
        else {
            int mixed = 0, fp = 0, st = 0, ld = 0;
            for (j = i; j < c1; j++) {
                mixed |= p[j].w != p[i].w;
                fp |= p[j].fp;
                if (p[j].st && (!st || p[j].st < st))
                    st = p[j].st;
                if (p[j].ld > ld)
                    ld = p[j].ld;
            }
            need = mixed && (fp || (st && st < ld));
        }
        if (!need || hi > 0 || hi - lo > 64)
            ok = 0;
        for (j = i; j < c1 && ok; j++) {
            int in_one = 0;
            if (p[j].vec)
                ok = 0;
            for (k = 0; k < nreg && !in_one; k++)
                in_one = p[j].off >= reg[k].lo && p[j].off + p[j].w <= reg[k].hi;
            if (!in_one)
                ok = 0;
        }
        if (ok) {
            /* the shapes never reading each other's bytes: each its own */
            int cls[32], ncls = 0, c;
            for (j = i; j < c1 && ncls <= 16; j++) {
                for (c = 0; c < ncls && !(cls[2 * c] == p[j].off && cls[2 * c + 1] == p[j].w); c++)
                    ;
                if (c == ncls && ncls < 16)
                    cls[2 * ncls] = p[j].off, cls[2 * ncls + 1] = p[j].w, ncls++;
                else if (c == ncls)
                    ncls = 17;
            }
            if (ncls <= 16 && ir_split_disjoint(f, acc, nacc, lo, hi, cls, ncls)) {
                grp++;
                for (c = 0; c < ncls; c++) {
                    IRPiece *s;
                    IR_GROW(out, nout, aout);
                    s = &out[nout++];
                    memset(s, 0, sizeof *s);
                    s->off = cls[2 * c], s->w = cls[2 * c + 1], s->split = grp, s->disj = 1;
                    s->nvec = 1;
                    for (j = i; j < c1; j++) {
                        if (p[j].off != s->off || p[j].w != s->w)
                            continue;
                        if (p[j].ld > s->ld)
                            s->ld = p[j].ld;
                        if (p[j].st && (!s->st || p[j].st < s->st))
                            s->st = p[j].st;
                        s->fp |= p[j].fp, s->fst |= p[j].fst, s->ist |= p[j].ist;
                    }
                }
                continue;
            }
        }
        /* the cuts: every access's start and end, in order */
        for (j = i; j < c1 && ok; j++) {
            int e[2] = { p[j].off, p[j].off + p[j].w }, x, y;
            for (x = 0; x < 2 && ok; x++) {
                for (y = 0; y < ncut && cut[y] < e[x]; y++)
                    ;
                if (y < ncut && cut[y] == e[x])
                    continue;
                if (ncut == 17) {
                    ok = 0;
                    break;
                }
                memmove(cut + y + 1, cut + y, (ncut - y) * sizeof *cut);
                cut[y] = e[x], ncut++;
            }
        }
        /* (a piece of 3, 5, 6 or 7 bytes cut again into 4, 2, 1 from its
           start: every access still covers whole pieces) */
        for (k = 0; k + 1 < ncut && ok; k++) {
            int w = cut[k + 1] - cut[k];
            if (w != 1 && w != 2 && w != 4 && w != 8) {
                int q = w > 8 ? 8 : w >= 4 ? 4 : 2;
                if (ncut >= 17) {
                    ok = 0;
                    break;
                }
                memmove(cut + k + 2, cut + k + 1, (ncut - k - 1) * sizeof *cut);
                cut[k + 1] = cut[k] + q, ncut++;
            }
        }
        if (!ok) {
            for (j = i; j < c1; j++) {
                IR_GROW(out, nout, aout);
                out[nout++] = p[j];
            }
            continue;
        }
        grp++;
        for (k = 0; k + 1 < ncut; k++) {
            IRPiece *s;
            IR_GROW(out, nout, aout);
            s = &out[nout++];
            memset(s, 0, sizeof *s);
            s->off = cut[k], s->w = cut[k + 1] - cut[k], s->split = grp;
            s->nvec = 1;
            for (j = i; j < c1; j++) {
                if (p[j].off > s->off || p[j].off + p[j].w < s->off + s->w)
                    continue;
                if (p[j].ld && p[j].ld > s->ld)
                    s->ld = p[j].ld;
                if (p[j].st && (!s->st || p[j].st < s->st))
                    s->st = p[j].st;
                s->fp |= p[j].fp, s->fst |= p[j].fst, s->ist |= p[j].ist;
            }
        }
    }
    pecc_free(p);
    *pp = out, *ap = aout;
    return nout;
}

/* IR.24: the run of split pieces an access [off, off + w) covers whole:
   its first, *cnt of them; -1 when there is none */
static int ir_split_run(IRPiece *p, int n, int off, int w, int *cnt)
{
    int lo = 0, hi = n - 1, m = -1, k, sum = 0;
    while (lo <= hi) {
        int x = (lo + hi) / 2;
        if (p[x].off == off) {
            m = x;
            break;
        }
        if (p[x].off < off)
            lo = x + 1;
        else
            hi = x - 1;
    }
    if (m < 0 || !p[m].split || p[m].disj || p[m].bad)
        return -1;
    for (k = m; sum < w; k++) {
        if (k >= n || p[k].split != p[m].split || p[k].bad || p[k].off != off + sum)
            return -1;
        sum += p[k].w;
    }
    if (sum != w)
        return -1;
    *cnt = k - m;
    return m;
}

/* IR.24: the shape piece (disj) of exactly [off, off + w) made a variable,
   or -1 */
static int ir_piece_disj(IRPiece *p, int n, int off, int w)
{
    int lo = 0, hi = n - 1, m = -1, k;
    while (lo <= hi) {
        int x = (lo + hi) / 2;
        if (p[x].off == off) {
            m = x;
            break;
        }
        if (p[x].off < off)
            lo = x + 1;
        else
            hi = x - 1;
    }
    if (m < 0)
        return -1;
    while (m > 0 && p[m - 1].off == off)
        m--;
    for (k = m; k < n && p[k].off == off; k++)
        if (p[k].disj && p[k].w == w)
            return p[k].bad ? -1 : k;
    return -1;
}

/* IR.24: whether the access [off, off + w) touches a split piece made a
   variable (then it must be one ir_split_run finds) */
static int ir_split_touch(IRPiece *p, int n, int off, int w)
{
    int k;
    for (k = 0; k < n; k++)
        if (p[k].split && !p[k].bad && p[k].off < off + w && off < p[k].off + p[k].w)
            return 1;
    return 0;
}

static int ir_zbits(IRFunc *f, int v);
static int ir_constv(IRFunc *f, int v, int64_t *c);
static IRIns *ir_def(IRFunc *f, int v);

/* IR.24: whether integer value a has no bit set in [s, s + w): it is zero
   from bit s up, it is shifted left by s + w or more, or it is the or of
   two such */
static int ir_nobits(IRFunc *f, int a, int s, int w, int depth)
{
    IRIns *d;
    int64_t k;
    a = ir_res(f, a);
    if (ir_zbits(f, a) <= s)
        return 1;
    if (depth > 8 || !(d = ir_def(f, a)) || d->t != IRT_I64 || d->w != 64)
        return 0;
    if (d->op == IR_SHL && ir_constv(f, d->b, &k) && k >= s + w && k < 64)
        return 1;
    return d->op == IR_OR && ir_nobits(f, d->a, s, w, depth + 1) && ir_nobits(f, d->b, s, w, depth + 1);
}

/* IR.24: a value already made that is bits [s, s + w) of integer value a,
   zero from bit w up: a itself when s is 0 and a is zero from bit w up;
   in an or, the side that holds those bits where the other has none; in a
   shift left by k <= s, its operand's bits [s - k, s - k + w) (s + w is at
   most 64). 0: none found (the pieces of a struct built by
   ir_promote's load and taken apart again by its store) */
static int ir_bits_part(IRFunc *f, int a, int s, int w, int depth)
{
    IRIns *d;
    int64_t k;
    a = ir_res(f, a);
    if (!s && ir_zbits(f, a) <= w)
        return a;
    if (depth > 8 || !(d = ir_def(f, a)) || d->t != IRT_I64)
        return 0;
    if (d->op == IR_ZEXT && d->w >= s + w && d->a)
        return ir_bits_part(f, d->a, s, w, depth + 1);
    if (d->w != 64)
        return 0;
    if (d->op == IR_OR) {
        if (ir_nobits(f, d->b, s, w, 0))
            return ir_bits_part(f, d->a, s, w, depth + 1);
        if (ir_nobits(f, d->a, s, w, 0))
            return ir_bits_part(f, d->b, s, w, depth + 1);
        return 0;
    }
    if (d->op == IR_SHL && ir_constv(f, d->b, &k) && k >= 0 && k <= s)
        return ir_bits_part(f, d->a, s - (int)k, w, depth + 1);
    return 0;
}

/* a value whose low w bits are v's: v, or past what leaves them as they are:
   extensions from w bits or more (a cast, a load of what a store made) and
   the front's (u32)x, x << 32 >> 32 */
static int ir_part_cut(IRFunc *f, int v, int w)
{
    IRIns *d, *e;
    int64_t c, k;
    for (;;) {
        v = ir_res(f, v);
        if (!(d = ir_def(f, v)) || d->t != IRT_I64 || !d->a)
            return v;
        if ((d->op == IR_ZEXT || d->op == IR_SEXT) && d->w >= w)
            v = d->a;
        else if (d->op == IR_LSHR && d->w == 64 && ir_constv(f, d->b, &c) && c > 0 && c + w <= 64
                 && (e = ir_def(f, ir_res(f, d->a))) && e->op == IR_SHL && e->w == 64 && ir_constv(f, e->b, &k) && k == c)
            v = e->a;
        else
            return v;
    }
}

/* IR.24: the integer value y whose bits [*s, *s + w) are x's low w bits: x
   itself, or what it is shifted right from by a constant; 0 when x is a
   constant or undefined */
static int ir_part_src(IRFunc *f, int x, int w, int *s)
{
    IRIns *d;
    int64_t c;
    x = ir_part_cut(f, x, w);
    *s = 0;
    if (!(d = ir_def(f, x)) || d->t != IRT_I64 || d->op == IR_CONST || d->op == IR_UNDEF)
        return 0;
    if (d->op == IR_LSHR && d->w == 64 && ir_constv(f, d->b, &c) && c > 0 && c + w <= 64) {
        *s = (int)c;
        return ir_part_cut(f, d->a, 64);
    }
    return x;
}

static int ir_before(IRFunc *f, int bi, int *at, int op, int w, int a, int b, int64_t imm, int orig);
/* an operation of type t put before index *at of block bi, *at moved past it */
static int ir_before_t(IRFunc *f, int bi, int *at, int op, int t, int w, int a, int b, int64_t imm, int orig);

static IRIns *ir_def(IRFunc *f, int v);
static void ir_alias(IRFunc *f, IRIns *in, int x);

/* whether value v is not negative as 64 bits: a constant that is not, an
   integer operation of fewer than 64 bits (the IR zero-extends its
   result; a sign extension is 64 bits), or the sign extension from k bits
   of what is zero from bit k - 1 up (IR.22: an int index masked, i & 63,
   or a char made unsigned) */
static int ir_zbits(IRFunc *f, int v);
static int ir_constv(IRFunc *f, int v, int64_t *c);
static int ir_nonneg(IRFunc *f, int v)
{
    IRIns *d = v ? ir_def(f, ir_res(f, v)) : NULL;
    if (!d)
        return 0;
    if (d->op == IR_CONST)
        return !d->rel.sym && d->imm >= 0;
    if (d->op == IR_SEXT && d->t == IRT_I64 && d->w > 1 && d->w < 64 && d->a) {
        IRIns *e = ir_def(f, ir_res(f, d->a));
        int64_t c;
        if (ir_zbits(f, d->a) < d->w)
            return 1;
        return e && e->op == IR_AND && e->t == IRT_I64
               && ((ir_constv(f, e->b, &c) && c >= 0 && c < (int64_t)1 << (d->w - 1))
                   || (ir_constv(f, e->a, &c) && c >= 0 && c < (int64_t)1 << (d->w - 1)));
    }
    if (d->op == IR_SEXT || d->op == IR_CALL || d->op == IR_CALLRES || d->op == IR_ENTRY
        || d->op == IR_UNDEF || d->op == IR_ADDR || d->op == IR_FTOSI || d->op == IR_INSERT
        || d->t != IRT_I64)
        return 0;
    return d->w > 0 && d->w < 64;
}

/* Frame memory the program reaches only by name becomes values. The
   condition: an access [fp + off, w bytes) with off < 0 is made a variable
   of its own when
   - every frame access the function makes lies in a region the front gave
     an object (regions: ir_frame_note; an object lies in one region);
   - when one has an index (an array's element: its displacement need not
     lie in the array), it lies in no region but a scalar's
     (ir_frame_scalar: no array, struct or vector there), and not in the
     region that access's displacement lies in, whatever it is (a scalar
     indexed as an array of one, its address passed to a function
     inlined);
   - no region that holds a byte of it has its address taken (IR_ADDR of
     the frame pointer in it or at its end): then nothing but this code's
     own accesses reaches its bytes;
   - every other access that touches its bytes is at the same off, and of
     the same w unless all are integer and no load is wider than a store;
   - none of its bytes is in a keep range (the front's volatile objects).
   Each load of it is then the variable's value (zero-extended from w
   bytes, or the bits in a floating container), each store sets it.
   dead(off, w) is told each piece made a value (DWARF loses its location).
   The number of pieces made values. */
static int ir_promote(IRFunc *f, struct ir_region *reg, int nreg, struct ir_region *keep, int nkeep,
                      void (*dead)(int off, int w))
{
    IRPiece *p = NULL;
    int np = 0, ap = 0, i, j, k, n = 0, nesc = 0, aesc = 0, *esc = NULL, *order, nown = 0, aown = 0;
    char *own = NULL;   /* own[j]: esc[j] is an object's own address (the front's ir_lstart_note) */
    struct ir_region *vk = NULL;
    int nvk = 0, avk = 0;
    int ok = 1, indexed = 0, nacc = 0, aacc = 0;
    IRAcc *acc = NULL;   /* (IR.24: the frame accesses in order) */

    /* the accesses and the escapes */
    for (i = 0; i < f->nblocks && ok; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins && ok; j++) {
            IRIns *in = &b->ins[j];
            if (in->op != IR_LOAD && in->op != IR_STORE && in->op != IR_ADDR)
                continue;
            if (in->m.kind != IRA_FP)
                continue;
            if (in->m.index) {
                /* an array's element. Its index not negative and its
                   displacement in a region: C keeps it in that object,
                   which stays (as an escape); else every region but a
                   scalar's stays */
                int in_one = 0;
                for (k = 0; k < nreg; k++)
                    if (ir_in((int)in->m.disp, reg[k].lo, reg[k].hi))
                        in_one = 1;
                /* (the region its displacement lies in stays whatever the
                   index: a scalar too, an array of one once its address
                   was passed to a function inlined, which indexes it) */
                if (in_one) {
                    IR_GROW(esc, nesc, aesc);
                    esc[nesc++] = (int)in->m.disp;
                }
                if (!(in_one && in->m.disp < 0 && ir_nonneg(f, in->m.index)))
                    indexed = 1;
                continue;
            }
            if (in->op == IR_ADDR) {
                /* (the objects at that address: those it lies in, and
                   one it is the end of unless it is the address of the
                   object that begins there, the front says: C reaches
                   no byte before an object through its address) */
                while (nown < nesc) {
                    IR_GROW(own, nown, aown);
                    own[nown++] = 0;
                }
                IR_GROW(own, nown, aown);
                own[nown++] = !in->m.index && in->m.disp < 0 && in->objlo == in->m.disp && in->objhi == in->m.disp;
                IR_GROW(esc, nesc, aesc);
                esc[nesc++] = (int)in->m.disp;
                continue;
            }
            if (in->vol) {
                /* a volatile access (or one the front made inside one):
                   its bytes stay memory, for every access */
                IR_GROW(vk, nvk, avk);
                vk[nvk].lo = (int)in->m.disp, vk[nvk].hi = (int)in->m.disp + in->w / 8;
                nvk++;
            }
            IR_GROW(acc, nacc, aacc);
            acc[nacc].blk = i, acc[nacc].ld = in->op == IR_LOAD, acc[nacc].off = (int)in->m.disp, acc[nacc].w = in->w / 8;
            nacc++;
            IR_GROW(p, np, ap);
            memset(&p[np], 0, sizeof p[np]);
            p[np].off = (int)in->m.disp, p[np].w = in->w / 8;
            if (in->op == IR_LOAD)
                p[np].ld = in->w / 8, p[np].fp = in->t == IRT_F64;
            else
                p[np].st = in->w / 8, p[np].fp = in->a && f->v[ir_res(f, in->a)].t == IRT_F64,
                p[np].fst = p[np].fp, p[np].ist = !p[np].fp;
            if ((in->op == IR_LOAD && in->t == IRT_V) || (in->op == IR_STORE && in->a && f->v[ir_res(f, in->a)].t == IRT_V))
                p[np].vec = 1, p[np].fp = 0, p[np].fst = p[np].ist = 0;
            else
                p[np].nvec = 1;
            np++;
        }
    }
    if (!ok || np == 0)
        goto out;
    /* one piece for the accesses at one offset. Of more than one width
       (a parameter stored whole, read as int) only when all are integer
       and no load is wider than any store: each load is then the low bytes
       of the value the last store gave (little-endian) */
    if (np)
        qsort(p, np, sizeof *p, ir_cmp_piece);
    /* (IR.24: overlapping accesses cut into pieces where that alone kept
       them in memory; a split piece has an offset no other entry has) */
    if (ir_split_on && np)
        np = ir_split_pieces(f, &p, np, &ap, reg, nreg, acc, nacc);
    for (i = 0, n = 0; i < np; i++)
        if (n == 0 || p[n - 1].off != p[i].off || p[i].disj)
            p[n++] = p[i];
        else {
            IRPiece *q = &p[n - 1];
            if (q->w != p[i].w)
                q->mixed = 1;
            if (p[i].w > q->w)
                q->w = p[i].w;
            if (p[i].st && (!q->st || p[i].st < q->st))
                q->st = p[i].st;
            if (p[i].ld > q->ld)
                q->ld = p[i].ld;
            q->fp |= p[i].fp;
            q->fst |= p[i].fst, q->ist |= p[i].ist;
            q->vec |= p[i].vec, q->nvec |= p[i].nvec;
        }
    np = n;
    for (i = 0; i < np; i++)
        if (p[i].mixed && (p[i].fp || (p[i].st && p[i].st < p[i].ld)))
            p[i].bad = 1;
    /* IR.15: a vector piece only when every access is the whole vector */
    for (i = 0; i < np; i++)
        if (p[i].vec && (p[i].nvec || p[i].mixed))
            p[i].bad = 1;
    /* every access below the frame pointer in a region; an escape below it
       in or at the end of one */
    for (i = 0; i < np; i++) {
        int in_one = 0;
        if (p[i].off >= 0) {
            p[i].bad = 1; /* the caller's: arguments, the return address */
            continue;
        }
        for (k = 0; k < nreg; k++)
            if (p[i].off >= reg[k].lo && p[i].off + p[i].w <= reg[k].hi)
                in_one = 1;
        if (!in_one) {
            ok = 0;
            goto out;
        }
    }
    for (j = 0; j < nesc; j++) {
        int in_one = esc[j] >= 0;
        for (k = 0; k < nreg; k++)
            if (ir_in(esc[j], reg[k].lo, reg[k].hi) || esc[j] == reg[k].hi)
                in_one = 1;
        if (!in_one) {
            ok = 0;
            goto out;
        }
    }
    /* overlapping pieces: none of them */
    {
        int end = 0, first = 0;
        for (i = 0; i < np; i++) {
            if (p[i].disj)
                continue; /* (IR.24: its cluster's shapes overlap one another only) */
            if (i > 0 && p[i].off < end) {
                for (k = first; k <= i; k++)
                    p[k].bad = 1;
            } else
                first = i;
            if (i == 0 || p[i].off + p[i].w > end)
                end = p[i].off + p[i].w;
        }
    }
    /* escaped regions, kept ranges */
    for (i = 0; i < np; i++) {
        int lo = p[i].off, hi = p[i].off + p[i].w;
        if (p[i].bad)
            continue;
        for (k = 0; k < nreg && !p[i].bad; k++) {
            if (hi <= reg[k].lo || lo >= reg[k].hi)
                continue;
            for (j = 0; j < nesc; j++)
                if (ir_in(esc[j], reg[k].lo, reg[k].hi) || (esc[j] == reg[k].hi && !(j < nown && own[j]))) {
                    p[i].bad = 1;
                    break;
                }
        }
        for (k = 0; k < nreg && indexed && !p[i].bad; k++)
            if (!(hi <= reg[k].lo || lo >= reg[k].hi) && !reg[k].scalar)
                p[i].bad = 1;
        for (k = 0; k < nkeep && !p[i].bad; k++)
            if (!(hi <= keep[k].lo || lo >= keep[k].hi))
                p[i].bad = 1;
        for (k = 0; k < nvk && !p[i].bad; k++)
            if (!(hi <= vk[k].lo || lo >= vk[k].hi))
                p[i].bad = 1;
    }
    /* IR.24: a cluster's pieces are values all or none (an access covers
       several; they are consecutive entries) */
    for (i = 0; i < np; i = j) {
        int bad = 0;
        for (j = i; j < np && p[j].split && p[j].split == p[i].split; j++)
            bad |= p[j].bad;
        if (j == i) {
            j = i + 1;
            continue;
        }
        for (k = i; k < j; k++)
            p[k].bad = bad;
    }
    for (i = 0, n = 0; i < np; i++)
        n += !p[i].bad;
    if (n == 0)
        goto out;

    /* a second construction: the pieces are its variables (floating where
       every store is of a floating value, of one width; a split piece of 4
       or 8 bytes) */
    ir_vars(f, np);
    for (i = 0; i < np; i++)
        if ((p[i].fvar = p[i].fst && !p[i].ist && !p[i].mixed && (!p[i].split || p[i].w == 4 || p[i].w == 8)))
            f->var_t[i] = IRT_F64;
        else if (p[i].vec)
            f->var_t[i] = IRT_V;
    {
        /* what a piece holds before anything sets it: anything */
        IRBlock *b0 = &f->b[0];
        IRIns u = { 0 };
        u.op = IR_UNDEF, u.t = IRT_I64, u.orig = b0->start;
        IR_GROW(b0->ins, b0->nins, b0->ains);
        memmove(b0->ins + 1, b0->ins, b0->nins * sizeof *b0->ins);
        b0->nins++;
        u.dst = ir_value(f, IRT_I64, 0, 0, 0);
        b0->ins[0] = u;
        for (j = 1; j < b0->nins; j++)
            if (b0->ins[j].dst)
                f->v[b0->ins[j].dst].idx = j;
        f->entry_undef = u.dst;
    }
    order = pecc_mallocz(f->nblocks * sizeof *order);
    for (i = 0; i < f->nblocks && !f->fail; i++) {
        IRBlock *b = &f->b[i];
        if (order[i] == b->npred)
            ir_seal(f, i);
        for (j = 0; j < b->nins && !f->fail; j++) {
            IRIns *in = &b->ins[j];
            int pc;
            if ((in->op != IR_LOAD && in->op != IR_STORE) || in->m.kind != IRA_FP || in->vol
                || in->m.index)
                continue;
            pc = ir_piece_of(p, np, (int)in->m.disp, in->w / 8);
            if (pc >= 0 && (p[pc].split || p[pc].disj) && p[pc].w != in->w / 8)
                pc = -1;
            {
                /* (IR.24: one shape of a cluster of shapes: exactly it) */
                int pd = ir_piece_disj(p, np, (int)in->m.disp, in->w / 8);
                if (pd >= 0)
                    pc = pd;
            }
            if (pc < 0 && ir_split_on) {
                /* IR.24: an access over several split pieces */
                int cnt = 0, off = (int)in->m.disp, wb = in->w / 8, at = j, orig = in->orig, x, d;
                pc = ir_split_run(p, np, off, wb, &cnt);
                if (pc < 0) {
                    if (ir_split_touch(p, np, off, wb))
                        ir_fail(f, "promote: an access across split pieces");
                    continue;
                }
                if (in->op == IR_LOAD) {
                    /* the pieces' bits joined: piece k's at bit 8 * (its
                       offset - off), each zero above its width (an
                       integer variable holds what a store zero-extended
                       from its width; a floating one its low bits) */
                    int acc = 0, t = in->t, y = 0, ys = 0, s, joined = 0;
                    uint64_t mask = 0;
                    /* (every piece still bits of one value y, each where
                       it was in y, as the store that cut them left them,
                       or those bits xor a constant (the front's negation
                       of a float: a xor of its sign's byte in the frame):
                       y's bits from ys up, xor the constants, no or) */
                    for (k = pc; k < pc + cnt; k++) {
                        int yk, wk = 8 * p[k].w;
                        IRIns *xd, *xx;
                        int64_t c;
                        x = ir_read_var(f, i, k);
                        if (!p[k].fvar && (xd = ir_def(f, x)) && xd->op == IR_ZEXT && xd->w == wk && xd->a
                            && (xx = ir_def(f, ir_part_cut(f, xd->a, wk))) && xx->op == IR_XOR && xx->t == IRT_I64
                            && xx->w >= wk && (ir_constv(f, xx->b, &c) || ir_constv(f, xx->a, &c))) {
                            mask |= ((uint64_t)c & (wk == 64 ? ~0ull : (1ull << wk) - 1)) << (8 * (p[k].off - off));
                            x = ir_constv(f, xx->b, &c) ? ir_res(f, xx->a) : ir_res(f, xx->b);
                        }
                        if (p[k].fvar || !(yk = ir_part_src(f, x, wk, &s)) || (y && yk != y)
                            || (y && s - 8 * (p[k].off - off) != ys)) {
                            y = 0;
                            break;
                        }
                        y = yk, ys = s - 8 * (p[k].off - off);
                    }
                    if (y && ys >= 0 && ys + 8 * wb <= 64 && f->v[y].t == IRT_I64) {
                        if (ys)
                            y = ir_before(f, i, &at, IR_LSHR, 64, y,
                                          ir_before(f, i, &at, IR_CONST, 64, 0, 0, ys, orig), 0, orig);
                        if (wb < 8 && ir_zbits(f, y) > 8 * wb)
                            y = ir_before(f, i, &at, IR_ZEXT, 8 * wb, y, 0, 0, orig);
                        if (mask)
                            y = ir_before(f, i, &at, IR_XOR, 64, y,
                                          ir_before(f, i, &at, IR_CONST, 64, 0, 0, (int64_t)mask, orig), 0, orig);
                        acc = y, joined = 1;
                    }
                    for (k = pc; k < pc + cnt && !joined; k++) {
                        IRIns *ud;
                        x = ir_read_var(f, i, k);
                        if (x == f->entry_undef || ((ud = ir_def(f, x)) && ud->op == IR_UNDEF))
                            continue; /* (nothing stored there: any bits, zero) */
                        if (p[k].fvar) {
                            /* (a float made from integer bits zero above
                               its width: those bits) */
                            IRIns *xd = ir_def(f, x);
                            if (xd && xd->op == IR_BITCAST && xd->t == IRT_F64 && xd->w == 8 * p[k].w
                                && f->v[ir_res(f, xd->a)].t == IRT_I64 && ir_zbits(f, xd->a) <= xd->w)
                                x = ir_res(f, xd->a);
                            else
                                x = ir_before(f, i, &at, IR_BITCAST, p[k].w * 8, x, 0, 0, orig);
                        }
                        /* (a join with nothing stored on one way: its
                           bits above the piece's width are anything) */
                        if (p[k].w < 8 && ir_zbits(f, x) > 8 * p[k].w)
                            x = ir_before(f, i, &at, IR_ZEXT, p[k].w * 8, x, 0, 0, orig);
                        if ((d = p[k].off - off))
                            x = ir_before(f, i, &at, IR_SHL, 64, x,
                                          ir_before(f, i, &at, IR_CONST, 64, 0, 0, 8 * d, orig), 0, orig);
                        acc = acc ? ir_before(f, i, &at, IR_OR, 64, acc, x, 0, orig) : x;
                    }
                    if (!acc)
                        acc = ir_before(f, i, &at, IR_CONST, 64, 0, 0, 0, orig);
                    in = &b->ins[at];
                    if (t == IRT_F64)
                        in->op = IR_BITCAST, in->a = acc;
                    else
                        ir_alias(f, in, acc); /* (zero from the load's width up) */
                } else {
                    /* each piece the value's bytes over it: bits 8 * (its
                       offset - off) up, as an integer of its width (a
                       floating piece at the value's start the value: its
                       low bits) */
                    int a = ir_res(f, in->a), bits = 0, fa = f->v[a].t == IRT_F64, w = in->w;
                    for (k = pc; k < pc + cnt; k++) {
                        d = p[k].off - off;
                        if (p[k].fvar && fa && d == 0) {
                            ir_write_var(f, i, k, a);
                            continue;
                        }
                        if (!fa && (x = ir_bits_part(f, a, 8 * d, 8 * p[k].w, 0))) {
                            /* (bits made by a load of these pieces: a
                               floating piece's value as it was) */
                            IRIns *xd = ir_def(f, x);
                            if (p[k].fvar && xd && xd->op == IR_BITCAST && xd->w == 8 * p[k].w
                                && f->v[ir_res(f, xd->a)].t == IRT_F64)
                                x = ir_res(f, xd->a);
                            else if (p[k].fvar)
                                x = ir_before_t(f, i, &at, IR_BITCAST, IRT_F64, p[k].w * 8, x, 0, 0, orig);
                            ir_write_var(f, i, k, x);
                            continue;
                        }
                        if (!bits)
                            bits = fa ? ir_before(f, i, &at, IR_BITCAST, w, a, 0, 0, orig) : a;
                        x = bits;
                        if (d)
                            x = ir_before(f, i, &at, IR_LSHR, 64, x,
                                          ir_before(f, i, &at, IR_CONST, 64, 0, 0, 8 * d, orig), 0, orig);
                        if (p[k].w < 8)
                            x = ir_before(f, i, &at, IR_ZEXT, p[k].w * 8, x, 0, 0, orig);
                        if (p[k].fvar)
                            x = ir_before_t(f, i, &at, IR_BITCAST, IRT_F64, p[k].w * 8, x, 0, 0, orig);
                        ir_write_var(f, i, k, x);
                    }
                    in = &b->ins[at];
                    in->op = IR_NOP, in->a = 0;
                }
                memset(&in->m, 0, sizeof in->m);
                j = at;
                continue;
            }
            if (pc < 0)
                continue;
            if (p[pc].vec) {
                /* IR.15: a vector variable: a load is it, a store sets it */
                if (in->op == IR_LOAD) {
                    int v = ir_read_var(f, i, pc);
                    in = &b->ins[j];
                    ir_alias(f, in, v);
                } else {
                    ir_write_var(f, i, pc, ir_res(f, in->a));
                    in = &b->ins[j];
                    in->op = IR_NOP, in->a = 0;
                }
            } else             if (p[pc].fvar) {
                /* a floating variable: a store sets it to the value, a
                   floating load is it, an integer load its bits */
                if (in->op == IR_LOAD) {
                    int v = ir_read_var(f, i, pc);
                    in = &b->ins[j];
                    if (in->t == IRT_F64)
                        ir_alias(f, in, v);
                    else
                        in->op = IR_BITCAST, in->a = v;
                } else {
                    ir_write_var(f, i, pc, ir_res(f, in->a));
                    in = &b->ins[j];
                    in->op = IR_NOP, in->a = 0;
                }
            } else if (in->op == IR_LOAD) {
                int v = ir_read_var(f, i, pc);
                in = &b->ins[j];
                in->op = in->t == IRT_F64 ? IR_BITCAST : IR_ZEXT;
                in->a = v;
            } else {
                int a = ir_res(f, in->a);
                in->op = f->v[a].t == IRT_F64 ? IR_BITCAST : IR_ZEXT;
                in->t = IRT_I64;
                in->dst = ir_value(f, IRT_I64, 0, i, j);
                ir_write_var(f, i, pc, in->dst);
            }
            memset(&in->m, 0, sizeof in->m);
        }
        b->filled = 1;
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int s = b->succ[k].to;
            order[s]++;
            if (order[s] == f->b[s].npred && f->b[s].filled && !f->b[s].sealed)
                ir_seal(f, s);
        }
    }
    for (i = 0; i < f->nblocks && !f->fail; i++)
        if (!f->b[i].sealed)
            ir_fail(f, "promote: a block never sealed");
    pecc_free(order);
    f->entry_undef = 0;
    if (dead)
        for (i = 0; i < np; i++)
            if (!p[i].bad)
                dead(p[i].off, p[i].w);
out:
    pecc_free(p);
    pecc_free(esc);
    pecc_free(own);
    pecc_free(vk);
    pecc_free(acc);
    return ok ? n : 0;
}

/* ---- clean-up passes (IR.2) ---- */

/* the instruction defining value v, or NULL (a parameter) */
static IRIns *ir_def(IRFunc *f, int v)
{
    IRValue *x = &f->v[v];
    if (x->kind != 0)
        return NULL;
    return &f->b[x->block].ins[x->idx];
}

/* bits from which v is known zero-extended (64: nothing known) */
static int ir_zbits(IRFunc *f, int v)
{
    IRIns *d;
    v = ir_res(f, v);
    d = ir_def(f, v);
    if (!d || d->t != IRT_I64)
        return 64;
    switch (d->op) {
    case IR_CONST:
        if (d->rel.sym)
            return 64;
        if (d->imm >= 0 && d->imm < 256)
            return 8;
        if (d->imm >= 0 && d->imm < 65536)
            return 16;
        if (d->imm >= 0 && d->imm <= 0xffffffffLL)
            return 32;
        return 64;
    case IR_ICMP: case IR_FCMP:
        return 8;
    case IR_CRC32:
        return 32;
    case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR:
    case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
    case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM:
    case IR_BZHI: case IR_BEXTR: case IR_PDEP: case IR_PEXT:
    case IR_NEG: case IR_NOT: case IR_BSWAP: case IR_POPCNT: case IR_LZCNT: case IR_TZCNT: case IR_UMULH:
    case IR_ZEXT: case IR_SELECT: case IR_LOAD:
        return d->w ? d->w : 64;
    case IR_FTOSI:              /* (its w is the source's) */
        return d->imm == 64 ? 64 : 32;
    case IR_BITCAST:
        return d->w;
    case IR_VOP: {
        /* (a mask moved to a general register: a bit an element) */
        IRIns *k = ir_def(f, ir_res(f, d->b));
        return !d->a && k && k->t == IRT_K ? k->w : 64;
    }
    }
    return 64;
}

/* zb[v]: bits from which each value is known zero-extended, block
   parameters included (the most of their arguments'; found by iteration,
   from none known for parameters) */
static void ir_zbits_all(IRFunc *f, unsigned char *zb)
{
    int i, j, k, e, changed = 1;
    for (i = 1; i < f->nvals; i++)
        zb[i] = f->v[i].kind == 1 ? 0 : (unsigned char)ir_zbits(f, i);
    while (changed) {
        changed = 0;
        for (i = 0; i < f->nblocks; i++) {
            IRBlock *b = &f->b[i];
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
                IREdge *x = &b->succ[e];
                IRBlock *s = &f->b[x->to];
                for (k = 0; k < x->nargs; k++) {
                    int a = ir_res(f, x->args[k]), p = s->param[k];
                    int za = f->v[a].kind == 1 ? zb[a] : ir_zbits(f, a);
                    if (f->v[p].t != IRT_I64)
                        za = 64;
                    if (za > zb[p]) {
                        zb[p] = za;
                        changed = 1;
                    }
                }
            }
        }
    }
    (void)j;
}

/* value v now stands for x: its instruction becomes a nop */
static void ir_alias(IRFunc *f, IRIns *in, int x)
{
    f->v[in->dst].replaced = x;
    in->op = IR_NOP;
    in->dst = 0;
    in->a = in->b = in->c = 0;
}

/* copies made by the lifter go: a zero extension of what is already
   zero-extended, a 64-bit bit cast there and back */
static int ir_copies(IRFunc *f)
{
    int i, j, n = 0;
    unsigned char *zb = NULL;   /* (the parameters', made when one is extended) */
#define XZB(a) (f->v[a].kind == 1 ? (zb ? zb : (zb = pecc_malloc(f->nvals), ir_zbits_all(f, zb), zb))[a] : ir_zbits(f, a))
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j], *d;
            int a = ir_res(f, in->a), x;
            int64_t k;
            if (in->op == IR_ZEXT && in->t == IRT_I64 && a && f->v[a].t == IRT_I64
                && XZB(a) <= in->w) {
                ir_alias(f, in, a);
                n++;
            } else if (in->op == IR_SEXT && in->t == IRT_I64 && a && f->v[a].t == IRT_I64
                       && XZB(a) < in->w) {
                /* (its sign bit 0) */
                ir_alias(f, in, a);
                n++;
            } else if ((in->op == IR_ZEXT || in->op == IR_SEXT) && in->t == IRT_I64 && a
                       && (d = ir_def(f, a)) && d->op == IR_INSERT && d->w == in->w) {
                /* the low bits of what setcc put in a register: b's */
                in->a = ir_res(f, d->b);
                n++;
            } else if (in->op == IR_BITCAST && in->w == 64 && a && (d = ir_def(f, a))
                       && d->op == IR_BITCAST && d->w == 64
                       && f->v[ir_res(f, d->a)].t == in->t) {
                ir_alias(f, in, ir_res(f, d->a));
                n++;
            } else if (ir_split_on && in->t == IRT_I64 && a && f->v[a].t == IRT_I64
                       && ((in->op == IR_ZEXT && in->w < 64 && (x = ir_bits_part(f, a, 0, in->w, 0)))
                           || (in->op == IR_LSHR && in->w == 64 && ir_constv(f, in->b, &k) && k > 0 && k < 64
                               && (x = ir_bits_part(f, a, (int)k, 64 - (int)k, 0))))
                       && x != a && x != in->dst) {
                /* IR.24: bits of an or of shifted parts (a struct joined
                   by ir_promote and taken apart again): the part */
                ir_alias(f, in, x);
                n++;
            } else if (ir_split_on && in->op == IR_BITCAST && in->t == IRT_I64 && in->w <= 32 && a
                       && (d = ir_def(f, a)) && d->op == IR_BITCAST && d->t == IRT_F64 && d->w == in->w
                       && f->v[ir_res(f, d->a)].t == IRT_I64 && XZB(ir_res(f, d->a)) <= in->w) {
                /* IR.24: an integer's bits as a float and back, the
                   integer (zero from the width up) */
                ir_alias(f, in, ir_res(f, d->a));
                n++;
            }
            if (ir_split_on && in->w == 32
                && (in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV
                    || in->op == IR_FSQRT || in->op == IR_FCMP || in->op == IR_FROUND || in->op == IR_FTOSI
                    || in->op == IR_FCVT || in->op == IR_BITCAST || in->op == IR_STORE)) {
                /* IR.24: an operation on a float reads its operand's low
                   32 bits; of a double's bits with the low 32 replaced by
                   a floating value's (the lifter's vmovss between
                   registers), those are that value's */
                int *ops[2] = { &in->a, &in->b }, q;
                for (q = 0; q < (in->op == IR_STORE || in->op == IR_BITCAST || in->op == IR_FSQRT
                                 || in->op == IR_FROUND || in->op == IR_FTOSI || in->op == IR_FCVT ? 1 : 2); q++) {
                    int o = ir_res(f, *ops[q]);
                    IRIns *bc = o ? ir_def(f, o) : NULL, *ins, *yb;
                    if (!bc || f->v[o].t != IRT_F64 || bc->op != IR_BITCAST || bc->t != IRT_F64 || bc->w != 64
                        || !(ins = ir_def(f, ir_res(f, bc->a))) || ins->op != IR_INSERT || ins->w != 32
                        || !(yb = ir_def(f, ir_res(f, ins->b))) || yb->op != IR_BITCAST || yb->t != IRT_I64
                        || yb->w != 64 || f->v[ir_res(f, yb->a)].t != IRT_F64)
                        continue;
                    *ops[q] = ir_res(f, yb->a);
                    n++;
                }
            }
        }
    }
    pecc_free(zb);
#undef XZB
    return n;
}

/* IR.12 (-fopt-irsel): bits from which v is known zero-extended, closer
   than ir_zbits: a 64-bit shift right by a constant, an and with a
   constant or with a narrow value, an or and a xor of narrow values;
   *zbp: the parameters' (ir_zbits_all), made when one is asked for */
static int ir_constv(IRFunc *f, int v, int64_t *c);
static int ir_before(IRFunc *f, int bi, int *at, int op, int w, int a, int b, int64_t imm, int orig);

static int ir_zb2(IRFunc *f, int v, unsigned char **zbp, int depth)
{
    IRIns *d;
    int64_t c;
    int z, za, zb;
    v = ir_res(f, v);
    if (!v)
        return 64;
    if (f->v[v].kind == 1) {
        if (!*zbp) {
            *zbp = pecc_malloc(f->nvals);
            ir_zbits_all(f, *zbp);
        }
        return (*zbp)[v];
    }
    d = ir_def(f, v);
    if (!d || d->t != IRT_I64)
        return 64;
    z = ir_zbits(f, v);
    if (d->w != 64 || depth > 6)
        return z;
    switch (d->op) {
    case IR_LSHR:
        if (ir_constv(f, d->b, &c) && c > 0 && c < 64) {
            za = ir_zb2(f, d->a, zbp, depth + 1) - (int)c;
            if (64 - c < z)
                z = 64 - (int)c;
            if (za < z)
                z = za < 0 ? 0 : za;
        }
        break;
    case IR_AND:
        za = ir_zb2(f, d->a, zbp, depth + 1);
        zb = ir_zb2(f, d->b, zbp, depth + 1);
        if (za < z)
            z = za;
        if (zb < z)
            z = zb;
        break;
    case IR_OR: case IR_XOR:
        za = ir_zb2(f, d->a, zbp, depth + 1);
        zb = ir_zb2(f, d->b, zbp, depth + 1);
        if ((za > zb ? za : zb) < z)
            z = za > zb ? za : zb;
        break;
    }
    return z;
}

/* IR.12 (-fopt-irsel): what known zero bits make plain, 64-bit
   operations of I64 values:
   * (y << c) >> c (logical) of a y zero above 64 - c bits: y; with c 32
     and y not known so: y & 0xffffffff (one mov of 32 bits);
   * y & m with every bit of m set below where y is known zero: y;
   * (y & (2^k - 1)) << c with k >= 64 - c: y << c (the mask's bits go out);
   * a zero extension of what is zero above its width: the value.
   C's (u32)(x >> 32) was three shifts (poly1305's carries). */
static int ir_bool(IRFunc *f, int v, int depth);

/* a number integer value v is never above (all ones: nothing known) */
static uint64_t ir_umax(IRFunc *f, int v, int depth)
{
    IRIns *d;
    uint64_t u, x, y;
    int64_t c;
    int z;
    v = ir_res(f, v);
    d = v ? ir_def(f, v) : NULL;
    if (!d || d->t != IRT_I64)
        return ~(uint64_t)0;
    z = ir_zbits(f, v);
    u = z >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << z) - 1;
    if (depth > 6)
        return u;
    switch (d->op) {
    case IR_CONST:
        return d->rel.sym ? u : (uint64_t)d->imm;
    case IR_ICMP: case IR_FCMP:
        return 1;
    case IR_AND:
        x = ir_umax(f, d->a, depth + 1), y = ir_umax(f, d->b, depth + 1);
        x = x < y ? x : y;
        return x < u ? x : u;
    case IR_ZEXT:
        x = ir_umax(f, d->a, depth + 1);
        return x < u ? x : u;
    case IR_LSHR:
        if (ir_constv(f, d->b, &c) && c > 0 && c < d->w && (d->w == 32 || d->w == 64)) {
            x = ir_umax(f, d->a, depth + 1);
            if (d->w == 32 && x > 0xffffffffULL)
                x = 0xffffffffULL;
            return x >> c;
        }
        break;
    case IR_SELECT:
        x = ir_umax(f, d->b, depth + 1), y = ir_umax(f, d->c, depth + 1);
        x = x > y ? x : y;
        return x < u ? x : u;
    }
    return u;
}

static int ir_known_bits(IRFunc *f)
{
    int i, j, n = 0;
    unsigned char *zb = NULL;
    for (i = 0; i < f->nblocks; i++) {
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *d;
            int64_t c, m;
            int a, y, k;
            if (!in->dst || in->t != IRT_I64)
                continue;
            a = ir_res(f, in->a);
            /* (an operation reading its own result: in a block no edge
               reaches that no pass took away, -fno-opt-irloops; an alias
               to it would make ir_res go round for ever) */
            if (a && a == in->dst)
                continue;
            if (in->op == IR_ZEXT && in->w < 64 && a && f->v[a].t == IRT_I64
                && ir_zb2(f, a, &zb, 0) <= in->w) {
                ir_alias(f, in, a);
                n++;
                continue;
            }
            /* x != 0 of an x that is 0 or 1 (a comparison's result kept in
               a _Bool and tested: setcc, test, setne): x; its sign
               extension from 2 bits or more (the _Bool read as a char): x */
            if (a && f->v[a].t == IRT_I64
                && ((in->op == IR_ICMP && in->cc == IRC_NE && ir_constv(f, in->b, &m) && m == 0)
                    || (in->op == IR_SEXT && in->w >= 2))
                && ir_bool(f, a, 0)) {
                ir_alias(f, in, a);
                n++;
                continue;
            }
            /* y & m with every bit of m set that y can have (y at most u:
               (x & 7) & 31, a shift's count masked twice): y */
            if (in->op == IR_AND && (in->w == 32 || in->w == 64)) {
                int other = 0;
                if (ir_constv(f, in->b, &m))
                    other = a;
                else if (ir_constv(f, in->a, &m))
                    other = ir_res(f, in->b);
                if (other && other != in->dst && f->v[other].t == IRT_I64) {
                    uint64_t u = ir_umax(f, other, 0);
                    u |= u >> 1, u |= u >> 2, u |= u >> 4, u |= u >> 8, u |= u >> 16, u |= u >> 32;
                    if (((uint64_t)m & u) == u && (in->w == 64 || u <= 0xffffffffULL)) {
                        ir_alias(f, in, other);
                        n++;
                        continue;
                    }
                }
            }
            /* IR.19: an extension of an extension (C's char through int
               and back: a byte loaded, sign-extended, its int zero-extended,
               the char sign-extended again):
               sext.k(sext.j y): sext.j y if j <= k, else sext.k y;
               sext.k(zext.j y): sext.k y if j >= k, else zext.j y (bit k-1 zero);
               zext.k(zext.j y): zext.j y if j <= k, else zext.k y;
               zext.k(sext.j y) with k <= j: zext.k y */
            if ((in->op == IR_SEXT || in->op == IR_ZEXT) && in->w < 64 && a && f->v[a].t == IRT_I64
                && (d = ir_def(f, a)) && d->t == IRT_I64 && (d->op == IR_SEXT || d->op == IR_ZEXT)
                && d->w < 64 && (y = ir_res(f, d->a)) && f->v[y].t == IRT_I64 && y != in->dst && y != a) {
                int k = in->w, jw = d->w, done = 1;
                if (in->op == d->op && jw <= k)
                    ir_alias(f, in, a);    /* (the inner one keeps fewer bits) */
                else if (in->op == d->op)
                    in->a = y;
                else if (in->op == IR_SEXT && jw >= k)
                    in->a = y;
                else if (in->op == IR_SEXT)
                    ir_alias(f, in, a);    /* (zext.j y, j < k: bit k-1 is zero) */
                else if (k <= jw)
                    in->a = y;             /* (zext.k of sext.j y: y's low k bits) */
                else
                    done = 0;
                if (done) {
                    n++;
                    continue;
                }
            }
            /* select(c, 1, 0) of a c that is 0 or 1 (a comparison): c;
               select(c, 0, 1): c ^ 1 (a cmov between two constants and
               the test of c again was five instructions; the
               compute_element investigation) */
            if (in->op == IR_SELECT && a && f->v[a].t == IRT_I64 && ir_bool(f, a, 0)) {
                int64_t kb, kc;
                if (ir_constv(f, in->b, &kb) && ir_constv(f, in->c, &kc)
                    && ((kb == 1 && kc == 0) || (kb == 0 && kc == 1))) {
                    if (kb == 1) {
                        ir_alias(f, in, a);
                    } else {
                        int at = j, one = ir_before(f, i, &at, IR_CONST, 64, 0, 0, 1, in->orig);
                        in = &f->b[i].ins[at];
                        in->op = IR_XOR, in->w = 64, in->a = a, in->b = one, in->c = 0;
                        j = at;
                    }
                    n++;
                    continue;
                }
            }
            /* IR.19: x == K (or !=) on w bits, x a sign extension from k < w
               bits (zero-extended again from w or more bits or not) of a
               value zero above k bits, K in [0, 2^(k-1)): the value itself
               (a char compared with ' ': no extension) */
            if (in->op == IR_ICMP && (in->cc == IRC_EQ || in->cc == IRC_NE) && a && ir_constv(f, in->b, &m)) {
                int x = a;
                IRIns *e = ir_def(f, x);
                uint64_t kw = in->w >= 64 ? (uint64_t)m : (uint64_t)m & (((uint64_t)1 << in->w) - 1);
                if (e && e->op == IR_ZEXT && e->t == IRT_I64 && e->w >= in->w)
                    e = ir_def(f, x = ir_res(f, e->a));
                if (e && e->op == IR_SEXT && e->t == IRT_I64 && e->w < in->w && e->w > 1
                    && kw < ((uint64_t)1 << (e->w - 1)) && (y = ir_res(f, e->a)) && f->v[y].t == IRT_I64
                    && y != in->dst && ir_zb2(f, y, &zb, 0) <= e->w) {
                    in->a = y;
                    n++;
                    continue;
                }
            }
            if (in->op == IR_ICMP && (in->cc == IRC_EQ || in->cc == IRC_NE) && a && ir_constv(f, in->b, &m)
                && (d = ir_def(f, a)) && d->op == IR_SELECT && d->t == IRT_I64) {
                /* (c ? k1 : k2) == k with k1, k2, k constants: c or its
                   inverse (a flag set by if-conversion, tested again) */
                int64_t k1, k2;
                IRIns *cd = ir_def(f, ir_res(f, d->a));
                static const unsigned char inv[IRC_COUNT] = {
                    IRC_NE, IRC_EQ, IRC_SGE, IRC_SGT, IRC_SLE, IRC_SLT, IRC_UGE, IRC_UGT, IRC_ULE, IRC_ULT };
                if (ir_constv(f, d->b, &k1) && ir_constv(f, d->c, &k2) && cd && cd->op == IR_ICMP
                    && cd->cc < IRC_COUNT && (k1 == m) != (k2 == m)) {
                    int same = (k1 == m) == (in->cc == IRC_EQ);
                    in->cc = same ? cd->cc : inv[cd->cc];
                    in->w = cd->w;
                    in->a = ir_res(f, cd->a);
                    in->b = ir_res(f, cd->b);
                    n++;
                    continue;
                }
            }
            if (in->w != 64)
                continue;
            if (in->op == IR_LSHR && ir_constv(f, in->b, &c) && c > 0 && c < 64 && a
                && (d = ir_def(f, a)) && d->op == IR_SHL && d->w == 64 && d->t == IRT_I64
                && ir_constv(f, d->b, &m) && m == c) {
                y = ir_res(f, d->a);
                if (!y || f->v[y].t != IRT_I64)
                    continue;
                if (ir_zb2(f, y, &zb, 0) <= 64 - c) {
                    ir_alias(f, in, y);
                    n++;
                } else if (c == 32) {
                    int at = j, cv = ir_before(f, i, &at, IR_CONST, 64, 0, 0, 0xffffffffLL, in->orig);
                    in = &f->b[i].ins[at];
                    in->op = IR_AND;
                    in->a = y;
                    in->b = cv;
                    j = at;
                    n++;
                }
                continue;
            }
            if (in->op == IR_AND) {
                int other = 0;
                if (ir_constv(f, in->b, &m))
                    other = a;
                else if (ir_constv(f, in->a, &m))
                    other = ir_res(f, in->b);
                if (other && f->v[other].t == IRT_I64) {
                    int z = ir_zb2(f, other, &zb, 0);
                    uint64_t low = z >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << z) - 1;
                    if (((uint64_t)m & low) == low) {
                        ir_alias(f, in, other);
                        n++;
                    }
                }
                continue;
            }
            if (in->op == IR_SHL && ir_constv(f, in->b, &c) && c > 0 && c < 64 && a
                && (d = ir_def(f, a)) && d->op == IR_AND && d->w == 64 && d->t == IRT_I64) {
                int x = 0;
                if (ir_constv(f, d->b, &m))
                    x = ir_res(f, d->a);
                else if (ir_constv(f, d->a, &m))
                    x = ir_res(f, d->b);
                if (!x || f->v[x].t != IRT_I64 || m <= 0 || ((uint64_t)m & ((uint64_t)m + 1)))
                    continue;
                for (k = 0; k < 64 && ((uint64_t)m >> k & 1); k++)
                    ;
                if (k >= 64 - c) {
                    in->a = x;
                    n++;
                }
            }
        }
    }
    pecc_free(zb);
    return n;
}

static void ir_count_uses(IRFunc *f, int *uses);
static int ir_insert(IRFunc *f, int bi, int at, IRIns *in);
static void ir_pred_drop(IRFunc *f, int bi, int p);

/* IR.19: block bi a link of a chain of equality tests: its branch on
   icmp.eq or icmp.ne of a value with a constant, nothing else in it but
   constants and nops; *v, *k, *w: the value, the constant, the width; *eq
   and *ne: the way taken when equal and when not. 0 when it is not */
static int ir_chain_link(IRFunc *f, int bi, int *v, int64_t *k, int *w, int *eq, int *ne, int first)
{
    IRBlock *b = &f->b[bi];
    IRIns *c = NULL;
    int j;
    if (b->term != IRT_CBR || b->ibr || b->succ[0].to == b->succ[1].to)
        return 0;
    for (j = 0; j < b->nins; j++) {
        IRIns *in = &b->ins[j];
        if (in->op == IR_NOP)
            continue;
        if (in->dst && in->dst == ir_res(f, b->cond))
            c = in;
        else if (!first && in->op != IR_CONST)
            return 0;
    }
    if (!c || c->op != IR_ICMP || c->t != IRT_I64 || (c->cc != IRC_EQ && c->cc != IRC_NE)
        || !ir_constv(f, c->b, k) || !ir_res(f, c->a))
        return 0;
    *v = ir_res(f, c->a), *w = c->w;
    *eq = c->cc == IRC_EQ ? 0 : 1, *ne = 1 - *eq;
    return 1;
}

/* IR.19: a chain of tests of one value against constants that go one way
   (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f': html_space)
   as one range check and one bit test of a mask:
       t = v - lo; t <u span ? ((M >> t) & 1 ? way : other) : other
   when there are 3 or more and the constants lie within 64 of each other.
   Each link after the first: its only way in is the one before, it has no
   parameter, nothing but constants and its test, nothing of it read
   outside it; the ways when equal the same block with the same arguments.
   The links after the first end in a stop (no way in: gone). The number
   of chains made so */
/* the target's: whether block bi is in a chain it makes a table of (its
   cases go more than one way), left to it; NULL: none */
static int (*ir_chain_table)(IRFunc *f, int bi, const int *uses);

static int ir_cmp_chain(IRFunc *f)
{
    int i, n = 0, *uses = NULL;
    for (i = 0; i < f->nblocks; i++) {
        int v, w, eq, ne, links[64], nl = 1, cur, q, x, T, F, a;
        int64_t k, ks[64], lo, hi;
        uint64_t mask = 0;
        IREdge te, fe;
        IRBlock *b;
        if (!ir_chain_link(f, i, &v, &k, &w, &eq, &ne, 1))
            continue;
        links[0] = i, ks[0] = k;
        te = f->b[i].succ[eq];
        cur = f->b[i].succ[ne].to;
        if (f->b[i].succ[ne].nargs)
            continue;
        if (!uses) {
            uses = pecc_mallocz(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
        }
        if (ir_chain_table && ir_chain_table(f, i, uses))
            continue;
        /* the links after it */
        while (nl < 64) {
            int v2, w2, eq2, ne2, j, ok = 1;
            int64_t k2;
            IRBlock *c = &f->b[cur];
            if (cur == i || c->npred != 1 || c->pred[0] != links[nl - 1] || c->nparam
                || !ir_chain_link(f, cur, &v2, &k2, &w2, &eq2, &ne2, 0) || v2 != v || w2 != w)
                break;
            if (c->succ[eq2].to != te.to || c->succ[eq2].nargs != te.nargs)
                break;
            for (a = 0; a < te.nargs; a++)
                if (ir_res(f, c->succ[eq2].args[a]) != ir_res(f, te.args[a]))
                    ok = 0;
            /* (nothing of the link read outside it: its constants and its
               test, read once each there) */
            for (j = 0; j < c->nins && ok; j++)
                if (c->ins[j].dst && uses[c->ins[j].dst] != 1)
                    ok = 0;
            if (!ok)
                break;
            links[nl] = cur, ks[nl++] = k2;
            if (c->succ[ne2].nargs || nl == 64)
                break; /* (the last: its other way may pass values) */
            cur = c->succ[ne2].to;
        }
        if (nl < 3)
            continue;
        /* the last link's other way, its arguments made before the chain */
        {
            IRBlock *lb = &f->b[links[nl - 1]];
            int lne = ir_res(f, lb->cond) && ir_def(f, ir_res(f, lb->cond))->cc == IRC_EQ ? 1 : 0;
            fe = lb->succ[lne];
            for (a = 0; a < fe.nargs; a++) {
                int av = ir_res(f, fe.args[a]), l;
                for (l = 1; l < nl; l++)
                    if (av && f->v[av].block == links[l])
                        break;
                if (l < nl)
                    break;
            }
            if (a < fe.nargs)
                continue;
        }
        lo = hi = ks[0];
        for (q = 0; q < nl; q++) {
            uint64_t kw = w >= 64 ? (uint64_t)ks[q] : (uint64_t)ks[q] & (((uint64_t)1 << w) - 1);
            ks[q] = (int64_t)kw;
        }
        lo = hi = ks[0];
        for (q = 1; q < nl; q++) {
            if ((uint64_t)ks[q] < (uint64_t)lo)
                lo = ks[q];
            if ((uint64_t)ks[q] > (uint64_t)hi)
                hi = ks[q];
        }
        if ((uint64_t)hi - (uint64_t)lo >= 64)
            continue;
        for (q = 0; q < nl; q++)
            mask |= (uint64_t)1 << ((uint64_t)ks[q] - (uint64_t)lo);
        T = te.to, F = fe.to;
        if (T == F)
            continue;
        /* the first link: t = v - lo, t <u span to the bit test, else F */
        {
            int at, xat, t, cl, orig = f->b[i].term_orig, cv, s, one, bit, z, c2;
            IRIns *old = ir_def(f, ir_res(f, f->b[i].cond));
            int span = (int)((uint64_t)hi - (uint64_t)lo + 1);
            IRIns in;
            (void)old;
            b = &f->b[i];
            at = b->nins;
            t = v;
            if (lo) {
                int lc = ir_before(f, i, &at, IR_CONST, 64, 0, 0, lo, orig);
                t = ir_before(f, i, &at, IR_SUB, w, v, lc, 0, orig);
            }
            if (w < 64 && !lo)
                t = ir_before(f, i, &at, IR_ZEXT, w, v, 0, 0, orig);
            cl = ir_before(f, i, &at, IR_CONST, 64, 0, 0, span, orig);
            memset(&in, 0, sizeof in);
            in.op = IR_ICMP, in.t = IRT_I64, in.w = 64, in.cc = IRC_ULT, in.a = t, in.b = cl, in.orig = orig;
            cl = ir_insert(f, i, at++, &in);
            /* the links after the first: gone (their edges out dropped), the
               second made the bit test, where it was (in line) */
            for (q = 1; q < nl; q++) {
                IRBlock *lb = &f->b[links[q]];
                int e, j;
                for (e = 0; e < 2; e++)
                    ir_pred_drop(f, lb->succ[e].to, links[q]);
                for (j = 0; j < lb->nins; j++)
                    lb->ins[j].op = IR_NOP, lb->ins[j].dst = 0;
                lb->term = IRT_STOP, lb->cond = 0;
                memset(lb->succ, 0, sizeof lb->succ);
                lb->npred = 0;
            }
            x = links[1];
            b = &f->b[i];
            xat = f->b[x].nins; /* (its constants first, so the shift, the
                                   and and the test end it: the lowering's bt) */
            cv = ir_before(f, x, &xat, IR_CONST, 64, 0, 0, (int64_t)mask, orig);
            one = ir_before(f, x, &xat, IR_CONST, 64, 0, 0, 1, orig);
            z = ir_before(f, x, &xat, IR_CONST, 64, 0, 0, 0, orig);
            s = ir_before(f, x, &xat, IR_LSHR, 64, cv, t, 0, orig);
            bit = ir_before(f, x, &xat, IR_AND, 64, s, one, 0, orig);
            memset(&in, 0, sizeof in);
            in.op = IR_ICMP, in.t = IRT_I64, in.w = 64, in.cc = IRC_NE, in.a = bit, in.b = z, in.orig = orig;
            c2 = ir_insert(f, x, xat++, &in);
            {
                IRBlock *xb = &f->b[x];
                xb->term = IRT_CBR, xb->cond = c2, xb->term_orig = orig;
                xb->succ[0].to = T, xb->succ[0].nargs = te.nargs;
                xb->succ[0].args = pecc_malloc((te.nargs + 1) * sizeof(int));
                if (te.nargs)
                    memcpy(xb->succ[0].args, te.args, te.nargs * sizeof(int));
                xb->succ[1].to = F, xb->succ[1].nargs = fe.nargs;
                xb->succ[1].args = pecc_malloc((fe.nargs + 1) * sizeof(int));
                if (fe.nargs)
                    memcpy(xb->succ[1].args, fe.args, fe.nargs * sizeof(int));
            }
            /* the first: to x when in range, else to F */
            b = &f->b[i];
            ir_pred_drop(f, b->succ[0].to, i);
            ir_pred_drop(f, b->succ[1].to, i);
            b->cond = cl;
            b->succ[0].to = x, b->succ[0].nargs = 0, b->succ[0].args = NULL;
            b->succ[1].to = F, b->succ[1].nargs = fe.nargs;
            b->succ[1].args = pecc_malloc((fe.nargs + 1) * sizeof(int));
            if (fe.nargs)
                memcpy(b->succ[1].args, fe.args, fe.nargs * sizeof(int));
            ir_add_pred(f, x, i);
            ir_add_pred(f, F, i);
            ir_add_pred(f, T, x);
            ir_add_pred(f, F, x);
        }
        n++;
        pecc_free(uses), uses = NULL; /* (counted again for the next) */
    }
    pecc_free(uses);
    return n;
}

/* block bi's predecessors, each once */
static int ir_upreds(IRFunc *f, int bi, int *out)
{
    IRBlock *b = &f->b[bi];
    int i, j, n = 0;
    for (i = 0; i < b->npred; i++) {
        for (j = 0; j < n; j++)
            if (out[j] == b->pred[i])
                break;
        if (j == n)
            out[n++] = b->pred[i];
    }
    return n;
}

/* parameter k of block bi goes, with the k-th argument of every edge into
   it */
static void ir_drop_param(IRFunc *f, int bi, int k)
{
    IRBlock *b = &f->b[bi];
    int *up = pecc_malloc((b->npred + 1) * sizeof *up), n = ir_upreds(f, bi, up), i, j, e;
    for (i = 0; i < n; i++) {
        IRBlock *p = &f->b[up[i]];
        for (e = 0; e < (p->term == IRT_CBR ? 2 : p->term == IRT_BR ? 1 : 0); e++)
            if (p->succ[e].to == bi) {
                IREdge *x = &p->succ[e];
                memmove(x->args + k, x->args + k + 1, (x->nargs - k - 1) * sizeof *x->args);
                x->nargs--;
            }
    }
    pecc_free(up);
    memmove(b->param + k, b->param + k + 1, (b->nparam - k - 1) * sizeof *b->param);
    memmove(b->param_var + k, b->param_var + k + 1, (b->nparam - k - 1) * sizeof *b->param_var);
    b->nparam--;
    for (j = k; j < b->nparam; j++)
        f->v[b->param[j]].idx = j;
}

/* a push and its pop with nothing else on the slot (a value kept across a
   call the inliner took away): within a block, a stack move down by k and
   the next one up by k, between them no call, string move, vector loop or
   address of the stack, every stack access at [sp + d] with 0 <= d and
   d + w <= k: each load is the last store before it of its place and
   width (64 bits, or a value zero-extended from that width), and the two
   moves, the stores and the loads go. The number of pairs gone */
static int ir_sp_pairs(IRFunc *f)
{
    int i, j, e, q, r, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            int64_t k;
            int ok = 1;
            if (b->ins[j].op != IR_SPADJ || b->ins[j].imm >= 0)
                continue;
            k = -b->ins[j].imm;
            for (e = j + 1; e < b->nins && b->ins[e].op != IR_SPADJ && b->ins[e].op != IR_SPSET; e++) {
                IRIns *in = &b->ins[e];
                if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VLOOP
                    || in->op == IR_VMASK)
                    ok = 0;
                else if (in->m.kind == IRA_SP && (in->op != IR_LOAD && in->op != IR_STORE))
                    ok = 0;
                else if (in->m.kind == IRA_SP && (in->vol || in->m.index || in->m.disp < 0
                                                  || in->m.disp + in->w / 8 > k))
                    ok = 0;
            }
            if (!ok || e == b->nins || b->ins[e].op != IR_SPADJ || b->ins[e].imm != k)
                continue;
            /* (each load's store: the last one before it that meets it) */
            for (q = j + 1; q < e && ok; q++) {
                IRIns *ld = &b->ins[q], *st = NULL;
                if (ld->op != IR_LOAD || ld->m.kind != IRA_SP)
                    continue;
                for (r = q - 1; r > j && !st; r--) {
                    IRIns *s = &b->ins[r];
                    if (s->op == IR_STORE && s->m.kind == IRA_SP && s->m.disp < ld->m.disp + ld->w / 8
                        && ld->m.disp < s->m.disp + s->w / 8)
                        st = s;
                }
                if (!st || st->m.disp != ld->m.disp || st->w != ld->w || ld->t != IRT_I64
                    || f->v[ir_res(f, st->a)].t != IRT_I64 || (ld->w != 64 && ir_zbits(f, st->a) > ld->w))
                    ok = 0;
            }
            if (!ok)
                continue;
            for (q = j + 1; q < e; q++) {
                IRIns *ld = &b->ins[q], *st = NULL;
                if (ld->op != IR_LOAD || ld->m.kind != IRA_SP)
                    continue;
                for (r = q - 1; r > j && !st; r--)
                    if (b->ins[r].op == IR_STORE && b->ins[r].m.kind == IRA_SP && b->ins[r].m.disp == ld->m.disp)
                        st = &b->ins[r];
                ir_alias(f, ld, ir_res(f, st->a));
            }
            for (q = j; q <= e; q++)
                if (q == j || q == e || (b->ins[q].op == IR_STORE && b->ins[q].m.kind == IRA_SP)) {
                    b->ins[q].op = IR_NOP, b->ins[q].dst = 0;
                    b->ins[q].a = b->ins[q].b = b->ins[q].c = 0;
                    b->ins[q].m.kind = IRA_NONE;
                }
            n++;
        }
    }
    return n;
}

/* a parameter every edge gives the same value (or itself) is that value */
static int ir_trivial_params(IRFunc *f)
{
    int i, k, e, n = 0, changed = 1, *up = pecc_malloc(sizeof *up);
    int aup = 1;
    while (changed) {
        changed = 0;
        for (i = 0; i < f->nblocks; i++) {
            IRBlock *b = &f->b[i];
            int nu;
            if (!b->nparam)
                continue;
            if (b->npred + 1 > aup) {
                aup = b->npred + 1;
                up = pecc_realloc(up, aup * sizeof *up);
            }
            nu = ir_upreds(f, i, up);
            for (k = 0; k < b->nparam; k++) {
                int p = b->param[k], same = 0, ok = 1, j;
                for (j = 0; j < nu && ok; j++) {
                    IRBlock *q = &f->b[up[j]];
                    for (e = 0; e < (q->term == IRT_CBR ? 2 : q->term == IRT_BR ? 1 : 0); e++) {
                        int a;
                        if (q->succ[e].to != i)
                            continue;
                        a = ir_res(f, q->succ[e].args[k]);
                        if (a == p)
                            continue;
                        if (same && a != same)
                            ok = 0;
                        same = a;
                    }
                }
                if (ok && same) {
                    f->v[p].replaced = same;
                    ir_drop_param(f, i, k);
                    k--;
                    n++;
                    changed = 1;
                }
            }
        }
    }
    pecc_free(up);
    return n;
}
/* whether instruction in must stay though nothing reads its value */
static int ir_effect(IRIns *in)
{
    switch (in->op) {
    case IR_STORE: case IR_CALL: case IR_MEMCPY: case IR_MEMSET: case IR_SPADJ: case IR_SPSET: case IR_VLOOP:
    case IR_TRAP:
    case IR_VMASK:  /* (memory: a masked load stays, as a store does) */
    case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM: /* may trap */
        return 1;
    case IR_LOAD:
        /* a volatile one is kept; another nothing reads goes (C: a read of
           memory that is not there is undefined) */
        return in->vol;
    }
    return 0;
}

static void ir_use(IRFunc *f, int *uses, int v)
{
    v = ir_res(f, v);
    if (v)
        uses[v]++;
}

/* instruction *in put at index at of block bi (the ones from there move
   up); its value */
static int ir_insert(IRFunc *f, int bi, int at, IRIns *in)
{
    IRBlock *b = &f->b[bi];
    int k;
    IR_GROW(b->ins, b->nins, b->ains);
    memmove(b->ins + at + 1, b->ins + at, (b->nins - at) * sizeof *b->ins);
    b->nins++;
    in->dst = in->t != IRT_VOID ? ir_value(f, in->t, 0, bi, at) : 0;
    b->ins[at] = *in;
    for (k = at + 1; k < b->nins; k++)
        if (b->ins[k].dst)
            f->v[b->ins[k].dst].idx = k;
    return in->dst;
}

/* an operation put before index *at of block bi, *at moved past it */
static int ir_before(IRFunc *f, int bi, int *at, int op, int w, int a, int b, int64_t imm, int orig)
{
    IRIns in = { 0 };
    int v;
    in.op = op, in.w = w, in.t = IRT_I64, in.a = a, in.b = b, in.imm = imm, in.orig = orig;
    v = ir_insert(f, bi, *at, &in);
    ++*at;
    return v;
}

static int ir_before_t(IRFunc *f, int bi, int *at, int op, int t, int w, int a, int b, int64_t imm, int orig)
{
    IRIns in = { 0 };
    int v;
    in.op = op, in.w = w, in.t = t, in.a = a, in.b = b, in.imm = imm, in.orig = orig;
    v = ir_insert(f, bi, *at, &in);
    ++*at;
    return v;
}

/* the constant value of v, if it is one (no relocation) */
static int ir_constv(IRFunc *f, int v, int64_t *c)
{
    IRIns *d = v ? ir_def(f, ir_res(f, v)) : NULL;
    if (d && d->op == IR_CONST && !d->rel.sym) {
        *c = d->imm;
        return 1;
    }
    return 0;
}

/* division by a power of two: shifts and masks, which cannot trap (the
   divisor is not 0, not -1). w bits: a signed quotient rounds toward 0,
   so a negative dividend gets 2^k - 1 added first; the remainder is
   a - ((a + that) & -2^k) */
static int ir_divpow2(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            int64_t c;
            int k, w = in->w, a, o = in->orig, at;
            uint64_t mask;
            if (in->op != IR_SDIV && in->op != IR_UDIV && in->op != IR_SREM && in->op != IR_UREM)
                continue;
            if (!ir_constv(f, in->b, &c) || (w != 32 && w != 64))
                continue;
            mask = w == 64 ? ~(uint64_t)0 : 0xffffffffu;
            c = (int64_t)((uint64_t)c & mask);
            if (c <= 0 || (c & (c - 1)))
                continue;
            for (k = 0; ((int64_t)1 << k) != c; k++)
                ;
            if (k >= w - 1 && (in->op == IR_SDIV || in->op == IR_SREM))
                continue;   /* 2^(w-1) is negative for a signed division */
            a = ir_res(f, in->a);
            at = j;
            if (in->op == IR_UDIV || in->op == IR_UREM) {
                int udiv = in->op == IR_UDIV;
                int cv = ir_before(f, i, &at, IR_CONST, 64, 0, 0,
                                   udiv ? k : (int64_t)(((uint64_t)c - 1) & mask), o);
                in = &f->b[i].ins[at];  /* (moved by the insertion) */
                in->op = udiv ? IR_LSHR : IR_AND;
                in->b = cv;
            } else if (k == 0) {
                /* by 1: the quotient is a, the remainder 0 */
                if (in->op == IR_SDIV) {
                    in->op = IR_ZEXT;
                    in->b = 0;
                } else {
                    in->op = IR_CONST;
                    in->a = in->b = 0;
                    in->w = 0;
                    in->imm = 0;
                }
            } else {
                int t = ir_before(f, i, &at, IR_ASHR, w, a,
                                  ir_before(f, i, &at, IR_CONST, 64, 0, 0, w - 1, o), 0, o);
                int u = ir_before(f, i, &at, IR_LSHR, w, t,
                                  ir_before(f, i, &at, IR_CONST, 64, 0, 0, w - k, o), 0, o);
                int s = ir_before(f, i, &at, IR_ADD, w, a, u, 0, o);
                if (f->b[i].ins[at].op == IR_SDIV) {
                    int kv = ir_before(f, i, &at, IR_CONST, 64, 0, 0, k, o);
                    in = &f->b[i].ins[at];
                    in->op = IR_ASHR;
                    in->a = s;
                    in->b = kv;
                } else {
                    int m = ir_before(f, i, &at, IR_AND, w, s,
                                      ir_before(f, i, &at, IR_CONST, 64, 0, 0, (int64_t)(~((uint64_t)c - 1) & mask), o),
                                      0, o);
                    b = &f->b[i];
                    in = &b->ins[at];
                    in->op = IR_SUB;
                    in->a = a;
                    in->b = m;
                }
            }
            b = &f->b[i];
            j = at;
            n++;
        }
    }
    return n;
}

/* floor(2^k / d) modulo 2^64 for k < 128 (the bits of 2^k divided one by
   one), and the remainder in *rem */
static uint64_t ir_pow2_div(int k, uint64_t d, uint64_t *rem)
{
    uint64_t q = 0, r = 0, carry;
    int bit;
    for (bit = k; bit >= 0; bit--) {
        carry = r >> 63;
        r = r << 1 | (bit == k);
        q <<= 1;
        if (carry || r >= d) {
            r -= d;
            q |= 1;
        }
    }
    *rem = r;
    return q;
}

/* An unsigned division or remainder of w bits (32 or 64) by a constant d
   that is not a power of two (ir_divpow2 takes those): a multiplication
   by its reciprocal, as Granlund and Montgomery ("Division by invariant
   integers using multiplication", 1994) and gcc do it, which cannot trap,
   so one nothing reads goes too. With 2^(l-1) < d < 2^l and N = w:
     m = ceil(2^(N+l-1) / d) when m*d - 2^(N+l-1) <= 2^(l-1): then
       q = (x * m) >> (N+l-1) for every x < 2^N, m < 2^N;
     else m = ceil(2^(N+l) / d) - 2^N (m*d - 2^(N+l) < d <= 2^l always
       holds, but m takes N+1 bits) and with t = (x * m) >> N,
       q = (t + x) >> l, as (t + ((x - t) >> 1)) >> (l-1) where t + x
       could carry out of 64 bits (N = 64);
     d > 2^(N-1) (l = N): q = x >= d.
   N = 32 multiplies the zero-extended x in 64 bits; N = 64 takes the
   product's high half (IR_UMULH). The remainder is x - q * d. */
static int ir_divconst(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int64_t c;
            uint64_t d, m, rem;
            int w = in->w, l, s, o = in->orig, at, a, x, q, rem_op, shortm;
            if ((in->op != IR_UDIV && in->op != IR_UREM) || in->t != IRT_I64)
                continue;
            if (!ir_constv(f, in->b, &c) || (w != 32 && w != 64))
                continue;
            d = w == 64 ? (uint64_t)c : (uint32_t)c;
            if (d < 3 || !(d & (d - 1)))
                continue;   /* 0 (never here), powers of two: ir_divpow2's */
            for (l = 0; l < w && ((uint64_t)1 << l) < d; l++)
                ;           /* (l = w: d above 2^(w-1)) */
            rem_op = in->op == IR_UREM;
            a = ir_res(f, in->a);
            at = j;
            if (l == w) {
                /* the quotient is 0 or 1 */
                q = ir_before(f, i, &at, IR_ICMP, w, a, ir_before(f, i, &at, IR_CONST, 64, 0, 0, c, o), 0, o);
                f->b[i].ins[at - 1].cc = IRC_UGE;
            } else {
                s = w + l - 1;
                m = ir_pow2_div(s, d, &rem) + 1;
                shortm = d - rem <= ((uint64_t)1 << (l - 1)) && (w == 64 ? m != 0 : m < ((uint64_t)1 << 32));
                if (!shortm)
                    m = ir_pow2_div(w + l, d, &rem) + 1;    /* (modulo 2^64: less 2^64 for w 64) */
                if (w == 32) {
                    if (!shortm)
                        m -= (uint64_t)1 << 32;
                    x = ir_before(f, i, &at, IR_ZEXT, 32, a, 0, 0, o);
                    q = ir_before(f, i, &at, IR_MUL, 64, x, ir_before(f, i, &at, IR_CONST, 64, 0, 0, (int64_t)m, o), 0, o);
                    if (shortm) {
                        q = ir_before(f, i, &at, IR_LSHR, 64, q, ir_before(f, i, &at, IR_CONST, 64, 0, 0, s, o), 0, o);
                    } else {
                        q = ir_before(f, i, &at, IR_LSHR, 64, q, ir_before(f, i, &at, IR_CONST, 64, 0, 0, 32, o), 0, o);
                        q = ir_before(f, i, &at, IR_ADD, 64, q, x, 0, o);
                        q = ir_before(f, i, &at, IR_LSHR, 64, q, ir_before(f, i, &at, IR_CONST, 64, 0, 0, l, o), 0, o);
                    }
                } else {
                    int t = ir_before(f, i, &at, IR_UMULH, 64, a, ir_before(f, i, &at, IR_CONST, 64, 0, 0, (int64_t)m, o), 0, o);
                    if (shortm) {
                        q = l > 1 ? ir_before(f, i, &at, IR_LSHR, 64, t, ir_before(f, i, &at, IR_CONST, 64, 0, 0, l - 1, o), 0, o) : t;
                    } else {
                        int u = ir_before(f, i, &at, IR_SUB, 64, a, t, 0, o);
                        u = ir_before(f, i, &at, IR_LSHR, 64, u, ir_before(f, i, &at, IR_CONST, 64, 0, 0, 1, o), 0, o);
                        u = ir_before(f, i, &at, IR_ADD, 64, u, t, 0, o);
                        q = l > 1 ? ir_before(f, i, &at, IR_LSHR, 64, u, ir_before(f, i, &at, IR_CONST, 64, 0, 0, l - 1, o), 0, o) : u;
                    }
                }
            }
            in = &f->b[i].ins[at];  /* (moved by the insertions) */
            if (rem_op) {
                int p = ir_before(f, i, &at, IR_MUL, w, q, ir_before(f, i, &at, IR_CONST, 64, 0, 0, c, o), 0, o);
                in = &f->b[i].ins[at];
                in->op = IR_SUB;
                in->a = a;
                in->b = p;
            } else {
                in->op = IR_ZEXT;   /* (q < 2^w already: the value as it is) */
                in->a = q;
                in->b = 0;
            }
            j = at;
            n++;
        }
    }
    return n;
}

/* an address whose base is computed by the code: the computation in the
   address itself. A base that is an IR_ADDR (not of the stack pointer,
   which moves) is that address plus the displacement; a 64-bit add is
   base + index (an operand shifted left by 0 to 3 its index times the
   scale, a constant the displacement). The same sum modulo 2^64, as the
   address is. Nothing else changes; what is no longer read goes (ir_dce). */
static int ir_fold_addr(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j], *d, *s;
            IRAddr *m = &in->m;
            int64_t c, disp;
            if (in->op != IR_LOAD && in->op != IR_STORE && in->op != IR_ADDR)
                continue;
            /* a constant index, not negative (the same at any width): in
               the displacement */
            if (m->index && ir_constv(f, ir_res(f, m->index), &c) && c >= 0 && c <= 0x7fffffff) {
                disp = m->disp + c * m->scale;
                if (disp == (int32_t)disp) {
                    m->disp = disp, m->index = 0, m->scale = 1;
                    n++;
                }
            }
            if (m->kind != IRA_VAL || !m->base)
                continue;
            d = ir_def(f, ir_res(f, m->base));
            if (!d)
                continue;
            if (d->op == IR_ADDR && d->m.kind != IRA_SP && d->m.kind != IRA_TLS
                && !(m->index && d->m.index)) {
                IRAddr nm = d->m;
                if (nm.kind == IRA_SYM) {
                    /* (a symbol's offset is its relocation's addend; no
                       index with rip) */
                    if (m->index)
                        continue;
                    disp = nm.rel.addend + m->disp;
                    if (disp != (int32_t)disp)
                        continue;
                    nm.rel.addend = disp;
                    *m = nm;
                    n++;
                    continue;
                }
                disp = nm.disp + m->disp;
                if (disp != (int32_t)disp)
                    continue;
                if (m->index)
                    nm.index = m->index, nm.scale = m->scale;
                nm.disp = disp;
                *m = nm;
                n++;
                continue;
            }
            if (d->op == IR_SUB && d->w == 64 && ir_constv(f, ir_res(f, d->b), &c) && c >= -0x7fffffff
                && c <= 0x7fffffff) {
                /* (a pointer moved back: JS_VALUE_GET_PTR(v) - 8, then a member) */
                disp = m->disp - c;
                if (disp != (int32_t)disp)
                    continue;
                m->base = ir_res(f, d->a), m->disp = disp;
                n++;
                continue;
            }
            if (d->op == IR_ADD && d->w == 64 && !m->index) {
                int a = ir_res(f, d->a), x = ir_res(f, d->b), sc = 1;
                if (ir_constv(f, x, &c)) {
                    disp = c + m->disp;
                    if (disp != (int32_t)disp)
                        continue;
                    m->base = a, m->disp = disp;
                    n++;
                    continue;
                }
                s = ir_def(f, x);
                if (s && s->op == IR_SHL && s->w == 64 && ir_constv(f, s->b, &c) && c >= 0 && c <= 3) {
                    x = ir_res(f, s->a);
                    sc = 1 << c;
                }
                m->base = a, m->index = x, m->scale = sc;
                n++;
            }
        }
    }
    return n;
}

/* ---- constants, dominators, values across blocks, loops ---- */

static int ir_same(IRFunc *f, IRIns *x, IRIns *y);

/* an operation of width w on constants as the IR defines it (the result
   zero-extended from w bits); 0 when it is not one to fold here */
static int ir_eval(int op, int w, int cc, uint64_t a, uint64_t b, uint64_t *r)
{
    uint64_t m = w == 64 ? ~(uint64_t)0 : ((uint64_t)1 << w) - 1;
    int sh = (int)(b & (w == 64 ? 63 : 31));
    int64_t sa = w == 64 ? (int64_t)a : (int64_t)(a << (64 - w)) >> (64 - w);
    int64_t sb = w == 64 ? (int64_t)b : (int64_t)(b << (64 - w)) >> (64 - w);
    a &= m, b &= m;
    switch (op) {
    case IR_ADD: *r = a + b; break;
    case IR_SUB: *r = a - b; break;
    case IR_MUL: *r = a * b; break;
    case IR_AND: *r = a & b; break;
    case IR_OR:  *r = a | b; break;
    case IR_XOR: *r = a ^ b; break;
    case IR_SHL: *r = sh >= w ? 0 : a << sh; break;
    case IR_LSHR: *r = sh >= w ? 0 : a >> sh; break;
    case IR_ASHR: *r = (uint64_t)(sh >= w ? sa >> (w - 1) : sa >> sh); break;
    case IR_NEG: *r = 0 - a; break;
    case IR_NOT: *r = ~a; break;
    case IR_ZEXT: *r = a; break;
    case IR_SEXT: *r = (uint64_t)sa; m = ~(uint64_t)0; break;
    case IR_BSWAP: {
        /* (IR.23: a literal's bytes in memcmp's order) */
        int k;
        if (w != 32 && w != 64)
            return 0;
        for (*r = 0, k = 0; k < w; k += 8)
            *r = *r << 8 | ((a >> k) & 0xff);
        break;
    }
    case IR_ICMP:
        switch (cc) {
        case IRC_EQ: *r = a == b; break;
        case IRC_NE: *r = a != b; break;
        case IRC_SLT: *r = sa < sb; break;
        case IRC_SLE: *r = sa <= sb; break;
        case IRC_SGT: *r = sa > sb; break;
        case IRC_SGE: *r = sa >= sb; break;
        case IRC_ULT: *r = a < b; break;
        case IRC_ULE: *r = a <= b; break;
        case IRC_UGT: *r = a > b; break;
        case IRC_UGE: *r = a >= b; break;
        default:        /* cover: every comparison is above */
            return 0;
        }
        return 1;
    default:
        return 0;
    }
    *r &= m;
    return 1;
}

/* an integer operation with one constant operand that does not need the
   other: x * 0, x & 0 and umulh(x, 0) are 0; x + 0, 0 + x, x - 0, x | 0,
   x ^ 0, x * 1 and shifts by 0 are x (for w < 64 only when x has no bits
   above w: the result is zero-extended from w). 1 when in changed (the
   high half of an unsigned __int128 made from a 64-bit value is 0, and
   gen_opq's cross products by it were multiplied out) */
static int ir_ident_op(int op)
{
    switch (op) {
    case IR_MUL: case IR_AND: case IR_UMULH: case IR_ADD: case IR_OR: case IR_XOR:
    case IR_SUB: case IR_SHL: case IR_LSHR: case IR_ASHR:
        return 1;
    }
    return 0;
}

static int ir_fold_ident(IRFunc *f, IRIns *in)
{
    int64_t c;
    int x, ca = ir_constv(f, in->a, &c);
    uint64_t m = in->w == 64 ? ~(uint64_t)0 : ((uint64_t)1 << in->w) - 1;
    if (ca == ir_constv(f, in->b, &c))
        return 0;                           /* none or both constants */
    if (!ca)
        ir_constv(f, in->b, &c);
    c = (int64_t)((uint64_t)c & m);
    x = ir_res(f, ca ? in->b : in->a);
    switch (in->op) {
    case IR_MUL: case IR_AND: case IR_UMULH:
        if (c != 0 || (in->op == IR_UMULH && in->w != 64))
            break;
        in->op = IR_CONST;
        in->a = in->b = in->c = 0;
        in->w = 0, in->cc = 0;
        in->imm = 0;
        return 1;
    case IR_ADD: case IR_OR: case IR_XOR:
        if (c == 0)
            goto same;
        break;
    case IR_SUB: case IR_SHL: case IR_LSHR: case IR_ASHR:
        if (!ca && c == 0)                  /* (0 - x, 0 << x: not x) */
            goto same;
        break;
    }
    if (in->op == IR_MUL && c == 1)
        goto same;
    return 0;
same:
    if (!x || f->v[x].t != IRT_I64 || (in->w < 64 && ir_zbits(f, x) > in->w))
        return 0;
    ir_alias(f, in, x);
    return 1;
}

/* operations on constants become constants (rotations, divisions, bit
   counts and floating operations are left) */
static int ir_fold_consts(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            int64_t ca, cb = 0;
            uint64_t r;
            int unary = in->op == IR_NEG || in->op == IR_NOT || in->op == IR_ZEXT || in->op == IR_SEXT
                || in->op == IR_BSWAP;
            if (in->t != IRT_I64 || !in->w || !in->a)
                continue;
            if (in->op == IR_INSERT && in->w < 64 && ir_constv(f, in->a, &ca)) {
                /* a's bits above w: kept; none there, b's low w bits alone */
                uint64_t m = ((uint64_t)1 << in->w) - 1;
                if (ir_constv(f, in->b, &cb)) {
                    in->op = IR_CONST;
                    in->imm = (int64_t)(((uint64_t)ca & ~m) | ((uint64_t)cb & m));
                    in->a = in->b = in->c = 0;
                    in->w = 0, in->cc = 0;
                    n++;
                } else if (((uint64_t)ca & ~m) == 0) {
                    in->op = IR_ZEXT;
                    in->a = in->b;
                    in->b = 0;
                    n++;
                }
                continue;
            }
            if (ir_ident_op(in->op) && !in->rel.sym && ir_fold_ident(f, in)) {
                n++;
                continue;
            }
            if (in->op == IR_SELECT && in->t == IRT_I64 && in->dst) {
                /* x == 0 ? w : tzcnt.w x (lzcnt): the count, which is w
                   for 0 (BMI1's tzcnt, LZCNT's lzcnt: the IR's only
                   counts; bsf and bsr are not lifted as these) */
                IRIns *c = ir_def(f, ir_res(f, in->a)), *d;
                int eq = c && c->op == IR_ICMP && c->cc == IRC_EQ;
                int64_t z, k;
                if (c && c->op == IR_ICMP && (c->cc == IRC_EQ || c->cc == IRC_NE) && ir_constv(f, c->b, &z) && !z
                    && (d = ir_def(f, ir_res(f, eq ? in->c : in->b))) && (d->op == IR_TZCNT || d->op == IR_LZCNT)
                    && d->w == c->w && ir_res(f, d->a) == ir_res(f, c->a) && d->dst
                    && ir_constv(f, eq ? in->b : in->c, &k) && k == d->w) {
                    ir_alias(f, in, d->dst);
                    n++;
                    continue;
                }
            }
            if (in->op == IR_ICMP && in->b && ir_res(f, in->a) == ir_res(f, in->b)) {
                /* a value against itself (the overflow builtins' low
                   halves: (W)(T)P != P of a 128-bit P) */
                in->op = IR_CONST;
                in->imm = in->cc == IRC_EQ || in->cc == IRC_SLE || in->cc == IRC_SGE || in->cc == IRC_ULE
                    || in->cc == IRC_UGE;
                in->a = in->b = in->c = 0;
                in->w = 0, in->cc = 0;
                n++;
                continue;
            }
            if (!ir_constv(f, in->a, &ca) || (!unary && !ir_constv(f, in->b, &cb)))
                continue;
            if (!ir_eval(in->op, in->w, in->cc, (uint64_t)ca, (uint64_t)cb, &r))
                continue;
            in->op = IR_CONST;
            in->a = in->b = in->c = 0;
            in->w = 0, in->cc = 0;
            in->imm = (int64_t)r;
            n++;
        }
    }
    return n;
}

/* sums of constants joined: (x + c1) + c2 one addition of x (x - c1, a
   constant either side of an add, c2 subtracted; the same width, which
   wraps alike), and an address plus a constant one address ((size + 8) - 1:
   lea 8, sub 1; &rt->state + 0x1f0: lea 0x48, add 0x1f0). The first sum
   stays for its other readers */
static int ir_reassoc(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *d;
            int64_t c1, c2, k;
            int a, b, x, ca, cv, orig;
            if ((in->op != IR_ADD && in->op != IR_SUB) || in->t != IRT_I64 || in->rel.sym || !in->dst)
                continue;
            a = ir_res(f, in->a), b = ir_res(f, in->b);
            if (ir_constv(f, b, &c2))
                x = a;
            else if (in->op == IR_ADD && ir_constv(f, a, &c2))
                x = b;
            else
                continue;
            if (in->op == IR_SUB)
                c2 = (int64_t)(0 - (uint64_t)c2);
            d = ir_def(f, x);
            if (!d || d->rel.sym)
                continue;
            if (d->op == IR_ADDR && in->op == IR_ADD && in->w == 64 && (d->m.kind == IRA_VAL || d->m.kind == IRA_SYM)) {
                /* (a symbol's offset is its relocation's addend) */
                int64_t disp = (d->m.kind == IRA_SYM ? d->m.rel.addend : d->m.disp) + c2;
                if (disp != (int32_t)disp)
                    continue;
                {
                    IRAddr m = d->m;
                    if (m.kind == IRA_SYM)
                        m.rel.addend = disp;
                    else
                        m.disp = disp;
                    in->op = IR_ADDR;
                    in->a = in->b = in->c = 0;
                    in->m = m;
                }
                n++;
                continue;
            }
            if ((d->op != IR_ADD && d->op != IR_SUB) || d->w != in->w || d->t != IRT_I64)
                continue;
            ca = ir_constv(f, d->b, &c1);
            if (ca)
                cv = ir_res(f, d->a);
            else if (d->op == IR_ADD && ir_constv(f, d->a, &c1))
                cv = ir_res(f, d->b);
            else
                continue;
            if (!cv || f->v[cv].t != IRT_I64)
                continue;
            if (d->op == IR_SUB)
                c1 = (int64_t)(0 - (uint64_t)c1);
            k = (int64_t)((uint64_t)c1 + (uint64_t)c2);
            if (in->w < 64)
                k = (int64_t)((uint64_t)k & (((uint64_t)1 << in->w) - 1));
            orig = in->orig;
            {
                int at = j, kv = ir_before(f, i, &at, IR_CONST, 64, 0, 0, k, orig);
                j = at;
                in = &f->b[i].ins[j];   /* (moved by the insertion) */
                in->op = IR_ADD;
                in->a = cv, in->b = kv;
            }
            n++;
        }
    return n;
}

/* dominators (Cooper, Harvey and Kennedy): idom[b], blocks in reverse
   postorder (rpo, its length the reachable blocks'); unreachable blocks
   -1. 1 when it worked */
static int ir_doms(IRFunc *f, int *idom, int *rpo, int *nrpo, int *order)
{
    int nb = f->nblocks, i, k, n = 0, changed = 1;
    int *stack = pecc_malloc((nb + 1) * sizeof *stack), *edge = pecc_mallocz(nb * sizeof *edge);
    char *seen = pecc_mallocz(nb);
    int sp = 0, *post = pecc_malloc(nb * sizeof *post), npost = 0;
    /* depth first from the entry: postorder */
    stack[sp++] = 0;
    seen[0] = 1;
    while (sp) {
        int b = stack[sp - 1];
        IRBlock *x = &f->b[b];
        int ns = x->term == IRT_CBR ? 2 : x->term == IRT_BR ? 1 : 0;
        if (edge[b] < ns) {
            int s = x->succ[edge[b]++].to;
            if (!seen[s]) {
                seen[s] = 1;
                stack[sp++] = s;
            }
        } else {
            post[npost++] = b;
            sp--;
        }
    }
    for (i = 0; i < npost; i++)
        rpo[i] = post[npost - 1 - i];
    *nrpo = npost;
    for (i = 0; i < nb; i++)
        order[i] = -1, idom[i] = -1;
    for (i = 0; i < npost; i++)
        order[rpo[i]] = i;
    idom[0] = 0;
    while (changed) {
        changed = 0;
        for (i = 1; i < npost; i++) {
            int b = rpo[i], nd = -1;
            IRBlock *x = &f->b[b];
            for (k = 0; k < x->npred; k++) {
                int p = x->pred[k];
                if (idom[p] < 0)
                    continue;
                if (nd < 0)
                    nd = p;
                else {
                    int a1 = p, a2 = nd;
                    while (a1 != a2) {
                        while (order[a1] > order[a2])
                            a1 = idom[a1];
                        while (order[a2] > order[a1])
                            a2 = idom[a2];
                    }
                    nd = a1;
                }
            }
            if (nd >= 0 && idom[b] != nd) {
                idom[b] = nd;
                changed = 1;
            }
        }
    }
    (void)n;
    pecc_free(stack);
    pecc_free(edge);
    pecc_free(seen);
    pecc_free(post);
    return 1;
}

/* the dominator tree's depth-first numbers: a dominates b exactly when
   pre[a] <= pre[b] and post[b] <= post[a] (unreachable blocks: -1) */
static void ir_domnum(IRFunc *f, int *idom, int *pre, int *post)
{
    int nb = f->nblocks, i, n = 0, sp = 0;
    int *first = pecc_malloc(nb * sizeof *first), *next = pecc_malloc(nb * sizeof *next);
    int *stack = pecc_malloc((nb + 1) * sizeof *stack), *cur = pecc_malloc(nb * sizeof *cur);
    for (i = 0; i < nb; i++)
        first[i] = -1, next[i] = -1, pre[i] = post[i] = -1;
    for (i = nb - 1; i > 0; i--)
        if (idom[i] >= 0 && idom[i] != i) {
            next[i] = first[idom[i]];
            first[idom[i]] = i;
        }
    stack[sp++] = 0;
    cur[0] = first[0];
    pre[0] = n++;
    while (sp) {
        int b = stack[sp - 1], c = cur[b];
        if (c >= 0) {
            cur[b] = next[c];
            pre[c] = n++;
            cur[c] = first[c];
            stack[sp++] = c;
        } else {
            post[b] = n++;
            sp--;
        }
    }
    pecc_free(first);
    pecc_free(next);
    pecc_free(stack);
    pecc_free(cur);
}

static int ir_dom_fast(int *pre, int *post, int a, int b)
{
    return pre[a] >= 0 && pre[b] >= 0 && pre[a] <= pre[b] && post[b] <= post[a];
}

/* whether block a dominates block b */
static int ir_dominates(int *idom, int a, int b)
{
    while (b != a) {
        if (b == 0 || idom[b] < 0)
            return a == b;
        b = idom[b];
    }
    return 1;
}

/* a branch on a condition a branch above it decided (IR.18: inlining makes
   them, js_malloc_rt's size == 0 and js_arena_malloc's): block b branching
   on value c, an ancestor a in the dominator tree branching on c too, one
   of a's ways the only way into a block s that dominates b: c is known in b
   (true when that way is a's taken one) and b jumps. The test made once is
   then read by one branch (no setcc, movzx, test for two). The number of
   branches made jumps */
static void ir_pred_drop(IRFunc *f, int bi, int p);

static int ir_dom_branch(IRFunc *f)
{
    int nb = f->nblocks, b, n = 0, nrpo = 0;
    int *idom, *rpo, *order;
    if (nb < 3)
        return 0;
    idom = pecc_malloc(nb * sizeof *idom);
    rpo = pecc_malloc(nb * sizeof *rpo);
    order = pecc_malloc(nb * sizeof *order);
    if (!ir_doms(f, idom, rpo, &nrpo, order))
        goto out;
    for (b = 1; b < nb; b++) {
        IRBlock *B = &f->b[b];
        int c, a, e, known = -1;
        if (B->term != IRT_CBR || idom[b] < 0 || B->ibr || B->succ[0].to == B->succ[1].to
            || !(c = ir_res(f, B->cond)))
            continue;
        for (a = idom[b]; a >= 0 && known < 0; a = a == 0 ? -1 : idom[a]) {
            IRBlock *A = &f->b[a];
            if (A->term != IRT_CBR || A->ibr || ir_res(f, A->cond) != c || A->succ[0].to == A->succ[1].to)
                continue;
            for (e = 0; e < 2; e++) {
                int s = A->succ[e].to;
                if (f->b[s].npred == 1 && f->b[s].pred[0] == a && ir_dominates(idom, s, b)) {
                    known = e;
                    break;
                }
            }
            if (a == 0)
                break;
        }
        if (known < 0)
            continue;
        /* b jumps the way c already went: the other way's edge goes */
        {
            IREdge keep = B->succ[known], drop = B->succ[!known];
            ir_pred_drop(f, drop.to, b);
            pecc_free(drop.args);
            B->term = IRT_BR, B->cond = 0;
            B->succ[0] = keep;
            memset(&B->succ[1], 0, sizeof B->succ[1]);
            n++;
        }
    }
out:
    pecc_free(idom), pecc_free(rpo), pecc_free(order);
    return n;
}

/* an operation with no effect, no trap, no memory and no place of its own
   (it may be computed earlier, or once for two) */
/* IR.5 (-fopt-irloops): constants through branches (sparse conditional
   constant propagation, Wegman and Zadeck, as rounds over the blocks):
   each integer value unknown, a constant or varying; a block runs when an
   edge that runs leads to it; a conditional branch on a constant runs
   one way only; a block parameter is the meet of its arguments on the
   edges that run. Then a value found constant is that constant (made in
   the entry block), a parameter one dropped, a branch on one a jump. The
   number of changes */
static void ir_count_uses(IRFunc *f, int *uses);
static void ir_pred_drop(IRFunc *f, int bi, int p);

static int ir_sccp(IRFunc *f)
{
    int nb = f->nblocks, nv = f->nvals, i, j, k, e, round, changed = 1, n = 0, cx;
    int64_t ck = 0;
    unsigned char *lat = pecc_mallocz(nv + 1), *exb = pecc_mallocz(nb), *exe = pecc_mallocz(2 * nb);
    uint64_t *val = pecc_mallocz((nv + 1) * sizeof *val);
#define LAT(v_) (lat[ir_res(f, (v_))])
#define VAL(v_) (val[ir_res(f, (v_))])
    /* (1 a constant, 2 varying; anything not an integer is varying) */
    for (i = 1; i < nv; i++)
        if (f->v[i].t != IRT_I64)
            lat[i] = 2;
    exb[0] = 1;
    for (round = 0; round < 40 && changed; round++) {
        changed = 0;
        for (i = 0; i < nb; i++) {
            IRBlock *b = &f->b[i];
            if (!exb[i])
                continue;
            /* parameters: the meet over the edges that run */
            for (k = 0; k < b->nparam; k++) {
                int p = b->param[k], q;
                unsigned char l = lat[p];
                uint64_t c = val[p];
                if (l == 2)
                    continue;
                for (q = 0; q < b->npred && l != 2; q++) {
                    IRBlock *pb = &f->b[b->pred[q]];
                    for (e = 0; e < (pb->term == IRT_CBR ? 2 : pb->term == IRT_BR ? 1 : 0) && l != 2; e++) {
                        int a;
                        if (pb->succ[e].to != i || !exe[2 * b->pred[q] + e] || k >= pb->succ[e].nargs)
                            continue;
                        a = ir_res(f, pb->succ[e].args[k]);
                        if (!a || lat[a] == 0)
                            continue;
                        if (lat[a] == 2 || (l == 1 && val[a] != c))
                            l = 2;
                        else
                            l = 1, c = val[a];
                    }
                }
                if (l != lat[p] || (l == 1 && c != val[p])) {
                    lat[p] = l, val[p] = c;
                    changed = 1;
                }
            }
            for (j = 0; j < b->nins; j++) {
                IRIns *in = &b->ins[j];
                unsigned char l = 2;
                uint64_t r = 0;
                if (!in->dst || in->op == IR_NOP || lat[in->dst] == 2)
                    continue;
                if (in->op == IR_CONST && !in->rel.sym)
                    l = 1, r = (uint64_t)in->imm;
                else if (in->op == IR_SELECT && in->t == IRT_I64 && LAT(in->a) == 1) {
                    int s = VAL(in->a) ? in->b : in->c;
                    l = LAT(s), r = VAL(s);
                } else if (in->t == IRT_I64 && in->w && in->a
                           && (in->op == IR_ADD || in->op == IR_SUB || in->op == IR_MUL || in->op == IR_AND
                               || in->op == IR_OR || in->op == IR_XOR || in->op == IR_SHL || in->op == IR_LSHR
                               || in->op == IR_ASHR || in->op == IR_NEG || in->op == IR_NOT || in->op == IR_ZEXT
                               || in->op == IR_SEXT || in->op == IR_ICMP)) {
                    int unary = in->op == IR_NEG || in->op == IR_NOT || in->op == IR_ZEXT || in->op == IR_SEXT;
                    unsigned char la = LAT(in->a), lb = unary ? 1 : LAT(in->b);
                    if (la == 2 || lb == 2)
                        l = 2;
                    else if (la == 0 || lb == 0)
                        l = 0;
                    else if (ir_eval(in->op, in->w, in->cc, VAL(in->a), unary ? 0 : VAL(in->b), &r))
                        l = 1;
                }
                if (l != lat[in->dst] || (l == 1 && r != val[in->dst])) {
                    if (lat[in->dst] == 1 && l == 1)
                        l = 2;  /* (two constants: varying; never so, once rounds are done) */
                    if (l > lat[in->dst] || l == 2) {
                        lat[in->dst] = l, val[in->dst] = r;
                        changed = 1;
                    }
                }
            }
            /* the edges that run */
            for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
                int on = 1;
                if (b->term == IRT_CBR) {
                    unsigned char l = LAT(b->cond);
                    if (l == 0)
                        on = 0;
                    else if (l == 1)
                        on = (VAL(b->cond) != 0) == (e == 0);
                }
                if (on && !exe[2 * i + e]) {
                    exe[2 * i + e] = 1;
                    changed = 1;
                }
                if (on && !exb[b->succ[e].to]) {
                    exb[b->succ[e].to] = 1;
                    changed = 1;
                }
            }
        }
    }
    if (changed)
        goto out;   /* (no fixed point: nothing changes) */
    /* the constants: made in the entry block, values found constant are
       them; a branch on one, a jump */
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (!exb[i])
            continue;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (!in->dst || lat[in->dst] != 1 || in->op == IR_CONST || f->v[in->dst].t != IRT_I64
                || ir_effect(in) || in->op == IR_CALLRES || in->op == IR_ENTRY)
                continue;
            in->op = IR_CONST, in->imm = (int64_t)val[in->dst];
            in->a = in->b = in->c = 0, in->w = 0, in->cc = 0;
            memset(&in->m, 0, sizeof in->m);
            n++;
        }
        for (k = 0; k < b->nparam; k++) {
            int p = b->param[k], at = 0, cv;
            if (lat[p] != 1 || f->v[p].t != IRT_I64)
                continue;
            cv = ir_before(f, 0, &at, IR_CONST, 64, 0, 0, (int64_t)val[p], f->b[0].start);
            b = &f->b[i];
            f->v[p].replaced = cv;
            ir_drop_param(f, i, k);
            k--;
            n++;
        }
        /* (the condition may be a parameter this loop just made a
           constant, here or in a block before: a value past the arrays,
           with the constant in its instruction) */
        cx = b->term == IRT_CBR ? ir_res(f, b->cond) : 0;
        if (cx && (cx >= nv ? ir_constv(f, cx, &ck) : lat[cx] == 1)) {
            int keep = (cx >= nv ? ck != 0 : val[cx] != 0) ? 0 : 1, drop = 1 - keep;
            if (b->succ[0].to != b->succ[1].to)
                ir_pred_drop(f, b->succ[drop].to, i);
            else
                ir_pred_drop(f, b->succ[drop].to, i);
            if (keep == 1) {
                IREdge t = b->succ[0];
                b->succ[0] = b->succ[1];
                b->succ[1] = t;
            }
            b->succ[1].nargs = 0;
            b->term = IRT_BR;
            b->cond = 0;
            n++;
        }
    }
    /* a block that never runs: nothing (its instructions nops, no way
       out, no longer its successors' predecessor), so that no edge out of
       it passes a value a later pass takes away (the inliner copied such
       an edge: a value defined nowhere) */
    for (i = 1; i < nb && n; i++) {
        IRBlock *b = &f->b[i];
        if (exb[i] || b->ibr || b->term == IRT_STOP)
            continue;
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op != IR_NOP) {
                b->ins[j].op = IR_NOP;
                b->ins[j].dst = 0;
                b->ins[j].a = b->ins[j].b = b->ins[j].c = 0;
                b->ins[j].naux = 0;
            }
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
            ir_pred_drop(f, b->succ[e].to, i);
            b->succ[e].nargs = 0;
        }
        b->term = IRT_STOP;
        b->cond = 0;
        b->nret = 0;
    }
out:
#undef LAT
#undef VAL
    pecc_free(lat);
    pecc_free(val);
    pecc_free(exb);
    pecc_free(exe);
    return n;
}

/* IR.5 (-fopt-irloops): jump threading. A block that does nothing but
   branch on one of its parameters (or on one compared with a constant: its
   only instruction but constants, IR.19), reached by an edge that passes that parameter a
   constant: the edge goes straight to the way the branch takes, with the
   arguments that way gives (the block's parameters as the edge passes
   them; any other value the way passes dominates the block, so the edge's
   source too). The number of edges moved */
static void ir_add_pred(IRFunc *f, int to, int from);

static int ir_jthread(IRFunc *f)
{
    int i, n = 0, e, k, q;
    int *uses = NULL;
    for (i = 1; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        IRIns *c = NULL;
        int pk = -1, cnt = 0, j;
        int64_t cc = 0;
        if (b->term != IRT_CBR || !b->nparam || b->ibr)
            continue;
        /* (IR.19: constants in it too, as the comparison's or a way's
           argument: html_space's bool made 0 or 1 and tested again) */
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op != IR_NOP && !(b->ins[j].op == IR_CONST && !b->ins[j].rel.sym)) {
                cnt++;
                c = &b->ins[j];
            }
        if (cnt > 1 || (cnt == 1 && !(c->op == IR_ICMP && c->dst == ir_res(f, b->cond) && c->t == IRT_I64
                                       && ir_constv(f, c->b, &cc))))
            continue;
        for (k = 0; k < b->nparam; k++)
            if (b->param[k] == (cnt ? ir_res(f, c->a) : ir_res(f, b->cond)))
                pk = k;
        if (pk < 0)
            continue;
        /* (the ways' arguments: the block's parameters or values from
           elsewhere, never its comparison) */
        for (e = 0; e < 2; e++)
            for (k = 0; k < b->succ[e].nargs; k++)
                if (cnt && ir_res(f, b->succ[e].args[k]) == c->dst)
                    pk = -1;
        if (pk < 0 || b->succ[0].to == i || b->succ[1].to == i)
            continue;
        /* (no parameter of the block read anywhere but its test and the
           arguments of its ways: an edge that passes it by leaves none
           of them without a value in the blocks it dominates) */
        if (!uses) {
            uses = pecc_mallocz(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
        }
        for (k = 0; k < b->nparam; k++) {
            int p = b->param[k], local = 0, a;
            if (cnt && ir_res(f, c->a) == p)
                local++;
            if (ir_res(f, b->cond) == p)
                local++;
            for (e = 0; e < 2; e++)
                for (a = 0; a < b->succ[e].nargs; a++)
                    if (ir_res(f, b->succ[e].args[a]) == p)
                        local++;
            if (uses[p] != local)
                break;
        }
        if (k < b->nparam)
            continue;
        /* (nor the comparison read anywhere but the block's own branch: a
           block the way leads to that branches on it again, as
           vpx_thread.c's reset, would read it on an edge that never made
           it; -fopt-check's verifier found the use it no longer dominated) */
        if (cnt && uses[c->dst] != 1)
            continue;
        /* (its constants read nowhere but in it and on its ways: an edge
           that passes it by takes a copy of one it passes on) */
        for (j = 0; j < b->nins; j++) {
            IRIns *kc = &b->ins[j];
            int local = 0, a;
            if (kc->op != IR_CONST || kc->rel.sym || !kc->dst)
                continue;
            if (cnt && (ir_res(f, c->a) == kc->dst || ir_res(f, c->b) == kc->dst))
                local++;
            for (e = 0; e < 2; e++)
                for (a = 0; a < b->succ[e].nargs; a++)
                    if (ir_res(f, b->succ[e].args[a]) == kc->dst)
                        local++;
            if (uses[kc->dst] != local)
                break;
        }
        if (j < b->nins)
            continue;
        for (q = 0; q < b->npred; q++) {
            int s = b->pred[q], se;
            IRBlock *sb = &f->b[s];
            if (s == i)
                continue;
            for (se = 0; se < (sb->term == IRT_CBR ? 2 : sb->term == IRT_BR ? 1 : 0); se++) {
                IREdge *x = &sb->succ[se];
                int64_t v;
                uint64_t r;
                int way, a, *args;
                if (x->to != i || pk >= x->nargs || !ir_constv(f, x->args[pk], &v))
                    continue;
                if (sb->term == IRT_CBR && sb->succ[0].to == sb->succ[1].to)
                    continue;
                if (cnt) {
                    if (!ir_eval(IR_ICMP, c->w, c->cc, (uint64_t)v, (uint64_t)cc, &r))
                        continue;
                    way = r ? 0 : 1;
                } else
                    way = v ? 0 : 1;
                /* the way's arguments, the block's parameters replaced by
                   what this edge passes */
                args = pecc_malloc((b->succ[way].nargs + 1) * sizeof *args);
                for (a = 0; a < b->succ[way].nargs; a++) {
                    int w = ir_res(f, b->succ[way].args[a]), m;
                    IRIns *kd;
                    for (m = 0; m < b->nparam; m++)
                        if (b->param[m] == w)
                            w = ir_res(f, x->args[m]);
                    if (w && f->v[w].block == i && (kd = ir_def(f, w)) && kd->op == IR_CONST) {
                        /* (one of the block's constants: a copy in the
                           edge's source, which the block no longer
                           dominates) */
                        IRIns kc = *kd;
                        kc.dst = 0;
                        w = ir_insert(f, s, f->b[s].nins, &kc);
                        b = &f->b[i], sb = &f->b[s], x = &sb->succ[se];
                    }
                    args[a] = w;
                }
                x->to = b->succ[way].to;
                x->nargs = b->succ[way].nargs;
                x->args = args;
                ir_pred_drop(f, i, s);
                ir_add_pred(f, x->to, s);
                n++;
                pecc_free(uses), uses = NULL;  /* (the edges changed: counted again) */
                q = -1;     /* (the predecessors changed: again) */
                break;
            }
        }
    }
    pecc_free(uses);
    return n;
}

/* ---- IR.6 (-fopt-irloops): what a loop's counter is known to be ----

   ir_small(v): v's low 32 bits, signed, lie in [0, 2^31 - 1], with its
   largest value (or -1: not known). A constant there; a value zero above
   30 bits; a block parameter p whose every argument is such a value or p
   plus a constant step on an edge only a test leads to: x < K or x <= K
   (signed, 32 bits; K a constant, or any n when the step is 1 and x is p
   or p + 1), x being p, p plus the step, or p plus another constant d,
   the largest p then K' - d (K' = K - 1 for <) and the edge's value that
   plus the step, every sum no larger than 2^31 - 1. From the code alone
   (no C rule on overflow). */
static int64_t ir_small(IRFunc *f, int v, int *idom, unsigned char *busy, int depth);

/* the test the edge from s (its k-th way) is taken under, on p, u (p's
   step added) or p + d: the largest value p has there (after the test),
   or -1; *dd: the constant x adds to p */
static int64_t ir_guard(IRFunc *f, int s, int k, int p, int u, int64_t step, int64_t *dd, int *idom)
{
    int g = s, prev = -1, hops;
    for (hops = 0; g >= 0 && hops < 64; hops++) {
        IRBlock *b = &f->b[g];
        if (b->term == IRT_CBR && (g != s || k == 0) && (g == s || b->succ[0].to == prev)
            && (g == s || f->b[prev].npred == 1)) {
            IRIns *c = ir_def(f, ir_res(f, b->cond)), *xd;
            int64_t K, d = -1;
            if (c && c->op == IR_ICMP && c->w == 32 && (c->cc == IRC_SLT || c->cc == IRC_SLE)) {
                int x = ir_res(f, c->a);
                if (x == p)
                    d = 0;
                else if (x == u)
                    d = step;
                else if ((xd = ir_def(f, x)) && xd->op == IR_ADD && xd->w == 32 && ir_res(f, xd->a) == p
                         && ir_constv(f, xd->b, &K) && K >= 0 && K < 0x40000000)
                    d = K;
                if (d >= 0) {
                    *dd = d;
                    if (ir_constv(f, c->b, &K)) {
                        K = (int32_t)K;
                        if (c->cc == IRC_SLT)
                            K--;
                        return K - d;
                    }
                    if (c->cc == IRC_SLT && step == 1 && d <= 1)
                        return 0x7ffffffeLL - d;
                }
            }
        }
        if (g == 0 || idom[g] == g)
            break;
        prev = g;
        g = idom[g];
    }
    return -1;
}

static int64_t ir_small(IRFunc *f, int v, int *idom, unsigned char *busy, int depth)
{
    int64_t c;
    v = ir_res(f, v);
    if (!v || depth > 8 || f->v[v].t != IRT_I64)
        return -1;
    if (ir_constv(f, v, &c))
        return c >= 0 && c <= 0x7fffffff ? c : -1;
    if (f->v[v].kind == 1) {
        IRBlock *h = &f->b[f->v[v].block];
        int k, i, e, ok = 1;
        int64_t M = 0, need = 0;
        if (busy[v])
            return -1;
        for (k = 0; k < h->nparam && h->param[k] != v; k++)
            ;
        if (k == h->nparam)
            return -1;
        busy[v] = 1;
        for (i = 0; i < h->npred && ok; i++) {
            int s = h->pred[i];
            IRBlock *sb = &f->b[s];
            for (e = 0; e < (sb->term == IRT_CBR ? 2 : sb->term == IRT_BR ? 1 : 0) && ok; e++) {
                int u;
                IRIns *d;
                int64_t st, top, dd = 0;
                if (sb->succ[e].to != f->v[v].block || k >= sb->succ[e].nargs)
                    continue;
                u = ir_res(f, sb->succ[e].args[k]);
                d = ir_def(f, u);
                if (d && d->op == IR_ADD && d->w == 32 && ir_res(f, d->a) == v && ir_constv(f, d->b, &st)
                    && st >= 1 && st < 0x40000000) {
                    top = ir_guard(f, s, sb->term == IRT_CBR ? e : 0, v, u, st, &dd, idom);
                    if (top < 0)
                        ok = 0;
                    else {
                        /* p there is at most top, the edge's value top + step
                           (made there, under the test: no wrap when it is at
                           most 2^31 - 1); a sum the test reads (p + d) is
                           made for any p, up to M: need */
                        if (top + st > M)
                            M = top + st;
                        if (dd > need)
                            need = dd;
                    }
                } else {
                    int64_t m = ir_small(f, u, idom, busy, depth + 1);
                    if (m < 0)
                        ok = 0;
                    else if (m > M)
                        M = m;
                }
            }
        }
        busy[v] = 0;
        /* (no sum of p made wraps: p + the step, p + d) */
        if (!ok || M + need > 0x7fffffffLL || M > 0x7fffffffLL)
            return -1;
        return M;
    }
    {
        /* a sum of small values that stays below 2^31 (a[i + 1]) */
        IRIns *d = ir_def(f, v);
        if (d && d->op == IR_ADD && d->w == 32) {
            int64_t ma = ir_small(f, d->a, idom, busy, depth + 1), mb = ma < 0 ? -1 : ir_small(f, d->b, idom, busy, depth + 1);
            if (ma >= 0 && mb >= 0 && ma + mb <= 0x7fffffffLL)
                return ma + mb;
        }
    }
    return ir_zbits(f, v) <= 30 ? 0x3fffffff : -1;
}

/* IR.8 (-fopt-irrange): comparisons decided by what is known where they
   stand. Personal C's checks (an index below a length, a divisor not 0:
   PERSONALC.md 4.4, 4.9) that a guard before them or the making of the
   index already decides go, with their branch and the failing call; any
   comparison of C a guard decides goes the same way (PECC-IR.md IR.8).

   Every value is a natural number below 2^64; the rules are about those
   numbers, not about C's types. Three conventions hold throughout, and a
   rule read without them is unsound:
   * an operation of width w reads low_w(x) = x mod 2^w of an operand.
     "x fits in w bits" is hi(x) < 2^w, and then low_w(x) is x; of an
     operand that does not fit, all that is kept is low_w(x) <=
     min(hi(x), 2^w - 1) (rr_low);
   * the operations ir_zbits gives a width below 64 make a result below
     2^w: whatever a rule finds for one is cut to [0, 2^w - 1] (the end
     of rr_make); for the others (a sign extension, a call's result, a
     value the function was entered with) nothing is assumed;
   * a constant is the natural number its bits are (low_w of it in an
     operation of width w), never a signed one; the prover's k is an
     int64_t, and nothing is proven when it or a constant added to it is
     RR_KMAX or more in size.

   Facts (rr_gather): at block b, the conditions of the branches that must
   have gone a known way to reach b: b and each block on its dominator
   chain that has one predecessor, ending in a conditional branch with two
   different successors, gives that branch's condition (true on the taken
   way). The edge dominates b, and a condition's value cannot be made
   again between the edge and b without passing the edge again, so the
   fact holds at b. Ranges (rr_rng): an interval [lo, hi] for a value at
   b, by the instruction that makes it, narrowed by b's facts. Relations
   (rr_le): "a + k <= b" as integers, proven from ranges, from how a and b
   are made, and through facts. A comparison either decides is a
   constant, a branch on it a jump; with -fopt-range-trap the comparison
   stays and the way it cannot go is a trap (ud2), so that a wrong rule
   stops the program where it was wrong. */
#define RR_DEPTH 4
#define RR_NAS 4               /* OPTI_IRINDUCT: claims proven by induction at once (rr_induct) */
#define RR_STEPS 80            /* rr_rng and rr_le calls for a comparison's ranges, again for its relations */
#define RR_FSTEPS 2000000L      /* for one function */
#define RR_KMAX ((int64_t)1 << 62)

typedef struct RRng { uint64_t lo, hi; } RRng;
/* a fact: cc (IRC_EQ, IRC_NE, IRC_ULT, IRC_ULE, IRC_SLT, IRC_SLE) of a and b, w bits */
/* (g: the block it holds in; sa, sb: b's operands when b is a difference;
   k: of IRC_ULE, a + k <= b, an entry fact's, else 0) */
typedef struct RFact { unsigned char cc, w; int a, b, g, sa, sb; int64_t k; } RFact;

typedef struct RCtx {
    IRFunc *f;
    int nb, nv;
    int *idom;
    int *pre, *post;            /* the dominator tree's numbers (ir_domnum) */
    RFact *fact;                /* every block's facts, found once */
    int nfact, afact, curg;
    /* the facts that name a value (as a or b, or as an operand of b when
       b is a difference: rule 6): from head[v] along ref[].next */
    int *head, *cnt;            /* (cnt[v]: how many) */
    struct RRef { int fact, next; } *ref;
    int nref, aref;
    /* block b's own facts: fn[b] from fact[fs[b]]; fup[b]: the nearest
       block above b on its dominator chain with facts of its own (-1:
       none), fdep[b]: how many blocks with facts the chain has, b's own */
    int *fs, *fn, *fup, *fdep;
    unsigned char *busy;        /* block parameters whose range is being found */
    unsigned char *sbusy;       /* ir_small's */
    int64_t *small;             /* ir_small of a parameter (-2: not asked yet) */
    int steps, maxsteps;        /* (RR_STEPS; more with the trap, which keeps every branch it decides) */
    long fsteps;
    long cyc;                   /* parameters read while their range was being found */
    /* rr_le's answers in one comparison's search (lgen: its number) */
    struct RLe { int a, b, blk, gen; int64_t k; signed char rem; char res; } *lememo;
    int lgen;
    /* rr_rng's answers by value and block, with the depth each was found
       at (one found deeper knows less). An answer stays true for the
       whole pass: what the pass changes only takes ways away (a branch
       made a jump, a comparison its constant) */
    struct RMemo { int v, b, d; RRng r; } *memo;
    int nmemo, amemo;           /* (amemo a power of two; v 0: free) */
    /* OPTI_IRCALLERS: facts [0, nentry) are f->callf's, of the entry
       values; erng[v] of an entry value, what its callers pass (when
       eon[v]) */
    int nentry;
    RRng *erng;
    unsigned char *eon;
    /* OPTI_IRINDUCT: rr_induct's claims being proven, a + k <= b on
       every way into h, taken as the hypothesis meanwhile (no proof
       found while there is one is kept in lememo) */
    struct { int a, b, h; int64_t k; } as[RR_NAS];
    int nas;
    unsigned char ind;          /* rule 7 tried (rr_decide's second search) */
} RCtx;

static struct RMemo *rr_memo(RCtx *c, int v, int b)
{
    unsigned h;
    if (!c->amemo)
        return NULL;
    h = ((unsigned)v * 2654435761u ^ (unsigned)b * 40503u) & (unsigned)(c->amemo - 1);
    while (c->memo[h].v && !(c->memo[h].v == v && c->memo[h].b == b))
        h = (h + 1) & (unsigned)(c->amemo - 1);
    return &c->memo[h];
}

static void rr_memo_put(RCtx *c, int v, int b, int d, RRng r)
{
    struct RMemo *m;
    if (c->nmemo * 2 >= c->amemo) {
        struct RMemo *old = c->memo;
        int n = c->amemo, i;
        c->amemo = n ? n * 2 : 256;
        c->memo = pecc_mallocz(c->amemo * sizeof *c->memo);
        c->nmemo = 0;
        for (i = 0; i < n; i++)
            if (old[i].v) {
                m = rr_memo(c, old[i].v, old[i].b);
                *m = old[i];
                c->nmemo++;
            }
        pecc_free(old);
    }
    m = rr_memo(c, v, b);
    if (!m->v)
        c->nmemo++;
    else if (m->d <= d)
        return;
    m->v = v, m->b = b, m->d = d, m->r = r;
}

static uint64_t rr_mask(int w)
{
    return w >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << w) - 1;
}

static RRng rr_mk(uint64_t lo, uint64_t hi)
{
    RRng r;
    r.lo = lo, r.hi = hi;
    return r;
}

static int rr_fits(RRng r, int w)
{
    return w >= 64 || r.hi <= rr_mask(w);
}

/* what an operation of width w reads of a value in r: r when it fits,
   else only the upper bound survives (low_w(x) <= x and <= 2^w - 1) */
static RRng rr_low(RRng r, int w)
{
    if (rr_fits(r, w))
        return r;
    return rr_mk(0, r.hi < rr_mask(w) ? r.hi : rr_mask(w));
}

static int rr_step(RCtx *c)
{
    return ++c->steps <= c->maxsteps && ++c->fsteps <= RR_FSTEPS;
}

/* the predicate that holds when cc does not */
static int rr_neg(int cc)
{
    switch (cc) {
    case IRC_EQ: return IRC_NE;
    case IRC_NE: return IRC_EQ;
    case IRC_SLT: return IRC_SGE;
    case IRC_SGE: return IRC_SLT;
    case IRC_SLE: return IRC_SGT;
    case IRC_SGT: return IRC_SLE;
    case IRC_ULT: return IRC_UGE;
    case IRC_UGE: return IRC_ULT;
    case IRC_ULE: return IRC_UGT;
    case IRC_UGT: return IRC_ULE;
    }
    return -1;
}

static void rr_add_fact(RCtx *c, int cc, int w, int a, int b)
{
    RFact *x;
    int t;
    /* (a > b is b < a: the smaller side first) */
    if (cc == IRC_UGT || cc == IRC_UGE || cc == IRC_SGT || cc == IRC_SGE) {
        t = a, a = b, b = t;
        cc = cc == IRC_UGT ? IRC_ULT : cc == IRC_UGE ? IRC_ULE : cc == IRC_SGT ? IRC_SLT : IRC_SLE;
    }
    if (cc < 0 || !a || !b || a == b)
        return;
    IR_GROW(c->fact, c->nfact, c->afact);
    x = &c->fact[c->nfact++];
    x->cc = (unsigned char)cc, x->w = (unsigned char)(w ? w : 64), x->a = a, x->b = b, x->g = c->curg, x->k = 0;
}

static void rr_link(RCtx *c, int v, int i)
{
    if (!v || v >= c->nv)
        return;
    IR_GROW(c->ref, c->nref, c->aref);
    c->ref[c->nref].fact = i, c->ref[c->nref].next = c->head[v];
    c->head[v] = c->nref++;
    c->cnt[v]++;
}

/* value v is not zero (t 1) or is zero (t 0): the facts that gives. A
   comparison is 1 or 0, so v != 0 is the comparison true. low_w(a & b)
   != 0 needs both a and b not zero; low_w(a | b) == 0 needs both zero;
   x != 0 and x == 0 of a comparison x say which way x went */
static void rr_cond(RCtx *c, int v, int t, int depth)
{
    IRFunc *f = c->f;
    IRIns *d;
    int64_t k;
    v = ir_res(f, v);
    d = v ? ir_def(f, v) : NULL;
    if (!d || d->t != IRT_I64 || depth > 4)
        return;
    if (d->op == IR_ICMP) {
        int a = ir_res(f, d->a), b = ir_res(f, d->b);
        if (!a || !b || f->v[a].t != IRT_I64 || f->v[b].t != IRT_I64)
            return;
        rr_add_fact(c, t ? d->cc : rr_neg(d->cc), d->w, a, b);
        if ((d->cc == IRC_EQ || d->cc == IRC_NE) && ir_constv(f, b, &k) && k == 0)
            rr_cond(c, a, (d->cc == IRC_NE) == t, depth + 1);
    } else if (d->op == IR_AND && t) {
        rr_cond(c, d->a, 1, depth + 1);
        rr_cond(c, d->b, 1, depth + 1);
    } else if (d->op == IR_OR && !t) {
        rr_cond(c, d->a, 0, depth + 1);
        rr_cond(c, d->b, 0, depth + 1);
    }
}

static IRBlock *rr_way_in(RCtx *c, int b);
static void rr_ret_facts(RCtx *c, int b);

/* every reachable block's own facts (its one way in, when that is one way
   of a conditional branch), each linked under the values it names. A
   fact of block g holds in every block g dominates (rr_holds). Found
   once for the pass: what the pass changes after keeps them true (a
   comparison made the constant it was, a way that is never taken gone) */
static void rr_gather(RCtx *c, int *rpo, int nrpo)
{
    IRFunc *f = c->f;
    int b, i;
    /* OPTI_IRCALLERS: what every call passes, the entry block's facts
       (it dominates every block) */
    if (f->callf) {
        int ev[IR_CALL_ARGS] = { 0 }, j, a;
        for (j = 0; j < f->b[0].nins; j++) {
            IRIns *in = &f->b[0].ins[j];
            if (in->op != IR_ENTRY || !in->dst)
                continue;
            for (a = 0; a < IR_CALL_ARGS; a++)
                if (in->imm == ir_call_reg[a] && !ev[a]) {
                    ev[a] = in->dst;
                    if (f->callf->hi[a] != ~(uint64_t)0 || f->callf->lo[a])
                        c->eon[in->dst] = 1, c->erng[in->dst] = rr_mk(f->callf->lo[a], f->callf->hi[a]);
                }
        }
        c->curg = 0;
        for (i = 0; i < IR_CALL_ARGS; i++)
            for (j = 0; j < IR_CALL_ARGS; j++)
                if (f->callf->k[i][j] && ev[i] && ev[j] && ev[i] != ev[j]) {
                    rr_add_fact(c, IRC_ULE, 64, ev[i], ev[j]);
                    c->fact[c->nfact - 1].k = f->callf->k[i][j];
                }
        c->nentry = c->fn[0] = c->nfact;
    }
    if (ir_ret_get) {
        c->curg = 0;
        rr_ret_facts(c, 0);
        c->fn[0] = c->nfact;
    }
    for (b = 0; b < c->nb; b++) {
        IRBlock *P;
        if (b == 0)
            continue;
        c->fs[b] = c->nfact;
        if (c->idom[b] < 0)
            continue;
        P = rr_way_in(c, b);
        if (P && P->term == IRT_CBR && !P->ibr && P->succ[0].to != P->succ[1].to) {
            c->curg = b;
            if (P->succ[0].to == b)
                rr_cond(c, P->cond, 1, 0);
            else if (P->succ[1].to == b)
                rr_cond(c, P->cond, 0, 0);
        }
        c->curg = b;
        if (ir_ret_get)
            rr_ret_facts(c, b);
        c->fn[b] = c->nfact - c->fs[b];
    }
    for (i = 0; i < nrpo; i++) {
        int p;
        b = rpo[i], p = c->idom[b];
        if (b == 0 || p < 0 || p == b) {
            c->fup[b] = -1, c->fdep[b] = c->fn[b] > 0;
            continue;
        }
        c->fup[b] = c->fn[p] > 0 ? p : c->fup[p];
        c->fdep[b] = (c->fn[b] > 0) + c->fdep[p];
    }
    for (i = 0; i < c->nfact; i++) {
        IRIns *q = ir_def(f, c->fact[i].b);
        rr_link(c, c->fact[i].a, i);
        rr_link(c, c->fact[i].b, i);
        c->fact[i].sa = c->fact[i].sb = 0;
        if (q && q->op == IR_SUB) {
            c->fact[i].sa = ir_res(f, q->a), c->fact[i].sb = ir_res(f, q->b);
            rr_link(c, c->fact[i].sa, i);
            rr_link(c, c->fact[i].sb, i);
        }
    }
}

/* the block whose conditional branch block b's facts come from: its one
   way in, or (OPTI_IRINDUCT) a loop's head's one way from outside; else
   NULL */
static IRBlock *rr_way_in(RCtx *c, int b)
{
    IRFunc *f = c->f;
    IRBlock *B = &f->b[b];
    int p = -1, j;
    if (B->npred == 1)
        return &f->b[B->pred[0]];
    /* OPTI_IRINDUCT: a loop's head whose every other way in comes from
       inside the loop (b dominates it): its one way from outside is the
       way it was first entered, and what held there of values made before
       the loop holds while the loop lasts (no value changes; none of b's
       parameters is named, each made before b) */
    if (!ir_induct_on || B->npred < 1)
        return NULL;
    for (j = 0; j < B->npred; j++) {
        int q = B->pred[j];
        if (c->idom[q] >= 0 && ir_dom_fast(c->pre, c->post, b, q))
            continue;
        if (p >= 0 && q != p)
            return NULL;
        p = q;
    }
    return p >= 0 ? &f->b[p] : NULL;
}

/* OPTI_IRCALLERS (irreturns): what a call's callee returns, facts of
   block b (the call's: its result is made there, read only where the
   call has been): its range and result + k <= the value of argument j */
static void rr_ret_facts(RCtx *c, int b)
{
    IRFunc *f = c->f;
    IRBlock *B = &f->b[b];
    int j, a, res;
    for (j = 0; j < B->nins; j++) {
        IRIns *in = &f->b[b].ins[j];
        const IRRetFacts *rf;
        if (in->op != IR_CALL || !in->dst || !(rf = ir_ret_get(f, in)))
            continue;
        /* its result in rax: the CALLRES 0 after it */
        res = 0;
        for (a = j + 1; a < B->nins && a <= j + 4; a++)
            if (B->ins[a].op == IR_CALLRES && B->ins[a].a == in->dst && B->ins[a].imm == 0 && B->ins[a].dst)
                res = B->ins[a].dst;
        if (!res || res >= c->nv)
            continue;
        if ((rf->lo || rf->hi != ~(uint64_t)0) && c->eon)
            c->eon[res] = 1, c->erng[res] = rr_mk(rf->lo, rf->hi);
        for (a = 0; a < IR_CALL_ARGS && a < in->naux; a++) {
            int v = in->aux[a] ? ir_res(f, in->aux[a]) : 0;
            if (rf->k[a] < 0 || !v || v >= c->nv || f->v[v].t != IRT_I64)
                continue;
            rr_add_fact(c, IRC_ULE, 64, res, v);
            if (c->nfact && c->fact[c->nfact - 1].a == res && c->fact[c->nfact - 1].b == v)
                c->fact[c->nfact - 1].k = rf->k[a];
        }
        in = &f->b[b].ins[j];
    }
}

/* whether fact i holds at block b */
static int rr_holds(RCtx *c, int i, int b)
{
    return ir_dom_fast(c->pre, c->post, c->fact[i].g, b);
}

/* whether fact i names v (as rr_gather links it) */
static int rr_names(RCtx *c, int i, int v)
{
    RFact *F = &c->fact[i];
    return F->a == v || F->b == v || (F->sa && (F->sa == v || F->sb == v));
}

/* the facts that hold at block b and name v1 or v2 (0: none), at most
   RR_NEAR of them, into out; found the cheaper way, along the values'
   lists or up b's dominator chain, looking at RR_SCAN at most (a fact
   left out is only something not known) */
#define RR_NEAR 24
#define RR_SCAN 48
static int rr_near(RCtx *c, int v1, int v2, int b, int *out)
{
    int n = 0, seen = 0, k, g, i;
    long lists = (v1 ? c->cnt[v1] : 0) + (v2 ? c->cnt[v2] : 0);
    if (!lists || b >= c->nb)
        return 0;
    if (lists <= c->fdep[b]) {
        for (k = 0; k < 2; k++)
            for (g = (k ? v2 : v1) ? c->head[k ? v2 : v1] : -1; g >= 0 && n < RR_NEAR && seen < RR_SCAN;
                 g = c->ref[g].next, seen++)
                if (rr_holds(c, c->ref[g].fact, b))
                    out[n++] = c->ref[g].fact;
        return n;
    }
    for (g = c->fn[b] > 0 ? b : c->fup[b]; g >= 0 && n < RR_NEAR && seen < RR_SCAN; g = c->fup[g])
        for (i = c->fs[g]; i < c->fs[g] + c->fn[g] && n < RR_NEAR; i++, seen++)
            if ((v1 && rr_names(c, i, v1)) || (v2 && rr_names(c, i, v2)))
                out[n++] = i;
    return n;
}

static RRng rr_rng(RCtx *c, int v, int b, int d);

/* ir_small (a loop's counter: its low 32 bits, read signed, in [0, M]) of
   parameter v, asked once */
static int64_t rr_small(RCtx *c, int v)
{
    if (c->small[v] == -2)
        c->small[v] = ir_small(c->f, v, c->idom, c->sbusy, 0);
    return c->small[v];
}

/* v's range by the instruction that makes it (b: where it is asked, whose
   facts hold for every value read there) */
static RRng rr_make(RCtx *c, int v, int b, int d)
{
    IRFunc *f = c->f;
    IRIns *x;
    RRng r = rr_mk(0, ~(uint64_t)0), ra, rb;
    int z, w, i, e, k, any;
    int64_t cv;
    uint64_t u, m;
    if (!v || v >= c->nv || f->v[v].t != IRT_I64)
        return r;
    if (c->eon && c->eon[v])
        return c->erng[v]; /* OPTI_IRCALLERS: an entry value, what every call passes */
    if (f->v[v].kind == 1) {
        IRBlock *h = &f->b[f->v[v].block];
        /* (no width of its own: each argument's range is cut by the
           width of what makes it) */
        m = ~(uint64_t)0;
        if (c->busy[v]) {
            /* (an answer made from this one is weaker than one asked
               afresh: rr_rng keeps none of another value's) */
            c->cyc++;
            if (c->busy[v] < 255)
                c->busy[v]++;
            return rr_mk(0, m);
        }
        if (d > RR_DEPTH || !rr_step(c))
            return rr_mk(0, m);
        for (k = 0; k < h->nparam && h->param[k] != v; k++)
            ;
        if (k == h->nparam)
            return rr_mk(0, m);
        /* the union of what each way in passes, each taken where it is
           passed (that block's facts hold there); while it is being
           found the parameter is unknown (a loop) */
        c->busy[v] = 1;
        any = 0;
        r = rr_mk(~(uint64_t)0, 0);
        for (i = 0; i < h->npred && (r.lo > 0 || r.hi < m); i++) {
            int p = h->pred[i];
            IRBlock *pb = &f->b[p];
            if (i > 0 && h->pred[i - 1] == p)
                continue;
            for (e = 0; e < (pb->term == IRT_CBR ? 2 : pb->term == IRT_BR ? 1 : 0); e++) {
                if (pb->succ[e].to != f->v[v].block || k >= pb->succ[e].nargs)
                    continue;
                ra = rr_rng(c, pb->succ[e].args[k], p, d + 1);
                if (ra.lo < r.lo)
                    r.lo = ra.lo;
                if (ra.hi > r.hi)
                    r.hi = ra.hi;
                any = 1;
            }
        }
        /* (its reads of itself leave its own answer as asked afresh) */
        if (c->busy[v] < 255)
            c->cyc -= c->busy[v] - 1;
        c->busy[v] = 0;
        if (!any)
            r = rr_mk(0, ~(uint64_t)0);
        if (r.hi > m)
            r.hi = m;
        if (r.lo > r.hi)
            r.lo = 0;
        /* a counter ir_small knows: its low 32 bits, read signed, are in
           [0, M]; when it fits in 32 bits that is the value */
        if (r.hi <= 0xffffffffULL) {
            int64_t M = rr_small(c, v);
            if (M >= 0 && (uint64_t)M < r.hi) {
                r.hi = (uint64_t)M;
                if (r.lo > r.hi)
                    r.lo = 0;
            }
        }
        return r;
    }
    x = ir_def(f, v);
    if (!x || x->op == IR_NOP)
        return r;
    z = ir_zbits(f, v);
    m = rr_mask(z);
    if (x->op == IR_CONST)
        return x->rel.sym ? rr_mk(0, m) : rr_mk((uint64_t)x->imm, (uint64_t)x->imm);
    if (d > RR_DEPTH || !rr_step(c))
        return rr_mk(0, m);
    w = x->w ? x->w : 64;
    switch (x->op) {
    case IR_ZEXT:
        /* low_w(x): x when it fits */
        r = rr_low(rr_rng(c, x->a, b, d + 1), w);
        break;
    case IR_SEXT:
        /* x fitting with its sign bit clear: the extension changes nothing */
        ra = rr_rng(c, x->a, b, d + 1);
        if (rr_fits(ra, w) && ra.hi <= (rr_mask(w) >> 1))
            r = ra;
        break;
    case IR_AND:
        /* low_w(a) & low_w(b) is at most each */
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        r = rr_mk(0, ra.hi < rb.hi ? ra.hi : rb.hi);
        break;
    case IR_LSHR: case IR_UDIV:
        /* by a constant: both ends of what is read moved alike (both are
           monotonic in the operand) */
        if (ir_constv(f, x->b, &cv)) {
            u = (uint64_t)cv & rr_mask(w);
            ra = rr_low(rr_rng(c, x->a, b, d + 1), w);
            if (x->op == IR_LSHR && u < (uint64_t)w)
                r = rr_mk(ra.lo >> u, ra.hi >> u);
            else if (x->op == IR_UDIV && u > 0)
                r = rr_mk(ra.lo / u, ra.hi / u);
        }
        break;
    case IR_ASHR: case IR_SDIV: case IR_SREM:
        /* of an x that fits with its sign bit clear (C's int promotion of
           a byte, a count): by a constant (a divisor above 0 as a w-bit
           signed number) the unsigned operation's */
        if (ir_constv(f, x->b, &cv)) {
            u = (uint64_t)cv & rr_mask(w);
            ra = rr_rng(c, x->a, b, d + 1);
            if (!rr_fits(ra, w) || ra.hi > (rr_mask(w) >> 1))
                break;
            if (x->op == IR_ASHR && u < (uint64_t)w)
                r = rr_mk(ra.lo >> u, ra.hi >> u);
            else if (x->op == IR_SDIV && u > 0 && u <= (rr_mask(w) >> 1))
                r = rr_mk(ra.lo / u, ra.hi / u);
            else if (x->op == IR_SREM && u > 0 && u <= (rr_mask(w) >> 1))
                r = rr_mk(0, ra.hi < u - 1 ? ra.hi : u - 1);
        }
        break;
    case IR_UREM:
        /* below the divisor read, which is at most its hi and not 0; at
           most the dividend read */
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        r = rr_mk(0, rb.hi ? rb.hi - 1 : 0);
        if (ra.hi < r.hi)
            r.hi = ra.hi;
        break;
    case IR_ICMP: case IR_FCMP:
        r = rr_mk(0, 1);
        break;
    case IR_POPCNT: case IR_LZCNT: case IR_TZCNT:
        r = rr_mk(0, (uint64_t)w);
        break;
    case IR_CRC32:
        r = rr_mk(0, 0xffffffffu);
        break;
    case IR_OR: case IR_XOR:
        /* no bit above both operands' highest */
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        u = ra.hi | rb.hi;
        u |= u >> 1, u |= u >> 2, u |= u >> 4, u |= u >> 8, u |= u >> 16, u |= u >> 32;
        r = rr_mk(0, u);
        break;
    case IR_SELECT:
        /* one of the arms, each read at w bits */
        ra = rr_rng(c, x->b, b, d + 1), rb = rr_rng(c, x->c, b, d + 1);
        if (rr_fits(ra, w) && rr_fits(rb, w))
            r = rr_mk(ra.lo < rb.lo ? ra.lo : rb.lo, ra.hi > rb.hi ? ra.hi : rb.hi);
        break;
    case IR_ADD:
        /* exact when the largest sum is below 2^w: then both operands fit
           and nothing wraps */
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        if (ra.hi <= rr_mask(w) && rb.hi <= rr_mask(w) - ra.hi)
            r = rr_mk(ra.lo + rb.lo, ra.hi + rb.hi);
        break;
    case IR_MUL:
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        if (ra.hi <= rr_mask(w) && rb.hi <= rr_mask(w) && (ra.hi == 0 || rb.hi <= rr_mask(w) / ra.hi))
            r = rr_mk(ra.lo * rb.lo, ra.hi * rb.hi);
        break;
    case IR_SHL:
        /* by a constant (taken mod w): exact when the largest result is
           below 2^w (then the operand fits) */
        if (ir_constv(f, x->b, &cv)) {
            u = (uint64_t)cv & (uint64_t)(w - 1);
            ra = rr_rng(c, x->a, b, d + 1);
            if (ra.hi <= (rr_mask(w) >> u))
                r = rr_mk(ra.lo << u, ra.hi << u);
        }
        break;
    case IR_SUB:
        /* exact when a fits (low_w(a) is a) and nothing borrows (then b
           fits too) */
        ra = rr_rng(c, x->a, b, d + 1), rb = rr_rng(c, x->b, b, d + 1);
        if (rr_fits(ra, w) && ra.lo >= rb.hi)
            r = rr_mk(ra.lo - rb.hi, ra.hi - rb.lo);
        break;
    }
    if (r.lo > r.hi) {  /* cover: an internal check */
        if (pecc_state->self_check)
            pecc_error("internal compiler error: -fopt-check: ir_range: v%d (%s): an empty range", v, ir_opname[x->op]);
        r = rr_mk(0, ~(uint64_t)0);
    }
    /* the cut: an operation of width w makes a result below 2^w */
    if (r.hi > m) {
        r.hi = m;
        if (r.lo > r.hi) {      /* cover: an internal check */
            if (pecc_state->self_check)
                pecc_error("internal compiler error: -fopt-check: ir_range: v%d (%s): exact above its width", v, ir_opname[x->op]);
            r.lo = 0;
        }
    }
    return r;
}

/* v's range at block b: as made, narrowed by b's facts that name it. A
   fact of width w says something about v only when v fits in w bits; one
   that would leave nothing (a block nothing reaches) is passed over */
static RRng rr_rng(RCtx *c, int v, int b, int d)
{
    IRFunc *f = c->f;
    RRng r, ro, n;
    int g, i;
    int64_t cv;
    struct RMemo *mm;
    int fl[RR_NEAR], nf;
    v = ir_res(f, v);
    long cy = c->cyc;
    if (v && (mm = rr_memo(c, v, b)) && mm->v && mm->d <= d)
        return mm->r;
    r = rr_make(c, v, b, d);
    if (!v || v >= c->nv || d > RR_DEPTH)
        return r;
    nf = rr_near(c, v, 0, b, fl);
    for (g = 0; g < nf; g++) {
        {
            RFact F = c->fact[i = fl[g]];
            int cc = F.cc, w = F.w, other, mine_small, sgn = 0;
            if (F.a != v && F.b != v)
                continue;
            if (!rr_fits(r, w) || !rr_step(c))
                continue;
            mine_small = F.a == v;
            other = mine_small ? F.b : F.a;
            n = r;
            if (cc == IRC_NE) {
                /* v != c trims an end that is c */
                if (ir_constv(f, other, &cv)) {
                    uint64_t k = (uint64_t)cv & rr_mask(w);
                    if (n.lo == k && n.lo < n.hi)
                        n.lo++;
                    else if (n.hi == k && n.hi > n.lo)
                        n.hi--;
                }
            } else if (cc == IRC_EQ) {
                /* v is low_w(y): within y's range when y fits, at most
                   its hi when not */
                ro = rr_rng(c, other, b, d + 1);
                if (rr_fits(ro, w)) {
                    if (ro.lo > n.lo)
                        n.lo = ro.lo;
                    if (ro.hi < n.hi)
                        n.hi = ro.hi;
                } else if (rr_low(ro, w).hi < n.hi)
                    n.hi = rr_low(ro, w).hi;
            } else {
                ro = rr_rng(c, other, b, d + 1);
                if (cc == IRC_SLT || cc == IRC_SLE) {
                    /* x <s y with x fitting and its sign bit clear: x is
                       not negative, so y is not, so low_w(y) is y's
                       signed value, below 2^(w-1): the comparison is the
                       unsigned one. Otherwise it says nothing here */
                    RRng rx = mine_small ? n : ro;
                    if (!rr_fits(rx, w) || rx.hi > (rr_mask(w) >> 1))
                        continue;
                    sgn = 1;
                    cc = cc == IRC_SLT ? IRC_ULT : IRC_ULE;
                }
                if (mine_small) {
                    /* v <u y: v < low_w(y) <= min(hi(y), 2^w - 1) */
                    uint64_t top = rr_low(ro, w).hi;
                    if (cc == IRC_ULT) {
                        if (top == 0)
                            continue;
                        top--;
                    }
                    /* (an entry fact v + k <= y, as integers) */
                    if (F.k) {
                        if (top < (uint64_t)F.k)
                            continue;
                        top -= (uint64_t)F.k;
                    }
                    if (top < n.hi)
                        n.hi = top;
                } else {
                    /* x <u v, v fitting: v > low_w(x), which is lo(x) or
                       more when x fits */
                    uint64_t bot = rr_fits(ro, w) ? ro.lo : 0;
                    if (cc == IRC_ULT) {
                        if (bot == ~(uint64_t)0)
                            continue;
                        bot++;
                    }
                    if (F.k) {
                        if (bot > ~(uint64_t)0 - (uint64_t)F.k)
                            continue;
                        bot += (uint64_t)F.k;
                    }
                    if (bot > n.lo)
                        n.lo = bot;
                    if (sgn && (rr_mask(w) >> 1) < n.hi)
                        n.hi = rr_mask(w) >> 1;
                }
            }
            if (n.lo <= n.hi)
                r = n;
        }
    }
    if (c->steps <= c->maxsteps && c->fsteps <= RR_FSTEPS && c->cyc == cy)
        rr_memo_put(c, v, b, d, r);  /* (not one cut short by the budget, nor one made from a parameter being found) */
    return r;
}

/* whether fact F can serve rr_le(a, k, b): it names a or b, or it is
   rule 6's constant below a difference that names them */
static int rr_fact_of(IRFunc *f, RFact *F, int a, int b)
{
    IRIns *q;
    int64_t k;
    if (F->cc == IRC_NE)
        return 0;
    if (F->a == a || F->b == b || F->a == b || F->b == a)
        return 1;
    q = ir_def(f, F->b);
    return ir_constv(f, F->a, &k) && q && q->op == IR_SUB
           && (ir_res(f, q->b) == a || ir_res(f, q->a) == b);
}

static int rr_le(RCtx *c, int a, int64_t k, int b, int blk, int d);
static int rr_induct(RCtx *c, int a, int64_t k, int b, int h, int d);

/* a + k <= b as integers, proven at block blk (1) or not (0) */
static int rr_le_go(RCtx *c, int a, int64_t k, int b, int blk, int d)
{
    IRFunc *f = c->f;
    IRIns *x;
    RRng ra, rb, rx;
    int g, i, j, o, fl[RR_NEAR], nf;
    int64_t cv;
    a = ir_res(f, a), b = ir_res(f, b);
    if (!a || !b || a >= c->nv || b >= c->nv || k >= RR_KMAX || k <= -RR_KMAX)
        return 0;
    /* 1: a + k <= a when k <= 0 */
    if (a == b && k <= 0)
        return 1;
    /* 7's hypothesis: a + K <= b of a loop's head h, being proven for its
       every way in, holds of the values a and b had when h was last
       entered (the way in it is proven for comes after), and so at a
       block h dominates */
    for (i = 0; i < c->nas; i++)
        if (c->as[i].a == a && c->as[i].b == b && k <= c->as[i].k
            && ir_dom_fast(c->pre, c->post, c->as[i].h, blk))
            return 1;
    if (d > RR_DEPTH || !rr_step(c))
        return 0;
    if (f->v[a].t != IRT_I64 || f->v[b].t != IRT_I64)
        return 0;
    /* 2: hi(a) + k <= lo(b) */
    ra = rr_rng(c, a, blk, d + 1), rb = rr_rng(c, b, blk, d + 1);
    if (k >= 0 ? rb.lo >= (uint64_t)k && ra.hi <= rb.lo - (uint64_t)k
               : ra.hi <= rb.lo || ra.hi - rb.lo <= (uint64_t)-k)
        return 1;
    /* 3: a taken apart: a bound above a is enough */
    if ((x = ir_def(f, a)) && x->t == IRT_I64) {
        int w = x->w ? x->w : 64;
        switch (x->op) {
        case IR_ADD:
            for (o = 0; o < 2; o++) {
                int xv = o ? x->b : x->a, cn = o ? x->a : x->b;
                uint64_t u, dd;
                if (!ir_constv(f, cn, &cv))
                    continue;
                u = (uint64_t)cv & rr_mask(w);
                /* (low_w(x) + c) mod 2^w <= low_w(x) + c <= x + c */
                if (u < (uint64_t)RR_KMAX && rr_le(c, xv, k + (int64_t)u, b, blk, d + 1))
                    return 1;
                /* x fitting and x >= 2^w - c: the sum passes 2^w once
                   and is x - (2^w - c) (d made before any limit on c) */
                if (u) {
                    dd = (w >= 64 ? (uint64_t)0 : (uint64_t)1 << w) - u;
                    if (dd < (uint64_t)RR_KMAX) {
                        rx = rr_rng(c, xv, blk, d + 1);
                        if (rr_fits(rx, w) && rx.lo >= dd && rr_le(c, xv, k - (int64_t)dd, b, blk, d + 1))
                            return 1;
                    }
                }
            }
            break;
        case IR_SUB:
            /* x fitting and x >= c: a is x - c */
            if (ir_constv(f, x->b, &cv)) {
                uint64_t u = (uint64_t)cv & rr_mask(w);
                rx = rr_rng(c, x->a, blk, d + 1);
                if (u < (uint64_t)RR_KMAX && rr_fits(rx, w) && rx.lo >= u
                    && rr_le(c, x->a, k - (int64_t)u, b, blk, d + 1))
                    return 1;
            }
            break;
        case IR_ZEXT: case IR_LSHR: case IR_UDIV:
            /* low_w(x), its shift right, its quotient (the divisor is
               not 0): at most x */
            if (rr_le(c, x->a, k, b, blk, d + 1))
                return 1;
            break;
        case IR_AND:
            /* at most each operand */
            if (rr_le(c, x->a, k, b, blk, d + 1) || rr_le(c, x->b, k, b, blk, d + 1))
                return 1;
            break;
        case IR_UREM:
            /* below the divisor read (at most the divisor), at most the
               dividend read */
            if (rr_le(c, x->b, k - 1, b, blk, d + 1) || rr_le(c, x->a, k, b, blk, d + 1))
                return 1;
            break;
        case IR_SELECT:
            /* low_w of one arm: at most that arm */
            if (rr_le(c, x->b, k, b, blk, d + 1) && rr_le(c, x->c, k, b, blk, d + 1))
                return 1;
            break;
        case IR_SEXT:
            rx = rr_rng(c, x->a, blk, d + 1);
            if (rr_fits(rx, w) && rx.hi <= (rr_mask(w) >> 1) && rr_le(c, x->a, k, b, blk, d + 1))
                return 1;
            break;
        }
    }
    /* 4: b taken apart: its exact number is needed */
    if ((x = ir_def(f, b)) && x->t == IRT_I64) {
        int w = x->w ? x->w : 64;
        switch (x->op) {
        case IR_ADD:
            /* y + c without a wrap: hi(y) + c below 2^w (y fits then) */
            for (o = 0; o < 2; o++) {
                int yv = o ? x->b : x->a, cn = o ? x->a : x->b;
                uint64_t u;
                if (!ir_constv(f, cn, &cv))
                    continue;
                u = (uint64_t)cv & rr_mask(w);
                rx = rr_rng(c, yv, blk, d + 1);
                if (u < (uint64_t)RR_KMAX && rx.hi <= rr_mask(w) - u
                    && rr_le(c, a, k - (int64_t)u, yv, blk, d + 1))
                    return 1;
            }
            break;
        case IR_SUB:
            /* y - c with y fitting and y >= c, both: sub.32 of a y at or
               above 2^32 is low_32(y) - c, less than y - c */
            if (ir_constv(f, x->b, &cv)) {
                uint64_t u = (uint64_t)cv & rr_mask(w);
                rx = rr_rng(c, x->a, blk, d + 1);
                if (u < (uint64_t)RR_KMAX && rr_fits(rx, w) && rx.lo >= u
                    && rr_le(c, a, k + (int64_t)u, x->a, blk, d + 1))
                    return 1;
            }
            break;
        case IR_ZEXT:
            rx = rr_rng(c, x->a, blk, d + 1);
            if (rr_fits(rx, w) && rr_le(c, a, k, x->a, blk, d + 1))
                return 1;
            break;
        case IR_SEXT:
            rx = rr_rng(c, x->a, blk, d + 1);
            if (rr_fits(rx, w) && rx.hi <= (rr_mask(w) >> 1) && rr_le(c, a, k, x->a, blk, d + 1))
                return 1;
            break;
        }
    }
    /* 5: through a fact "p + j <= q". A fact p <u q of width w with p
       fitting is p + 1 <= q (p < low_w(q) <= q); p <=u q is p + 0 <= q
       (an entry fact of OPTI_IRCALLERS: p + k <= q, 64 bits);
       p == q is both ways when both fit; x <s y (x <=s y) with x fitting
       and its sign bit clear is x + 1 <= y (x + 0 <= y): y is then not
       negative either, so low_w(y) is above x, and low_w(y) <= y. From
       p + j <= q: a = p needs q + (k - j) <= b; b = q needs
       a + (k - j) <= p */
    nf = rr_near(c, a, b, blk, fl);
    /* (first a fact of 64 bits of a and b themselves, a + j <= b with j
       >= k: no search, which the others may use up) */
    for (g = 0; g < nf; g++) {
        RFact *F = &c->fact[fl[g]];
        if ((F->cc == IRC_ULT || F->cc == IRC_ULE) && F->w >= 64 && F->a == a && F->b == b
            && (F->cc == IRC_ULT) + F->k >= k)
            return 1;
    }
    for (g = 0; g < nf; g++) {
            RFact F = c->fact[i = fl[g]];
            int np = 0, P[2], Q[2];
            int64_t J[2];
            if (!rr_fact_of(f, &F, a, b))
                continue;
            if (!rr_step(c))
                return 0;
            switch (F.cc) {
            case IRC_ULT: case IRC_ULE:
                if (F.w >= 64 || rr_fits(rr_rng(c, F.a, blk, d + 1), F.w))
                    P[np] = F.a, Q[np] = F.b, J[np++] = (F.cc == IRC_ULT) + F.k;
                break;
            case IRC_SLT: case IRC_SLE:
                rx = rr_rng(c, F.a, blk, d + 1);
                if (rr_fits(rx, F.w) && rx.hi <= (rr_mask(F.w) >> 1))
                    P[np] = F.a, Q[np] = F.b, J[np++] = F.cc == IRC_SLT;
                break;
            case IRC_EQ:
                if (F.w >= 64 || (rr_fits(rr_rng(c, F.a, blk, d + 1), F.w)
                                  && rr_fits(rr_rng(c, F.b, blk, d + 1), F.w))) {
                    P[np] = F.a, Q[np] = F.b, J[np++] = 0;
                    P[np] = F.b, Q[np] = F.a, J[np++] = 0;
                }
                break;
            }
            for (j = 0; j < np; j++) {
                IRIns *qd;
                int64_t cp;
                if (P[j] == a && rr_le(c, Q[j], k - J[j], b, blk, d + 1))
                    return 1;
                if (Q[j] == b && rr_le(c, a, k - J[j], P[j], blk, d + 1))
                    return 1;
                /* 6: a fact about a difference: p + j <= q with p a
                   constant and q = sub.w(L, M). With M <= L and both
                   fitting in w bits (no borrow, nothing cut) q is L - M,
                   so M + (p + j) <= L; without them the difference
                   wrapped or was of other numbers and says nothing */
                if (ir_constv(f, P[j], &cp) && (uint64_t)cp < (uint64_t)RR_KMAX
                    && (qd = ir_def(f, ir_res(f, Q[j]))) && qd->op == IR_SUB && qd->t == IRT_I64) {
                    int L = ir_res(f, qd->a), M = ir_res(f, qd->b), ws = qd->w ? qd->w : 64;
                    int64_t JJ = cp + J[j];
                    if ((M == a || L == b)
                        && (ws >= 64 || (rr_fits(rr_rng(c, L, blk, d + 1), ws)
                                         && rr_fits(rr_rng(c, M, blk, d + 1), ws)))
                        && rr_le(c, M, 0, L, blk, d + 1)) {
                        if (M == a && rr_le(c, L, k - JJ, b, blk, d + 1))
                            return 1;
                        if (L == b && rr_le(c, a, k - JJ, M, blk, d + 1))
                            return 1;
                    }
                }
            }
        }
    /* 7 (OPTI_IRINDUCT): a a block's parameter. b made before the block
       (the same number on every way in) or another of its parameters:
       each way in passes a + k <= b, proven where it leaves. At a loop's
       head a way from inside the loop may take the claim itself as
       proven for the values the head was last entered with (induction
       on how often it was entered). Else b is one of the block's other
       parameters q that the way in to blk proves q + k <= b of, and a <=
       q by the induction (a second counter that steps when the first
       does, or not) */
    if (c->ind && f->v[a].kind == 1 && c->nas < RR_NAS) {
        int h = f->v[a].block;
        IRBlock *H = &f->b[h];
        if (rr_induct(c, a, k, b, h, d))
            return 1;
        if (f->v[b].kind != 1 || f->v[b].block != h)
            for (j = 0; j < H->nparam && j < 8; j++) {
                int q = H->param[j];
                if (q == a || !q || f->v[q].t != IRT_I64 || f->v[q].replaced)
                    continue;
                if (rr_le(c, q, k, b, blk, d + 1) && rr_induct(c, a, 0, q, h, d))
                    return 1;
            }
    }
    return 0;
}

/* rule 7 of rr_le_go: a + k <= b on every way into block h, a one of
   h's parameters, b made in a block that dominates h or another of its
   parameters */
static int rr_induct(RCtx *c, int a, int64_t k, int b, int h, int d)
{
    IRFunc *f = c->f;
    IRBlock *H = &f->b[h];
    int ia, ib = -1, i, e, ok = 1, any = 0;
    for (ia = 0; ia < H->nparam && H->param[ia] != a; ia++)
        ;
    if (ia == H->nparam)
        return 0;
    if (f->v[b].kind == 1 && f->v[b].block == h) {
        for (ib = 0; ib < H->nparam && H->param[ib] != b; ib++)
            ;
        if (ib == H->nparam)
            return 0;
    } else if (f->v[b].block == h || !ir_dom_fast(c->pre, c->post, f->v[b].block, h))
        return 0;
    c->as[c->nas].a = a, c->as[c->nas].b = b, c->as[c->nas].k = k, c->as[c->nas].h = h;
    c->nas++;
    for (i = 0; i < H->npred && ok; i++) {
        int p = H->pred[i];
        IRBlock *P = &f->b[p];
        if (i > 0 && H->pred[i - 1] == p)
            continue;
        if (c->idom[p] < 0)
            continue;  /* (no way reaches it) */
        for (e = 0; e < (P->term == IRT_CBR ? 2 : P->term == IRT_BR ? 1 : 0) && ok; e++) {
            IREdge *E = &P->succ[e];
            if (E->to != h)
                continue;
            if (ia >= E->nargs || (ib >= 0 && ib >= E->nargs)) {    /* cover: an internal check: an edge passes one for each parameter */
                ok = 0;
                break;
            }
            any = 1;
            ok = rr_le(c, E->args[ia], k, ib >= 0 ? E->args[ib] : b, p, d + 1);
        }
        /* (a way in by another kind of jump: its arguments unknown) */
        if (P->term != IRT_CBR && P->term != IRT_BR)
            ok = 0;
    }
    c->nas--;
    return ok && any;
}

/* rr_le_go with what was found before: a proof holds for the whole pass
   (what the pass changes only takes ways away); a failure says no again
   only in the same comparison's search and where no more depth is left
   than it had (RR_LEMEMO entries, the last one of a slot kept) */
#define RR_LEMEMO 512
static int rr_le(RCtx *c, int a, int64_t k, int b, int blk, int d)
{
    struct RLe *e;
    unsigned h;
    int r, rem = RR_DEPTH - d;
    if (!c->lememo)
        return rr_le_go(c, a, k, b, blk, d);
    h = ((unsigned)a * 2654435761u ^ (unsigned)b * 40503u ^ (unsigned)blk * 97u ^ (unsigned)(uint64_t)k * 7919u)
        & (RR_LEMEMO - 1);
    e = &c->lememo[h];
    if (e->a == a && e->b == b && e->blk == blk && e->k == k && (e->res || (e->gen == c->lgen && e->rem >= rem)))
        return e->res;
    r = rr_le_go(c, a, k, b, blk, d);
    /* (a proof made with a hypothesis holds only if it is proven) */
    if (c->steps <= c->maxsteps && c->fsteps <= RR_FSTEPS && !(r && c->nas)) {
        e = &c->lememo[h];
        e->gen = c->lgen, e->a = a, e->b = b, e->blk = blk, e->k = k;
        e->rem = rem, e->res = (char)r;
    }
    return r;
}

/* whether a fact names v or a value v is made from in one step: else the
   relations prover has nothing to go by but ranges, which rr_decide
   has looked at already */
static int rr_related(RCtx *c, int v)
{
    IRIns *x;
    if (v >= c->nv)
        return 0;
    if (c->cnt[v])
        return 1;
    x = ir_def(c->f, v);
    if (!x)
        return 0;
    switch (x->op) {
    case IR_ADD: case IR_SUB: case IR_ZEXT: case IR_SEXT: case IR_AND: case IR_LSHR:
    case IR_UDIV: case IR_UREM: case IR_SELECT: {
        int p = ir_res(c->f, x->a), q = ir_res(c->f, x->b), r = ir_res(c->f, x->c);
        return (p && p < c->nv && c->cnt[p]) || (q && q < c->nv && c->cnt[q])
               || (x->op == IR_SELECT && r && r < c->nv && c->cnt[r]);
    }
    }
    return 0;
}

/* the relations' search of rr_decide (cc ULT, ULE, EQ, NE), with a budget
   of its own: 1 true, 0 false, -1 not known */
static int rr_relate(RCtx *c, int cc, int a, int b, int blk)
{
    c->steps = 0;
    switch (cc) {
    case IRC_EQ: case IRC_NE:
        if (rr_le(c, a, 1, b, blk, 0) || rr_le(c, b, 1, a, blk, 0))
            return cc == IRC_NE;
        return -1;
    case IRC_ULT:
        if (rr_le(c, a, 1, b, blk, 0))
            return 1;
        if (rr_le(c, b, 0, a, blk, 0))
            return 0;
        return -1;
    case IRC_ULE:
        if (rr_le(c, a, 0, b, blk, 0))
            return 1;
        if (rr_le(c, b, 1, a, blk, 0))
            return 0;
        return -1;
    }
    return -1;
}

/* whether v is a block's parameter or made from one in a step or two
   (zext, sext, add or sub of it): rule 7's */
static int rr_param_near(RCtx *c, int v)
{
    IRFunc *f = c->f;
    IRIns *x;
    int i, q;
    for (i = 0; i < 3; i++) {
        v = ir_res(f, v);
        if (!v || v >= c->nv)
            return 0;
        if (f->v[v].kind == 1)
            return 1;
        x = ir_def(f, v);
        if (!x || (x->op != IR_ZEXT && x->op != IR_SEXT && x->op != IR_ADD && x->op != IR_SUB))
            return 0;
        q = ir_res(f, x->b);
        if (x->op == IR_ADD && q && q < c->nv && f->v[q].kind == 1)
            return 1;
        v = x->a;
    }
    return 0;
}

/* comparison cc of a and b (w bits) at block blk: 1 true, 0 false, -1
   not known */
static int rr_decide(RCtx *c, int cc, int a, int b, int w, int blk)
{
    IRFunc *f = c->f;
    RRng ra, rb, t;
    int fa, fb, s, rel;
    uint64_t half;
    a = ir_res(f, a), b = ir_res(f, b);
    if (!a || !b || f->v[a].t != IRT_I64 || f->v[b].t != IRT_I64)
        return -1;
    w = w ? w : 64;
    half = rr_mask(w) >> 1;
    c->steps = 0;
    c->lgen++;
    ra = rr_rng(c, a, blk, 0), rb = rr_rng(c, b, blk, 0);
    fa = rr_fits(ra, w), fb = rr_fits(rb, w);
    /* (a comparison of w bits is one of the numbers when both fit, at 64
       bits always) */
    if (!fa || !fb)
        return -1;
    if (cc == IRC_SLT || cc == IRC_SLE || cc == IRC_SGT || cc == IRC_SGE) {
        /* both not negative as w-bit numbers: the unsigned comparison */
        if (ra.hi > half || rb.hi > half)
            return -1;
        cc = cc == IRC_SLT ? IRC_ULT : cc == IRC_SLE ? IRC_ULE : cc == IRC_SGT ? IRC_UGT : IRC_UGE;
    }
    if (cc == IRC_UGT || cc == IRC_UGE) {
        s = a, a = b, b = s;
        t = ra, ra = rb, rb = t;
        cc = cc == IRC_UGT ? IRC_ULT : IRC_ULE;
    }
    /* ranges first, then relations (when anything is known to relate) */
    switch (cc) {
    case IRC_EQ: case IRC_NE:
        if (ra.hi < rb.lo || rb.hi < ra.lo)
            return cc == IRC_NE;
        if (ra.lo == ra.hi && rb.lo == rb.hi && ra.lo == rb.lo)
            return cc == IRC_EQ;
        break;
    case IRC_ULT:
        if (ra.hi < rb.lo)
            return 1;
        if (ra.lo >= rb.hi)
            return 0;
        break;
    case IRC_ULE:
        if (ra.hi <= rb.lo)
            return 1;
        if (ra.lo > rb.hi)
            return 0;
        break;
    default:            /* cover: every comparison is above */
        return -1;
    }
    rel = rr_related(c, a) || rr_related(c, b);
    s = rel ? rr_relate(c, cc, a, b, blk) : -1;
    /* OPTI_IRINDUCT: then again with rule 7, a search of its own (the
       ones found before keep their budget; what the first found not to
       hold may hold by induction) when a block's parameter is in it */
    if (s < 0 && ir_induct_on && (rr_param_near(c, a) || rr_param_near(c, b))) {
        c->ind = 1;
        c->lgen++;
        s = rr_relate(c, cc, a, b, blk);
        c->ind = 0;
    }
    return s;
}

/* whether block t is a trap made here (-fopt-range-trap) */
static int rr_is_trap(IRFunc *f, int t)
{
    IRBlock *T = &f->b[t];
    return T->term == IRT_STOP && T->nins == 1 && T->ins[0].op == IR_TRAP;
}

/* blocks nothing reaches any more (a check's failing call, the branch to
   it gone): nothing, no way out, no longer their successors' predecessor
   (as ir_sccp leaves the blocks it finds never run). Reached as the
   lowering reaches (xl_slots): the block after one that ends in a call
   the IR takes never to return counts, should the call return; a block
   of a computed goto stays */
static void rr_prune(IRFunc *f)
{
    int nb = f->nblocks, sp = 0, i, j, e;
    unsigned char *reach = pecc_mallocz(nb + 1);
    int *stack = pecc_malloc((nb + 1) * sizeof *stack);
    reach[0] = 1, stack[sp++] = 0;
    while (sp) {
        int bi = stack[--sp], last;
        IRBlock *bb = &f->b[bi];
        for (e = 0; e < (bb->term == IRT_CBR ? 2 : bb->term == IRT_BR ? 1 : 0); e++)
            if (!reach[bb->succ[e].to])
                reach[bb->succ[e].to] = 1, stack[sp++] = bb->succ[e].to;
        for (last = bb->nins - 1; last >= 0 && bb->ins[last].op == IR_NOP; last--)
            ;
        if (bb->term == IRT_STOP && last >= 0 && bb->ins[last].op == IR_CALL && bi + 1 < nb && !reach[bi + 1])
            reach[bi + 1] = 1, stack[sp++] = bi + 1;
    }
    for (i = 1; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (reach[i] || b->ibr)
            continue;
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op != IR_NOP) {
                b->ins[j].op = IR_NOP;
                b->ins[j].dst = 0;
                b->ins[j].a = b->ins[j].b = b->ins[j].c = 0;
                b->ins[j].naux = 0;
            }
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++) {
            ir_pred_drop(f, b->succ[e].to, i);
            b->succ[e].nargs = 0;
        }
        b->term = IRT_STOP;
        b->cond = 0;
        b->nret = 0;
    }
    pecc_free(reach);
    pecc_free(stack);
}

/* the pass's context for f: its dominators, blocks in reverse postorder
   (*rpo, *nrpo; *order), the facts; 0 when the dominators were not found
   (rr_close frees it either way) */
static int rr_open(RCtx *c, IRFunc *f, int trap, int **rpo, int *nrpo, int **order)
{
    int nb = f->nblocks, nv = f->nvals, i;
    memset(c, 0, sizeof *c);
    c->f = f, c->nb = nb, c->nv = nv, c->maxsteps = trap ? 8 * RR_STEPS : RR_STEPS;
    c->idom = pecc_malloc(nb * sizeof *c->idom);
    *rpo = pecc_malloc(nb * sizeof **rpo);
    *order = pecc_malloc(nb * sizeof **order);
    *nrpo = 0;
    c->pre = pecc_malloc(nb * sizeof *c->pre);
    c->post = pecc_malloc(nb * sizeof *c->post);
    c->head = pecc_malloc((nv + 1) * sizeof *c->head);
    c->cnt = pecc_mallocz((nv + 1) * sizeof *c->cnt);
    c->fs = pecc_mallocz(nb * sizeof *c->fs);
    c->fn = pecc_mallocz(nb * sizeof *c->fn);
    c->fup = pecc_malloc(nb * sizeof *c->fup);
    c->fdep = pecc_mallocz(nb * sizeof *c->fdep);
    for (i = 0; i < nb; i++)
        c->fup[i] = -1;
    c->busy = pecc_mallocz(nv + 1);
    c->sbusy = pecc_mallocz(nv + 1);
    c->lememo = pecc_mallocz(RR_LEMEMO * sizeof *c->lememo);
    c->small = pecc_malloc((nv + 1) * sizeof *c->small);
    if (f->callf || ir_ret_get)
        c->erng = pecc_malloc((nv + 1) * sizeof *c->erng), c->eon = pecc_mallocz(nv + 1);
    for (i = 0; i <= nv; i++)
        c->small[i] = -2, c->head[i] = -1;
    if (!ir_doms(f, c->idom, *rpo, nrpo, *order))
        return 0;
    ir_domnum(f, c->idom, c->pre, c->post);
    rr_gather(c, *rpo, *nrpo);
    return 1;
}

static void rr_close(RCtx *c, int *rpo, int *order)
{
    pecc_free(c->idom), pecc_free(rpo), pecc_free(order);
    pecc_free(c->pre), pecc_free(c->post), pecc_free(c->head), pecc_free(c->cnt), pecc_free(c->ref), pecc_free(c->fact);
    pecc_free(c->fs), pecc_free(c->fn), pecc_free(c->fup), pecc_free(c->fdep);
    pecc_free(c->busy), pecc_free(c->sbusy), pecc_free(c->small), pecc_free(c->memo), pecc_free(c->lememo);
    pecc_free(c->erng), pecc_free(c->eon);
}

/* the pass: a comparison it decides is the constant 1 or 0, a
   conditional branch it decides a jump. trap (-fopt-range-trap): nothing
   is made a constant; a branch it decides keeps its test, and the way it
   says cannot be taken goes to a block of its own that traps (ud2). The
   number of changes */
static int ir_range(IRFunc *f, int trap)
{
    int i, j, n = 0, nrpo = 0;
    int *rpo, *order;
    RCtx C;
    if (f->nblocks < 2)
        return 0;
    /* a block no way reaches that still jumps into one would bring that
       block's parameters its own unknown values */
    rr_prune(f);
    if (!rr_open(&C, f, trap, &rpo, &nrpo, &order))
        goto out;
    for (i = 0; i < nrpo; i++) {
        int b = rpo[i], cv, r, keep;
        IRBlock *B;
        IRIns *d;
        if (C.idom[b] < 0)
            continue;
        if (!trap)
            for (j = 0; j < f->b[b].nins; j++) {
                IRIns *in = &f->b[b].ins[j];
                if (in->op != IR_ICMP || !in->dst || in->t != IRT_I64)
                    continue;
                /* (the block's own branch on it: decided below, once) */
                if (f->b[b].term == IRT_CBR && ir_res(f, f->b[b].cond) == in->dst)
                    continue;
                r = rr_decide(&C, in->cc, in->a, in->b, in->w, b);
                if (r < 0)
                    continue;
                in = &f->b[b].ins[j];
                in->op = IR_CONST, in->w = 64, in->cc = 0;
                in->a = in->b = in->c = 0;
                in->imm = r;
                memset(&in->rel, 0, sizeof in->rel);
                n++;
            }
        B = &f->b[b];
        if (B->term != IRT_CBR || B->ibr || B->succ[0].to == B->succ[1].to || !(cv = ir_res(f, B->cond)))
            continue;
        d = ir_def(f, cv);
        if (!d)
            continue;
        if (d->op == IR_CONST && !d->rel.sym && !trap)
            r = d->imm != 0;  /* (decided above) */
        else if (d->op == IR_ICMP)
            r = rr_decide(&C, d->cc, d->a, d->b, d->w, b);
        else
            continue;
        if (r < 0)
            continue;
        B = &f->b[b];
        keep = r ? 0 : 1;
        if (!trap) {
            IREdge k0 = B->succ[keep], drop = B->succ[!keep];
            ir_pred_drop(f, drop.to, b);
            pecc_free(drop.args);
            B->term = IRT_BR, B->cond = 0;
            B->succ[0] = k0;
            memset(&B->succ[1], 0, sizeof B->succ[1]);
            n++;
        } else if (!rr_is_trap(f, B->succ[!keep].to)) {
            IRIns tr;
            int t = ir_block(f, f->b[b].start), old;
            B = &f->b[b];
            memset(&tr, 0, sizeof tr);
            tr.op = IR_TRAP, tr.t = IRT_VOID, tr.orig = B->term_orig;
            ir_emit(f, t, &tr);
            f->b[t].term = IRT_STOP, f->b[t].term_orig = B->term_orig, f->b[t].unlikely = 1;
            f->b[t].sealed = f->b[t].filled = 1;
            old = B->succ[!keep].to;
            ir_pred_drop(f, old, b);
            pecc_free(B->succ[!keep].args);
            B->succ[!keep].to = t, B->succ[!keep].nargs = 0, B->succ[!keep].args = NULL;
            ir_add_pred(f, t, b);
            n++;
        }
    }
    if (n)
        rr_prune(f);
out:
    rr_close(&C, rpo, order);
    return n;
}

/* OPTI_IRCALLERS (IR.8): the target's. ir_call_want: whether call in is
   of a function of the file whose calls are followed; ir_call_put: what
   holds of its arguments there */
static int (*ir_call_want)(IRFunc *f, IRIns *in);
static void (*ir_call_put)(IRFunc *f, IRIns *in, const IRCallFacts *k);

/* what holds of call in's arguments at block b (c 0: nothing known) */
static void rr_call_facts(RCtx *c, int b, IRIns *in, IRCallFacts *out)
{
    static const unsigned char ks[] = { 1, 2, 3, 4, 5, 6, 8, 12, 16, 24, 32 };
    int i, j, q, v[IR_CALL_ARGS];
    memset(out, 0, sizeof *out);
    for (i = 0; i < IR_CALL_ARGS; i++) {
        v[i] = c && i < in->naux && in->aux[i] ? ir_res(c->f, in->aux[i]) : 0;
        if (v[i] && (v[i] >= c->nv || c->f->v[v[i]].t != IRT_I64))
            v[i] = 0;
        out->hi[i] = ~(uint64_t)0;
        if (v[i]) {
            RRng r;
            c->steps = 0, c->lgen++;
            r = rr_rng(c, v[i], b, 0);
            out->lo[i] = r.lo, out->hi[i] = r.hi;
        }
    }
    for (i = 0; i < IR_CALL_ARGS; i++)
        for (j = 0; j < IR_CALL_ARGS; j++)
            if (i != j && v[i] && v[j] && v[i] != v[j])
                for (q = 0; q < (int)sizeof ks; q++) {
                    c->steps = 0, c->lgen++;
                    if (!rr_le(c, v[i], ks[q], v[j], b, 0))
                        break;
                    out->k[i][j] = ks[q];
                }
}

/* the calls ir_call_want takes, each with what holds of its arguments
   (ir_call_put): every one of f, or only the one at only (the inliner's,
   before it puts the callee there). A call where the dominators are not
   found, or in a block nothing reaches, with nothing known */
static void ir_call_record(IRFunc *f, IRIns *only)
{
    RCtx C;
    int *rpo, *order, nrpo, b, j, ok;
    IRCallFacts k;
    if (!ir_call_want || !ir_call_put)
        return;
    for (b = 0; b < f->nblocks; b++)
        for (j = 0; j < f->b[b].nins; j++) {
            IRIns *in = &f->b[b].ins[j];
            if (in->op == IR_CALL && (!only || in == only) && ir_call_want(f, in))
                goto any;
        }
    return;
any:
    ok = rr_open(&C, f, 0, &rpo, &nrpo, &order);
    C.ind = ir_induct_on;   /* (rule 7 too: no search before it to keep the budget of) */
    for (b = 0; b < f->nblocks; b++)
        for (j = 0; j < f->b[b].nins; j++) {
            IRIns *in = &f->b[b].ins[j];
            if (in->op != IR_CALL || (only && in != only) || !ir_call_want(f, in))
                continue;
            rr_call_facts(ok && C.idom[b] >= 0 ? &C : NULL, b, in, &k);
            ir_call_put(f, in, &k);
        }
    rr_close(&C, rpo, order);
}

/* OPTI_IRRETURNS: what holds of f's result (rax) at every return, into
   *out: 0 when nothing is known (a return without rax's value, a jump to
   another function in a return's place, the dominators not found) */
static int ir_ret_record(IRFunc *f, IRRetFacts *out)
{
    static const signed char ks[] = { 0, 1, 2, 4, 8 };
    RCtx C;
    int *rpo, *order, nrpo, b, j, a, q, ev[IR_CALL_ARGS] = { 0 }, any = 0, ok;
    out->lo = ~(uint64_t)0, out->hi = 0;
    for (a = 0; a < IR_CALL_ARGS; a++)
        out->k[a] = 32;
    for (b = 0; b < f->nblocks; b++)
        for (j = 0; j < f->b[b].nins; j++)
            if (f->b[b].ins[j].op == IR_CALL && (f->b[b].ins[j].conv & IR_CONV_TAIL))
                return 0;
    for (j = 0; j < f->b[0].nins; j++) {
        IRIns *in = &f->b[0].ins[j];
        if (in->op == IR_ENTRY && in->dst)
            for (a = 0; a < IR_CALL_ARGS; a++)
                if (in->imm == ir_call_reg[a] && !ev[a])
                    ev[a] = in->dst;
    }
    ok = rr_open(&C, f, 0, &rpo, &nrpo, &order);
    C.ind = ir_induct_on;   /* (rule 7 too: no search before it to keep the budget of) */
    for (b = 0; ok && b < f->nblocks; b++) {
        IRBlock *B = &f->b[b];
        int v;
        RRng r;
        if (B->term != IRT_RET || C.idom[b] < 0)
            continue;
        v = B->nret > 0 && B->ret[0] ? ir_res(f, B->ret[0]) : 0;
        if (!v || v >= C.nv || f->v[v].t != IRT_I64) {      /* cover: rax has a value, an undefined one at least, at every return of a function that gives an integer */
            ok = 0;
            break;
        }
        any = 1;
        C.steps = 0, C.lgen++;
        r = rr_rng(&C, v, b, 0);
        if (r.lo < out->lo)
            out->lo = r.lo;
        if (r.hi > out->hi)
            out->hi = r.hi;
        for (a = 0; a < IR_CALL_ARGS; a++) {
            int best = -1;
            if (!ev[a] || out->k[a] < 0)
                continue;
            for (q = 0; q < (int)sizeof ks && ks[q] <= out->k[a]; q++) {
                C.steps = 0, C.lgen++;
                if (!rr_le(&C, v, ks[q], ev[a], b, 0))
                    break;
                best = ks[q];
            }
            out->k[a] = (signed char)best;
        }
    }
    rr_close(&C, rpo, order);
    if (!ok || !any)
        return 0;
    for (a = 0; a < IR_CALL_ARGS; a++)
        if (out->k[a] == 32 || !ev[a])
            out->k[a] = -1;
    return 1;
}

/* IR.8: index i as the code makes it, x + k: *x, *k, *w the width of the
   sum (x itself: k 0, w 64); a constant not in 1 .. 2^30 - 1 is not taken
   apart */
static int ir_join_idx(IRFunc *f, int v, int *x, int64_t *k, int *w)
{
    IRIns *d = ir_def(f, ir_res(f, v));
    int64_t c;
    *x = ir_res(f, v), *k = 0, *w = 64;
    if (d && d->op == IR_ADD && d->t == IRT_I64 && (d->w == 32 || d->w == 64)) {
        if (ir_constv(f, d->b, &c))
            *x = ir_res(f, d->a);
        else if (ir_constv(f, d->a, &c))
            *x = ir_res(f, d->b);
        else
            return 1;
        if (c <= 0 || c >= (int64_t)1 << 30)
            *x = ir_res(f, v), c = 0;
        else
            *w = d->w;
        *k = c;
    }
    return 1;
}

/* block bi ends in a check: cbr (icmp.uge.64 i, L) taken to a block that
   stops, no arguments on either way; its comparison */
static IRIns *ir_join_check(IRFunc *f, int bi)
{
    IRBlock *B = &f->b[bi];
    IRIns *c;
    if (B->term != IRT_CBR || B->ibr || B->succ[0].to == B->succ[1].to || B->succ[0].nargs
        || B->succ[1].nargs || f->b[B->succ[0].to].term != IRT_STOP)
        return NULL;
    c = ir_def(f, ir_res(f, B->cond));
    if (!c || c->op != IR_ICMP || c->cc != IRC_UGE || c->w != 64 || c->t != IRT_I64)
        return NULL;
    return c;
}

/* the target's: whether call in is to the run time's pc_oob; a symbol for
   the n bytes of tab in read-only data, *callee pc_oob_chain's (NULL: no
   joins) */
static int (*ir_join_is_oob)(IRFunc *f, IRIns *in);
static int (*ir_join_table)(const unsigned char *tab, int n, int *callee);

/* the failure of check i of a chain (block fb): a call of pc_oob (file,
   at, i, L) as the run time's check makes it, i the check's index (iv, or
   the same sum of x and k made again there); *at the place, *call the
   call. fa0: the first failure's call, whose file and other arguments it
   has */
static int ir_join_fail(IRFunc *f, int fb, int iv, int x, int64_t k, int w, int L, IRIns *fa0, int64_t *at,
                        IRIns **call)
{
    IRBlock *F = &f->b[fb];
    IRIns *c = NULL, *d0, *d1;
    int j, q, xi, wi;
    int64_t ki;
    if (F->term != IRT_STOP || F->nparam)
        return 0;
    for (j = 0; j < F->nins; j++)
        if (F->ins[j].op == IR_CALL) {
            if (c)
                return 0;
            c = &F->ins[j];
        }
    if (!c || c->naux < 4 || c->c || c->conv || !ir_join_is_oob(f, c) || ir_res(f, c->aux[3]) != L
        || !ir_constv(f, c->aux[1], at) || *at < 0 || *at > 0xffffffffLL)
        return 0;
    if (ir_res(f, c->aux[2]) != iv) {
        ir_join_idx(f, c->aux[2], &xi, &ki, &wi);
        if (xi != x || ki != k || (k && wi != w))
            return 0;
    }
    d0 = ir_def(f, c->aux[0]);
    if (!d0 || d0->op != IR_ADDR || d0->m.kind != IRA_SYM)
        return 0;
    if (fa0) {
        if (c->naux != fa0->naux || c->rel.sym != fa0->rel.sym || c->rel.type != fa0->rel.type)
            return 0;
        for (q = 0; q < c->naux; q++) {
            int u = ir_res(f, c->aux[q]), v = ir_res(f, fa0->aux[q]);
            if (q == 1 || q == 2 || u == v)
                continue;
            d0 = ir_def(f, u), d1 = ir_def(f, v);
            if (q || !d0 || !d1 || d0->op != IR_ADDR || d1->op != IR_ADDR || d0->m.kind != d1->m.kind
                || d0->m.base != d1->m.base || d0->m.index != d1->m.index || d0->m.scale != d1->m.scale
                || d0->m.disp != d1->m.disp || d0->m.rel.type != d1->m.rel.type || d0->m.rel.sym != d1->m.rel.sym
                || d0->m.rel.addend != d1->m.rel.addend)
                return 0;
        }
    }
    *call = c;
    return 1;
}

#define IR_JOIN_MAX 8

/* whether the first m checks of a chain (their k and widths w; ux the
   most x can be, ir_umax) can be made one (ir_check_join): no sum can
   wrap, x + K below 2^32 when a sum is 32-bit, below 2^63 */
static int ir_join_ok(int m, const int64_t *k, const int *w, uint64_t ux)
{
    int i, s32 = 0;
    uint64_t K = 0;
    for (i = 0; i < m; i++) {
        if ((uint64_t)k[i] > K)
            K = (uint64_t)k[i];
        if (k[i] && w[i] == 32)
            s32 = 1;
    }
    if (ux >= (uint64_t)1 << 63)
        return 0;
    return !s32 || ux + K <= 0xffffffffULL;
}

/* IR.8 (-fopt-irjoin): index checks in a row of the same index made one. A
   check is a block ending in cbr (icmp.uge.64 i, L), its taken way a block
   that stops in the run time's pc_oob (file, at, i, L). A chain: a check A
   (not a cold block), then B1 .. Bm, each the way on of the one before,
   its only predecessor, holding only loads and operations without effects
   and ending in a check of the same L and file; each index x + k as the
   code makes it (x itself k 0; an add of x and a constant below 128 at
   width w, 32 or 64), no sum able to wrap: x below 2^63, below 2^31 when a
   sum is 32-bit. K the largest k:

     A:   ...  s = add.64 x, K
          cbr (icmp.uge.64 s, L), N, B1         (each Bi's check gone: br on)
     N:   call pc_oob_chain (file, tab, x, L)   (cold; it does not return)
          stop

   tab: the checks' k, which sums are 32-bit, and their places, in the
   code's order. Why the program does the same: every index is x + k
   exactly, at most s. When s < L none fails: the Bs run as before without
   theirs. When s >= L the check of K fails, so one does: pc_oob_chain
   tests the indexes in the code's order and stops at the first that fails,
   with the message and place its own check had (the Bs the code would
   have passed did only loads of bytes the checks before made valid,
   nothing anyone sees). The failures' blocks are left to no one. A sum
   that may wrap at 32 bits (x a full 32-bit value, the tree's every chain
   in 2026-12) could make none fail and the code go on: a way back from the
   cold block to B1 for it cost more spills in large functions (stun_parse
   +44) than the checks it saved, so such chains stay as they are. The
   number of chains */
static int ir_check_join(IRFunc *f)
{
    int a, j, n = 0, nb0 = f->nblocks;
    if (!ir_join_is_oob || !ir_join_table)
        return 0;
    for (a = 0; a < nb0; a++) {
        IRIns *c0 = ir_join_check(f, a), *calls[IR_JOIN_MAX], in;
        int blk[IR_JOIN_MAX], fl[IR_JOIN_MAX], iv[IR_JOIN_MAX], w[IR_JOIN_MAX];
        int64_t k[IR_JOIN_MAX], at[IR_JOIN_MAX], K;
        unsigned char tab[4 + 5 * IR_JOIN_MAX];
        int m = 1, x, L, i, cur, s, cfail, orig, nb, file, tsym, callee, ntab, *aux;
        uint64_t ux;
        if (!c0 || f->b[a].unlikely)
            continue;
        L = ir_res(f, c0->b);
        blk[0] = a, fl[0] = f->b[a].succ[0].to, iv[0] = ir_res(f, c0->a);
        ir_join_idx(f, iv[0], &x, &k[0], &w[0]);
        ux = ir_umax(f, x, 0);
        if (k[0] > 127 || ux >= (uint64_t)1 << 63 || !ir_join_fail(f, fl[0], iv[0], x, k[0], w[0], L, NULL, &at[0], &calls[0]))
            continue;
        for (cur = a; m < IR_JOIN_MAX;) {
            int b = f->b[cur].succ[1].to, xb, ok = 1;
            IRBlock *B = &f->b[b];
            IRIns *cbi;
            if (B->npred != 1 || B->nparam || B->unlikely || !(cbi = ir_join_check(f, b))
                || ir_res(f, cbi->b) != L)
                break;
            for (i = 0; i < m; i++)
                if (blk[i] == b || fl[i] == b)
                    ok = 0;
            iv[m] = ir_res(f, cbi->a);
            ir_join_idx(f, iv[m], &xb, &k[m], &w[m]);
            if (!ok || xb != x || k[m] > 127
                || !ir_join_fail(f, B->succ[0].to, iv[m], x, k[m], w[m], L, calls[0], &at[m], &calls[m]))
                break;
            for (j = 0; j < B->nins && ok; j++) {
                IRIns *bi = &B->ins[j];
                if (bi->op == IR_NOP)
                    continue;
                if (bi->op == IR_VOP || bi->op == IR_CALLRES || bi->op == IR_ENTRY || ir_effect(bi))
                    ok = 0;
            }
            if (!ok)
                break;
            blk[m] = b, fl[m] = B->succ[0].to;
            m++;
            cur = b;
        }
        while (m >= 2 && !ir_join_ok(m, k, w, ux))
            m--;
        if (m < 2)
            continue;
        /* the table: c, the k (0x80: a 32-bit sum), the places from byte 4 */
        memset(tab, 0, sizeof tab);
        tab[0] = (unsigned char)m;
        K = 0;
        for (i = 0; i < m; i++) {
            tab[1 + i] = (unsigned char)(k[i] | (k[i] && w[i] == 32 ? 0x80 : 0));
            if (k[i] > K)
                K = k[i];
        }
        ntab = (1 + m + 3) & ~3;
        for (i = 0; i < m; i++, ntab += 4) {
            uint32_t u = (uint32_t)at[i];
            memcpy(tab + ntab, &u, 4);
        }
        tsym = ir_join_table(tab, ntab, &callee);
        orig = f->b[a].term_orig;
        /* A: the one test */
        memset(&in, 0, sizeof in);
        in.op = IR_CONST, in.t = IRT_I64, in.w = 64, in.imm = K, in.orig = orig;
        j = ir_emit(f, a, &in);
        memset(&in, 0, sizeof in);
        in.op = IR_ADD, in.t = IRT_I64, in.w = 64, in.a = x, in.b = j, in.orig = orig;
        s = ir_emit(f, a, &in);
        memset(&in, 0, sizeof in);
        in.op = IR_ICMP, in.t = IRT_I64, in.w = 64, in.cc = IRC_UGE, in.a = s, in.b = L, in.orig = orig;
        cfail = ir_emit(f, a, &in);
        /* N: pc_oob_chain (file, tab, x, L), which stops (the call's other
           arguments the first failure's: none) */
        nb = ir_block(f, f->b[fl[0]].start);
        f->b[nb].sealed = f->b[nb].filled = 1, f->b[nb].unlikely = 1;
        file = ir_res(f, calls[0]->aux[0]);
        if (f->v[file].kind == 0 && f->v[file].block == fl[0]) {
            in = *ir_def(f, file);
            in.dst = 0, in.naux = 0, in.aux = NULL;
            file = ir_emit(f, nb, &in);
        }
        memset(&in, 0, sizeof in);
        in.op = IR_ADDR, in.t = IRT_I64, in.w = 64, in.orig = orig;
        in.m.kind = IRA_SYM, in.m.rel.type = ir_def(f, file)->m.rel.type;
        in.m.rel.sym = tsym;
        j = ir_emit(f, nb, &in);
        in = *calls[0];
        aux = pecc_mallocz(in.naux * sizeof *aux);
        aux[0] = file, aux[1] = j, aux[2] = x, aux[3] = L;
        in.dst = 0, in.aux = aux, in.rel.sym = callee, in.orig = orig;
        ir_emit(f, nb, &in);
        f->b[nb].term = IRT_STOP, f->b[nb].term_orig = orig;
        /* the edges: A to N and B1; each B on, its failure left */
        ir_pred_drop(f, fl[0], a);
        f->b[a].cond = cfail;
        f->b[a].succ[0].to = nb;
        ir_add_pred(f, nb, a);
        for (i = 1; i < m; i++) {
            IRBlock *B = &f->b[blk[i]];
            ir_pred_drop(f, fl[i], blk[i]);
            B->term = IRT_BR, B->cond = 0;
            B->succ[0] = B->succ[1];
            memset(&B->succ[1], 0, sizeof B->succ[1]);
        }
        n++;
    }
    if (n)
        rr_prune(f);
    return n;
}
/* IR.6: a sign extension of a small counter is the counter (it is zero
   above 31 bits already); a signed division or remainder of a small value
   by a constant is the unsigned one (ir_divpow2: a shift, a mask); a
   constant added to a sum with a constant, one addition (a pointer's
   steps: p + 4 + 4 + 4 as p + 12). The number of changes */
static int ir_loops(IRFunc *f)
{
    int i, j, n = 0, nrpo, *idom, *rpo, *order;
    unsigned char *busy, *zb = NULL;
    if (f->nblocks < 2)
        return 0;
    idom = pecc_malloc(f->nblocks * sizeof *idom);
    rpo = pecc_malloc(f->nblocks * sizeof *rpo);
    order = pecc_malloc(f->nblocks * sizeof *order);
    busy = pecc_mallocz(f->nvals + 1);
    if (!ir_doms(f, idom, rpo, &nrpo, order))
        goto out;
    for (i = 0; i < f->nblocks; i++) {
        if (idom[i] < 0)
            continue;
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *d;
            int64_t c1, c2;
            int a = ir_res(f, in->a);
            if (!in->dst || in->t != IRT_I64)
                continue;
            if (in->op == IR_SEXT && in->w == 32 && a && f->v[a].t == IRT_I64
                && (f->v[a].kind == 1 ? (zb ? zb : (zb = pecc_malloc(f->nvals), ir_zbits_all(f, zb), zb))[a] : ir_zbits(f, a)) <= 32
                && ir_small(f, a, idom, busy, 0) >= 0) {
                ir_alias(f, in, a);
                n++;
            } else if ((in->op == IR_SDIV || in->op == IR_SREM) && in->w == 32 && ir_constv(f, in->b, &c1)
                       && (int32_t)c1 > 0 && ir_small(f, a, idom, busy, 0) >= 0) {
                in->op = in->op == IR_SDIV ? IR_UDIV : IR_UREM;
                n++;
            } else if (in->op == IR_ADD && (in->w == 64 || in->w == 32) && ir_constv(f, in->b, &c2) && a
                       && (d = ir_def(f, a)) && d->op == IR_ADD && d->w == in->w && d->t == IRT_I64
                       && ir_constv(f, d->b, &c1) && !d->rel.sym && ir_res(f, d->a)) {
                int at = j, cv, x = ir_res(f, d->a);
                int64_t s = (int64_t)((uint64_t)c1 + (uint64_t)c2);
                if (in->w == 32)
                    s = (int64_t)(uint32_t)s;
                cv = ir_before(f, i, &at, IR_CONST, 64, 0, 0, s, in->orig);
                in = &f->b[i].ins[at];
                in->a = x;
                in->b = cv;
                j = at;
                n++;
            }
        }
    }
out:
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(busy);
    pecc_free(zb);
    return n;
}

/* IR.6 (irloops): strength reduction. In an innermost loop whose header
   h has one predecessor outside it (pre), a parameter p of h that every
   edge back into h passes as p + c (64 bits, c a constant) is a counter.
   A 64-bit product of a value affine in p (p shifted or multiplied by
   constants, values the loop does not change added or subtracted; s its
   scale) and a value k the loop does not change becomes a new parameter t
   of h: t enters as the product made at pre's end with p's first value,
   and each edge back passes t + s * c * k (s * c * k made at pre's end).
   Modular arithmetic: the same bits as the products (gcc: -fivopts). The
   number of products replaced */
#define IR_SR_DEPTH 8
#define IR_SR_MAX 4

static char *ir_inner_loops(IRFunc *f);

/* whether v is one the loop does not change: a constant, or defined
   outside the loop */
static int ir_sr_inv(IRFunc *f, int v, const char *inloop)
{
    int64_t c;
    v = ir_res(f, v);
    return v && (ir_constv(f, v, &c) || !inloop[f->v[v].block]);
}

/* whether v is affine in p (a + s * p), its scale in *s */
static int ir_sr_aff(IRFunc *f, int v, int p, const char *inloop, int depth, int64_t *s)
{
    IRIns *d;
    int64_t c, sa;
    v = ir_res(f, v);
    if (v == p) {
        *s = 1;
        return 1;
    }
    if (!v || depth > IR_SR_DEPTH || f->v[v].kind != 0 || !inloop[f->v[v].block])
        return 0;
    d = ir_def(f, v);
    if (!d || d->w != 64 || d->t != IRT_I64 || d->rel.sym)
        return 0;
    switch (d->op) {
    case IR_ADD:
    case IR_SUB:
        if (ir_sr_inv(f, d->b, inloop) && ir_sr_aff(f, d->a, p, inloop, depth + 1, &sa)) {
            *s = sa;
            return 1;
        }
        if (ir_sr_inv(f, d->a, inloop) && ir_sr_aff(f, d->b, p, inloop, depth + 1, &sa)) {
            *s = d->op == IR_SUB ? (int64_t)(0 - (uint64_t)sa) : sa;
            return 1;
        }
        return 0;
    case IR_SHL:
        if (ir_constv(f, d->b, &c) && c >= 0 && c < 63 && ir_sr_aff(f, d->a, p, inloop, depth + 1, &sa)) {
            *s = (int64_t)((uint64_t)sa << c);
            return 1;
        }
        return 0;
    case IR_MUL:
        if (ir_constv(f, d->b, &c) && ir_sr_aff(f, d->a, p, inloop, depth + 1, &sa)) {
            *s = (int64_t)((uint64_t)sa * (uint64_t)c);
            return 1;
        }
        return 0;
    /* (-x is 0 - x: a sub. IR_NEG is only blsi's, read by its and) */
    }
    return 0;
}

/* a value the loop does not change, usable at pre's end: a constant made
   there again (its instruction may be in the loop) */
static int ir_sr_at_pre(IRFunc *f, int v, int pre, int orig)
{
    int64_t c;
    int at;
    v = ir_res(f, v);
    if (!ir_constv(f, v, &c))
        return v;
    at = f->b[pre].nins;
    return ir_before(f, pre, &at, IR_CONST, 64, 0, 0, c, orig);
}

/* the affine value v made again at pre's end, p0 for p */
static int ir_sr_clone(IRFunc *f, int v, int p, int p0, int pre, const char *inloop)
{
    IRIns d;
    int a, b, at;
    v = ir_res(f, v);
    if (v == p)
        return p0;
    if (ir_sr_inv(f, v, inloop))
        return ir_sr_at_pre(f, v, pre, 0);
    d = *ir_def(f, v);
    a = ir_sr_clone(f, d.a, p, p0, pre, inloop);
    b = ir_sr_clone(f, d.b, p, p0, pre, inloop);
    at = f->b[pre].nins;
    return ir_before(f, pre, &at, d.op, 64, a, b, 0, d.orig);
}

/* a new parameter of loop header h: t0 on the edge from pre, t + dl on
   each edge back (dl a value made at pre's end); 0 when an edge's
   arguments do not fit (the function fails) */
static int ir_sr_param(IRFunc *f, int h, int pre, int t0, int dl, int orig)
{
    IRBlock *hb = &f->b[h];
    int t = ir_value(f, IRT_I64, 1, h, hb->nparam), q;
    IR_GROW(hb->param, hb->nparam, hb->aparam);
    hb->param_var = pecc_realloc(hb->param_var, hb->aparam * sizeof *hb->param_var);
    hb->param[hb->nparam] = t, hb->param_var[hb->nparam] = 0;
    hb->nparam++;
    for (q = 0; q < hb->npred; q++) {
        int pb = hb->pred[q], seen = 0, r;
        IREdge *ed;
        for (r = 0; r < q; r++)
            if (hb->pred[r] == pb)
                seen++;
        ed = ir_edge_to(f, pb, h, seen);
        if (!ed || ed->nargs != hb->nparam - 1) {   /* cover: an internal check */
            ir_fail(f, "strength: edge arguments");
            return 0;
        }
        if (pb == pre)
            r = t0;
        else {
            int at2 = f->b[pb].nins;
            r = ir_before(f, pb, &at2, IR_ADD, 64, t, dl, 0, orig);
        }
        ed->args = pecc_realloc(ed->args, (ed->nargs + 1) * sizeof *ed->args);
        ed->args[ed->nargs++] = r;
        hb = &f->b[h];
    }
    return t;
}

static int ir_strength(IRFunc *f)
{
    int nb = f->nblocks, h, i, j, k, e, n = 0, nrpo;
    int *idom, *rpo, *order, *stack;
    char *inner, *inloop;
    if (nb < 2 || nb > 2000)
        return 0;
    idom = pecc_malloc(nb * sizeof *idom), rpo = pecc_malloc(nb * sizeof *rpo);
    order = pecc_malloc(nb * sizeof *order), stack = pecc_malloc((nb + 1) * sizeof *stack);
    inloop = pecc_malloc(nb);
    inner = ir_inner_loops(f);
    if (!ir_doms(f, idom, rpo, &nrpo, order))
        goto out;
    for (h = 0; h < nb; h++) {
        IRBlock *hb = &f->b[h];
        int sp = 0, pre = -1, npre = 0, ok = 1, done = 0, np, nmade = 0;
        int made[IR_SR_MAX], made0[IR_SR_MAX], madedl[IR_SR_MAX];   /* the products made parameters: t, t0, dl */
        if (order[h] < 0 || !inner[h] || hb->ibr)
            continue;
        memset(inloop, 0, nb);
        inloop[h] = 1;
        for (k = 0; k < hb->npred; k++) {
            int q = hb->pred[k];
            if (order[q] >= 0 && ir_dominates(idom, h, q) && !inloop[q])
                inloop[q] = 1, stack[sp++] = q;
        }
        if (!sp)
            continue;
        while (sp) {
            int b = stack[--sp];
            for (k = 0; k < f->b[b].npred; k++) {
                int q = f->b[b].pred[k];
                if (!inloop[q] && order[q] >= 0)
                    inloop[q] = 1, stack[sp++] = q;
            }
        }
        for (i = 0; i < nb && ok; i++)
            if (inloop[i] && (!inner[i] || f->b[i].ibr))
                ok = 0;
        for (k = 0; k < hb->npred && ok; k++)
            if (!inloop[hb->pred[k]]) {
                if (pre >= 0 && pre != hb->pred[k])
                    ok = 0;
                pre = hb->pred[k], npre++;
            }
        if (!ok || npre != 1 || !ir_edge_to(f, pre, h, 0) || ir_edge_to(f, pre, h, 1))
            continue;
        np = hb->nparam;
        for (k = 0; k < np && done < IR_SR_MAX; k++) {
            int p = hb->param[k], p0;
            int64_t c = 0;
            int have = 0;
            if (f->v[p].t != IRT_I64)
                continue;
            /* every edge back: p + c, one c */
            for (i = 0; i < hb->npred && ok; i++) {
                int q = hb->pred[i];
                IRBlock *qb = &f->b[q];
                if (q == pre)
                    continue;
                for (e = 0; e < (qb->term == IRT_CBR ? 2 : qb->term == IRT_BR ? 1 : 0); e++) {
                    IRIns *d;
                    int64_t cc;
                    if (qb->succ[e].to != h)
                        continue;
                    if (k >= qb->succ[e].nargs || !(d = ir_def(f, ir_res(f, qb->succ[e].args[k])))
                        || d->op != IR_ADD || d->w != 64 || d->rel.sym || ir_res(f, d->a) != p
                        || !ir_constv(f, d->b, &cc) || cc == 0 || (have && cc != c))
                        have = -1;
                    else if (have >= 0)
                        c = cc, have = 1;
                }
                if (have < 0)
                    break;
            }
            if (have != 1)
                continue;
            {
                IREdge *pe = ir_edge_to(f, pre, h, 0);
                if (k >= pe->nargs)
                    continue;
                p0 = ir_res(f, pe->args[k]);
            }
            /* the products */
            for (i = 0; i < nb && done < IR_SR_MAX; i++) {
                if (!inloop[i])
                    continue;
                for (j = 0; j < f->b[i].nins && done < IR_SR_MAX; j++) {
                    IRIns *x = &f->b[i].ins[j];
                    int64_t s = 0, kc, step;
                    int av, kv, t, t0, dl;
                    if (x->op != IR_MUL || x->w != 64 || x->t != IRT_I64 || !x->dst || x->rel.sym)
                        continue;
                    if (ir_sr_inv(f, x->b, inloop) && ir_sr_aff(f, x->a, p, inloop, 0, &s))
                        av = x->a, kv = x->b;
                    else if (ir_sr_inv(f, x->a, inloop) && ir_sr_aff(f, x->b, p, inloop, 0, &s))
                        av = x->b, kv = x->a;
                    else
                        continue;
                    /* (a constant power of two: a shift or an address's scale already) */
                    if (ir_constv(f, kv, &kc) && (kc & (kc - 1)) == 0)
                        continue;
                    step = (int64_t)((uint64_t)s * (uint64_t)c);
                    {
                        int orig = x->orig, at;
                        int e0 = ir_sr_clone(f, av, p, p0, pre, inloop);
                        int k0 = ir_sr_at_pre(f, kv, pre, orig);
                        at = f->b[pre].nins;
                        t0 = ir_before(f, pre, &at, IR_MUL, 64, e0, k0, 0, orig);
                        if (ir_constv(f, kv, &kc))
                            dl = ir_before(f, pre, &at, IR_CONST, 64, 0, 0,
                                           (int64_t)((uint64_t)step * (uint64_t)kc), orig);
                        else {
                            int sc = ir_before(f, pre, &at, IR_CONST, 64, 0, 0, step, orig);
                            dl = ir_before(f, pre, &at, IR_MUL, 64, sc, k0, 0, orig);
                        }
                        if (!(t = ir_sr_param(f, h, pre, t0, dl, orig)))
                            goto out;
                        x = &f->b[i].ins[j];
                        ir_alias(f, x, t);
                        if (nmade < IR_SR_MAX)
                            made[nmade] = t, made0[nmade] = t0, madedl[nmade] = dl, nmade++;
                        n++, done++;
                    }
                }
            }
        }
        /* a sum or difference of a product made a parameter t above and a
           value the loop does not change, when nothing else reads t (but
           its steps), is t itself made that value: it enters as A +- t0
           and steps by +-dl (e = A - t: gfx_fill_triangle's edge
           functions, three subtractions a pixel and the registers they
           held, which spilled the rest) */
        if (nmade) {
            int *uses = pecc_mallocz(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
            for (i = 0; i < nb; i++) {
                if (!inloop[i])
                    continue;
                for (j = 0; j < f->b[i].nins; j++) {
                    IRIns *x = &f->b[i].ins[j];
                    int a, b, m, inv, tside, u0, du, orig, at, kt, q, nback = 0, isstep = 0;
                    IREdge *pe;
                    if ((x->op != IR_ADD && x->op != IR_SUB) || x->w != 64 || x->t != IRT_I64 || !x->dst
                        || x->rel.sym)
                        continue;
                    a = ir_res(f, x->a), b = ir_res(f, x->b);
                    for (m = 0; m < nmade && made[m] != a && made[m] != b; m++)
                        ;
                    if (m == nmade || (a == made[m] && b == made[m]))
                        continue;
                    tside = made[m] == a ? 0 : 1;
                    inv = tside ? a : b;
                    if (!ir_sr_inv(f, inv, inloop))
                        continue;
                    /* t's index; its steps (each edge back's argument) */
                    hb = &f->b[h];
                    for (kt = 0; kt < hb->nparam && hb->param[kt] != made[m]; kt++)
                        ;
                    if (kt == hb->nparam)
                        continue;
                    for (q = 0; q < hb->npred; q++) {
                        int pb = hb->pred[q], seen = 0, r;
                        IREdge *ed;
                        IRIns *sd;
                        if (pb == pre)
                            continue;
                        for (r = 0; r < q; r++)
                            if (hb->pred[r] == pb)
                                seen++;
                        ed = ir_edge_to(f, pb, h, seen);
                        if (!ed || kt >= ed->nargs || !(sd = ir_def(f, ir_res(f, ed->args[kt])))
                            || sd->op != IR_ADD || ir_res(f, sd->a) != made[m] || ir_res(f, sd->b) != madedl[m]) {    /* cover: ir_sr_param made each step so */
                            nback = -1;
                            break;
                        }
                        if (ir_res(f, ed->args[kt]) == x->dst)
                            isstep = 1;
                        nback++;
                    }
                    /* (x is not one of t's steps; t is read by x and them only) */
                    if (nback <= 0 || isstep || uses[made[m]] != 1 + nback)
                        continue;
                    orig = x->orig;
                    inv = ir_sr_at_pre(f, inv, pre, orig);
                    at = f->b[pre].nins;
                    u0 = ir_before(f, pre, &at, x->op, 64, tside ? inv : made0[m], tside ? made0[m] : inv, 0, orig);
                    du = madedl[m];
                    if (x->op == IR_SUB && tside)   /* inv - t: the other way */
                        du = ir_before(f, pre, &at, IR_NEG, 64, du, 0, 0, orig);
                    /* t enters as u0 and steps by du; x is t */
                    hb = &f->b[h];
                    pe = ir_edge_to(f, pre, h, 0);
                    pe->args[kt] = u0;
                    for (q = 0; q < hb->npred; q++) {
                        int pb = hb->pred[q], seen = 0, r;
                        if (pb == pre)
                            continue;
                        for (r = 0; r < q; r++)
                            if (hb->pred[r] == pb)
                                seen++;
                        ir_def(f, ir_res(f, ir_edge_to(f, pb, h, seen)->args[kt]))->b = du;
                    }
                    x = &f->b[i].ins[j];
                    ir_alias(f, x, made[m]);
                    made[m] = 0; /* (t is now another value: once) */
                    n++;
                }
            }
            pecc_free(uses);
        }
    }
out:
    pecc_free(idom), pecc_free(rpo), pecc_free(order), pecc_free(stack);
    pecc_free(inloop), pecc_free(inner);
    return n;
}

static int ir_pure(IRIns *in)
{
    switch (in->op) {
    case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR:
    case IR_SHL: case IR_LSHR: case IR_ASHR: case IR_ROL: case IR_ROR:
    case IR_NEG: case IR_NOT: case IR_BSWAP: case IR_POPCNT: case IR_LZCNT: case IR_TZCNT: case IR_UMULH:
    case IR_CRC32:
    case IR_BZHI: case IR_BEXTR: case IR_PDEP: case IR_PEXT:
    case IR_SEXT: case IR_ZEXT: case IR_INSERT: case IR_ICMP: case IR_SELECT:
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FSQRT: case IR_FCMP:
    case IR_FROUND: case IR_BITCAST: case IR_SITOF: case IR_FTOSI: case IR_FCVT: case IR_VOP:
    case IR_CONST:
        return 1;
    case IR_ADDR:
        return in->m.kind != IRA_SP && in->m.kind != IRA_TLS;
    case IR_LOAD:
        return in->ro && !in->vol;   /* (read-only data: the same bytes always) */
    }
    return 0;
}

/* a hash of what an instruction computes (ir_same's fields) */
static unsigned ir_hash(IRFunc *f, IRIns *in)
{
    uint64_t h = in->op;
    h = h * 31 + in->w;
    h = h * 31 + in->t;
    h = h * 31 + in->cc;
    h = h * 1000003 + (uint64_t)in->imm;
    h = h * 1000003 + (unsigned)ir_res(f, in->a);
    h = h * 1000003 + (unsigned)ir_res(f, in->b);
    h = h * 1000003 + (unsigned)ir_res(f, in->c);
    h = h * 1000003 + (unsigned)ir_res(f, in->k);
    h = h * 31 + (unsigned)in->rel.sym + (uint64_t)in->rel.addend;
    h = h * 31 + in->m.kind;
    h = h * 1000003 + (unsigned)ir_res(f, in->m.base) + (uint64_t)in->m.disp;
    h = h * 1000003 + (unsigned)ir_res(f, in->m.index) * 8 + in->m.scale;
    h = h * 31 + (unsigned)in->m.rel.sym + (uint64_t)in->m.rel.addend;
    return (unsigned)(h ^ (h >> 29));
}

/* values across blocks: a pure operation that one in a block dominating
   it computed already is that one's value (blocks in reverse postorder,
   the candidates in a hash table, dominance by the dominator tree's
   numbers) */
static int ir_gvn(IRFunc *f)
{
    int nb = f->nblocks, i, j, k, n = 0, nrpo, nins = 0, size, ne = 0;
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order);
    int *pre = pecc_malloc(nb * sizeof *pre), *post = pecc_malloc(nb * sizeof *post);
    int *head;
    struct ir_ge { int b, j, next; } *ent;
    ir_doms(f, idom, rpo, &nrpo, order);
    ir_domnum(f, idom, pre, post);
    for (i = 0; i < nb; i++)
        nins += f->b[i].nins;
    for (size = 64; size < 2 * nins; size *= 2)
        ;
    head = pecc_malloc(size * sizeof *head);
    for (i = 0; i < size; i++)
        head[i] = -1;
    ent = pecc_malloc((nins + 1) * sizeof *ent);
    for (i = 0; i < nrpo; i++) {
        int bi = rpo[i];
        IRBlock *b = &f->b[bi];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            unsigned h;
            if (!in->dst || !ir_pure(in) || b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN)
                continue; /* (the dispatch chain's comparisons stay its own: xs_dispatch) */
            h = ir_hash(f, in) & (size - 1);
            for (k = head[h]; k >= 0; k = ent[k].next) {
                IRIns *o = &f->b[ent[k].b].ins[ent[k].j];
                if (o->dst && ir_dom_fast(pre, post, ent[k].b, bi) && ir_same(f, o, in))
                    break;
            }
            if (k >= 0) {
                ir_alias(f, in, f->b[ent[k].b].ins[ent[k].j].dst);
                n++;
                continue;
            }
            ent[ne].b = bi, ent[ne].j = j, ent[ne].next = head[h];
            head[h] = ne++;
        }
    }
    pecc_free(head);
    pecc_free(ent);
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(pre);
    pecc_free(post);
    return n;
}

/* the blocks of innermost loops (loops none of whose blocks but the header
   is a header): 1 in the array returned (to free); none in a function of
   more than 2000 blocks */
static char *ir_inner_loops(IRFunc *f)
{
    int nb = f->nblocks, h, k, i, nrpo;
    char *inner = pecc_mallocz(nb + 1), *inloop, *hdr;
    int *idom, *rpo, *order, *stack;
    if (nb > 2000)
        return inner;
    idom = pecc_malloc(nb * sizeof *idom), rpo = pecc_malloc(nb * sizeof *rpo);
    order = pecc_malloc(nb * sizeof *order), stack = pecc_malloc((nb + 1) * sizeof *stack);
    inloop = pecc_malloc(nb), hdr = pecc_mallocz(nb);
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
        if (!other)
            for (i = 0; i < nb; i++)
                if (inloop[i])
                    inner[i] = 1;
    }
    pecc_free(idom), pecc_free(rpo), pecc_free(order), pecc_free(stack);
    pecc_free(inloop), pecc_free(hdr);
    return inner;
}

/* loop-invariant code: in a loop (a back edge's target, its header, and
   the blocks it dominates that reach the back edge), a pure operation
   whose operands are all defined outside the loop moves to the end of the
   header's one predecessor outside it, which every entry into the loop
   passes (no trap, no memory: computing it there when the loop then runs
   no round changes nothing) */
/* per value: 1 when it is read, and only as a branch's condition or a
   select's (its a) */
static char *ir_cond_only(IRFunc *f)
{
    int *all = pecc_malloc((f->nvals + 1) * sizeof *all), *cond = pecc_mallocz((f->nvals + 1) * sizeof *cond);
    char *r = pecc_mallocz(f->nvals + 1);
    int i, j, v;
    ir_count_uses(f, all);
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        if (b->term == IRT_CBR && (v = ir_res(f, b->cond)))
            cond[v]++;
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op == IR_SELECT && (v = ir_res(f, b->ins[j].a)))
                cond[v]++;
    }
    for (v = 1; v < f->nvals; v++)
        r[v] = all[v] > 0 && all[v] == cond[v];
    pecc_free(all), pecc_free(cond);
    return r;
}

static int ir_call_nowrite(IRFunc *f, IRIns *in);

/* whether an IR_VOP, or NULL: only those of integers, may run where the program did not
   (the target's: set by it for a function whose vector instructions leave
   loops) */
static int (*ir_vop_hoist)(IRIns *in);

static int ir_licm(IRFunc *f)
{
    int nb = f->nblocks, i, j, k, h, n = 0, nrpo, nowrite;
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order);
    char *inloop = pecc_malloc(nb);
    int *stack = pecc_malloc((nb + 1) * sizeof *stack);
    /* (a comparison read only as a branch's or a select's condition stays
       where it is: out of the loop it would be a 0/1 kept through it, set
       before and tested again each round, where in it it is one cmp the
       jump or cmov reads; compute_element's target == 11, target < 6 ...) */
    char *condonly = ir_cond_only(f);
    ir_doms(f, idom, rpo, &nrpo, order);
    for (h = 0; h < nb; h++) {
        IRBlock *hb = &f->b[h];
        int pre = -1, npre = 0, sp = 0, any = 0;
        if (order[h] < 0)
            continue;
        /* the loop of header h: blocks reaching a back edge into h */
        memset(inloop, 0, nb);
        inloop[h] = 1;
        for (k = 0; k < hb->npred; k++) {
            int p = hb->pred[k];
            if (order[p] >= 0 && ir_dominates(idom, h, p)) {
                any = 1;
                if (!inloop[p]) {
                    inloop[p] = 1;
                    stack[sp++] = p;
                }
            }
        }
        if (!any)
            continue;
        while (sp) {
            int b = stack[--sp];
            for (k = 0; k < f->b[b].npred; k++) {
                int p = f->b[b].pred[k];
                if (!inloop[p] && order[p] >= 0) {
                    inloop[p] = 1;
                    stack[sp++] = p;
                }
            }
        }
        for (k = 0; k < hb->npred; k++)
            if (!inloop[hb->pred[k]]) {
                if (pre != hb->pred[k])
                    npre++;
                pre = hb->pred[k];
            }
        /* one outside predecessor, which goes only to the header */
        if (npre != 1 || f->b[pre].term != IRT_BR)
            continue;
        /* IR.6 (irloops): a loop that writes no memory (no store, call,
           copy, vector code) and reads nothing volatile: a load in its
           header, which every round and every entry runs (so it is no
           earlier than the first one), moves out too */
        nowrite = pecc_opt(pecc_state, OPTI_IRLOOPS);
        for (i = 0; i < nb && nowrite; i++)
            if (inloop[i])
                for (j = 0; j < f->b[i].nins && nowrite; j++) {
                    IRIns *in = &f->b[i].ins[j];
                    if (in->op == IR_STORE || (in->op == IR_CALL && !ir_call_nowrite(f, in))
                        || in->op == IR_MEMCPY || in->op == IR_MEMSET
                        || in->op == IR_VLOOP || in->op == IR_VOP || in->op == IR_SPADJ || in->op == IR_SPSET
                        || in->op == IR_VMASK
                        || (in->op == IR_LOAD && in->vol) || f->b[i].ibr)
                        nowrite = 0;
                }
        for (i = 0; i < nrpo; i++) {
            int bi = rpo[i];
            IRBlock *b;
            if (!inloop[bi])
                continue;
            b = &f->b[bi];
            if (b->ibr == IRB_DISPATCH || b->ibr == IRB_CHAIN)
                continue; /* (made no code: xs_dispatch) */
            for (j = 0; j < b->nins; j++) {
                IRIns *in = &f->b[bi].ins[j], mv;
                int ops[4], q, ok = 1;
                int hload = nowrite && bi == h && in->op == IR_LOAD && !in->vol && in->m.kind != IRA_NONE;
                if (!in->dst || (!ir_pure(in) && !hload) || in->op == IR_CONST || ((in->op == IR_VOP && ir_vop_hoist ? !ir_vop_hoist(in) : in->t != IRT_I64) && !in->ro && !hload)
                    || in->op == IR_FCMP || in->op == IR_FTOSI)
                    continue; /* (floating operations raise flags: not earlier) */
                if (in->op == IR_ICMP && condonly[in->dst])
                    continue;
                if (in->op == IR_LOAD
                    && ((in->m.kind == IRA_VAL && in->m.base && inloop[f->v[ir_res(f, in->m.base)].block])
                        || (in->m.index && inloop[f->v[ir_res(f, in->m.index)].block])))
                    continue;
                ops[0] = ir_res(f, in->a), ops[1] = ir_res(f, in->b), ops[2] = ir_res(f, in->c);
                ops[3] = ir_res(f, in->k);
                for (q = 0; q < 4 && ok; q++)
                    if (ops[q] && inloop[f->v[ops[q]].block])
                        ok = 0;
                /* an address's base (of a value) and its index, whatever
                   the base's kind */
                if (in->op == IR_ADDR
                    && ((in->m.kind == IRA_VAL && in->m.base && inloop[f->v[ir_res(f, in->m.base)].block])
                        || (in->m.index && inloop[f->v[ir_res(f, in->m.index)].block])))
                    ok = 0;
                if (!ok)
                    continue;
                /* to the predecessor's end: the value keeps its number */
                mv = *in;
                {
                    IRBlock *pb = &f->b[pre];
                    int v = mv.dst, at = pb->nins;
                    IR_GROW(pb->ins, pb->nins, pb->ains);
                    pb->ins[at] = mv;
                    pb->nins++;
                    f->v[v].block = pre, f->v[v].idx = at;
                }
                in = &f->b[bi].ins[j];
                in->op = IR_NOP;
                in->dst = 0;
                in->a = in->b = in->c = 0;
                n++;
            }
        }
    }
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(inloop);
    pecc_free(stack);
    pecc_free(condonly);
    return n;
}

/* whether integer load x, in a block a's branch leads to, may run at a's
   end, before the branch: its bytes lie in what a load or store in a
   reaches with the same base and index, a load's whole object when the
   front noted it (ir_obj_load: reading a struct's member, all its bytes
   are there), with nothing after it in a that may free memory or move
   the stack */
static int ir_spec_load(IRFunc *f, int a, IRIns *x)
{
    IRBlock *b = &f->b[a];
    int j;
    int64_t xd;
    if (x->op == IR_LOAD && x->ro && !x->vol)
        return 1; /* (read-only data at a fixed place: there) */
    if (x->op != IR_LOAD || x->vol || x->t != IRT_I64 || (x->m.kind != IRA_VAL && x->m.kind != IRA_SYM))
        return 0;
    xd = x->m.disp + (x->m.kind == IRA_SYM ? x->m.rel.addend : 0);
    for (j = b->nins - 1; j >= 0; j--) {
        IRIns *in = &b->ins[j];
        int64_t d, lo, hi;
        if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_SPADJ || in->op == IR_SPSET
            || in->op == IR_VLOOP || in->op == IR_VMASK)
            return 0;
        if ((in->op != IR_LOAD && in->op != IR_STORE) || in->vol || in->m.kind != x->m.kind
            || in->m.scale != x->m.scale || ir_res(f, in->m.base) != ir_res(f, x->m.base)
            || ir_res(f, in->m.index) != ir_res(f, x->m.index)
            || in->m.rel.type != x->m.rel.type || in->m.rel.sym != x->m.rel.sym)
            continue;
        d = in->m.disp + (in->m.kind == IRA_SYM ? in->m.rel.addend : 0);
        lo = d, hi = d + in->w / 8;
        if (in->op == IR_LOAD && in->objhi > 0 && pecc_opt_on(pecc_state, OPTI_IRSPEC))
            lo = d + in->objlo, hi = d + in->objhi;
        if (xd >= lo && xd + x->w / 8 <= hi)
            return 1;
    }
    return 0;
}

/* an arm of an if-conversion: block s, entered only from a, goes to one
   block with no parameters of its own and at most lim pure integer
   operations (constants aside) and loads a's end may make (ir_spec_load);
   its target in *to. lim: IR_ARM_OPS; in an innermost loop on a condition
   made from loaded data IR_ARM_LOOP (such a branch is hard to predict, and
   a body of one block is what the vectorizer takes; a condition on the
   counter, as a hash's rounds have, is predicted well) */
#define IR_ARM_OPS 6
#define IR_ARM_LOOP 40
#define IR_MISSED 10        /* IR.9: a branch mispredicted in 1 of its runs in this many, or more */
#define IR_MISSED_MIN 64    /* ... of at least this many runs */

/* whether value v is computed from a load (pure operations, a few deep) */
static int ir_from_load(IRFunc *f, int v, int depth)
{
    IRIns *d = v ? ir_def(f, ir_res(f, v)) : NULL;
    if (!d || depth > 6)
        return 0;
    if (d->op == IR_LOAD)
        return 1;
    if (!ir_pure(d) || d->op == IR_CONST)
        return 0;
    return ir_from_load(f, d->a, depth + 1) || ir_from_load(f, d->b, depth + 1)
           || ir_from_load(f, d->c, depth + 1);
}

static int ir_arm(IRFunc *f, int a, int s, int *to, int lim)
{
    IRBlock *b = &f->b[s];
    int j, n = 0;
    if (s == a || b->npred != 1 || b->pred[0] != a || b->term != IRT_BR || b->nparam)
        return 0;
    for (j = 0; j < b->nins; j++) {
        IRIns *in = &b->ins[j];
        if (in->op == IR_NOP || in->op == IR_CONST)
            continue;
        if (in->op == IR_LOAD) {
            if (in->t != IRT_I64 || !ir_spec_load(f, a, in))
                return 0;
        } else if (!ir_pure(in) || in->t != IRT_I64 || in->op == IR_FCMP || in->op == IR_FTOSI
                   || in->op == IR_ADDR)
            return 0;
        if (++n > lim)
            return 0;
    }
    *to = b->succ[0].to;
    return 1;
}

/* a block's predecessor list without one entry of p */
static void ir_pred_drop(IRFunc *f, int bi, int p)
{
    IRBlock *b = &f->b[bi];
    int k;
    for (k = 0; k < b->npred; k++)
        if (b->pred[k] == p) {
            b->pred[k] = b->pred[--b->npred];
            return;
        }
}

/* a block with nothing to do (no instruction, no parameter, a branch on)
   is passed by: each edge into it goes to its target with its edge's
   arguments (values that dominate it, so its predecessors' ends too). It
   is left reached by nothing. */
static int ir_skip_empty(IRFunc *f)
{
    int e0, j, k, e, n = 0;
    for (e0 = 1; e0 < f->nblocks; e0++) {
        IRBlock *eb = &f->b[e0];
        int t, empty = 1, np;
        if (eb->term != IRT_BR || eb->nparam || eb->npred == 0 || eb->succ[0].to == e0
            || eb->ibr == IRB_LANDING)
            continue; /* (a label's address is a landing's: xl_dispatch) */
        for (j = 0; j < eb->nins; j++)
            if (eb->ins[j].op != IR_NOP)
                empty = 0;
        if (!empty)
            continue;
        t = eb->succ[0].to;
        np = eb->npred;
        for (k = 0; k < np; k++) {
            int p = eb->pred[k];
            IRBlock *pb = &f->b[p];
            for (e = 0; e < (pb->term == IRT_CBR ? 2 : pb->term == IRT_BR ? 1 : 0); e++) {
                IREdge *x = &pb->succ[e];
                if (x->to != e0)
                    continue;
                /* (once per predecessor entry: the next entry of p takes
                   its other edge) */
                x->to = t;
                pecc_free(x->args);
                x->nargs = eb->succ[0].nargs;
                x->args = pecc_malloc((x->nargs + 1) * sizeof *x->args);
                if (x->nargs)
                    memcpy(x->args, eb->succ[0].args, x->nargs * sizeof *x->args);
                ir_add_pred(f, t, p);
                eb = &f->b[e0];
                break;
            }
        }
        /* t had e0 once as a predecessor, for its one edge */
        ir_pred_drop(f, t, e0);
        eb = &f->b[e0];
        eb->npred = 0;
        eb->term = IRT_STOP;
        eb->succ[0].nargs = 0;
        n++;
    }
    return n;
}

/* a block (not the entry) whose one successor s has it as its one
   predecessor: s's code is appended to it, s's parameters are the edge's
   arguments, s's end its end. s is left with nothing, reached by nothing
   (inlining leaves such chains; the passes within a block then see all) */
static int ir_merge_blocks(IRFunc *f)
{
    int i, j, k, e, n = 0;
    for (i = 1; i < f->nblocks; i++) {
        for (;;) {
            IRBlock *a = &f->b[i], *s;
            int si = a->succ[0].to;
            if (a->term != IRT_BR || a->npred == 0 || si == i || si == 0 || f->b[si].npred != 1
                || f->b[si].pred[0] != i || f->b[si].ibr)
                break; /* (a landing stays where its label's address is: xl_dispatch) */
            s = &f->b[si];
            {
                /* (a cycle reached from nowhere else: an argument may be
                   s's own parameter, which would become itself) */
                int own = 0, q;
                for (k = 0; k < s->nparam && !own; k++)
                    for (q = 0; q < s->nparam; q++)
                        if (ir_res(f, a->succ[0].args[k]) == s->param[q])
                            own = 1;
                if (own)
                    break;
            }
            for (k = 0; k < s->nparam; k++)
                f->v[s->param[k]].replaced = ir_res(f, a->succ[0].args[k]);
            for (j = 0; j < s->nins; j++) {
                IRIns *in = &s->ins[j];
                a = &f->b[i];
                IR_GROW(a->ins, a->nins, a->ains);
                a->ins[a->nins] = *in;
                if (in->dst)
                    f->v[in->dst].block = i, f->v[in->dst].idx = a->nins;
                a->nins++;
            }
            a = &f->b[i], s = &f->b[si];
            s->nins = 0;
            pecc_free(a->succ[0].args);
            a->term = s->term, a->cond = s->cond, a->term_orig = s->term_orig;
            a->nret = s->nret, a->ret = s->ret;
            a->succ[0] = s->succ[0], a->succ[1] = s->succ[1];
            for (e = 0; e < (a->term == IRT_CBR ? 2 : a->term == IRT_BR ? 1 : 0); e++) {
                IRBlock *t = &f->b[a->succ[e].to];
                for (k = 0; k < t->npred; k++)
                    if (t->pred[k] == si)
                        t->pred[k] = i;
            }
            s->nparam = 0, s->npred = 0, s->nret = 0, s->ret = NULL;
            s->term = IRT_STOP, s->cond = 0;
            memset(s->succ, 0, sizeof s->succ);
            n++;
        }
    }
    return n;
}

/* full unrolling (IR.5 unroll). A loop of a header h, whose only
   instructions are constants and the comparison its branch reads, and of
   one body block b back to h, whose counter (a parameter of h) starts at a
   constant, goes by a constant in b and is compared with a constant: its
   rounds counted by the comparison itself (at most IR_UNROLL_TRIPS), b
   copied that many times into a new block u between the loop's entry and
   its exit, each copy reading the values the one before gave h; h's
   parameters after the loop the values of the last round. The loop is
   left reached by nothing. Constant indexes into a local array follow
   (ir_promote then makes it values). The number of loops unrolled */
#define IR_UNROLL_TRIPS 16
#define IR_UNROLL_INS 256

static int ir_unroll_map(IRFunc *f, int *vmap, int h, int *cur, int x)
{
    int k;
    IRBlock *H = &f->b[h];
    x = ir_res(f, x);
    if (!x)
        return 0;
    for (k = 0; k < H->nparam; k++)
        if (H->param[k] == x)
            return cur[k];
    return vmap[x] ? vmap[x] : x;
}

static int ir_unroll(IRFunc *f)
{
    int h, n = 0, nb = f->nblocks;
    for (h = 1; h < nb; h++) {
        IRBlock *H = &f->b[h], *B;
        int e, bi = 0, ex, pre, pei = -1, k, j, t, trips = 0, ctr = -1, size = 0, ok = 1;
        int other, cside, u, *cur, *vmap, hot, maxt;
        IRIns *c = NULL, *inc;
        int64_t cv, step, init;
        uint64_t v;
        if (H->term != IRT_CBR || H->npred != 2 || ir_heat_cold(f, h) || H->ibr)
            continue;
        for (e = 0; e < 2; e++) {
            bi = H->succ[e].to;
            if (bi != h && f->b[bi].term == IRT_BR && f->b[bi].succ[0].to == h && f->b[bi].npred == 1
                && f->b[bi].pred[0] == h)
                break;
        }
        if (e == 2 || H->succ[e].nargs)
            continue;
        ex = H->succ[!e].to;
        if (ex == h || ex == bi)
            continue;
        B = &f->b[bi];
        pre = H->pred[0] == bi ? H->pred[1] : H->pred[0];
        /* (not a loop nothing reaches: its entry's arguments may be its
           own parameters, which would stand for themselves) */
        if (pre == bi || pre == h || (pre != 0 && f->b[pre].npred == 0))
            continue;
        for (k = 0; k < (f->b[pre].term == IRT_CBR ? 2 : 1); k++)
            if (f->b[pre].succ[k].to == h)
                pei = pei < 0 ? k : -2;
        if (pei < 0)
            continue;
        for (j = 0; j < H->nins && ok; j++) {
            IRIns *in = &H->ins[j];
            if (in->op == IR_NOP || in->op == IR_CONST)
                continue;
            if (in->op != IR_ICMP || c || in->dst != ir_res(f, H->cond))
                ok = 0;
            c = in;
        }
        if (!ok || !c)
            continue;
        /* (the comparison read by nothing but h's branch: it goes with the
           loop, and a reader elsewhere would read a value nothing makes;
           Csmith 8002518, 8100390, -fopt-check's verifier) */
        {
            int *cu = pecc_mallocz(f->nvals * sizeof *cu), once;
            ir_count_uses(f, cu);
            once = cu[c->dst] == 1;
            pecc_free(cu);
            if (!once)
                continue;
        }
        /* the comparison: a parameter of h against a constant */
        for (k = 0; k < H->nparam; k++)
            if (H->param[k] == ir_res(f, c->a) || H->param[k] == ir_res(f, c->b))
                ctr = k;
        if (ctr < 0)
            continue;
        cside = H->param[ctr] == ir_res(f, c->a) ? 1 : 0;   /* the constant's side: b 1, a 0 */
        other = cside ? c->b : c->a;
        if (!ir_constv(f, other, &cv) || !ir_constv(f, f->b[pre].succ[pei].args[ctr], &init))
            continue;
        inc = ir_def(f, ir_res(f, B->succ[0].args[ctr]));
        if (!inc || (inc->op != IR_ADD && inc->op != IR_SUB) || ir_res(f, inc->a) != H->param[ctr]
            || !ir_constv(f, inc->b, &step) || f->v[inc->dst].block != bi)
            continue;
        /* the rounds: the comparison done as the loop would */
        /* (IR.9: a loop a profile says never ran is left; one it says runs
           at least once a call, up to twice the rounds and the size) */
        hot = ir_heat_hot(f, h);
        maxt = hot ? 2 * IR_UNROLL_TRIPS : IR_UNROLL_TRIPS;
        for (v = (uint64_t)init; trips <= maxt; trips++) {
            uint64_t r;
            if (!ir_eval(IR_ICMP, c->w, c->cc, cside ? v : (uint64_t)cv, cside ? (uint64_t)cv : v, &r)
                || ((r != 0) == (e == 0) && !ir_eval(inc->op, inc->w, 0, v, (uint64_t)step, &v))) {     /* cover: it does both: a comparison and a sum */
                trips = maxt + 1; /* (not evaluated: refused) */
                break;
            }
            if ((r != 0) != (e == 0))
                break;
        }
        if (trips > maxt)
            continue;
        for (j = 0; j < B->nins; j++) {
            if (B->ins[j].op == IR_VLOOP)
                ok = 0;
            if (B->ins[j].op != IR_NOP)
                size++;
        }
        if (!ok || size * trips > (hot ? 2 : 1) * IR_UNROLL_INS)
            continue;
        /* the copies */
        u = ir_block(f, H->start);
        H = &f->b[h], B = &f->b[bi];
        /* (room for the values the copies make too: a copy's operand may
           be one of them) */
        vmap = pecc_mallocz((f->nvals + (size + H->nins + 2) * (trips + 1)) * sizeof *vmap);
        cur = pecc_malloc((H->nparam + 1) * sizeof *cur);
        for (k = 0; k < H->nparam; k++)
            cur[k] = ir_res(f, f->b[pre].succ[pei].args[k]);
        for (j = 0; j < H->nins; j++) {
            /* h's constants, read in b or after the loop */
            IRIns in = f->b[h].ins[j];
            int od = in.dst;
            if (in.op != IR_CONST || !od)
                continue;
            vmap[od] = ir_emit(f, u, &in);  /* (ir_emit gives in a new dst) */
            f->v[od].replaced = vmap[od];
        }
        for (t = 0; t < trips; t++) {
            int nn;
            for (j = 0; j < f->b[bi].nins; j++) {
                IRIns in = f->b[bi].ins[j];
                int od = in.dst, x;
                if (in.op == IR_NOP)
                    continue;
                in.a = ir_unroll_map(f, vmap, h, cur, in.a);
                in.b = ir_unroll_map(f, vmap, h, cur, in.b);
                in.c = ir_unroll_map(f, vmap, h, cur, in.c);
                in.k = ir_unroll_map(f, vmap, h, cur, in.k);
                if (in.m.kind == IRA_VAL)
                    in.m.base = ir_unroll_map(f, vmap, h, cur, in.m.base);
                in.m.index = ir_unroll_map(f, vmap, h, cur, in.m.index);
                if (in.naux) {
                    int *aux = pecc_malloc(in.naux * sizeof *aux);
                    for (x = 0; x < in.naux; x++)
                        aux[x] = ir_unroll_map(f, vmap, h, cur, in.aux[x]);
                    in.aux = aux;
                }
                nn = ir_emit(f, u, &in);
                if (od)
                    vmap[od] = nn;
            }
            {
                int *next = pecc_malloc((f->b[h].nparam + 1) * sizeof *next);
                for (k = 0; k < f->b[h].nparam; k++)
                    next[k] = ir_unroll_map(f, vmap, h, cur, f->b[bi].succ[0].args[k]);
                pecc_free(cur);
                cur = next;
            }
        }
        /* after the loop: h's parameters the last round's values */
        {
            IRBlock *U = &f->b[u];
            IREdge *xe = &f->b[h].succ[!e];
            int *args = pecc_malloc((xe->nargs + 1) * sizeof *args);
            for (k = 0; k < xe->nargs; k++)
                args[k] = ir_unroll_map(f, vmap, h, cur, xe->args[k]);
            for (k = 0; k < f->b[h].nparam; k++)
                if (ir_res(f, cur[k]) != f->b[h].param[k]) /* (never a cycle) */
                    f->v[f->b[h].param[k]].replaced = cur[k];
            U = &f->b[u];
            U->term = IRT_BR, U->term_orig = f->b[h].term_orig;
            U->succ[0].to = ex, U->succ[0].args = args, U->succ[0].nargs = xe->nargs;
        }
        /* the entry to u, u to the exit; the loop reached by nothing */
        {
            IREdge *pe = &f->b[pre].succ[pei];
            IRBlock *X = &f->b[ex];
            pecc_free(pe->args);
            pe->args = NULL, pe->nargs = 0, pe->to = u;
            ir_add_pred(f, u, pre);
            for (k = 0; k < X->npred; k++)
                if (X->pred[k] == h)
                    X->pred[k] = u;
            for (t = 0; t < 2; t++) {
                IRBlock *L = &f->b[t ? bi : h];
                for (j = 0; j < L->nins; j++)
                    L->ins[j].op = IR_NOP, L->ins[j].dst = 0;
                pecc_free(L->succ[0].args), pecc_free(L->succ[1].args);
                memset(L->succ, 0, sizeof L->succ);
                L->term = IRT_STOP, L->npred = 0, L->nparam = 0;
            }
        }
        pecc_free(cur);
        pecc_free(vmap);
        n++;
    }
    return n;
}

/* if-conversion: a conditional branch whose two ways reach one block d,
   each straight or through a small arm (ir_arm), becomes the arms'
   operations in the branching block (pure, no trap, no memory, no
   floating flags: computing both changes nothing) and a branch to d, each
   parameter of d the select of the condition between what the two ways
   give it. The arms are left with nothing, reached by nothing. */
static int ir_ifconv(IRFunc *f)
{
    int i, j, k, n = 0, lim;
    char *inner = NULL;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *a = &f->b[i];
        int t0 = a->succ[0].to, t1 = a->succ[1].to, d0, d1, arm0, arm1, d, cond;
        int *args;
        IRBlock *db;
        if (a->term != IRT_CBR || a->ibr)
            continue;
        if (!inner)
            inner = ir_inner_loops(f);
        lim = inner[i] && ir_from_load(f, a->cond, 0) ? IR_ARM_LOOP : IR_ARM_OPS;
        /* IR.9: a branch a profile saw mispredicted often (IR_MISSED of its
           runs, counting the taken ones only), arms as large as in a loop */
        {
            uint64_t runs, missed;
            if (ir_heat_branch(f, a->term_orig, &runs, &missed) && runs >= IR_MISSED_MIN
                && missed * IR_MISSED >= runs)
                lim = IR_ARM_LOOP;
        }
        arm0 = ir_arm(f, i, t0, &d0, lim);
        if (!arm0)
            d0 = t0;
        arm1 = ir_arm(f, i, t1, &d1, lim);
        if (!arm1)
            d1 = t1;
        /* (both ways straight to d: a branch whose edges only differ in
           their arguments) */
        if (d0 != d1 || (!arm0 && !arm1 && t0 != t1) || d0 == i)
            continue;
        /* (an arm holding more than one select made here before: a chain
           of tests, a switch's, would become selects of every arm, each
           computed every time; a clamp's two levels stay selects) */
        for (k = 0; k < 2; k++) {
            int s = k ? t1 : t0, nsel = 0;
            if (!(k ? arm1 : arm0))
                continue;
            for (j = 0; j < f->b[s].nins; j++)
                nsel += f->b[s].ins[j].op == IR_SELECT;
            if (nsel > 1)
                break;
        }
        if (k < 2)
            continue;
        d = d0;
        db = &f->b[d];
        /* (IR.15: no select of whole vector registers) */
        for (k = 0; k < db->nparam && f->v[db->param[k]].t != IRT_V && f->v[db->param[k]].t != IRT_K; k++)
            ;
        if (k < db->nparam)
            continue;
        /* the arms' instructions to a's end */
        for (k = 0; k < 2; k++) {
            int s = k ? t1 : t0;
            IRBlock *sb;
            if (!(k ? arm1 : arm0))
                continue;
            sb = &f->b[s];
            for (j = 0; j < sb->nins; j++) {
                IRIns *in = &sb->ins[j];
                if (in->op == IR_NOP)
                    continue;
                a = &f->b[i];
                IR_GROW(a->ins, a->nins, a->ains);
                a->ins[a->nins] = *in;
                if (in->dst)
                    f->v[in->dst].block = i, f->v[in->dst].idx = a->nins;
                a->nins++;
            }
            sb = &f->b[s];
            sb->nins = 0;
        }
        /* d's arguments: the two ways' (an arm's edge, or a's own) */
        a = &f->b[i];
        cond = ir_res(f, a->cond);
        args = pecc_malloc((db->nparam + 1) * sizeof *args);
        for (k = 0; k < db->nparam; k++) {
            int v0 = ir_res(f, arm0 ? f->b[t0].succ[0].args[k] : a->succ[0].args[k]);
            int v1 = ir_res(f, arm1 ? f->b[t1].succ[0].args[k] : a->succ[1].args[k]);
            if (v0 == v1)
                args[k] = v0;
            else {
                IRIns s = { 0 };
                s.op = IR_SELECT, s.w = 64, s.t = f->v[v0].t, s.a = cond, s.b = v0, s.c = v1;
                s.orig = a->term_orig;
                args[k] = ir_emit(f, i, &s);
                a = &f->b[i];
            }
        }
        /* the edges: a goes to d alone; the arms are reached by nothing */
        for (k = 0; k < 2; k++) {
            int s = k ? t1 : t0;
            if (k ? arm1 : arm0) {
                IRBlock *sb = &f->b[s];
                ir_pred_drop(f, d, s);
                sb->npred = 0;
                sb->term = IRT_STOP;
                sb->succ[0].nargs = 0;
            } else
                ir_pred_drop(f, d, i);
        }
        a = &f->b[i];
        pecc_free(a->succ[0].args);
        pecc_free(a->succ[1].args);
        a->succ[1].args = NULL, a->succ[1].nargs = 0;
        a->term = IRT_BR;
        a->cond = 0;
        a->succ[0].to = d;
        a->succ[0].args = args;
        a->succ[0].nargs = db->nparam;
        ir_add_pred(f, d, i);
        n++;
    }
    pecc_free(inner);
    return n;
}

/* whether value v is 0 or 1: a comparison, the constants, and, or, xor
   and selects of such */
static int ir_bool(IRFunc *f, int v, int depth)
{
    IRIns *d;
    v = v ? ir_res(f, v) : 0;
    if (!v || depth > 6)
        return 0;
    if (f->v[v].kind == 1) {
        /* a block's parameter: when every value passed for it is 0 or 1
           (itself aside: a loop that passes it on) */
        IRBlock *b = &f->b[f->v[v].block];
        int k, p, e, n = 0;
        for (k = 0; k < b->nparam && b->param[k] != v; k++)
            ;
        if (k == b->nparam || f->v[v].t != IRT_I64 || b->npred > 8)
            return 0;
        for (p = 0; p < b->npred; p++) {
            IRBlock *pb = &f->b[b->pred[p]];
            for (e = 0; e < (pb->term == IRT_CBR ? 2 : pb->term == IRT_BR ? 1 : 0); e++) {
                int x;
                if (pb->succ[e].to != f->v[v].block)
                    continue;
                if (k >= pb->succ[e].nargs)
                    return 0;
                x = ir_res(f, pb->succ[e].args[k]);
                n++;
                if (x != v && !ir_bool(f, x, depth + 2))
                    return 0;
            }
        }
        return n > 0;
    }
    d = ir_def(f, v);
    if (!d)
        return 0;
    switch (d->op) {
    case IR_ICMP: case IR_FCMP:
        return 1;
    case IR_CONST:
        return !d->rel.sym && (d->imm == 0 || d->imm == 1);
    case IR_AND:
        return ir_bool(f, d->a, depth + 1) || ir_bool(f, d->b, depth + 1);
    case IR_OR: case IR_XOR:
        return ir_bool(f, d->a, depth + 1) && ir_bool(f, d->b, depth + 1);
    case IR_ZEXT:
        return ir_bool(f, d->a, depth + 1);
    case IR_SELECT:
        return ir_bool(f, d->b, depth + 1) && ir_bool(f, d->c, depth + 1);
    }
    return 0;
}

/* masks: (x << k >> k) & m (a bit-field's load, then its bits tested)
   is x & m when m lies in the low w - k bits (w the width of all three);
   (x & m) == m for m one bit is (x & m) != 0 (and != m is == 0). The
   number of changes */
static int ir_masks(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *a, *sh;
            int64_t m, k, k2;
            if (in->op == IR_AND && in->t == IRT_I64 && in->w >= 8 && ir_constv(f, in->b, &m) && m >= 0
                && (a = ir_def(f, ir_res(f, in->a))) && a->op == IR_LSHR && a->w == in->w
                && ir_constv(f, a->b, &k) && k > 0 && k < in->w
                && (sh = ir_def(f, ir_res(f, a->a))) && sh->op == IR_SHL && sh->w == in->w
                && ir_constv(f, sh->b, &k2) && k2 == k && (uint64_t)m < ((uint64_t)1 << (in->w - k))) {
                in->a = ir_res(f, sh->a);
                n++;
                continue;
            }
            if (in->op == IR_ICMP && (in->cc == IRC_EQ || in->cc == IRC_NE) && ir_constv(f, in->b, &m)
                && m > 0 && !(m & (m - 1)) && (in->w == 64 || (uint64_t)m < ((uint64_t)1 << in->w))
                && (a = ir_def(f, ir_res(f, in->a))) && a->op == IR_AND && a->w >= in->w
                && ir_constv(f, a->b, &k) && k == m) {
                int at = j, z = ir_before(f, i, &at, IR_CONST, 0, 0, 0, 0, f->b[i].ins[j].orig);
                in = &f->b[i].ins[at];
                in->b = z;
                in->cc = in->cc == IRC_EQ ? IRC_NE : IRC_EQ;
                j = at;
                n++;
                continue;
            }
            /* a store of w bits keeps only the low w bits of its value: a
               zero or sign extension from w bits or more, or an and whose
               mask has all of them, gives it nothing (`*p++ = (uint8_t)x`
               zero-extended x before its byte store) */
            if (in->op == IR_STORE && !in->vol && in->w >= 8 && in->w < 64 && in->a
                && f->v[ir_res(f, in->a)].t == IRT_I64) {
                int steps;
                for (steps = 0; steps < 16; steps++) {
                    int v = ir_res(f, in->a), x;
                    a = ir_def(f, v);
                    /* (x == v: an extension of itself, in a block no edge
                       reaches that no pass took away, -fno-opt-irloops:
                       the walk went round for ever) */
                    if (!a || a->t != IRT_I64 || !(x = ir_res(f, a->a)) || f->v[x].t != IRT_I64 || x == v)
                        break;
                    if (!(((a->op == IR_ZEXT || a->op == IR_SEXT) && a->w >= in->w)
                          || (a->op == IR_AND && ir_constv(f, a->b, &m) && a->w >= in->w
                              && ((uint64_t)m & (((uint64_t)1 << in->w) - 1)) == ((uint64_t)1 << in->w) - 1)))
                        break;
                    in->a = x;
                    n++;
                }
            }
        }
    return n;
}

/* a branch on a comparison of a comparison's result with 0 (a function
   that answers a truth value, inlined: sete, movzx, cmp $0, jne) branches
   on that comparison itself, its ways swapped for == 0; the jcc then fuses
   with the first comparison's cmp. The number of branches changed */
static int ir_cond_cmp(IRFunc *f)
{
    int i, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        IRIns *c, *x;
        int64_t z;
        int v;
        if (b->term != IRT_CBR || b->ibr)
            continue;
        c = ir_def(f, ir_res(f, b->cond));
        if (!c || c->op != IR_ICMP || (c->cc != IRC_NE && c->cc != IRC_EQ) || !ir_constv(f, c->b, &z) || z)
            continue;
        v = ir_res(f, c->a);
        x = ir_def(f, v);
        while (x && x->op == IR_ZEXT && x->w >= 1) {
            v = ir_res(f, x->a);
            x = ir_def(f, v);
        }
        if (!x || (x->op != IR_ICMP && x->op != IR_FCMP))
            continue;
        if (c->cc == IRC_EQ) {
            IREdge t = b->succ[0];
            b->succ[0] = b->succ[1];
            b->succ[1] = t;
        }
        b->cond = v;
        n++;
    }
    return n;
}

/* a count kept by selects is a sum: p ? x + q : x is x + (p & q), and
   p ? x : x + q is x + (!p & q), q 0 or 1 (and p one for the and), the
   add's width w, x zero-extended from w unless w is 64. So an if-converted
   c++ under conditions is one add on c (the loop's chain), of conditions
   the vectorizer takes as masks. The number made so */
static const unsigned char ir_cc_not[IRC_COUNT] = {
    IRC_NE, IRC_EQ, IRC_SGE, IRC_SGT, IRC_SLE, IRC_SLT, IRC_UGE, IRC_UGT, IRC_ULE, IRC_ULT
};

static int ir_select_add(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *ad, *pd;
            int p, x, q = 0, w = 0, inv = 0, at;
            if (in->op != IR_SELECT || in->t != IRT_I64 || !ir_bool(f, in->a, 0))
                continue;
            p = ir_res(f, in->a);
            /* p ? x + q : x, or p ? x : x + q */
            for (k = 0; k < 2 && !q; k++) {
                int sum = ir_res(f, k ? in->c : in->b), other = ir_res(f, k ? in->b : in->c);
                ad = ir_def(f, sum);
                if (!ad || ad->op != IR_ADD || ad->t != IRT_I64)
                    continue;
                if (ir_res(f, ad->a) == other && ir_bool(f, ad->b, 0))
                    q = ir_res(f, ad->b);
                else if (ir_res(f, ad->b) == other && ir_bool(f, ad->a, 0))
                    q = ir_res(f, ad->a);
                if (q && ad->w != 64 && ir_zbits(f, other) > ad->w)
                    q = 0;
                if (q)
                    x = other, w = ad->w, inv = k;
            }
            if (!q)
                continue;
            at = j;
            if (inv) {
                /* (p may be a block's parameter: no instruction to turn) */
                pd = ir_def(f, p);
                if (pd && pd->op == IR_ICMP) {
                    IRIns c = *pd;
                    c.cc = ir_cc_not[pd->cc];
                    c.orig = in->orig;
                    p = ir_insert(f, i, at++, &c);
                } else {
                    int one;
                    IRIns c = { 0 };
                    c.op = IR_CONST, c.t = IRT_I64, c.w = 64, c.imm = 1, c.orig = in->orig;
                    one = ir_insert(f, i, at++, &c);
                    p = ir_before(f, i, &at, IR_XOR, 64, p, one, 0, in->orig);
                }
            }
            {
                int64_t one;
                if (!(ir_constv(f, q, &one) && one == 1))
                    p = ir_before(f, i, &at, IR_AND, 64, p, q, 0, in->orig);
            }
            in = &f->b[i].ins[at];
            in->op = IR_ADD, in->w = w, in->a = x, in->b = p, in->c = 0;
            j = at;
            n++;
        }
    return n;
}

/* whether instructions x and y compute the same from the same */
static int ir_same(IRFunc *f, IRIns *x, IRIns *y)
{
    if (x->op != y->op || x->w != y->w || x->t != y->t || x->cc != y->cc || x->imm != y->imm)
        return 0;
    if (ir_res(f, x->a) != ir_res(f, y->a) || ir_res(f, x->b) != ir_res(f, y->b)
        || ir_res(f, x->c) != ir_res(f, y->c) || ir_res(f, x->k) != ir_res(f, y->k))
        return 0;
    if (x->rel.type != y->rel.type || x->rel.sym != y->rel.sym || x->rel.addend != y->rel.addend)
        return 0;
    if (x->m.kind != y->m.kind || x->m.scale != y->m.scale || x->m.disp != y->m.disp
        || ir_res(f, x->m.base) != ir_res(f, y->m.base) || ir_res(f, x->m.index) != ir_res(f, y->m.index)
        || x->m.rel.type != y->m.rel.type || x->m.rel.sym != y->m.rel.sym
        || x->m.rel.addend != y->m.rel.addend)
        return 0;
    /* the front's facts about the object too: an object's own address
       (ir_lstart_note) and another one equal to it (the end of the object
       before it, &a + 1) are two addresses to ir_promote, the second an
       escape of the object before; one value for both would drop it */
    if (x->objlo != y->objlo || x->objhi != y->objhi)
        return 0;
    return 1;
}

/* within a block, an instruction that computes what one before it did is
   that one's value: operations without effects, constants, and loads of
   the same address with no store, call or string move between (a volatile
   load is never one of them; IR_SPADJ moves the stack, so loads too) */
static int ir_cse(IRFunc *f)
{
    int i, j, k, n = 0, *seen = NULL, nseen, aseen = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        nseen = 0;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            switch (in->op) {
            case IR_NOP: case IR_ENTRY: case IR_UNDEF: case IR_CALLRES:
                continue;
            case IR_STORE: case IR_CALL: case IR_MEMCPY: case IR_MEMSET: case IR_SPADJ: case IR_SPSET: case IR_VLOOP:
            case IR_VMASK:
                /* memory changes: loads seen so far no longer hold */
                for (k = 0; k < nseen;)
                    if (b->ins[seen[k]].op == IR_LOAD
                        || ((in->op == IR_SPADJ || in->op == IR_SPSET) && b->ins[seen[k]].m.kind == IRA_SP))
                        seen[k] = seen[--nseen];
                    else
                        k++;
                continue;
            }
            if (!in->dst || (in->op == IR_LOAD && in->vol))
                continue;
            for (k = 0; k < nseen; k++)
                if (ir_same(f, &b->ins[seen[k]], in))
                    break;
            if (k < nseen) {
                ir_alias(f, in, b->ins[seen[k]].dst);
                n++;
                continue;
            }
            IR_GROW(seen, nseen, aseen);
            seen[nseen++] = j;
        }
    }
    pecc_free(seen);
    return n;
}

/* the leaves of an | tree of w bits in block bi: (a byte's load, its
   shift); 0 when more than 8 or one is something else */
static int ir_cl_leaves(IRFunc *f, int v, int w, int bi, IRIns **ld, int *sh, int *n, int depth)
{
    IRIns *d = ir_def(f, ir_res(f, v)), *x;
    int64_t c = 0;
    if (d && d->op == IR_CONST && !d->rel.sym && d->imm == 0)
        return 1; /* (x | 0: nothing) */
    if (!d || f->v[ir_res(f, v)].block != bi)
        return 0;
    if (d->op == IR_OR && d->w == w)
        return depth < 8 && ir_cl_leaves(f, d->a, w, bi, ld, sh, n, depth + 1)
            && ir_cl_leaves(f, d->b, w, bi, ld, sh, n, depth + 1); /* (8 leaves at most: an operand that is itself, in code reached from nowhere, stops) */
    x = d;
    if (d->op == IR_SHL && d->w == w) {
        if (!ir_constv(f, d->b, &c) || c < 0 || c >= w || (c & 7))
            return 0;
        x = ir_def(f, ir_res(f, d->a));
    }
    if (x && x->op == IR_ZEXT && x->w >= 8)
        x = ir_def(f, ir_res(f, x->a));
    if (!x || x->op != IR_LOAD || (x->w != 8 && x->w != 16 && x->w != 32) || x->w >= w || x->vol
        || x->t != IRT_I64 || *n >= 8 || f->v[x->dst].block != bi)
        return 0;
    ld[*n] = x, sh[*n] = (int)c, ++*n;
    return 1;
}

/* the bytes of a little- or big-endian number: (b[0] << 24 | b[1] << 16 |
   b[2] << 8 | b[3]) and the like, of 4 or 8 byte loads at one base and
   index, consecutive displacements, in the |'s block with nothing that may
   write memory between the first load and it: one load of 32 or 64 bits
   (big-endian: and a bswap). Little-endian also of loads of 16 and 32 bits
   (lo | (u64)hi << 32 of two 32-bit words: IR.12), each byte of the result
   from exactly one of them, each shifted by 8 times its byte's offset. The
   number combined */
static int ir_combine_loads(IRFunc *f)
{
    int i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = f->b[i].nins - 1; j >= 0; j--) {
            IRIns *in = &f->b[i].ins[j], *ld[8];
            int sh[8], nl = 0, first, le = 1, be = 1, w = in->w, nb, ok = 1;
            int64_t d0;
            if (in->op != IR_OR || (w != 32 && w != 64) || !in->dst)
                continue;
            if (!ir_cl_leaves(f, in->dst, w, i, ld, sh, &nl, 0))
                continue;
            {
                int bits = 0;
                for (k = 0; k < nl; k++) {
                    bits += ld[k]->w;
                    if (ld[k]->w != 8)
                        be = 0;     /* (big-endian: bytes only) */
                }
                if (bits != w)
                    continue;
            }
            nb = w / 8;
            d0 = ld[0]->m.disp;
            for (k = 1; k < nl; k++)
                if (ld[k]->m.disp < d0)
                    d0 = ld[k]->m.disp;
            first = j;
            for (k = 0; k < nl && ok; k++) {
                IRIns *x = ld[k];
                int64_t o = x->m.disp - d0;
                if (x->m.kind != ld[0]->m.kind || x->m.scale != ld[0]->m.scale
                    || ir_res(f, x->m.base) != ir_res(f, ld[0]->m.base)
                    || ir_res(f, x->m.index) != ir_res(f, ld[0]->m.index)
                    || x->m.rel.type != ld[0]->m.rel.type || x->m.rel.sym != ld[0]->m.rel.sym
                    || x->m.rel.addend != ld[0]->m.rel.addend || o < 0 || o + x->w / 8 > nb)
                    ok = 0;
                else {
                    if (sh[k] != 8 * o)
                        le = 0;
                    if (sh[k] != 8 * (nb - 1 - o))
                        be = 0;
                    if (f->v[x->dst].idx < first)
                        first = f->v[x->dst].idx;
                }
            }
            /* each byte once (the shifts a permutation), and memory as it was */
            {
                unsigned char seen[8] = { 0 };
                for (k = 0; k < nl && ok; k++) {
                    int q;
                    for (q = 0; q < ld[k]->w / 8 && ok; q++) {
                        int64_t o = ld[k]->m.disp - d0 + q;
                        if (o < 0 || o >= 8 || seen[o])
                            ok = 0;
                        else
                            seen[o] = 1;
                    }
                }
            }
            for (k = first; k < j && ok; k++) {
                IRIns *x = &f->b[i].ins[k];
                if (x->op == IR_STORE || x->op == IR_CALL || x->op == IR_MEMCPY || x->op == IR_MEMSET
                    || x->op == IR_SPADJ || x->op == IR_SPSET || (x->op == IR_LOAD && x->vol) || x->op == IR_VMASK)
                    ok = 0;
            }
            if (!ok || !(le || be))
                continue;
            {
                IRAddr m = ld[0]->m;
                m.disp = d0;
                if (le) {
                    in->op = IR_LOAD, in->a = in->b = 0, in->m = m;
                } else {
                    IRIns l = { 0 };
                    int at = j, v;
                    l.op = IR_LOAD, l.t = IRT_I64, l.w = w, l.m = m, l.orig = in->orig;
                    v = ir_insert(f, i, at, &l);
                    in = &f->b[i].ins[at + 1];
                    in->op = IR_BSWAP, in->a = v, in->b = 0;
                }
            }
            n++;
        }
    return n;
}

/* IR.24 (-fopt-irsplit): a load of 64 bits (integer, not volatile) whose
   every use takes one half of it, the low (a zero extension from 32 bits)
   or the high (a shift right by 32), becomes two loads of 32 bits where it
   was, each half its own: the same bytes at the same point (a struct of
   two floats copied 8 bytes at a time, ir_small_memcpy, its floats then
   read one by one, ir_promote's pieces: each a float load, not a load, a
   shift and two moves to xmm). And a load of 32 bits read only by one bit
   cast to a float is a float load. The number changed */
static int ir_narrow_loads(IRFunc *f)
{
    int i, j, n = 0, *uses, *half;
    char *flt;          /* flt[v]: a bit cast of 32 bits to a float reads v (a load: one of its halves) */
    if (!ir_split_on)
        return 0;
    uses = pecc_mallocz(f->nvals * sizeof *uses);
    half = pecc_mallocz(f->nvals * sizeof *half);
    flt = pecc_mallocz(f->nvals);
    ir_count_uses(f, uses);
    /* half[v]: uses of v that take a half of it (as operand a only) */
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int64_t c;
            int a = ir_res(f, in->a);
            if (!a || ir_res(f, in->b) == a || ir_res(f, in->c) == a)
                continue;
            if ((in->op == IR_ZEXT && in->w == 32 && in->t == IRT_I64)
                || (in->op == IR_LSHR && in->w == 64 && ir_constv(f, in->b, &c) && c == 32)
                || (in->op == IR_BITCAST && in->w == 32 && in->t == IRT_F64))
                half[a]++;
            if (in->op == IR_BITCAST && in->w == 32 && in->t == IRT_F64)
                flt[a] = 1;
        }
    /* (a half a float: worth two loads; integer halves the load and a
       shift take, or join again) */
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int a = ir_res(f, in->a);
            if (a && in->dst && flt[in->dst] && (in->op == IR_ZEXT || in->op == IR_LSHR))
                flt[a] = 1;
        }
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *u;
            int v = in->dst, lo, hi, at, q, r;
            if (in->op != IR_LOAD || in->vol || in->t != IRT_I64 || !v || !uses[v] || half[v] != uses[v])
                continue;
            if (in->w == 32) {
                /* (one use: a bit cast to a float) */
                if (uses[v] != 1)
                    continue;
                for (q = 0; q < f->nblocks; q++)
                    for (r = 0; r < f->b[q].nins; r++) {
                        u = &f->b[q].ins[r];
                        if (u->op == IR_BITCAST && u->w == 32 && u->t == IRT_F64 && ir_res(f, u->a) == v) {
                            f->b[i].ins[j].t = IRT_F64;
                            f->v[v].t = IRT_F64;
                            ir_alias(f, u, v);
                            n++;
                        }
                    }
                continue;
            }
            /* (a base and a displacement: a symbol's address is its relocation's, not the displacement) */
            if (in->w != 64 || (in->m.kind != IRA_VAL && in->m.kind != IRA_FP) || !flt[v])
                continue;
            {
                /* (the load itself the low half: a zero extension or a
                   bit cast of 32 bits reads what it read) */
                IRIns l = *in;
                l.w = 32, l.aux = NULL, l.naux = 0;
                l.m.disp += 4;
                if (l.objhi)
                    l.objlo -= 4, l.objhi -= 4;
                at = j + 1;
                hi = ir_insert(f, i, at, &l);
                in = &f->b[i].ins[j];
                in->w = 32;
                lo = in->dst;
            }
            for (q = 0; q < f->nblocks; q++)
                for (r = 0; r < f->b[q].nins; r++) {
                    int64_t c;
                    u = &f->b[q].ins[r];
                    if (ir_res(f, u->a) != lo || u->dst == lo || u->dst == hi)
                        continue;
                    if (u->op == IR_ZEXT && u->w == 32)
                        ir_alias(f, u, lo);
                    else if (u->op == IR_LSHR && u->w == 64 && ir_constv(f, u->b, &c) && c == 32)
                        ir_alias(f, u, hi);
                }
            n++;
            j++;
        }
    pecc_free(uses);
    pecc_free(half);
    pecc_free(flt);
    return n;
}

/* x << c | x >> (w - c), of w bits (32 or 64), the same x, constant
   counts: a rotate left by c (| or ^ or +: the two have no bit in common) */
static int ir_rotate(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *l, *r;
            int64_t cl, cr;
            if ((in->op != IR_OR && in->op != IR_XOR && in->op != IR_ADD)
                || (in->w != 32 && in->w != 64))
                continue;
            l = ir_def(f, ir_res(f, in->a)), r = ir_def(f, ir_res(f, in->b));
            if (!l || !r)
                continue;
            if (l->op == IR_LSHR) {
                IRIns *t = l;
                l = r, r = t;
            }
            if (l->op != IR_SHL || r->op != IR_LSHR || l->w != in->w || r->w != in->w
                || ir_res(f, l->a) != ir_res(f, r->a)
                || !ir_constv(f, l->b, &cl) || !ir_constv(f, r->b, &cr)
                || cl <= 0 || cr <= 0 || cl + cr != in->w)
                continue;
            in->op = IR_ROL;
            in->a = ir_res(f, l->a);
            in->b = ir_res(f, l->b);
            n++;
        }
    return n;
}

/* a shift count of w bits (32 or 64) as the shift takes it, modulo w:
   v without extensions and ands with w - 1's bits (at least 8 bits wide:
   the low ones stay) */
static int ir_rot_count(IRFunc *f, int v, int w)
{
    int64_t c;
    int k;
    for (k = 0; k < 8; k++) {
        IRIns *d;
        v = ir_res(f, v);
        d = v ? ir_def(f, v) : NULL;
        if (d && (d->op == IR_ZEXT || d->op == IR_SEXT) && d->w >= 8 && d->a)
            v = d->a;
        else if (d && d->op == IR_AND && d->w >= 8 && ir_constv(f, d->b, &c) && (c & (w - 1)) == w - 1 && d->a)
            v = d->a;
        else if (d && d->op == IR_AND && d->w >= 8 && ir_constv(f, d->a, &c) && (c & (w - 1)) == w - 1 && d->b)
            v = d->b;
        else
            break;
    }
    return ir_res(f, v);
}

/* (IR.3, irsel) x >> n | x << -n, of w bits (32 or 64), the same x, n a
   value: a rotate right by n (x << n | x >> -n left). The counts as the
   shifts take them (ir_rot_count), -n as 0 - n, -n or w - n of at least 8
   bits (a multiple of w less n: the same modulo w). | only: a count of 0
   is x | x, as the rotate's x (+ and ^ would not be). The number of
   rotates made */
static int ir_rotate_var(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j], *s[2];
            int k, w = in->w;
            if (in->op != IR_OR || (w != 32 && w != 64) || in->t != IRT_I64)
                continue;
            s[0] = ir_def(f, ir_res(f, in->a)), s[1] = ir_def(f, ir_res(f, in->b));
            if (!s[0] || !s[1] || s[0]->w != w || s[1]->w != w || ir_res(f, s[0]->a) != ir_res(f, s[1]->a)
                || !ir_res(f, s[0]->a))
                continue;
            if (!((s[0]->op == IR_SHL && s[1]->op == IR_LSHR) || (s[0]->op == IR_LSHR && s[1]->op == IR_SHL)))
                continue;
            for (k = 0; k < 2; k++) {
                /* s[k]'s count plain, the other's its negation */
                int c = ir_rot_count(f, s[k]->b, w), o = ir_rot_count(f, s[1 - k]->b, w);
                IRIns *d = o ? ir_def(f, o) : NULL;
                int64_t z;
                if (!c || !d || d->w < 8 || f->v[c].t != IRT_I64)
                    continue;
                if (!((d->op == IR_NEG && ir_rot_count(f, d->a, w) == c)
                      || (d->op == IR_SUB && ir_constv(f, d->a, &z) && (z & (w - 1)) == 0
                          && ir_rot_count(f, d->b, w) == c)))
                    continue;
                in->op = s[k]->op == IR_LSHR ? IR_ROR : IR_ROL;
                in->a = ir_res(f, s[k]->a);
                in->b = c;  /* (n itself: the rotate takes it modulo w) */
                n++;
                break;
            }
        }
    return n;
}

/* (irsel, after the last pass that changes the IR) a shift or rotate of 32
   or 64 bits takes its count modulo the width (the IR's, and x86's shl,
   shr, sar, rol, ror, shlx, shrx, sarx), so an and of the count with the
   width's low bits all ones, or an extension, gives it nothing: Personal
   C's x << n is x << (n & (w - 1)). The count is read past them
   (ir_rot_count) when every reader of the value it reads is such a count,
   so the and goes. Not a shl of 1 that an add or sub reads: (1 << n) - 1
   under an and is bzhi (x86_64-ir.c xs_bzhi_n), whose count saturates
   where the shift's wraps; nor a vector's shift (saturates too). A shift
   changed is marked, its cc 1 (a shift has no other use for it), for
   ir_shift_remask. The number of counts changed */
static int ir_shift_unmask(IRFunc *f)
{
    int i, j, r, n = 0, *uses = pecc_malloc(f->nvals * sizeof *uses), *cnt = pecc_mallocz(f->nvals * sizeof *cnt);
    unsigned char *arith = pecc_mallocz(f->nvals);
    int64_t c;
    ir_count_uses(f, uses);
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            if (in->op == IR_NOP || (in->op != IR_ADD && in->op != IR_SUB))
                continue;
            if (ir_res(f, in->a))
                arith[ir_res(f, in->a)] = 1;
            if (in->op == IR_ADD && ir_res(f, in->b))
                arith[ir_res(f, in->b)] = 1;
        }
    /* (r 0: each value's readers that are such counts; r 1: the change) */
    for (r = 0; r < 2; r++)
        for (i = 0; i < f->nblocks; i++)
            for (j = 0; j < f->b[i].nins; j++) {
                IRIns *in = &f->b[i].ins[j];
                int v, x;
                if ((in->op != IR_SHL && in->op != IR_LSHR && in->op != IR_ASHR && in->op != IR_ROL
                     && in->op != IR_ROR) || in->t != IRT_I64 || (in->w != 32 && in->w != 64) || !in->dst
                    || !(v = ir_res(f, in->b)) || f->v[v].t != IRT_I64)
                    continue;
                if (in->op == IR_SHL && ir_constv(f, in->a, &c) && arith[ir_res(f, in->dst)]
                    && ((uint64_t)c & (in->w == 64 ? ~(uint64_t)0 : 0xffffffffu)) == 1)
                    continue;
                x = ir_rot_count(f, v, in->w);
                if (!x || x == v || f->v[x].t != IRT_I64)
                    continue;
                if (!r)
                    cnt[v]++;
                else if (cnt[v] == uses[v]) {
                    in->b = x;
                    in->cc = 1; /* (ir_shift_remask) */
                    n++;
                }
            }
    pecc_free(uses), pecc_free(cnt), pecc_free(arith);
    return n;
}

/* a function kept for inlining (xk_keep) after ir_shift_unmask: each count
   read past its mask masked again (an and with w - 1), so that the passes
   run on it in a caller see the count below the width as the front made
   it (a shl of 1 there may become bzhi's, a constant count stays below w,
   a vector's shift saturates); the caller's ir_shift_unmask takes the
   mask away again. The number masked */
static int ir_shift_remask(IRFunc *f)
{
    int i, j, n = 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *in = &f->b[i].ins[j];
            int at = j, w = in->w, x, m, o = in->orig;
            if ((in->op != IR_SHL && in->op != IR_LSHR && in->op != IR_ASHR && in->op != IR_ROL
                 && in->op != IR_ROR) || !in->cc)
                continue;
            x = ir_res(f, in->b);
            m = ir_before(f, i, &at, IR_CONST, 0, 0, 0, w - 1, o);
            m = ir_before(f, i, &at, IR_AND, w, x, m, 0, o);
            in = &f->b[i].ins[at];
            in->b = m, in->cc = 0;
            j = at;
            n++;
        }
    return n;
}

/* IR.8 (OPTI_IRBORROW): the pointer parameters (f->borrow: their
   registers, a bit each) whose entry values value v is made from, through
   additions, subtractions and addresses */
static unsigned ir_ptr_params(IRFunc *f, int v, int depth)
{
    IRIns *d;
    v = ir_res(f, v);
    if (!v || depth > 8 || f->v[v].kind != 0)
        return 0;
    d = ir_def(f, v);
    if (!d)
        return 0;
    switch (d->op) {
    case IR_ENTRY:
        return d->imm >= 0 && d->imm < 16 && f->borrow[d->imm] ? 1u << d->imm : 0;
    case IR_ADD: case IR_SUB:
        return ir_ptr_params(f, d->a, depth + 1) | ir_ptr_params(f, d->b, depth + 1);
    case IR_ADDR:
        return d->m.kind == IRA_VAL ? ir_ptr_params(f, d->m.base, depth + 1) | ir_ptr_params(f, d->m.index, depth + 1)
                                    : 0;
    }
    return 0;
}

/* the borrow parameter (f->borrow 1 or 2) value v points into what it
   reaches: its register, through additions of what is made of no pointer
   parameter and addresses of it; -1 none. (Safe Personal C makes a
   pointer into an object only from that object's, and reads and writes
   through it only within it: its checks) */
static int ir_borrow_addr(IRFunc *f, IRAddr *m, int depth);
static int ir_borrow_root(IRFunc *f, int v, int depth)
{
    IRIns *d;
    v = ir_res(f, v);
    if (!v || depth > 8 || f->v[v].kind != 0)
        return -1;
    d = ir_def(f, v);
    if (!d)
        return -1;
    switch (d->op) {
    case IR_ENTRY:
        return d->imm >= 0 && d->imm < 16 && (f->borrow[d->imm] == 1 || f->borrow[d->imm] == 2) ? (int)d->imm : -1;
    case IR_ADD:
        if (d->w != 64)
            return -1;
        if (!ir_ptr_params(f, d->b, 0))
            return ir_borrow_root(f, d->a, depth + 1);
        if (!ir_ptr_params(f, d->a, 0))
            return ir_borrow_root(f, d->b, depth + 1);
        return -1;
    case IR_SUB:
        if (d->w != 64 || ir_ptr_params(f, d->b, 0))
            return -1;
        return ir_borrow_root(f, d->a, depth + 1);
    case IR_ADDR:
        return ir_borrow_addr(f, &d->m, depth + 1);
    }
    return -1;
}

/* the borrow parameter an address is into (ir_borrow_root), -1 none */
static int ir_borrow_addr(IRFunc *f, IRAddr *m, int depth)
{
    if (m->kind != IRA_VAL)
        return -1;
    if (!m->index || !ir_ptr_params(f, m->index, 0))
        return ir_borrow_root(f, m->base, depth);
    if (m->scale == 1 && !ir_ptr_params(f, m->base, 0))
        return ir_borrow_root(f, m->index, depth);
    return -1;
}

/* accesses x and y apart by a borrow (IR.8): one into what a borrow
   reaches and the other a store (nothing writes it while the call lasts),
   or one into what a borrow mut reaches and the other into a global, the
   frame, or made only of other pointer parameters (nothing else reaches
   it) */
static int ir_borrow_apart1(IRFunc *f, IRIns *x, IRIns *y)
{
    int r = ir_borrow_addr(f, &x->m, 0);
    unsigned py;
    if (r < 0)
        return 0;
    if (f->borrow[r] == 1)
        return y->op == IR_STORE && ir_borrow_addr(f, &y->m, 0) != r;
    if (y->m.kind == IRA_SYM || y->m.kind == IRA_FP || y->m.kind == IRA_SP)
        return 1;
    if (y->m.kind != IRA_VAL)
        return 0;
    py = ir_ptr_params(f, y->m.base, 0) | ir_ptr_params(f, y->m.index, 0);
    return py && !(py & (1u << r));
}

static int ir_borrow_apart(IRFunc *f, IRIns *x, IRIns *y)
{
    return ir_borrow_apart1(f, x, y) || ir_borrow_apart1(f, y, x);
}

/* memory within a block. Two accesses are apart (IR.D6) only when the IR
   proves it: the same base and index (the same values, scale and kind)
   at displacements whose bytes do not meet, two different symbols, or a
   Personal C borrow (ir_borrow_apart). 0 apart, 1 maybe the same bytes, 2
   exactly the same address and width */
static int ir_mem_meet(IRFunc *f, IRIns *x, IRIns *y)
{
    IRAddr *a = &x->m, *b = &y->m;
    int wa = x->w / 8, wb = y->w / 8;
    if (f->borrows && ir_borrow_apart(f, x, y))
        return 0;
    if (a->kind == IRA_SYM && b->kind == IRA_SYM
        && (a->rel.sym != b->rel.sym || a->rel.type != b->rel.type))
        return 0;
    if (a->kind != b->kind || ir_res(f, a->index) != ir_res(f, b->index)
        || (a->index && a->scale != b->scale)
        || (a->kind == IRA_VAL && ir_res(f, a->base) != ir_res(f, b->base)))
        return 1;
    if (a->kind == IRA_SYM) {
        int64_t da = a->rel.addend + a->disp, db = b->rel.addend + b->disp;
        if (da + wa <= db || db + wb <= da)
            return 0;
        return da == db && wa == wb ? 2 : 1;
    }
    if (a->kind != IRA_VAL && a->kind != IRA_FP)
        return 1;
    if (a->disp + wa <= b->disp || b->disp + wb <= a->disp)
        return 0;
    return a->disp == b->disp && wa == wb ? 2 : 1;
}

/* within a block, an integer store s of fewer bits over the start of an
   earlier integer store k of 32 or 64 (the same address), nothing between
   that may write k's bytes, a call, string move, stack move or volatile
   access: s stores k's width, its value k's with the low bits s's
   (IR_INSERT). k is then written over whole (ir_memfwd drops it and
   forwards s to a load of the width), and the frame piece has one width
   (ir_promote): a struct built in the frame and returned in registers, as
   (JSValue){ .u.int32 = v, .tag = t }. The number of stores widened */
static int ir_store_widen(IRFunc *f)
{
    int i, j, q, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *st = &f->b[i].ins[j], *k = NULL;
            int at, v, kq = -1;
            if (st->op != IR_STORE || st->vol || st->w >= 64 || f->v[ir_res(f, st->a)].t != IRT_I64
                || (st->m.kind != IRA_FP && st->m.kind != IRA_VAL))
                continue;
            /* (IR.24: the frame's are cut into pieces instead, ir_promote:
               a floating part stays floating) */
            if (ir_split_on && st->m.kind == IRA_FP && !st->m.index)
                continue;
            for (q = j - 1; q >= 0; q--) {
                IRIns *x = &f->b[i].ins[q];
                int m;
                if (x->op == IR_CALL || x->op == IR_MEMCPY || x->op == IR_MEMSET || x->op == IR_VLOOP
                    || x->op == IR_SPADJ || x->op == IR_SPSET || ((x->op == IR_LOAD || x->op == IR_STORE) && x->vol)
                    || x->op == IR_VMASK)
                    break;
                if (x->op != IR_STORE)
                    continue;
                /* (what may write st's bytes: k when it starts there, else nothing found) */
                m = ir_mem_meet(f, x, st);
                if (!m)
                    continue;
                if (m == 1 && x->m.kind == st->m.kind && x->m.disp == st->m.disp
                    && ir_res(f, x->m.base) == ir_res(f, st->m.base) && ir_res(f, x->m.index) == ir_res(f, st->m.index)
                    && (!x->m.index || x->m.scale == st->m.scale) && !x->vol
                    && (x->w == 64 || x->w == 32) && x->w > st->w && f->v[ir_res(f, x->a)].t == IRT_I64)
                    k = x, kq = q;
                break;
            }
            if (!k)
                continue;
            /* (nothing between may write the rest of k's bytes) */
            for (q = q + 1; q < j && k; q++) {
                IRIns *x = &f->b[i].ins[q];
                if (x->op == IR_STORE && ir_mem_meet(f, x, k))
                    k = NULL;
            }
            if (!k)
                continue;
            at = j;
            v = ir_before(f, i, &at, IR_INSERT, f->b[i].ins[j].w, ir_res(f, k->a), ir_res(f, f->b[i].ins[j].a), 0,
                          f->b[i].ins[j].orig);
            st = &f->b[i].ins[at];
            st->w = f->b[i].ins[kq].w; /* (k before j: where it was) */
            st->a = v;
            j = at;
            n++;
        }
    }
    return n;
}

/* IR.21: a direct call of a C library function that writes no memory the
   caller sees and sets no errno: it reads (a string, an array), and what
   was known of memory before it is known after it. The name is the C
   standard's (reserved: a program defining it differently is undefined),
   a global symbol, not a static function of the file of that name */
static int ir_call_noread_cmp(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static int ir_call_nowrite(IRFunc *f, IRIns *in)
{
    static const char *const names[] = { /* (sorted: bsearch) */
        "bcmp", "memchr", "memcmp", "memrchr", "rawmemchr", "strcasecmp", "strchr", "strchrnul",
        "strcmp", "strcspn", "strlen", "strncasecmp", "strncmp", "strnlen", "strpbrk", "strrchr",
        "strspn", "strstr" };
    ElfW(Sym) *es;
    const char *name;
    (void)f;
    if (in->op != IR_CALL || in->c || in->conv || in->rel.sym <= 0
        || (size_t)in->rel.sym * sizeof(ElfW(Sym)) >= symtab_section->data_offset)
        return 0;
    es = &((ElfW(Sym) *)symtab_section->data)[in->rel.sym];
    if (ELFW(ST_BIND)(es->st_info) == STB_LOCAL)
        return 0;
    name = (char *)symtab_section->link->data + es->st_name;
    return bsearch(&name, names, sizeof names / sizeof *names, sizeof *names, ir_call_noread_cmp) != NULL;
}

/* IR.8: whether known load h stays known past in, a store, by a borrow
   fact alone (ir_mem_meet without the facts says they may meet) */
static int ir_borrow_kept(IRFunc *f, IRIns *h, IRIns *in)
{
    int m;
    if (!f->borrows || h->op != IR_LOAD || !h->dst || !ir_borrow_apart(f, h, in))
        return 0;
    f->borrows = 0;
    m = ir_mem_meet(f, h, in);
    f->borrows = 1;
    return m != 0;
}

/* load j of block b read once, by the next instruction (constants
   aside), an add, sub (its first operand), and, or or xor read once, by
   the next instruction, a store of the load's width to the load's
   address: what the lowering makes one instruction on the memory
   (xs_mfuse_find) */
static int ir_rmw_load(IRFunc *f, IRBlock *b, int j, const int *uses)
{
    IRIns *x = &b->ins[j], *y = NULL, *z = NULL;
    int k = j + 1;
    if (!x->dst || x->t != IRT_I64 || uses[x->dst] != 1)
        return 0;
    for (; k < b->nins && (b->ins[k].op == IR_NOP || b->ins[k].op == IR_CONST); k++)
        ;
    if (k < b->nins)
        y = &b->ins[k++];
    for (; k < b->nins && (b->ins[k].op == IR_NOP || b->ins[k].op == IR_CONST); k++)
        ;
    if (k < b->nins)
        z = &b->ins[k];
    if (!y || !z || !y->dst || uses[y->dst] != 1 || y->t != IRT_I64 || y->w < x->w
        || (y->op != IR_ADD && y->op != IR_SUB && y->op != IR_AND && y->op != IR_OR && y->op != IR_XOR))
        return 0;
    if ((ir_res(f, y->a) == x->dst) == (ir_res(f, y->b) == x->dst) || (y->op == IR_SUB && ir_res(f, y->a) != x->dst))
        return 0;
    return z->op == IR_STORE && !z->vol && z->w == x->w && ir_res(f, z->a) == y->dst
        && z->m.kind == x->m.kind && z->m.disp == x->m.disp && z->m.rel.sym == x->m.rel.sym
        && z->m.rel.addend == x->m.rel.addend && z->m.rel.type == x->m.rel.type
        && ir_res(f, z->m.base) == ir_res(f, x->m.base) && ir_res(f, z->m.index) == ir_res(f, x->m.index)
        && (!x->m.index || x->m.scale == z->m.scale);
}

static void ir_count_uses(IRFunc *f, int *uses);

/* within a block, and on into a block whose one predecessor it is: a load
   of what a store before it wrote (the same address and width, nothing
   that may write those bytes between) is the stored value, zero-extended
   from the width (a floating one its bits); a load of what a load before
   it read, that load's value. Within a block only: a store a later store
   to the same address and width writes over, with nothing between that
   may read those bytes, goes. Volatile accesses, calls, string moves and
   stack moves end everything known; a call that writes nothing the caller
   sees (ir_call_nowrite: strlen, memcmp ...) only the stores pending, which
   it may read. A load known past a store by a borrow fact alone (IR.8)
   is not the value of a later load of the one-instruction read, change
   and write back (ir_rmw_load): that instruction is shorter than the
   value's own. The number of changes */
static int ir_memfwd(IRFunc *f)
{
    int i, j, k, n = 0, nk, ak = 0, *pend = NULL, np, ap = 0, nb = f->nblocks, nrpo, ri;
    IRIns **known = NULL, ***out = pecc_mallocz(nb * sizeof *out);
    int *nout = pecc_mallocz(nb * sizeof *nout);
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order);
    /* (IR.8: the loads known by a borrow fact alone; how many times each
       value is read) */
    unsigned char *bk = f->borrows ? pecc_mallocz(f->nvals + 1) : NULL;
    int *uses = NULL;
    if (bk) {
        uses = pecc_malloc((f->nvals + 1) * sizeof *uses);
        ir_count_uses(f, uses);
    }
    /* blocks in reverse postorder: one whose only predecessor is done
       starts with what that one knew at its end (no memory between) */
    ir_doms(f, idom, rpo, &nrpo, order);
    for (ri = 0; ri < nrpo; ri++) {
        IRBlock *b = &f->b[i = rpo[ri]];
        nk = np = 0;
        if (b->npred == 1 && out[b->pred[0]]) {
            int p = b->pred[0];
            for (k = 0; k < nout[p]; k++) {
                IR_GROW(known, nk, ak);
                known[nk++] = out[p][k];
            }
        }
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_LOAD || in->op == IR_STORE) {
                if (in->vol || (in->m.kind != IRA_VAL && in->m.kind != IRA_FP && in->m.kind != IRA_SYM)) {
                    nk = np = 0;
                    continue;
                }
            } else if (in->op == IR_CALL && ir_call_nowrite(f, in)) {
                np = 0;
                continue;
            } else if (in->op == IR_CALL || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VLOOP
                       || in->op == IR_SPADJ || in->op == IR_SPSET || in->op == IR_VMASK) {
                /* (IR.8: a load through a borrow known past a call was
                   measured: the value kept in a register across it cost
                   more spills than the load) */
                nk = np = 0;
                continue;
            } else
                continue;
            if (in->op == IR_LOAD) {
                IRIns *h = NULL;
                for (k = nk - 1; k >= 0 && !h; k--)
                    if (ir_mem_meet(f, known[k], in) == 2)
                        h = known[k];
                if (!h && in->dst && in->t == IRT_I64 && in->w < 64) {
                    /* a narrower integer load at the start of the last
                       integer store that meets it: the store's low bits */
                    for (k = nk - 1; k >= 0; k--) {
                        IRIns *x = known[k];
                        if (!ir_mem_meet(f, x, in))
                            continue;
                        if (x->op == IR_STORE && x->w > 64 && (in->w == 32 || in->w == 64)
                            && f->v[ir_res(f, x->a)].t == IRT_V && x->m.kind == in->m.kind
                            && x->m.disp == in->m.disp && x->m.rel.sym == in->m.rel.sym
                            && x->m.rel.addend == in->m.rel.addend && x->m.rel.type == in->m.rel.type
                            && ir_res(f, x->m.base) == ir_res(f, in->m.base)
                            && ir_res(f, x->m.index) == ir_res(f, in->m.index)
                            && (!x->m.index || x->m.scale == in->m.scale)) {
                            /* IR.15: a vector's low 32 or 64 bits (vmovd, vmovq) */
                            in->op = IR_BITCAST;
                            in->a = ir_res(f, x->a);
                            memset(&in->m, 0, sizeof in->m);
                            n++;
                            break;
                        }
                        if (x->op == IR_STORE && x->w > in->w && x->m.kind == in->m.kind
                            && x->m.disp == in->m.disp && x->m.rel.sym == in->m.rel.sym
                            && x->m.rel.addend == in->m.rel.addend && x->m.rel.type == in->m.rel.type
                            && ir_res(f, x->m.base) == ir_res(f, in->m.base)
                            && ir_res(f, x->m.index) == ir_res(f, in->m.index)
                            && (!x->m.index || x->m.scale == in->m.scale)
                            && f->v[ir_res(f, x->a)].t == IRT_I64) {
                            in->op = IR_ZEXT;
                            in->a = ir_res(f, x->a);
                            memset(&in->m, 0, sizeof in->m);
                            n++;
                        }
                        break;
                    }
                    if (in->op == IR_ZEXT || in->op == IR_BITCAST)
                        continue;
                }
                if (h && in->dst) {
                    /* (no longer a load: the pending stores stay pending) */
                    if (h->op == IR_LOAD && h->t == in->t
                        && !(bk && bk[h->dst] && ir_rmw_load(f, b, j, uses))) {
                        ir_alias(f, in, h->dst);
                        n++;
                        continue;
                    }
                    if (h->op == IR_STORE && (in->t == IRT_V || f->v[ir_res(f, h->a)].t == IRT_V)) {
                        /* IR.15: a vector stored, a vector of its width
                           loaded: the value (nothing else forwarded) */
                        if (in->t == IRT_V && f->v[ir_res(f, h->a)].t == IRT_V) {
                            ir_alias(f, in, ir_res(f, h->a));
                            n++;
                            continue;
                        }
                    } else if (h->op == IR_STORE) {
                        int v = ir_res(f, h->a);
                        in->op = in->t == IRT_F64 ? IR_BITCAST : IR_ZEXT;
                        in->a = v;
                        memset(&in->m, 0, sizeof in->m);
                        n++;
                        continue;
                    }
                }
                /* a store still pending may be read here */
                for (k = 0; k < np;)
                    if (ir_mem_meet(f, &b->ins[pend[k]], in))
                        pend[k] = pend[--np];
                    else
                        k++;
                if (h && h->op == IR_LOAD && bk && bk[h->dst])
                    h = NULL; /* (it stays a load: ir_rmw_load) */
                if (h)
                    continue;
                IR_GROW(known, nk, ak);
                known[nk++] = in;
            } else {
                /* what it may write over is no longer known; a pending
                   store it writes over exactly goes */
                for (k = 0; k < nk;)
                    if (ir_mem_meet(f, known[k], in))
                        known[k] = known[--nk];
                    else {
                        if (bk && ir_borrow_kept(f, known[k], in))
                            bk[known[k]->dst] = 1;
                        k++;
                    }
                for (k = 0; k < np;) {
                    int m = ir_mem_meet(f, &b->ins[pend[k]], in);
                    if (m == 2) {
                        IRIns *d = &b->ins[pend[k]];
                        d->op = IR_NOP, d->a = 0;
                        memset(&d->m, 0, sizeof d->m);
                        n++;
                    }
                    if (m)
                        pend[k] = pend[--np];
                    else
                        k++;
                }
                IR_GROW(known, nk, ak);
                known[nk++] = in;
                IR_GROW(pend, np, ap);
                pend[np++] = j;
            }
        }
        /* (what it knows at its end, for a successor of its own) */
        out[i] = pecc_malloc((nk + 1) * sizeof **out);
        if (nk)
            memcpy(out[i], known, nk * sizeof *known);
        nout[i] = nk;
    }
    for (i = 0; i < nb; i++)
        pecc_free(out[i]);
    pecc_free(out);
    pecc_free(nout);
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(bk);
    pecc_free(uses);
    pecc_free(known);
    pecc_free(pend);
    return n;
}

/* how many times each value is read (uses[], f->nvals of them) */
static void ir_count_uses(IRFunc *f, int *uses)
{
    int i, j, k;
    memset(uses, 0, f->nvals * sizeof *uses);
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            ir_use(f, uses, in->a);
            ir_use(f, uses, in->b);
            ir_use(f, uses, in->c);
            ir_use(f, uses, in->k);
            if (in->m.kind == IRA_VAL)
                ir_use(f, uses, in->m.base);
            ir_use(f, uses, in->m.index);
            for (k = 0; k < in->naux; k++)
                ir_use(f, uses, in->aux[k]);
        }
        if (b->term == IRT_CBR)
            ir_use(f, uses, b->cond);
        for (k = 0; k < b->nret; k++)
            ir_use(f, uses, b->ret[k]);
        for (k = 0; k < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); k++) {
            int a;
            /* (an argument read only by its own parameter's loop is still
               read here: parameters nothing else reads go one round at a
               time) */
            for (a = 0; a < b->succ[k].nargs; a++)
                ir_use(f, uses, b->succ[k].args[a]);
        }
    }
}

/* IR.12: pecc compares floats once and jumps twice on the flags (jp to
   the unordered case's target, then the jcc), which the lifter makes two
   conditional blocks, each with its own comparison. A block whose
   condition is "a, b unordered", read by its branch alone, whose other
   successor is a block entered only from it with nothing but a
   comparison p of the same a and b (same width and kind) read by its
   branch, one of whose successors is the first's taken one with the same
   arguments: one comparison, "unordered or p" (or "unordered or not p"),
   and its branch to the second's other successor. ucomis (comis) sets
   the flags of an unordered pair as of an equal and less one, so
   ir_fcmp's predicates that include unordered are one jcc. The number
   joined */
static int ir_fcmp_join(IRFunc *f)
{
    /* "unordered or p" and "not p" (-1: always true, nothing to join) */
    static const signed char uno_or[IRF_COUNT] = {
        IRF_UEQ, IRF_UNE, IRF_ULT, IRF_ULE, IRF_UGT, IRF_UGE,
        IRF_UEQ, IRF_UNE, IRF_ULT, IRF_ULE, IRF_UGT, IRF_UGE, -1, IRF_UNO };
    static const signed char not_p[IRF_COUNT] = {
        IRF_UNE, IRF_UEQ, IRF_UGE, IRF_UGT, IRF_ULE, IRF_ULT,
        IRF_ONE, IRF_OEQ, IRF_OGE, IRF_OGT, IRF_OLE, IRF_OLT, IRF_UNO, IRF_ORD };
    int *uses = NULL, i, j, k, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *a = &f->b[i], *b;
        IRIns *c, *d = NULL;
        IREdge *t, *keep;
        int bi, other, cc, same;
        if (a->term != IRT_CBR || a->npred == 0)
            continue;
        c = ir_def(f, ir_res(f, a->cond));
        bi = a->succ[1].to;
        if (!c || c->op != IR_FCMP || c->cc != IRF_UNO || bi == i || bi == a->succ[0].to)
            continue;
        b = &f->b[bi];
        if (b->term != IRT_CBR || b->npred != 1 || b->pred[0] != i || b->nparam || b->succ[0].to == bi
            || b->succ[1].to == bi || b->succ[0].to == b->succ[1].to)
            continue;
        for (j = 0; j < b->nins; j++) {
            IRIns *x = &b->ins[j];
            if (x->op == IR_NOP)
                continue;
            if (d || x->op != IR_FCMP)
                break;
            d = x;
        }
        if (j < b->nins || !d || d->dst != ir_res(f, b->cond) || ir_res(f, d->a) != ir_res(f, c->a)
            || ir_res(f, d->b) != ir_res(f, c->b) || d->w != c->w || d->imm != c->imm)
            continue;
        if (!uses) {
            uses = pecc_malloc(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
        }
        if (uses[c->dst] != 1 || uses[d->dst] != 1)
            continue;
        /* which of b's successors is a's taken one, with its arguments */
        t = &a->succ[0];
        for (k = 0; k < 2; k++) {
            IREdge *e = &b->succ[k];
            int q;
            same = e->to == t->to && e->nargs == t->nargs;
            for (q = 0; q < t->nargs && same; q++)
                same = ir_res(f, e->args[q]) == ir_res(f, t->args[q]);
            if (same)
                break;
        }
        if (k == 2)
            continue;
        cc = uno_or[k == 0 ? d->cc : not_p[d->cc]];
        if (cc < 0)
            continue;
        keep = &b->succ[1 - k];
        other = keep->to;
        c->cc = cc;
        pecc_free(a->succ[1].args);
        a->succ[1] = *keep;              /* (its arguments now a's) */
        keep->args = NULL, keep->nargs = 0;
        ir_add_pred(f, other, i);
        ir_pred_drop(f, other, bi);
        ir_pred_drop(f, t->to, bi);
        b = &f->b[bi];
        d->op = IR_NOP;
        b->npred = 0;
        b->term = IRT_STOP;
        b->cond = 0;
        pecc_free(b->succ[0].args), pecc_free(b->succ[1].args);
        b->succ[0].args = b->succ[1].args = NULL;
        b->succ[0].nargs = b->succ[1].nargs = 0;
        n++;
        pecc_free(uses), uses = NULL;    /* (counted again for the next) */
    }
    pecc_free(uses);
    return n;
}

/* IR.12: pecc's setcc of a floating comparison: 0 or 1 in the register
   first (insert.8 x, K), jp past the setcc when a, b are unordered (the
   lifter's block a with "a, b unordered" its condition), then the setcc
   of p (block b, entered from a alone: a comparison of the same a and b,
   insert.8 of it into that register, a branch to a's taken successor
   with the same arguments but that one). One comparison instead, the
   predicate p on ordered values and K on unordered ones, and no branch
   (a goes on to b, which ir_merge_blocks joins): `d[i] = a[i] < b[i]` a
   block of the loop as the vectorizer wants it. The number made so */
static int ir_fcmp_set(IRFunc *f)
{
    int *uses = NULL, i, j, n = 0;
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *a = &f->b[i], *b;
        IRIns *c, *d = NULL, *r = NULL, *k0;
        IREdge *t, *e;
        int bi, q, at = -1, cc;
        int64_t K;
        if (a->term != IRT_CBR || a->npred == 0)
            continue;
        c = ir_def(f, ir_res(f, a->cond));
        bi = a->succ[1].to;
        t = &a->succ[0];
        if (!c || c->op != IR_FCMP || c->cc != IRF_UNO || bi == i || bi == t->to)
            continue;
        b = &f->b[bi];
        if (b->term != IRT_BR || b->npred != 1 || b->pred[0] != i || b->nparam || b->succ[0].to != t->to
            || b->succ[0].nargs != t->nargs)
            continue;
        for (j = 0; j < b->nins; j++) {
            IRIns *x = &b->ins[j];
            if (x->op == IR_NOP)
                continue;
            if (!d && x->op == IR_FCMP)
                d = x;
            else if (d && !r && x->op == IR_INSERT && x->w == 8 && ir_res(f, x->b) == d->dst)
                r = x;
            else
                break;
        }
        if (j < b->nins || !r || d->w != c->w || d->imm != c->imm
            || !((ir_res(f, d->a) == ir_res(f, c->a) && ir_res(f, d->b) == ir_res(f, c->b))
                 || (ir_res(f, d->a) == ir_res(f, c->b) && ir_res(f, d->b) == ir_res(f, c->a))))
            continue;
        e = &b->succ[0];
        for (q = 0; q < t->nargs; q++)
            if (ir_res(f, e->args[q]) != ir_res(f, t->args[q])) {
                if (at >= 0 || ir_res(f, e->args[q]) != r->dst)
                    break;
                at = q;
            }
        /* a's argument there: the register r inserts into, K in its low byte */
        if (q < t->nargs || at < 0 || ir_res(f, r->a) != ir_res(f, t->args[at])
            || !(k0 = ir_def(f, ir_res(f, t->args[at]))) || k0->op != IR_INSERT || k0->w != 8
            || !ir_constv(f, k0->b, &K) || (K & 0xff) > 1)
            continue;
        /* p on ordered values, K on unordered ones (ord and uno against
           K: a constant, left as it is) */
        cc = d->cc;
        if (cc < IRF_UEQ)
            cc += (K & 1) * (IRF_UEQ - IRF_OEQ);
        else if (cc < IRF_ORD)
            cc -= !(K & 1) * (IRF_UEQ - IRF_OEQ);
        else if ((cc == IRF_ORD) == (int)(K & 1))
            continue;
        if (!uses) {
            uses = pecc_malloc(f->nvals * sizeof *uses);
            ir_count_uses(f, uses);
        }
        if (uses[c->dst] != 1 || uses[d->dst] != 1 || uses[r->dst] != 1)
            continue;
        d->cc = cc;
        /* a goes to b alone */
        ir_pred_drop(f, t->to, i);
        pecc_free(t->args);
        a->succ[0] = a->succ[1];
        a->succ[1].args = NULL, a->succ[1].nargs = 0, a->succ[1].to = 0;
        a->term = IRT_BR;
        a->cond = 0;
        n++;
        pecc_free(uses), uses = NULL;
    }
    pecc_free(uses);
    return n;
}

/* (ir_dce: one read of v less; nothing reads it now: to look at again) */
static void ir_unuse(IRFunc *f, int *uses, int v, int *wl, int *nwl)
{
    v = ir_res(f, v);
    if (v && --uses[v] == 0)
        wl[(*nwl)++] = v;
}

/* values nothing reads, and their instructions without effects, go; so do
   parameters nothing reads. The reads counted once; each value gone takes
   its operands' counts down, and one no longer read is looked at again
   (wl: room for every read, each pushed once when its count reaches 0) */
/* a division or remainder nothing reads, in a block with another of the
   same operands, width and sign (the lifter makes a div instruction's
   quotient and remainder both): that one traps when this one would */
static int ir_div_twin(IRFunc *f, IRBlock *b, IRIns *in)
{
    int j, sgn = in->op == IR_SDIV || in->op == IR_SREM;
    if (in->op != IR_SDIV && in->op != IR_UDIV && in->op != IR_SREM && in->op != IR_UREM)
        return 0;
    for (j = 0; j < b->nins; j++) {
        IRIns *y = &b->ins[j];
        if (y != in && (sgn ? y->op == IR_SDIV || y->op == IR_SREM : y->op == IR_UDIV || y->op == IR_UREM)
            && y->w == in->w && ir_res(f, y->a) == ir_res(f, in->a) && ir_res(f, y->b) == ir_res(f, in->b))
            return 1;
    }
    return 0;
}

/* a quotient and the remainder of the same operands (width and sign) with
   other instructions between them, or the second in a block the first's
   dominates: the second is made right after the first, where the lowering
   makes both by one division (x86_64's XB_DIVREM). It traps exactly when
   the first does, which has run whenever it would, on the same values (a
   value's definition dominates its uses). The number moved */
static int ir_divrem_join(IRFunc *f)
{
    int i, j, k, bi, n = 0, nd = 0, nrpo = 0, *idom = NULL, *rpo = NULL, *order = NULL;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            int op = f->b[i].ins[j].op;
            nd += op == IR_SDIV || op == IR_UDIV || op == IR_SREM || op == IR_UREM;
        }
    if (nd < 2)
        return 0;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++) {
            IRIns *x = &f->b[i].ins[j], *y;
            int xq = x->op == IR_SDIV || x->op == IR_UDIV, xs = x->op == IR_SDIV || x->op == IR_SREM;
            int want = xs ? (xq ? IR_SREM : IR_SDIV) : (xq ? IR_UREM : IR_UDIV);
            int a = ir_res(f, x->a), b = ir_res(f, x->b), w = x->w, orig = x->orig, gap = 0, fb = -1, fk = -1, at, nv;
            if ((x->op != IR_SDIV && x->op != IR_UDIV && x->op != IR_SREM && x->op != IR_UREM)
                || !x->dst || x->t != IRT_I64 || !a || !b)
                continue;
            for (k = j + 1; k < f->b[i].nins; k++) {
                y = &f->b[i].ins[k];
                if (y->op == want && y->w == w && y->dst && y->t == IRT_I64 && ir_res(f, y->a) == a && ir_res(f, y->b) == b) {
                    if (gap)
                        fb = i, fk = k;
                    else
                        fb = -2;    /* (right after it already) */
                    break;
                }
                if (y->op != IR_NOP && y->op != IR_CONST)
                    gap = 1;
            }
            if (fb == -2)
                continue;
            for (bi = 1; bi < f->nblocks && fb < 0; bi++) {
                int any = 0;
                if (bi == i)
                    continue;
                for (k = 0; k < f->b[bi].nins && fb < 0; k++) {
                    y = &f->b[bi].ins[k];
                    if (y->op != want || y->w != w || !y->dst || y->t != IRT_I64 || ir_res(f, y->a) != a || ir_res(f, y->b) != b)
                        continue;
                    any = 1;
                    if (!idom) {
                        idom = pecc_malloc(f->nblocks * sizeof *idom);
                        rpo = pecc_malloc(f->nblocks * sizeof *rpo);
                        order = pecc_malloc(f->nblocks * sizeof *order);
                        ir_doms(f, idom, rpo, &nrpo, order);
                    }
                    if (idom[i] >= 0 && idom[bi] >= 0 && ir_dominates(idom, i, bi))
                        fb = bi, fk = k;
                }
                (void)any;
            }
            if (fb < 0)
                continue;
            at = j + 1;
            nv = ir_before(f, i, &at, want, w, a, b, 0, orig);
            y = &f->b[fb].ins[fb == i ? fk + 1 : fk];  /* (moved down by the one put in) */
            ir_alias(f, y, nv);
            n++;
        }
    pecc_free(idom), pecc_free(rpo), pecc_free(order);
    return n;
}

static int ir_dce(IRFunc *f)
{
    int *uses = pecc_mallocz(f->nvals * sizeof *uses), i, j, k, e, n = 0, nwl = 0, tot = 0;
    int *wl;
    ir_count_uses(f, uses);
    for (i = 1; i < f->nvals; i++)
        tot += uses[i];
    wl = pecc_malloc((tot + f->nvals + 1) * sizeof *wl);
    for (i = 1; i < f->nvals; i++)
        if (!uses[i] && !f->v[i].replaced)
            wl[nwl++] = i;
    while (nwl) {
        int v = wl[--nwl];
        IRValue *x = &f->v[v];
        if (uses[v] || x->replaced || x->block < 0 || x->block >= f->nblocks)
            continue;
        if (x->kind == 0) {
            IRBlock *b = &f->b[x->block];
            IRIns *in;
            if (x->idx < 0 || x->idx >= b->nins)
                continue;
            in = &b->ins[x->idx];
            if (in->op == IR_NOP || in->dst != v || (ir_effect(in) && !ir_div_twin(f, b, in)))
                continue;
            ir_unuse(f, uses, in->a, wl, &nwl);
            ir_unuse(f, uses, in->b, wl, &nwl);
            ir_unuse(f, uses, in->c, wl, &nwl);
            ir_unuse(f, uses, in->k, wl, &nwl);
            if (in->m.kind == IRA_VAL)
                ir_unuse(f, uses, in->m.base, wl, &nwl);
            ir_unuse(f, uses, in->m.index, wl, &nwl);
            for (k = 0; k < in->naux; k++)
                ir_unuse(f, uses, in->aux[k], wl, &nwl);
            in->op = IR_NOP;
            in->dst = 0;
            n++;
        } else {
            int bi = x->block, p = x->idx, *up, nup;
            IRBlock *b = &f->b[bi];
            if (p < 0 || p >= b->nparam || b->param[p] != v)
                continue;
            /* (its arguments on every edge in: one read less each) */
            up = pecc_malloc((b->npred + 1) * sizeof *up);
            nup = ir_upreds(f, bi, up);
            for (i = 0; i < nup; i++) {
                IRBlock *pb = &f->b[up[i]];
                for (e = 0; e < (pb->term == IRT_CBR ? 2 : pb->term == IRT_BR ? 1 : 0); e++)
                    if (pb->succ[e].to == bi && p < pb->succ[e].nargs)
                        ir_unuse(f, uses, pb->succ[e].args[p], wl, &nwl);
            }
            pecc_free(up);
            ir_drop_param(f, bi, p);
            n++;
        }
    }
    (void)j;
    pecc_free(wl);
    pecc_free(uses);
    return n;
}
/* ---- checks and printing ---- */

static void ir_verify_dom(IRFunc *f);

static int ir_is_term_value(IRFunc *f, int v)
{
    return v > 0 && v < f->nvals;
}

/* the function's form is as this file describes: every operand a value
   defined before its use in its block or in a block that may come before,
   edges carry one argument per parameter of their target, each block
   ends in a terminator. A full dominance check is the passes' (IR.2). */
static void ir_verify_ex(IRFunc *f, int dom)
{
    int i, j, k;
    for (i = 0; i < f->nblocks && !f->fail; i++) {
        IRBlock *b = &f->b[i];
        if (b->term == IRT_NONE) {      /* cover: an internal check */
            ir_fail(f, "verify: a block without a terminator");
            break;
        }
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            int ops[4] = { in->a, in->b, in->c, in->op == IR_NOP ? 0 : in->k };
            for (k = 0; k < 4; k++)
                if (ops[k] && !ir_is_term_value(f, ops[k]))
                    ir_fail(f, "verify: operand out of range");
                else if (ops[k] && f->v[ir_res(f, ops[k])].block < 0)
                    ir_fail(f, "verify: an operand defined nowhere");
            if (in->dst && (f->v[in->dst].block != i || f->v[in->dst].idx != j))
                ir_fail(f, "verify: a value's definition misplaced");
        }
        for (k = 0; k < 2; k++) {
            IREdge *e = &b->succ[k];
            if (!((b->term == IRT_BR && k == 0) || b->term == IRT_CBR))
                continue;
            if (e->to < 0 || e->to >= f->nblocks)
                ir_fail(f, "verify: an edge to no block");
            else if (e->nargs != f->b[e->to].nparam)
                ir_fail(f, "verify: an edge's arguments and its target's parameters differ");
            else {
                int a;
                for (a = 0; a < e->nargs; a++) {
                    int v = ir_res(f, e->args[a]);
                    if (v && f->v[v].block < 0) {       /* cover: an internal check */
                        static char why[96];
                        snprintf(why, sizeof why, "verify: an edge passes a value defined nowhere (v%d, b%d to b%d)", v, i, e->to);
                        ir_fail(f, why);
                    }
                }
            }
        }
        if (b->term == IRT_CBR && !ir_is_term_value(f, b->cond))
            ir_fail(f, "verify: a conditional branch without a condition");
    }
    if (!f->fail && dom)
        ir_verify_dom(f);
}

/* the IR's form: its structure (ir_verify_ex 1 also dominance) */
static void ir_verify(IRFunc *f)
{
    ir_verify_ex(f, 0);
}

/* every use of a value is where its definition dominates it: a value
   defined in a block before the use in it, or in a block dominating the
   use's (a parameter at its block's start); an edge's argument is used at
   the end of the edge's source. Code nothing reaches is not checked. A
   pass that breaks this leaves the function's code as it was. */
static void ir_verify_dom_use(IRFunc *f, int *pre, int *post, int v, int bi, int j)
{
    IRValue *x;
    v = ir_res(f, v);
    if (!v || f->fail)
        return;
    x = &f->v[v];
    if (x->kind == 0 && (x->block < 0 || x->block >= f->nblocks
                         || x->idx >= f->b[x->block].nins || f->b[x->block].ins[x->idx].dst != v)) {    /* cover: an internal check */
        ir_fail(f, "verify: a use of a value no instruction defines");
        return;
    }
    /* (a block parameter: still that block's; one a pass took off the
       block while a use stayed has no value on any edge) */
    if (x->kind == 1 && (x->block < 0 || x->block >= f->nblocks || x->idx >= f->b[x->block].nparam
                         || f->b[x->block].param[x->idx] != v)) {       /* cover: an internal check */
        static char why[96];
        snprintf(why, sizeof why, "verify: a use of v%d, a parameter no longer its block's (in b%d)", v, bi);
        ir_fail(f, why);
        return;
    }
    /* (an instruction made a nop that still names the value: nothing
       computes it, its use reads what was never written) */
    if (x->kind == 0 && f->b[x->block].ins[x->idx].op == IR_NOP) {      /* cover: an internal check */
        static char why[96];
        snprintf(why, sizeof why, "verify: a use of v%d, whose definition in b%d is a nop (in b%d)", v, x->block, bi);
        ir_fail(f, why);
        return;
    }
    if (x->block == bi) {
        if (x->kind == 0 && x->idx >= j)
            ir_fail(f, "verify: a use before its definition in a block");
        return;
    }
    if (!ir_dom_fast(pre, post, x->block, bi)) {        /* cover: an internal check */
        static char why[96];
        snprintf(why, sizeof why, "verify: a use its definition does not dominate (v%d of b%d in b%d)", v, x->block, bi);
        ir_fail(f, why);
    }
}

static void ir_verify_dom(IRFunc *f)
{
    int nb = f->nblocks, i, j, k, e, nrpo;
    int *idom = pecc_malloc(nb * sizeof *idom), *rpo = pecc_malloc(nb * sizeof *rpo);
    int *order = pecc_malloc(nb * sizeof *order);
    int *pre = pecc_malloc(nb * sizeof *pre), *post = pecc_malloc(nb * sizeof *post);
    ir_doms(f, idom, rpo, &nrpo, order);
    ir_domnum(f, idom, pre, post);
    for (i = 0; i < nb && !f->fail; i++) {
        IRBlock *b = &f->b[i];
        if (order[i] < 0)
            continue;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            ir_verify_dom_use(f, pre, post, in->a, i, j);
            ir_verify_dom_use(f, pre, post, in->b, i, j);
            ir_verify_dom_use(f, pre, post, in->c, i, j);
            ir_verify_dom_use(f, pre, post, in->k, i, j);
            if (in->m.kind == IRA_VAL)
                ir_verify_dom_use(f, pre, post, in->m.base, i, j);
            ir_verify_dom_use(f, pre, post, in->m.index, i, j);
            for (k = 0; k < in->naux; k++)
                ir_verify_dom_use(f, pre, post, in->aux[k], i, j);
        }
        if (b->term == IRT_CBR)
            ir_verify_dom_use(f, pre, post, b->cond, i, b->nins);
        for (k = 0; k < b->nret; k++)
            ir_verify_dom_use(f, pre, post, b->ret[k], i, b->nins);
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (k = 0; k < b->succ[e].nargs; k++)
                ir_verify_dom_use(f, pre, post, b->succ[e].args[k], i, b->nins);
    }
    pecc_free(idom);
    pecc_free(rpo);
    pecc_free(order);
    pecc_free(pre);
    pecc_free(post);
}

static void ir_print_val(FILE *o, IRFunc *f, int v)
{
    if (v)
        fprintf(o, "v%d", ir_res(f, v));
    else
        fputs("_", o);
}

static const char *ir_tname(int t)
{
    return t == IRT_I64 ? "i64" : t == IRT_F32 ? "f32" : t == IRT_F64 ? "f64" : t == IRT_V ? "v" : t == IRT_K ? "k" : "void";
}

static void ir_print_addr(FILE *o, IRFunc *f, IRAddr *m)
{
    fputs("[", o);
    switch (m->kind) {
    case IRA_VAL: ir_print_val(o, f, m->base); break;
    case IRA_FP: fputs("fp", o); break;
    case IRA_SP: fputs("sp", o); break;
    case IRA_SYM: fprintf(o, "sym%d%+lld", m->rel.sym, (long long)m->rel.addend); break;
    case IRA_TLS: fputs("tls", o); break;
    }
    if (m->index) {
        fputs(" + ", o);
        ir_print_val(o, f, m->index);
        fprintf(o, "*%d", m->scale);
    }
    if (m->disp)
        fprintf(o, " %+lld", (long long)m->disp);
    fputs("]", o);
}

/* the function as text (-fopt-ir-dump), for people and tests */
static void ir_print(FILE *o, IRFunc *f, const char *name)
{
    int i, j, k;
    fprintf(o, "func %s {\n", name);
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        fprintf(o, "b%d(", i);
        for (j = 0; j < b->nparam; j++)
            fprintf(o, "%s%s v%d", j ? ", " : "", ir_tname(f->v[b->param[j]].t), b->param[j]);
        fprintf(o, "):  ; +%#x\n", b->start);
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            fputs("  ", o);
            if (in->dst)
                fprintf(o, "v%d = ", in->dst);
            fprintf(o, "%s", ir_opname[in->op]);
            if (in->op == IR_ICMP)
                fprintf(o, ".%s", ir_icc[in->cc]);
            if (in->op == IR_FCMP)
                fprintf(o, ".%s", ir_fcc[in->cc]);
            if (in->w)
                fprintf(o, ".%d", in->w);
            if (in->t != IRT_VOID && in->t != IRT_I64)
                fprintf(o, " %s", ir_tname(in->t));
            if (in->vol)
                fputs(" volatile", o);
            if (in->a || in->b || in->c) {
                fputs(" ", o);
                ir_print_val(o, f, in->a);
                if (in->b || in->c) {
                    fputs(", ", o);
                    ir_print_val(o, f, in->b);
                }
                if (in->c) {
                    fputs(", ", o);
                    ir_print_val(o, f, in->c);
                }
            }
            if (in->k) {
                fputs(" {", o);
                ir_print_val(o, f, in->k);
                fputs("}", o);
            }
            if (in->op == IR_VOP)
                fprintf(o, " #%llx", (unsigned long long)in->imm);
            if (in->op == IR_CONST || in->op == IR_ENTRY || in->op == IR_SPADJ
                || in->op == IR_CALLRES || in->op == IR_FROUND || in->op == IR_FTOSI
                || in->op == IR_MEMCPY || in->op == IR_MEMSET || in->op == IR_VMASK)
                fprintf(o, " %lld", (long long)in->imm);
            if (in->rel.sym)
                fprintf(o, " @sym%d%+lld/r%d", in->rel.sym, (long long)in->rel.addend, in->rel.type);
            if (in->op == IR_LOAD || in->op == IR_STORE || in->op == IR_ADDR) {
                fputs(" ", o);
                ir_print_addr(o, f, &in->m);
            }
            if (in->op == IR_CALL)
                for (k = 0; k < in->naux; k++) {
                    fputs(k ? ", " : " (", o);
                    ir_print_val(o, f, in->aux[k]);
                    if (k == in->naux - 1)
                        fputs(")", o);
                }
            fputs("\n", o);
        }
        switch (b->term) {
        case IRT_BR:
        case IRT_CBR:
            if (b->term == IRT_CBR) {
                fputs("  cbr ", o);
                ir_print_val(o, f, b->cond);
                fputs(",", o);
            } else
                fputs("  br", o);
            for (k = 0; k < (b->term == IRT_CBR ? 2 : 1); k++) {
                fprintf(o, " b%d(", b->succ[k].to);
                for (j = 0; j < b->succ[k].nargs; j++) {
                    if (j)
                        fputs(", ", o);
                    ir_print_val(o, f, b->succ[k].args[j]);
                }
                fputs(")", o);
            }
            fputs("\n", o);
            break;
        case IRT_RET:
            fputs("  ret", o);
            for (j = 0; j < b->nret; j++) {
                fputs(j ? ", " : " ", o);
                ir_print_val(o, f, b->ret[j]);
            }
            fputs("\n", o);
            break;
        case IRT_STOP:
            fputs("  stop\n", o);
            break;
        default:        /* cover: every end of a block is above */
            fputs("  ???\n", o);
        }
    }
    fputs("}\n", o);
}
