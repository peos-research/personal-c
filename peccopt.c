/* PECC: the optimization switches */
/* The switches every optimization goes through
   (the optimizer's levels and switches):

   -O0 or no -O     none, unless named by -fopt-<name>: upstream's code
   -O1, -O          those whose table entry's level is 1: gcc -O1 has
                    their counterparts (the table names them)
   -O2 and above    also those of level 2, whose counterparts only gcc -O2
                    has; -O3, -Os and -Ofast as -O2 for now
   -fopt-<name>     turns one on at any -O level, -fno-opt-<name> off;
                    the last one given wins
   -fopt-limit=N    only the first N decisions of each file are made
   -fopt-profile=FILE  the branch profile the build goes by
                    (OPTI_IRPROFILE, PECC-IR.md 9)
   -fopt-profile-lib=NAME  the build is library NAME's: the profile's
                    functions NAME:f are its (without: those without ':')
   -fopt-trace      each decision made, to stderr:
                    "file:line: opt N: name in function"
   -fopt-check      pecc checks its own facts and stops with an internal
                    error at the first wrong one, the code unchanged
                    (PECC-RELIABILITY.md CR1)
   -fopt-range-trap  irrange's decisions checked when the program runs:
                    a comparison it decides stays, the way it rules out
                    traps (ud2); not an optimization, in no level

   A place that may optimize asks pecc_opt() once per decision, only where
   code is generated (not under nocode_wanted), and keeps the -O0 code in
   the other branch:

       if (pecc_opt(pecc_state, OPTI_ADDR)) { ...optimized... } else { ...-O0... }

   pecc_opt_on() asks whether an optimization is on without counting a
   decision (for analysis that generates nothing). */

#include "pecc.h"

/* Each optimization's level is that of its counterpart in gcc (the
   owner, 2026-10-19): what gcc -O1 does is in pecc -O1, what only gcc -O2
   does in pecc -O2 (`gcc -Q --help=optimizers -O1` and `-O2` list them;
   has the table). Level 0: in no level yet
   (TO.7.1 item 3: an optimization goes into its level only after the long
   fuzz run has passed with it on). */
static const struct {
    const char *name;
    unsigned char level; /* on at -O<level> and above; 0: only by name */
} opt_table[OPTI_COUNT] = {  /* in the order of the OPTI_ enum (pecc.h) */
    { "regs",    1 }, /* more registers for expressions; gcc -O1: register allocation, -fpeephole */
    { "addr",    1 }, /* addressing modes, lea; gcc -O1: combine, -ffold-mem-offsets */
    { "loops",   1 }, /* loops test at the bottom; gcc -O1: -ftree-ch */
    { "regvars", 1 }, /* locals in callee-saved registers; gcc -O1: register allocation, -ftree-coalesce-vars */
    { "inline",  2 }, /* small static functions inlined; gcc -O2: -finline-small-functions */
    { "stackshare", 1 }, /* sibling blocks share frame space; gcc -O1: stack slot sharing, -fira-share-spill-slots */
    { "index",   1 }, /* a bounded index plus a constant in the address; gcc -O1: -fivopts, -ffold-mem-offsets */
    { "leafregs", 1 }, /* locals in caller-saved registers where no call is made; gcc -O1: register allocation */
    { "inplace", 1 }, /* x op= y on a register variable as one instruction; gcc -O1: combine, -fforward-propagate */
    { "rotate",  1 }, /* (x >> c) | (x << (w - c)) as one rotate; gcc folds it at every level */
    { "noreturn", 1 }, /* c ? x : f(), f noreturn: no saves for a join that never comes; gcc -O1: register allocation over the CFG */
    { "cold",    1 }, /* ... and f's call after the function's end; gcc -O1: -freorder-blocks, -fguess-branch-probability */
    { "shortjmp", 1 }, /* a loop's jump back in two bytes when it reaches; gcc: the assembler's relaxation, every level */
    { "checks",  1 }, /* such a check again, its register unchanged, no label between: known; gcc -O1: -ftree-fre, -ftree-dominator-opts */
    { "inlinecalls", 2 }, /* with inline: also functions whose e calls others; gcc -O2: -finline-small-functions */
    { "inlinevoid", 2 }, /* with inline: also void functions of expression statements; gcc -O2: -finline-small-functions */
    { "merge",   1 }, /* string literals and float constants in sections the linker merges (merge_section); gcc -O1: -fmerge-constants */
    { "fpregs",  1 }, /* float and double locals in xmm8-xmm15, stored around calls; gcc -O1: register allocation */
    { "inlinelocals", 2 }, /* with inline: also functions { declarations; return e; }; gcc -O2: -finline-small-functions */
    { "vector",  2 }, /* counted loops over arrays element by element, W at a time (peccgen.c's loop_vectorize); gcc -O2: -ftree-loop-vectorize */
    { "ir",      2 }, /* the function lifted to the IR and written again (PECC-IR.md); gcc: GIMPLE and RTL, every level */
    { "irinline", 2 }, /* with ir: calls of functions written again copied in; gcc -O2: -finline-small-functions */
    { "irvector", 2 }, /* with ir: the IR's vector loops (x86_64-ir.c's xv_loops, AVX2); gcc -O2: -ftree-loop-vectorize */
    { "irspec",  2 }, /* with ir: a struct's member read before a branch, the struct read whole, once a member of it was read (C reads members of whole objects only); gcc: -ftree-loop-if-convert, -fsched-spec-load */
    { "irprofile", 2 }, /* with ir and -fopt-profile=FILE: the passes go by the profile's counts (if-conversion of mispredicted branches, unrolling and inlining where hot, no unrolling or vector loop where never run), blocks laid out by them, the hot path falling through, blocks never run to .text.unlikely; gcc -O2 with -fprofile-use: -freorder-blocks-and-partition and the rest */
    { "irshort", 2 }, /* with ir: the block jumps and a vector loop's jump back in two bytes where they reach (x86_64-ir.c's xs_layout); gcc: the assembler's relaxation, every level */
    { "irlayout", 2 }, /* with ir: loop heads padded so the fewest loop jumps (a compare and its jcc as one) cross or end on 32 bytes or start a 64-byte line, sections with loops aligned to 64 (xs_layout); Intel's Skylake to Comet Lake (the JCC erratum) and Zen 5 (PECC-IR.md 11, the second batch); gcc: -mbranches-within-32B-boundaries, -falign-loops */
    { "irregs", 2 }, /* with ir: the allocator's affinities (a two-address result in its operand's register, values in the registers calls, shifts and divisions need), leaves in caller-saved registers, short lives split around calls (PECC-IR.md IR.13); gcc -O1: register allocation, -fira-* */
    { "irsel", 2 }, /* with ir: BMI's shlx/sarx/shrx/rorx, andn, blsr/blsi/blsmsk, bzhi, mulx, movbe, a rotation by a variable, adc on a carry, minss/maxss (IR.3, IR.12); gcc: instruction selection at -march's level */
    { "irvex", 2 }, /* with ir: scalar floating point in VEX's three-operand forms at x86-64-v3, VEX code lifted (IR.14, IR.15); gcc: -mavx's encodings */
    { "irloops", 2 }, /* with ir: counters and their exits, % and / of non-negative values by powers of two, constants through branches, jump threading, partial unrolling (IR.5, IR.6); gcc -O2: -fivopts, -ftree-vrp, -fthread-jumps */
    { "irslp", 0 }, /* with ir: straight code's adjacent operations as vectors, outer loops of reductions (IR.16); gcc -O2: -ftree-slp-vectorize */
    { "irleaf", 0 }, /* with ir: a function that calls nothing and needs no stack (no slot, spill, save, canary or alloca) without push %rbp, mov %rsp, %rbp and leave (PECC-IR.md IR.13); measured only: the frame walkers do not know such leaves; gcc: its leaves without a frame under -fno-omit-frame-pointer */
    { "irmemv", 2 }, /* with ir: memcpy and memset of a constant size in xmm and ymm moves, the tail overlapping (IR.20); gcc: inline memcpy and memset by -march's vectors */
    { "irjtab", 2 }, /* with ir: a dense chain of == against constants (a switch) as a table of values or of jumps in .data.ro (IR.3); gcc: -fjump-tables, switch conversion */
    { "irstr", 2 }, /* with ir: memcmp and bcmp of a constant size up to 32 bytes inline (16 when the sign is read), strlen of a literal its length (IR.23); gcc: -O1's inline memcmp by pieces, strlen folded */
    { "irsplit", 2 }, /* with ir: frame bytes reached by accesses of more than one width (a small struct built by fields and read whole, passed in registers and read by fields) as values, cut at the accesses' edges (IR.24); gcc -O1: -ftree-sra */
    { "irhint", 2 }, /* with ir: __builtin_expect read: the blocks reached only the way it names unlikely laid out last, to .text.unlikely when large enough (phase JI); gcc -O1: -fguess-branch-probability, -freorder-blocks */
    { "irguess", 2 }, /* with irhint: without a profile or a hint, a test that returns a constant on one way and goes on on the other: the return made unlikely (ir_guess; gcc's PRED_CONST_RETURN, PRED_NULL_RETURN) */
    { "irret", 2 }, /* with ir: a jump to a block that only returns: that return in its place (xs_ret_dup: when its copy loads at most one callee-saved register more; gcc: -freorder-blocks' duplication of small return blocks) */
    { "irorder", 2 }, /* with irhint: without a profile, the blocks laid out as a profile would lay them (ir_pgo_order's chains) by counts guessed from loops, hints and guesses (ir_static_counts): a test's likely way falls through; gcc -O2: -freorder-blocks */
    { "irwrap", 0 }, /* with irhint: the frame set up after the entry's test when its one way only returns (xs_wrap, ir_wrap_split; shrink-wrapping): that return needs none; measured only (Speedometer as without it; a frame walker misses the caller there); gcc -O2: -fshrink-wrap */
    { "irsink", 2 }, /* with irregs: v + c made before v's last reading in its block (p + 1 before *p), v read nowhere after: moved down past that reading, the sum in v's register, an add in place (ir_sink; without it lea 1(p), t; ...; mov t, p); gcc: -fforward-propagate, the allocator's coalescing */
    { "irdispatch", 2 }, /* with ir: a computed goto through a table as one jmp *(table, index, 8) (xs_ijmp_mem), and a jump to a small block that ends in a computed goto that block's copy, with a jump of its own (xs_tail_dup); gcc -O2: -freorder-blocks' duplication of computed gotos */
    { "irrange", 2 }, /* with irloops: a comparison decided by ranges and by the guards above it (ir_range: Personal C's index and division checks a guard or the index's making decides, IR.8); gcc -O2: -ftree-vrp, -fipa-vrp */
    { "irjoin", 2 }, /* with irloops: index checks in a row against one length, x and x plus constants, made one test of the largest before them all where no sum can wrap (ir_check_join, IR.8); its failure pc_oob_chain, which names the first check that fails, as before; gcc: none (the checks are Personal C's) */
    { "irborrow", 2 }, /* with ir: a .pc function's borrowed pointer parameters (the restrict ones its front writes, PERSONALC.md 6) as proven facts: what a borrow reaches no store into anything else writes; what a borrow mut reaches no access through another parameter, a global or the frame meets (ir_borrow_apart, ir_memfwd; IR.8); gcc: restrict, which C may break */
    { "ircallers", 2 }, /* with irrange: a file made twice; what every call of a static function passes (a_i + k <= a_j, a_i <= hi: ir_call_record) taken by its range pass as facts at its entry, every call checked again after (ir_callers_end; IR.8); gcc: -fipa-vrp, -fipa-cp */
    { "irinduct", 2 }, /* with irrange: a loop's facts by induction: what held on the one way into a loop holds in it (its values do not change), a counter's bounds proven by its way in and its step (ir_range; IR.8); gcc: VRP's loop-carried ranges (scev), LLVM's IndVarSimplify, ConstraintElimination */
    { "irreturns", 2 }, /* with irrange: a file made twice (as ircallers); what a static function returning a 64-bit integer gives at every return (its range, r + k <= an argument: ir_ret_record) taken by its callers' range pass as facts after each call, every function's returns checked again after (ir_callers_end; IR.8); gcc: IPA value ranges of returns (-fipa-vrp) */
};

/* PECCState's opt_set and opt_val hold a bit per optimization */
typedef char opt_bits_fit[OPTI_COUNT <= 64 ? 1 : -1];

/* if s starts with prefix, move *s past it */
static int opt_prefix(const char *prefix, const char **s)
{
    size_t n = strlen(prefix);
    if (strncmp(*s, prefix, n))
        return 0;
    *s += n;
    return 1;
}

/* optarg: what follows -f. 1: an option of ours, done; 0: not ours (the
   other -f options); -1: an error, reported */
ST_FUNC int pecc_opt_option(PECCState *s1, const char *optarg)
{
    const char *r = optarg;
    int on = !opt_prefix("no-", &r), i;
    long n;

    if (!opt_prefix("opt-", &r))
        return 0;
    /* gcc's -fopt-info, -fopt-info-<what>[=file]: not ours, ignored as
       the other gcc options pecc does not have */
    if (!strncmp(r, "info", 4) && (r[4] == 0 || r[4] == '-' || r[4] == '='))
        return 0;
    if (opt_prefix("profile=", &r)) {
        pecc_profile_free(s1);
        pecc_free(s1->opt_profile);
        s1->opt_profile = on && *r ? pecc_strdup(r) : NULL;
        return 1;
    }
    if (opt_prefix("profile-lib=", &r)) {
        pecc_profile_free(s1);
        pecc_free(s1->opt_profile_lib);
        s1->opt_profile_lib = on && *r ? pecc_strdup(r) : NULL;
        return 1;
    }
    if (!strcmp(r, "ir-dump")) {
        s1->ir_dump = on;
        return 1;
    }
    if (!strcmp(r, "vec-dump")) {
        s1->vec_dump = on;
        return 1;
    }
    if (!strcmp(r, "check")) {
        s1->self_check = on;
        return 1;
    }
    if (!strcmp(r, "range-trap")) {
        s1->range_trap = on;
        return 1;
    }
    if (!strcmp(r, "trace")) {
        s1->opt_trace = on;
        return 1;
    }
    if (!on && !strcmp(r, "limit")) {
        s1->opt_limit = -1;
        return 1;
    }
    if (on && opt_prefix("limit=", &r)) {
        /* a decimal number, nothing else, at most INT_MAX */
        for (n = 0, i = 0; r[i] >= '0' && r[i] <= '9'; i++) {
            n = n * 10 + (r[i] - '0');
            if (n > 0x7fffffff)
                break;
        }
        if (i == 0 || r[i] != 0)
            return pecc_error_noabort("invalid number in '-f%s'", optarg);
        s1->opt_limit = (int)n;
        return 1;
    }
    for (i = 0; i < OPTI_COUNT; i++) {
        if (!strcmp(r, opt_table[i].name)) {
            s1->opt_set |= 1ull << i;
            if (on)
                s1->opt_val |= 1ull << i;
            else
                s1->opt_val &= ~(1ull << i);
            return 1;
        }
    }
    return pecc_error_noabort("unknown optimization '-f%s'", optarg);
}

/* whether optimization opt is on, no decision counted */
ST_INLN int pecc_opt_on(PECCState *s1, int opt)
{
    if (s1->opt_set & (1ull << opt))
        return (s1->opt_val >> opt) & 1;
    return opt_table[opt].level && s1->optimize >= opt_table[opt].level;
}

/* one decision: 1 to optimize here, 0 for the -O0 code. The decisions are
   counted per file in the order pecc makes them, which is the order of the
   source (the same source and flags make the same decisions), so
   -fopt-limit=N stops after the same N each time
   (compiler/tests/opt/bisect.rc). */
ST_INLN int pecc_opt(PECCState *s1, int opt)
{
    if (!pecc_opt_on(s1, opt))
        return 0;
#ifdef PECC_REGVARS
    /* OPTI_REGVARS' pre-scan reads a function without code: no decision is
       made there (they are made where the code is, in pass 2); but
       OPTI_INLINE's, OPTI_INLCALLS' and OPTI_INLVOID's, which pass 1 must know (whether a call is made: a
       leaf, OPTI_LEAFREGS), are made there and replayed in pass 2
       (peccgen.c's inl_call) */
    if (rv_state == RV_SCAN && opt != OPTI_INLINE && opt != OPTI_INLCALLS
        && opt != OPTI_INLVOID)
        return 0;
#endif
    if (s1->opt_limit >= 0 && s1->opt_count >= s1->opt_limit)
        return 0;
    ++s1->opt_count;
    if (s1->opt_trace)
        fprintf(stderr, "%s:%d: opt %d: %s in %s\n",
                file ? file->filename : "?", file ? file->line_num : 0,
                s1->opt_count, opt_table[opt].name,
                funcname && *funcname ? funcname : "?");
    return 1;
}

/* a file begins: its decisions are counted from 1 */
ST_FUNC void pecc_opt_begin_file(PECCState *s1)
{
    s1->opt_count = 0;
    s1->opt_quiet = 0;
#ifdef PECC_REGVARS
    /* after an error in a function nothing of it is left */
    rv_func_end();
#endif
}

/* whether name v is that of a function that returns twice (gcc's list,
   special_function_p: setjmp, sigsetjmp, savectx, vfork, getcontext,
   qsetjmp, with _, __ or __builtin_ before them) */
ST_FUNC int pecc_opt_twice_name(int v)
{
    static const char *const names[] = {
        "setjmp", "sigsetjmp", "savectx", "vfork", "getcontext", "qsetjmp", NULL
    };
    const char *n = get_tok_str(v, NULL);
    int i;

    if (!strncmp(n, "__builtin_", 10))
        n += 10;
    if (n[0] == '_')
        n += n[1] == '_' ? 2 : 1;
    for (i = 0; names[i]; i++)
        if (!strcmp(n, names[i]))
            return 1;
    return 0;
}

#ifdef PECC_REGVARS
/* ------------------------------------------------------------------------- */
/* OPTI_REGVARS: which locals of a function live in registers (phase TO step
   2). peccgen.c reads the body of each
   function twice from the same tokens (rv_body()): pass 1 without code
   (rv_state RV_SCAN), where the hooks below note for each local and
   parameter whether its address is taken and how often it is used; then
   rv_scan_end() chooses; pass 2 (RV_GEN) generates the code, with the
   chosen ones in callee-saved registers (x86_64-opt.c).

   The condition under which a variable can live in a register and keep the
   program's meaning: its value is reached only by naming it, so it changes
   only by the assignments of this function; each of them goes through the
   back end's store() and each read through its load(), which move to and
   from the register what they would store to and load from its frame slot;
   and nothing else writes the register while the function runs. That holds
   when:
     - its address is never taken: pass 1 sees every place where pecc makes
       one (gaddrof(): unary &, and anything else that takes the address of
       an lvalue; init_putz(); a constexpr object; a cleanup function; an
       inline asm operand that may be memory), in all of the body, dead code
       and sizeof included. In pass 2 the address of one, and a frame access
       to one, is an internal error (rv_no_memory), never wrong code;
     - it is a scalar that pecc keeps in one integer register: an integer (no
       _BitInt), an enum, a bool or a pointer; not volatile or atomic (each
       access stays a memory access); no array, struct, union, VLA or
       floating type; not an explicit register variable;
     - every store to it is of its whole width (rv_store_to: pecc takes a
       cast as an lvalue, and (char)x = 0 writes one byte of x in memory);
     - nothing else writes the register: it is callee-saved (calls keep it)
       and in no register class (no expression gets it: x86_64 rbx,
       r12-r15); no inline asm in the function clobbers it or asks for it
       by name (rv_reserve), and asm_compute_constraints() gives the chosen
       ones to no operand (rv_need keeps it enough registers);
     - the function returns once: nothing in it names setjmp or another
       function that returns twice (as gcc: setjmp, sigsetjmp, savectx,
       vfork, getcontext, qsetjmp, with _, __ or __builtin_ before them) or
       calls one declared returns_twice, after which a longjmp would give a
       register the value it had at setjmp; and it has no asm goto;
     - pass 2 declares the same variable: pass 2 finds a declaration by its
       name, line and type (a loop tested at the bottom reads its
       condition after its body in pass 2, and its body in a scope of its
       own, so the order and the scope depth of declarations can differ
       from pass 1's), and a key that two declarations of pass 1
       share is not given a register; and pass 2 reads the body as -O0
       does: pass 1 changes nothing it sees (peccgen.c's rv_body), and where
       it would (an error; a declaration with linkage in the body or an
       implicit one, which change the file's symbols; a tag of the
       parameters completed in the body) pass 1 stops and the function has
       no register variables.
   Each variable given a register is one decision (pecc_opt), made in the
   order of declaration (parameters first) before the function's code, so
   -fopt-limit finds the variable; -fopt-trace gives its line.

   OPTI_LEAFREGS (phase TO step 3, with OPTI_REGVARS): in a function that
   calls nothing, caller-saved registers hold register variables too
   (x86_64 rdi, rsi, r8, r9, r10: rv_target_leaf_regs), not saved by the
   prologue. The condition above holds for them, its "nothing else writes
   the register" so: a caller-saved register keeps its value across the
   function when nothing calls out of it and no instruction pecc emits
   writes it. In pass 2 they are in no register class (rv_target_leaf),
   so no expression gets one. What else writes them, each excluded:
     - a call of any kind (the callee may write them): pass 1 sees every
       one pecc makes through gfunc_call(), the source's calls and its own
       (memmove/memcpy/memset, the long double, unsigned long long <->
       floating and _BitInt helpers, the atomics, __va_arg, alloca,
       __builtin_* that are calls; rv_call()), in all of the body, dead
       code included; and those that only pass 2 makes, because pass 1
       generates no data (a VLA's = {} memset, an initialized object
       aligned beyond 16's memcpy, a compound literal's initializer, a
       cleanup function's calls: any VLA, object aligned beyond 16,
       aggregate compound literal or cleanup attribute in the body is
       taken as a call, rv_decl_leaf). A call made in pass 2 when a
       caller-saved register holds a variable is an internal error, never
       wrong code. Not a call: the stack protector's __stack_chk_fail
       (made after the epilogue's check, when the body and every variable
       are done, and it does not return);
     - rep movs (a struct copy: rsi, rdi, rcx): taken as a call (rv_call
       from gen_struct_copy); va_start is one, so is a struct assignment,
       argument or return through memory;
     - the argument registers that gfunc_call() loads: no call;
     - inline asm: a clobber, a register asked for by name (S rsi, D rdi)
       or an explicit register variable is not given (rv_reserve), and
       asm_compute_constraints() gives none of the chosen to an operand;
     - pecc's own fixed uses are of rax, rcx, rdx and r11 only, which stay
       pecc's: cqto/cltd, div and idiv (rax, rdx), shifts by a variable
       (cl), mul's rdx, setcc into al for floating comparisons and fnstsw
       %ax, the return value (rax, rdx), rep movs's count (rcx), store()
       through the GOT or beyond 32 bits, indirect calls and jumps
       (computed goto) and the varargs prologue (r11), the stack
       protector's canary (rax at entry, r11 at the check).
   A parameter given the register it arrives in keeps it (rv_prolog: no
   load, when no code ran between the prologue's stores and the body);
   rdx and rcx (parameters 3 and 4) stay pecc's. One decision
   (OPTI_LEAFREGS) per variable given a caller-saved register, in the
   order of declaration with the others' (OPTI_REGVARS). */

struct rv_var {
    int off;                /* pass 1: its frame offset (loc only decreases
                               in a function: only an object of size 0
                               shares one, rv_add) */
    int v, line, t;         /* the declaration (pass 2 finds it by these) */
    int k1, k2;             /* and these for a parameter of an expanded call
                               (OPTI_INLINE, rv_decl_key), 0 for others */
    Sym *param;             /* a parameter: the same Sym in both passes */
    uint64_t weight;        /* its uses, those in loops weighted by depth */
    unsigned char bad;      /* never in a register */
    signed char reg;        /* the register it gets, -1 none */
    unsigned char range;    /* OPTI_INDEX: a loop counter in [lo, hi] (rv_for) */
    int stores;             /* pass 1: the stores to it (rv_store_to) */
    int lo, hi;
};

ST_DATA int rv_state;
ST_DATA unsigned rv_regmask;

static struct rv_var *rv_var;
static int rv_n, rv_alloc;
static int *rv_hash, rv_hsize;  /* pass 1: offset -> index + 1 */
static int rv_depth, rv_none, rv_need;
static unsigned rv_reserved;
static int rv_calls;            /* pass 1: a call (or rep movs) seen */
static uint64_t rv_callw;       /* pass 1: the calls, weighted as uses (OPTI_FPREGS) */
static int rv_asm_seen;         /* pass 1: an asm statement seen */
ST_DATA int rv_fpsave;          /* pass 2: xmm8-xmm15 saved around calls (OPTI_FPREGS) */
ST_DATA int rv_nocall;          /* OPTI_INLINE's inl_dry: its calls are no calls */
static unsigned rv_leafmask;    /* pass 2: the caller-saved registers given */
static struct rv_var rv_chosen[32];
static int rv_nchosen;
static int rv_nfor, rv_nlabels; /* OPTI_INDEX: rv_for's loops, the labels */

/* a type that a register holds as pecc keeps it in memory */
static int rv_scalar(int t)
{
    int bt = t & VT_BTYPE;
    if ((t & (VT_ARRAY | VT_VLA | VT_VOLATILE | VT_BITFIELD)) || IS_BITINT(t))
        return 0;
    return bt == VT_BYTE || bt == VT_SHORT || bt == VT_INT || bt == VT_LLONG
        || bt == VT_PTR || bt == VT_BOOL;
}

/* OPTI_FPREGS: a float or a double, which an xmm register holds as pecc
   keeps it in memory (its low 4 or 8 bytes) */
static int rv_fp(int t)
{
    int bt = t & VT_BTYPE;
    if (t & (VT_ARRAY | VT_VLA | VT_VOLATILE | VT_BITFIELD))
        return 0;
    return bt == VT_FLOAT || bt == VT_DOUBLE;
}

/* a type a register variable can have */
static int rv_regtype(int t)
{
    return rv_scalar(t) || rv_fp(t);
}

static unsigned rv_hashof(int off)
{
    return ((unsigned)off * 2654435761u) & (rv_hsize - 1);
}

static void rv_hash_put(int off, int i)
{
    unsigned h = rv_hashof(off);
    while (rv_hash[h])
        h = (h + 1) & (rv_hsize - 1);
    rv_hash[h] = i + 1;
}

static struct rv_var *rv_find_off(int off)
{
    unsigned h;
    int i;
    if (!rv_hsize)
        return NULL;
    for (h = rv_hashof(off); (i = rv_hash[h]); h = (h + 1) & (rv_hsize - 1))
        if (rv_var[i - 1].off == off)
            return &rv_var[i - 1];
    return NULL;
}

static void rv_add(int off, int v, int line, int t, Sym *param, int bad)
{
    struct rv_var *p;
    int i;

    if ((p = rv_find_off(off))) {
        /* an object of size 0 at the offset of the next: neither (the
           address of one would find only the first) */
        p->bad = bad = 1;
    }
    if (rv_n == rv_alloc) {
        rv_alloc = rv_alloc ? rv_alloc * 2 : 64;
        rv_var = pecc_realloc(rv_var, rv_alloc * sizeof *rv_var);
    }
    if (2 * (rv_n + 1) > rv_hsize) {
        pecc_free(rv_hash);
        rv_hsize = rv_hsize ? rv_hsize * 2 : 256;
        rv_hash = pecc_mallocz(rv_hsize * sizeof *rv_hash);
        for (i = 0; i < rv_n; i++)
            rv_hash_put(rv_var[i].off, i);
    }
    p = &rv_var[rv_n];
    p->off = off, p->v = v, p->line = line, p->t = t, p->k1 = p->k2 = 0;
    p->param = param, p->weight = 0, p->bad = bad, p->reg = -1;
    p->range = 0, p->stores = 0;
    rv_hash_put(off, rv_n++);
}

/* pass 1 begins: the parameters (on the local stack already, at their
   offsets: gfunc_prolog() ran); line: the body's first */
ST_FUNC void rv_scan_begin(Sym *func, int line)
{
    Sym *a, *s;

    rv_func_end();
    rv_n = 0;
    if (rv_hsize)
        memset(rv_hash, 0, rv_hsize * sizeof *rv_hash);
    rv_depth = rv_none = rv_need = 0;
    rv_nfor = rv_nlabels = 0;
    rv_reserved = 0;
    rv_calls = 0;
    rv_callw = 0;
    rv_asm_seen = 0;
    rv_state = RV_SCAN;
    for (a = func->type.ref->next; a; a = a->next) {
        if ((a->v & ~SYM_FIELD) >= SYM_FIRST_ANOM || !(s = sym_find(a->v)))
            continue;
        rv_add(s->c, s->v, line, s->type.t, s,
               s->r != (VT_LOCAL | VT_LVAL) || !rv_regtype(s->type.t));
    }
}

static int rv_decl_bad(CType *type, int r, AttributeDef *ad)
{
    return r != (VT_LOCAL | VT_LVAL) || !rv_regtype(type->t)
        || ad->asm_label || ad->cleanup_func || ad->a.constexpr_;
}

/* pass 1: local v declared at off (r its storage, ad its attributes) */
ST_FUNC void rv_decl(int v, CType *type, int r, AttributeDef *ad, int off)
{
    rv_add(off, v, file->line_num, type->t, NULL, rv_decl_bad(type, r, ad));
}

/* pass 2: the register of local v declared here, -1 if none */
ST_FUNC int rv_decl_reg(int v, CType *type, int r, AttributeDef *ad)
{
    int i, line = file->line_num;
    if (!rv_regmask || rv_decl_bad(type, r, ad))
        return -1;
    for (i = 0; i < rv_nchosen; i++) {
        struct rv_var *p = &rv_chosen[i];
        if (!p->param && p->v == v && p->line == line
            && p->t == type->t && !p->k1)
            return p->reg;
    }
    return -1;
}

/* OPTI_INLINE (peccgen.c's inl_call): a parameter of an expanded call is a
   local of the caller, declared where the call is. Its key adds k1, the
   callee's name, and k2, the parameter's index and how many calls of that
   callee were expanded before on the same line in this pass (line is the
   call's): pass 2 reads a loop's condition after its body, so two calls of
   one callee on one line may be counted in another order there, which
   gives one's register to the other: the same parameter of the same
   callee, so the same type and the same uses (the callee's expression),
   and pass 1 found neither's address taken. */
ST_FUNC void rv_decl_key(int v, int line, int t, int k1, int k2, int off)
{
    rv_add(off, v, line, t, NULL, !rv_regtype(t));
    rv_var[rv_n - 1].k1 = k1, rv_var[rv_n - 1].k2 = k2;
}

/* pass 2: the register of such a parameter, -1 if none */
ST_FUNC int rv_decl_reg_key(int v, int line, int t, int k1, int k2)
{
    int i;
    if (!rv_regmask || !rv_regtype(t))
        return -1;
    for (i = 0; i < rv_nchosen; i++) {
        struct rv_var *p = &rv_chosen[i];
        if (!p->param && p->v == v && p->line == line && p->t == t
            && p->k1 == k1 && p->k2 == k2)
            return p->reg;
    }
    return -1;
}

/* the i-th parameter given a register (in *reg), NULL after the last */
ST_FUNC Sym *rv_param(int i, int *reg)
{
    int j;
    for (j = 0; j < rv_nchosen; j++)
        if (rv_chosen[j].param && i-- == 0) {
            *reg = rv_chosen[j].reg;
            return rv_chosen[j].param;
        }
    return NULL;
}

/* pass 1: s named, a use (in a loop: 8 per level, up to 8^10) */
ST_FUNC void rv_use(Sym *s)
{
    struct rv_var *p;
    if ((s->r & (VT_VALMASK | VT_LVAL | VT_SYM)) != (VT_LOCAL | VT_LVAL)
        || !(p = rv_find_off(s->c)))
        return;
    p->weight += (uint64_t)1 << 3 * (rv_depth < 10 ? rv_depth : 10);
}

/* pass 1: the address of the local at off is taken */
ST_FUNC void rv_addr_off(int off)
{
    struct rv_var *p = rv_find_off(off);
    if (p)
        p->bad = 1;
}

/* pass 1: the address of lvalue sv is taken (an offset into a struct or
   array finds no scalar: no scalar shares its storage) */
ST_FUNC void rv_addr(SValue *sv)
{
    if ((sv->r & (VT_VALMASK | VT_SYM)) == VT_LOCAL)
        rv_addr_off((int)sv->c.i);
}

/* the size of a scalar of type t, 0 for others */
static int rv_size(int t)
{
    switch (t & VT_BTYPE) {
    case VT_BYTE: case VT_BOOL: return 1;
    case VT_SHORT: return 2;
    case VT_INT: return 4;
    case VT_LLONG: return 8;
    case VT_PTR: return (t & VT_ARRAY) ? 0 : PTR_SIZE;
    case VT_FLOAT: return 4;
    case VT_DOUBLE: return 8;
    }
    return 0;
}

/* pass 1: a store to lvalue sv: one narrower than the variable (pecc takes
   a cast as an lvalue: (char)x = 0) writes part of it, which a register
   cannot take as memory does */
ST_FUNC void rv_store_to(SValue *sv)
{
    struct rv_var *p;
    if ((sv->r & (VT_VALMASK | VT_SYM)) != VT_LOCAL
        || !(p = rv_find_off((int)sv->c.i)))
        return;
    p->stores++; /* every store (OPTI_INDEX: rv_for) */
    if (!p->bad && rv_size(p->t) != rv_size(sv->type.t))
        p->bad = 1;
}

/* pass 1: a loop's condition, increment and body begin (1), end (-1) */
ST_FUNC void rv_loop(int d)
{
    rv_depth += d;
}

/* pass 1: name v is used: a function that returns twice means no
   register variables in this function */
ST_FUNC void rv_name(int v)
{
    if (pecc_opt_twice_name(v))
        rv_none = 1;
}

/* pass 1: no register variables in this function */
ST_FUNC void rv_no_regs(void)
{
    rv_none = 1;
}

/* pass 1: register reg is not given to a variable of this function */
ST_FUNC void rv_reserve(int reg)
{
    if (reg >= 0 && reg < 32)
        rv_reserved |= 1u << reg;
}

/* a call (gfunc_call) or rep movs (gen_struct_copy) is generated: in pass
   1 the function is no leaf (OPTI_LEAFREGS); in pass 2 it must be none
   with caller-saved registers given (else an internal error, never wrong
   code: they would not keep their values) */
ST_FUNC void rv_call(void)
{
    if (rv_state == RV_SCAN && !rv_nocall) {
        rv_calls = 1;
        rv_callw += (uint64_t)1 << 3 * (rv_depth < 10 ? rv_depth : 10);
    }
    else if (rv_leafmask && !nocode_wanted)
        rv_error("a call in a function with caller-saved register variables");
}

/* pass 1: a local object of type with attributes ad, aligned to align: one
   whose initialization or end makes a call only pass 2 generates (pass 1
   generates no data: a VLA's = {}, an object aligned beyond the frame's
   16 copied from its initializer, a compound literal's initializer; a
   cleanup function) is taken as a call (OPTI_LEAFREGS) */
ST_FUNC void rv_decl_leaf(int v, CType *type, AttributeDef *ad, int align)
{
    int bt = type->t & VT_BTYPE, a;
    /* (pass 1 gives a compound literal alignment 1: its own) */
    if (!(type->t & VT_VLA) && type_size(type, &a) >= 0 && a > align)
        align = a;
    if (ad->a.aligned && 1 << (ad->a.aligned - 1) > align)
        align = 1 << (ad->a.aligned - 1);
    if ((type->t & VT_VLA) || align > 16 || ad->cleanup_func
        || (!v && ((type->t & VT_ARRAY) || bt == VT_STRUCT)))
        rv_calls = 1;
}

/* pass 1: an inline asm statement needs nregs registers (operands and
   clobbers) */
ST_FUNC void rv_asm(int nregs)
{
    if (nregs > rv_need)
        rv_need = nregs;
    rv_asm_seen = 1; /* OPTI_FPREGS: an asm statement may name any xmm */
}

static int rv_key_cmp(const void *a, const void *b)
{
    const struct rv_var *p = &rv_var[*(const int *)a], *q = &rv_var[*(const int *)b];
    if (p->v != q->v)
        return p->v < q->v ? -1 : 1;
    if (p->line != q->line)
        return p->line < q->line ? -1 : 1;
    if (p->t != q->t)
        return p->t < q->t ? -1 : 1;
    if (p->k1 != q->k1)
        return p->k1 < q->k1 ? -1 : 1;
    if (p->k2 != q->k2)
        return p->k2 < q->k2 ? -1 : 1;
    return *(const int *)a - *(const int *)b;
}

static int rv_key_eq(struct rv_var *p, struct rv_var *q)
{
    return p->v == q->v && p->line == q->line && p->t == q->t
        && p->k1 == q->k1 && p->k2 == q->k2;
}

static int rv_weight_cmp(const void *a, const void *b)
{
    const struct rv_var *p = &rv_var[*(const int *)a], *q = &rv_var[*(const int *)b];
    if (p->weight != q->weight)
        return p->weight > q->weight ? -1 : 1;
    return *(const int *)a - *(const int *)b; /* then the first declared */
}

/* the least weight worth a register: a register costs a store and a load
   (prologue, epilogue), a use in the frame one access */
#define RV_MIN_WEIGHT 3

/* OPTI_LEAFREGS: at most this many caller-saved registers are given (each
   is one expression register less: rax, rcx and rdx stay) */
#define RV_LEAF_MAX 5

/* rv_scan_end() in a leaf: the n most used (ix[], in that order) get the
   callee-saved registers (regs[], nregs; those in avail) and the
   caller-saved ones (rv_target_leaf_regs(); those not reserved). A
   parameter given a caller-saved register gets the one it arrives in,
   when that is one (it keeps it, rv_prolog). The callee-saved registers
   go first: a caller-saved one costs no save, but takes an expression
   register. Measured (make pecc-bench):
   caller-saved first made rows up to 1.6 times slower (bytes,
   scale-fifth, chacha20); at most 3 of them gave the same times as 5. */
static void rv_choose_leaf(int *ix, int n, const unsigned char *regs, int nregs,
                           unsigned avail)
{
    const unsigned char *lregs;
    int i, j, k, nl, nc, nleaf, lfree, cfree, reg;
    unsigned lavail = 0, taken = 0;
    struct rv_var *p;

    nleaf = rv_target_leaf_regs(&lregs);
    for (i = 0; i < nleaf; i++)
        if (!(rv_reserved >> lregs[i] & 1))
            lavail |= 1u << lregs[i];
    for (cfree = i = 0; i < nregs; i++)
        cfree += avail >> regs[i] & 1;
    for (lfree = i = 0; i < nleaf; i++)
        lfree += lavail >> lregs[i] & 1;
    if (lfree > RV_LEAF_MAX)
        lfree = RV_LEAF_MAX;
    if (n > cfree + lfree)
        n = cfree + lfree;
    nl = n > cfree ? n - cfree : 0;     /* caller-saved ones to give */
    nc = n - nl;
    /* the parameters that arrive in one keep it, the most used first */
    for (i = k = 0; i < n && k < nl; i++) {
        p = &rv_var[ix[i]];
        if (p->param && (reg = rv_target_arrives(p->off)) >= 0
            && (lavail >> reg & 1) && !(taken >> reg & 1)) {
            p->reg = reg;
            taken |= 1u << reg;
            k++;
        }
    }
    /* the others, in their order: callee-saved first */
    for (i = j = 0; i < n; i++) {
        p = &rv_var[ix[i]];
        if (p->reg >= 0)
            continue;
        if (nc > 0) {
            while (!(avail >> regs[j] & 1))
                j++;
            p->reg = regs[j++];
            nc--;
        } else {
            for (k = 0; !(lavail >> lregs[k] & 1) || (taken >> lregs[k] & 1); k++)
                ;
            p->reg = lregs[k];
            taken |= 1u << lregs[k];
        }
    }
}

/* pass 1 ends: choose (the most used first, as many as there are registers
   that nothing in the function needs), then decide each */
ST_FUNC void rv_scan_end(void)
{
    const unsigned char *regs;
    int *ix, i, j, n, nregs, max, line;
    unsigned avail, leaf;

    rv_state = RV_GEN; /* pass 2 follows, with registers or not */
    rv_regmask = 0;
    rv_leafmask = 0;
    rv_nchosen = 0;
    if (rv_none || !rv_n)
        return;
    ix = pecc_malloc(rv_n * sizeof *ix);
    /* a key that two declarations share: none of them */
    for (n = i = 0; i < rv_n; i++)
        if (!rv_var[i].param)
            ix[n++] = i;
    qsort(ix, n, sizeof *ix, rv_key_cmp);
    for (i = 1; i < n; i++)
        if (rv_key_eq(&rv_var[ix[i - 1]], &rv_var[ix[i]]))
            rv_var[ix[i - 1]].bad = rv_var[ix[i]].bad = 1;
    /* the candidates, the most used first */
    for (n = i = 0; i < rv_n; i++)
        if (!rv_var[i].bad && rv_var[i].weight >= RV_MIN_WEIGHT && rv_scalar(rv_var[i].t))
            ix[n++] = i;
    qsort(ix, n, sizeof *ix, rv_weight_cmp);
    nregs = rv_target_regs(&regs);
    /* asm_compute_constraints() gives the chosen registers to no operand:
       of the 14 (no rsp, rbp) an asm statement keeps 14 less them */
    max = 14 - rv_need;
    for (avail = 0, i = 0; i < nregs; i++)
        if (!(rv_reserved >> regs[i] & 1))
            avail |= 1u << regs[i];
    if (!rv_calls && pecc_opt_on(pecc_state, OPTI_LEAFREGS)) {
        /* a leaf: the caller-saved registers too (OPTI_LEAFREGS) */
        rv_choose_leaf(ix, n < max ? n : max, regs, nregs, avail);
    } else {
        for (i = j = 0; i < n && i < max; i++) {
            while (j < nregs && !(avail >> regs[j] & 1))
                j++;
            if (j == nregs)
                break;
            rv_var[ix[i]].reg = regs[j++];
        }
    }
    /* OPTI_FPREGS: in a function without asm, the floating ones, the most
       used first, in xmm8-xmm15 (RV_FP0 + k): pecc's code uses xmm0-xmm7
       only. A call may write them: where the function calls, each is
       stored before every call and loaded after it (x86_64-opt.c's
       rv_fsave), so one is given only to a variable used more than twice
       as often as calls are made (each weighted by its loops) */
    rv_fpsave = 0;
    if (!rv_asm_seen && pecc_opt_on(pecc_state, OPTI_FPREGS)) {
        uint64_t least = rv_calls ? 2 * rv_callw + 1 : 1;
        for (n = i = 0; i < rv_n; i++)
            if (!rv_var[i].bad && rv_var[i].weight >= least && rv_fp(rv_var[i].t))
                ix[n++] = i;
        qsort(ix, n, sizeof *ix, rv_weight_cmp);
        for (i = 0; i < n && i < 8; i++)
            rv_var[ix[i]].reg = RV_FP0 + i;
        rv_fpsave = rv_calls && n;
    }
    pecc_free(ix);
    /* one decision per variable, in the order of declaration */
    line = file->line_num;
    leaf = rv_target_leaf_mask();
    for (n = i = 0; i < rv_n; i++) {
        struct rv_var *p = &rv_var[i];
        if (p->reg < 0)
            continue;
        file->line_num = p->line;
        if (!pecc_opt(pecc_state, p->reg >= RV_FP0 ? OPTI_FPREGS
                      : (leaf >> p->reg & 1) ? OPTI_LEAFREGS : OPTI_REGVARS))
            continue;
        rv_regmask |= 1u << p->reg;
        if (leaf >> p->reg & 1)
            rv_leafmask |= 1u << p->reg;
        rv_chosen[n++] = *p;
    }
    file->line_num = line;
    rv_nchosen = n;
    if (rv_leafmask)
        rv_target_leaf(rv_leafmask); /* out of the register classes */
}

/* the function is done, or another begins */
ST_FUNC void rv_func_end(void)
{
    rv_fpsave = 0;
    rv_state = RV_OFF;
    rv_regmask = 0;
    rv_leafmask = 0;
    rv_nchosen = 0;
}

/* the compilation ends */
ST_FUNC void rv_free(void)
{
    rv_func_end();
    pecc_free(rv_var), rv_var = NULL, rv_n = rv_alloc = 0;
    pecc_free(rv_hash), rv_hash = NULL, rv_hsize = 0;
}

/* ------------------------------------------------------------------------- */
/* OPTI_INDEX (phase TO step 3): the
   range of a loop counter, found in pass 1 for x86_64-opt.c's index folds.

   A counter is an int declared in a for loop's header, its tokens exactly

       for (int i = c0; i < n; i++)      (or ++i, i += k; or i <= n)

   with c0, n and k integer constants of type int (decimal or other literals
   without a suffix that fit int: TOK_CINT, never negative) and k > 0. Its
   range is [c0, hi]: hi = max(c0, n - 1 + k) for <, max(c0, n + k) for <=,
   when hi <= INT_MAX (no increment overflows); else none.

   Why it holds: the variable's scope is the loop, so it is read only in the
   condition, the increment and the body. Pass 1 counts every store to it
   (rv_store_to: vstore() and inline asm outputs, the only ways a store to
   a local is made) and every label defined (rv_label: goto, case and
   default labels, and those of computed gotos); the range is given only
   when the stores are two, the initializer's and the increment's, and no
   label is defined in the loop. Then the loop is entered only at its top
   (a jump into it needs a label in it), where i becomes c0; nothing but the
   increment changes it; the increment runs only after the condition held
   for the value it adds k to (the body does not change it: no store), so
   i <= n - 1 (or n) there and i + k <= hi <= INT_MAX does not overflow, and
   every value is >= c0 (k > 0). A function that returns twice (setjmp) has
   no register variables. The range is used only for a register variable
   (x86_64-opt.c), whose value changes only by those stores. */

static struct rv_for_s {
    int v, c0, n, le, k, labels, var;
} rv_fors[16];

/* the next tokens are an int constant: its value in *c */
static int rv_tok_cint(int *t, CValue *cv, int i, int *c)
{
    if (t[i] != TOK_CINT || (int64_t)cv[i].i < 0 || cv[i].i > 0x7fffffff)
        return 0;
    *c = (int)cv[i].i;
    return 1;
}

/* pass 1: a for loop's header (at 0: the current token the one after '(';
   1: the initializer is parsed), its end (2) */
ST_FUNC void rv_for(int at)
{
    struct rv_for_s *f;
    int t[12], n, v;
    CValue cv[12];

    if (at == 0 && rv_nfor++ < (int)(sizeof rv_fors / sizeof rv_fors[0])) {
        f = &rv_fors[rv_nfor - 1];
        f->var = -1, f->v = 0;
        n = tok_peek(t, cv, 12);
        /* int i = c0 ; i < n ; */
        if (tok != TOK_INT || n < 11 || (v = t[0]) < TOK_UIDENT || t[1] != '='
            || !rv_tok_cint(t, cv, 2, &f->c0) || t[3] != ';' || t[4] != v
            || (t[5] != TOK_LT && t[5] != TOK_LE) || !rv_tok_cint(t, cv, 6, &f->n)
            || t[7] != ';')
            return;
        f->le = t[5] == TOK_LE;
        /* i++ ) or ++i ) or i += k ) */
        if ((t[8] == v && t[9] == TOK_INC && t[10] == ')')
            || (t[8] == TOK_INC && t[9] == v && t[10] == ')'))
            f->k = 1;
        else if (!(n == 12 && t[8] == v && t[9] == TOK_A_ADD
                   && rv_tok_cint(t, cv, 10, &f->k) && f->k > 0 && t[11] == ')'))
            return;
        f->v = v;
        f->labels = rv_nlabels;
    } else if (at == 1 && rv_nfor <= (int)(sizeof rv_fors / sizeof rv_fors[0])) {
        f = &rv_fors[rv_nfor - 1];
        /* the variable declared, stored once (its initializer) */
        if (f->v && rv_n && rv_var[rv_n - 1].v == f->v
            && rv_var[rv_n - 1].t == VT_INT && rv_var[rv_n - 1].stores == 1)
            f->var = rv_n - 1;
    } else if (at == 2 && rv_nfor-- <= (int)(sizeof rv_fors / sizeof rv_fors[0])) {
        int64_t hi;
        struct rv_var *p;
        f = &rv_fors[rv_nfor];
        if (f->var < 0 || rv_nlabels != f->labels)
            return;
        p = &rv_var[f->var];
        if (p->stores != 2)
            return;
        hi = (int64_t)f->n - !f->le + f->k;
        if (hi < f->c0)
            hi = f->c0;
        if (hi > 0x7fffffff)
            return;
        p->range = 1, p->lo = f->c0, p->hi = (int)hi;
    }
}

/* pass 1: a label is defined */
ST_FUNC void rv_label(void)
{
    rv_nlabels++;
}

/* pass 2: whether register reg's variable is a loop counter, its range in
   [*lo, *hi] */
ST_FUNC int rv_range(int reg, int *lo, int *hi)
{
    int i;
    for (i = 0; i < rv_nchosen; i++)
        if (rv_chosen[i].reg == reg && rv_chosen[i].range) {
            *lo = rv_chosen[i].lo, *hi = rv_chosen[i].hi;
            return 1;
        }
    return 0;
}
#endif /* PECC_REGVARS */

/* ---- -fopt-profile=FILE (PECC-IR.md 9) ------------------------------------------- */

typedef struct PfProfile {
    int n, a;
    PfFunc *f;                          /* by name (sorted after reading) */
} PfProfile;

/* "name+0xoff": the name's length and the offset; 0: not such a place */
static int pf_place(const char *p, unsigned *off)
{
    const char *x = strstr(p, "+0x"), *q;
    unsigned long v = 0;
    if (!x)
        return 0;
    while ((q = strstr(x + 1, "+0x")))
        x = q;                          /* (the last: a name may hold one) */
    for (q = x + 3; (*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f'); q++) {
        v = v * 16 + (unsigned)(*q <= '9' ? *q - '0' : *q - 'a' + 10);
        if (v > 0x7fffffff)
            return 0;
    }
    if (*q || q == x + 3)
        return 0;
    *off = (unsigned)v;
    return (int)(x - p);
}

#define PF_GROW(p, n, a) do { if ((n) >= (a)) { (a) = (a) ? (a) * 2 : 8; \
    (p) = pecc_realloc((p), (a) * sizeof *(p)); } } while (0)

static unsigned pf_hash(const char *s, int len)
{
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < len; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}

/* the function named name[0..len), made when new; idx: an open-addressed
   index of P->f (index + 1), *cap its size */
static PfFunc *pf_get(PfProfile *P, int **idx, int *cap, const char *name, int len)
{
    unsigned h;
    int i;
    if ((P->n + 1) * 2 > *cap) {
        int nc = *cap ? *cap * 2 : 256, *t = pecc_mallocz(nc * sizeof *t);
        for (i = 0; i < P->n; i++) {
            h = pf_hash(P->f[i].name, (int)strlen(P->f[i].name)) & (nc - 1);
            while (t[h])
                h = (h + 1) & (nc - 1);
            t[h] = i + 1;
        }
        pecc_free(*idx);
        *idx = t, *cap = nc;
    }
    for (h = pf_hash(name, len) & (*cap - 1); (*idx)[h]; h = (h + 1) & (*cap - 1)) {
        PfFunc *f = &P->f[(*idx)[h] - 1];
        if ((int)strlen(f->name) == len && !memcmp(f->name, name, len))
            return f;
    }
    PF_GROW(P->f, P->n, P->a);
    memset(&P->f[P->n], 0, sizeof P->f[P->n]);
    P->f[P->n].name = pecc_malloc(len + 1);
    memcpy(P->f[P->n].name, name, len);
    P->f[P->n].name[len] = 0;
    (*idx)[h] = P->n + 1;
    return &P->f[P->n++];
}

static int pf_cmp(const void *a, const void *b)
{
    return strcmp(((const PfFunc *)a)->name, ((const PfFunc *)b)->name);
}

static PfProfile *pf_read(PECCState *s1)
{
    PfProfile *P = pecc_mallocz(sizeof *P);
    FILE *fp = fopen(s1->opt_profile, "r");
    char line[1024];
    int *idx = NULL, cap = 0;
    const char *lib = s1->opt_profile_lib;
    size_t nlib = lib ? strlen(lib) : 0;
    if (!fp) {
        pecc_warning("-fopt-profile: cannot read %s: built without it", s1->opt_profile);
        return P;
    }
    while (fgets(line, sizeof line, fp)) {
        char a[480], b[480];
        unsigned long long n, m = 0;
        unsigned oa, ob;
        int la, lb, k, range;
        if (!strncmp(line, "branch ", 7))
            range = 0, k = sscanf(line + 7, "%479s %479s %llu %llu", a, b, &n, &m);
        else if (!strncmp(line, "range ", 6))
            range = 1, k = sscanf(line + 6, "%479s %479s %llu", a, b, &n);
        else
            continue;                   /* (a comment, an image's header) */
        if (k < 3 + !range || !(la = pf_place(a, &oa)) || !(lb = pf_place(b, &ob)))
            continue;
        /* a library's function is "lib:name": with -fopt-profile-lib=lib
           those of lib, as name; without, the program's own (no ':') */
        {
            const char *ca = memchr(a, ':', la), *cb = memchr(b, ':', lb);
            if (!lib ? ca != NULL
                     : !ca || ca - a != (int)nlib || memcmp(a, lib, nlib)) /* (a library's place, or another's) */
                continue;
            if (lib) {
                memmove(a, a + nlib + 1, (size_t)(la -= (int)nlib + 1));
                if (cb && cb - b == (int)nlib && !memcmp(b, lib, nlib))
                    memmove(b, b + nlib + 1, (size_t)(lb -= (int)nlib + 1));
                else
                    lb = -1;                    /* (into another image: elsewhere) */
            } else if (cb)
                lb = -1;
        }
        PfFunc *f = pf_get(P, &idx, &cap, a, la);
        if (range) {
            if (la != lb || memcmp(a, b, la) || ob < oa)
                continue;
            PF_GROW(f->r, f->nr, f->ar);
            f->r[f->nr].s = oa, f->r[f->nr].e = ob, f->r[f->nr++].n = n;
        } else {
            PF_GROW(f->b, f->nb, f->ab);
            f->b[f->nb].from = oa;
            f->b[f->nb].to = la == lb && !memcmp(a, b, la) ? ob : ~0u;
            f->b[f->nb].taken = n, f->b[f->nb++].missed = m;
        }
    }
    fclose(fp);
    pecc_free(idx);
    if (P->n)
        qsort(P->f, P->n, sizeof *P->f, pf_cmp);
    return P;
}

ST_FUNC const PfFunc *pecc_profile_func(PECCState *s1, const char *name)
{
    PfProfile *P;
    PfFunc key;
    if (!s1->opt_profile)
        return NULL;
    if (!s1->profile)
        s1->profile = pf_read(s1);
    P = s1->profile;
    if (!P->n)
        return NULL;
    key.name = (char *)name;
    return bsearch(&key, P->f, P->n, sizeof *P->f, pf_cmp);
}

ST_FUNC void pecc_profile_free(PECCState *s1)
{
    PfProfile *P = s1->profile;
    int i;
    if (!P)
        return;
    for (i = 0; i < P->n; i++) {
        pecc_free(P->f[i].name);
        pecc_free(P->f[i].b);
        pecc_free(P->f[i].r);
    }
    pecc_free(P->f);
    pecc_free(P);
    s1->profile = NULL;
}
