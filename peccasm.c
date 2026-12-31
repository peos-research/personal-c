/* GAS like assembler for PECC */
#define USING_GLOBALS
#include "pecc.h"
#ifdef CONFIG_PECC_ASM

static int asmgoto_n;

static int pecc_assemble_internal(PECCState *s1, int do_preprocess, int global);
static Sym* asm_new_label(PECCState *s1, int label, int is_local);
static Sym* asm_new_label1(PECCState *s1, int label, int is_local, int sh_num, int64_t value);

#if PTR_SIZE == 8
/* output constant with relocation if 'r & VT_SYM' is true */
ST_FUNC void gen_addr64(int r, Sym *sym, int64_t c)
{
    if (r & VT_SYM)
        greloca(cur_text_section, sym, ind, R_DATA_PTR, c), c=0;
    gen_le32(c);
    gen_le32(c>>32);
}

ST_FUNC void gen_expr64(ExprValue *pe)
{
    gen_addr64(pe->sym ? VT_SYM : 0, pe->sym, pe->v);
}
#endif

static int asm_get_prefix_name(PECCState *s1, const char *prefix, unsigned int n)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%s%u", prefix, n);
    return tok_alloc_const(buf);
}

ST_FUNC int asm_get_local_label_name(PECCState *s1, unsigned int n)
{
    return asm_get_prefix_name(s1, "L..", n);
}

/* If a C name has an _ prepended then only asm labels that start
   with _ are representable in C, by removing the first _.  ASM names
   without _ at the beginning don't correspond to C names, but we use
   the global C symbol table to track ASM names as well, so we need to
   transform those into ones that don't conflict with a C name,
   so prepend a '.' for them, but force the ELF asm name to be set.  */
static int asm2cname(int v, int *addeddot)
{
    const char *name;
    *addeddot = 0;
    if (!pecc_state->leading_underscore)
      return v;
    name = get_tok_str(v, NULL);
    if (!name)
      return v;
    if (name[0] == '_') {
        v = tok_alloc_const(name + 1);
    } else if (!strchr(name, '.')) {
        char newname[256];
        snprintf(newname, sizeof newname, ".%s", name);
        v = tok_alloc_const(newname);
        *addeddot = 1;
    }
    return v;
}

static Sym *asm_label_find(int v)
{
    Sym *sym;
    int addeddot;
    v = asm2cname(v, &addeddot);
    sym = sym_find(v);
    while (sym && sym->sym_scope && !(sym->type.t & VT_STATIC))
        sym = sym->prev_tok;
    return sym;
}

static Sym *asm_label_push(int v)
{
    int addeddot, v2 = asm2cname(v, &addeddot);
    /* We always add VT_EXTERN, for sym definition that's tentative
       (for .set, removed for real defs), for mere references it's correct
       as is.  */
    Sym *sym = global_identifier_push(v2, VT_ASM | VT_EXTERN | VT_STATIC, 0);
    if (addeddot)
        sym->asm_label = v;
    return sym;
}

/* Return a symbol we can use inside the assembler, having name NAME.
   Symbols from asm and C source share a namespace.  If we generate
   an asm symbol it's also a (file-global) C symbol, but it's
   either not accessible by name (like "L.123"), or its type information
   is such that it's not usable without a proper C declaration.

   Sometimes we need symbols accessible by name from asm, which
   are anonymous in C, in this case CSYM can be used to transfer
   all information from that symbol to the (possibly newly created)
   asm symbol.  */
ST_FUNC Sym* get_asm_sym(int name, Sym *csym)
{
    Sym *sym = asm_label_find(name);
    if (!sym) {
        sym = asm_label_push(name);
        if (csym)
          sym->c = csym->c;
    }
    return sym;
}

static Sym* asm_section_sym(PECCState *s1, Section *sec)
{
    char buf[100]; int label; Sym *sym;
    snprintf(buf, sizeof buf, "L.%s", sec->name);
    label = tok_alloc_const(buf);
    sym = asm_label_find(label);
    return sym ? sym : asm_new_label1(s1, label, 1, sec->sh_num, 0);
}

/* We do not use the C expression parser to handle symbols. Maybe the
   C expression parser could be tweaked to do so. */

static void asm_expr_unary(PECCState *s1, ExprValue *pe)
{
    Sym *sym;
    int op, label;
    uint64_t n;
    const char *p;

    switch (tok) {
    case TOK_PPNUM:
        p = tokc.str.data;
        n = strtoull(p, (char **)&p, 0);
        if (*p == 'b' || *p == 'f') {
            /* backward or forward label */
            label = asm_get_local_label_name(s1, n);
            sym = asm_label_find(label);
            if (*p == 'b') {
                /* backward : find the last corresponding defined label */
                if (sym && (!sym->c || elfsym(sym)->st_shndx == SHN_UNDEF))
                    sym = sym->prev_tok;
                if (!sym)
                    pecc_error("local label '%d' not found backward", (int)n);
            } else {
                /* forward */
                if (!sym || (sym->c && elfsym(sym)->st_shndx != SHN_UNDEF)) {
                    /* if the last label is defined, then define a new one */
                    sym = asm_label_push(label);
                }
            }
            pe->v = 0;
            pe->sym = sym;
            pe->pcrel = 0;
        } else if (*p == '\0') {
            pe->v = n;
            pe->sym = NULL;
            pe->pcrel = 0;
        } else {
            pecc_error("invalid number syntax");
        }
        next();
        break;
    case '+':
        next();
        asm_expr_unary(s1, pe);
        break;
    case '-':
    case '~':
        op = tok;
        next();
        asm_expr_unary(s1, pe);
        if (pe->sym)
            pecc_error("invalid operation with label");
        if (op == '-')
            pe->v = -pe->v;
        else
            pe->v = ~pe->v;
        break;
    case TOK_CCHAR:
    case TOK_LCHAR:
        pe->v = tokc.i;
        pe->sym = NULL;
        pe->pcrel = 0;
        next();
        break;
    case '(':
        next();
        asm_expr(s1, pe);
        skip(')');
        break;
    case '.':
        pe->v = ind;
        pe->sym = asm_section_sym(s1, cur_text_section);
        pe->pcrel = 0;
        next();
        break;
    default:
        if (tok >= TOK_IDENT) {
            ElfSym *esym;
            /* label case : if the label was not found, add one */
            sym = get_asm_sym(tok, NULL);
            esym = elfsym(sym);
            if (esym && esym->st_shndx == SHN_ABS) {
                /* if absolute symbol, no need to put a symbol value */
                pe->v = esym->st_value;
                pe->sym = NULL;
                pe->pcrel = 0;
            } else {
                pe->v = 0;
                pe->sym = sym;
                pe->pcrel = 0;
            }
            next();
        } else {
            pecc_error("bad expression syntax [%s]", get_tok_str(tok, &tokc));
        }
        break;
    }
}

static void asm_expr_prod(PECCState *s1, ExprValue *pe)
{
    int op;
    ExprValue e2;

    asm_expr_unary(s1, pe);
    for (;;) {
        op = tok;
        if (op != '*' && op != '/' && op != '%' &&
            op != TOK_SHL && op != TOK_SAR)
            break;
        next();
        asm_expr_unary(s1, &e2);
        if (pe->sym || e2.sym)
            pecc_error("invalid operation with label");
        switch (op) {
        case '*':
            pe->v *= e2.v;
            break;
        case '/':
            if (e2.v == 0) {
            div_error:
                pecc_error("division by zero");
            }
            /* (signed, as gas) */
            pe->v = e2.v == ~(uint64_t)0 ? -pe->v : (uint64_t)((int64_t)pe->v / (int64_t)e2.v);
            break;
        case '%':
            if (e2.v == 0)
                goto div_error;
            pe->v = e2.v == ~(uint64_t)0 ? 0 : (uint64_t)((int64_t)pe->v % (int64_t)e2.v);
            break;
        case TOK_SHL:
            pe->v = e2.v < 64 ? pe->v << e2.v : 0;
            break;
        default: /* >> */
            pe->v = e2.v < 64 ? pe->v >> e2.v : 0;
            break;
        }
    }
}

static void asm_expr_logic(PECCState *s1, ExprValue *pe)
{
    int op;
    ExprValue e2;

    asm_expr_prod(s1, pe);
    for (;;) {
        op = tok;
        if (op != '&' && op != '|' && op != '^')
            break;
        next();
        asm_expr_prod(s1, &e2);
        if (pe->sym || e2.sym)
            pecc_error("invalid operation with label");
        switch (op) {
        case '&':
            pe->v &= e2.v;
            break;
        case '|':
            pe->v |= e2.v;
            break;
        default: /* ^ */
            pe->v ^= e2.v;
            break;
        }
    }
}

static inline void asm_expr_sum(PECCState *s1, ExprValue *pe)
{
    int op;
    ExprValue e2;

    asm_expr_logic(s1, pe);
    for (;;) {
        op = tok;
        if (op != '+' && op != '-')
            break;
        next();
        asm_expr_logic(s1, &e2);
        if (op == '+') {
            if (pe->sym != NULL && e2.sym != NULL)
                goto cannot_relocate;
            pe->v += e2.v;
            if (pe->sym == NULL && e2.sym != NULL)
                pe->sym = e2.sym;
        } else {
            pe->v -= e2.v;
            /* NOTE: we are less powerful than gas in that case
               because we store only one symbol in the expression */
            if (!e2.sym) {
                /* OK */
            } else if (pe->sym == e2.sym) {
                /* OK */
                pe->sym = NULL; /* same symbols can be subtracted to NULL */
            } else {
                ElfSym *esym1, *esym2;
                esym1 = elfsym(pe->sym);
                esym2 = elfsym(e2.sym);
                if (!esym2)
                    goto cannot_relocate;
                if (esym1 && esym1->st_shndx == esym2->st_shndx
                    && esym1->st_shndx != SHN_UNDEF) {
                    /* we also accept defined symbols in the same section */
                    pe->v += (int)(esym1->st_value - esym2->st_value);
                    pe->sym = NULL;
                } else if (esym2->st_shndx == cur_text_section->sh_num) {
                    /* When subtracting a defined symbol in current section
                       this actually makes the value PC-relative.  */
                    pe->v += (int)(0 - esym2->st_value);
                    pe->pcrel = 1;
                    e2.sym = NULL;
                } else {
cannot_relocate:
                    pecc_error("invalid operation with label");
                }
            }
        }
    }
}

static inline void asm_expr_cmp(PECCState *s1, ExprValue *pe)
{
    int op;
    ExprValue e2;

    asm_expr_sum(s1, pe);
    for (;;) {
        op = tok;
        if (op != TOK_EQ && op != TOK_NE
            && (op > TOK_GT || op < TOK_ULE))
            break;
        next();
        asm_expr_sum(s1, &e2);
        if (pe->sym || e2.sym)
            pecc_error("invalid operation with label");
        switch (op) {
        case TOK_EQ:
            pe->v = pe->v == e2.v;
            break;
        case TOK_NE:
            pe->v = pe->v != e2.v;
            break;
        case TOK_LT:
            pe->v = (int64_t)pe->v < (int64_t)e2.v;
            break;
        case TOK_GE:
            pe->v = (int64_t)pe->v >= (int64_t)e2.v;
            break;
        case TOK_LE:
            pe->v = (int64_t)pe->v <= (int64_t)e2.v;
            break;
        default: /* > */
            pe->v = (int64_t)pe->v > (int64_t)e2.v;
            break;
        }
        /* GAS compare results are -1/0 not 1/0.  */
        pe->v = -(int64_t)pe->v;
    }
}

ST_FUNC void asm_expr(PECCState *s1, ExprValue *pe)
{
    asm_expr_cmp(s1, pe);
}

ST_FUNC int asm_int_expr(PECCState *s1)
{
    ExprValue e;
    asm_expr(s1, &e);
    if (e.sym)
        expect("constant");
    if ((int)e.v != e.v)
        pecc_error("integer out of range %lld", (long long)e.v);
    return e.v;
}

static Sym* asm_new_label1(PECCState *s1, int label, int is_local,
                           int sh_num, int64_t value)
{
    Sym *sym, *old;
    ElfSym *esym;

    old = sym = asm_label_find(label);
    if (sym) {
        esym = elfsym(sym);
        /* A VT_EXTERN symbol, even if it has a section is considered
           overridable.  This is how we "define" .set targets.  Real
           definitions won't have VT_EXTERN set.  */
        if (esym && esym->st_shndx != SHN_UNDEF) {
            /* the label is already defined */
            if (IS_ASM_SYM(sym)
                && (is_local == 1 || (sym->type.t & VT_EXTERN)))
                goto new_label;
            if (!(sym->type.t & VT_EXTERN))
                pecc_error("assembler label '%s' already defined",
                          get_tok_str(label, NULL));
        }
    } else {
    new_label:
        sym = asm_label_push(label);
        if (old && !(old->type.t & VT_STATIC)) {
            /* .globl x; .set x, 1; .set x, 2: the last one is what others
               see, the one before keeps what was made with it */
            sym->type.t &= ~VT_STATIC;
            sym->a = old->a;
            old->type.t |= VT_STATIC;
            update_storage(old);
        }
    }
    if (!sym->c)
      put_extern_sym2(sym, SHN_UNDEF, 0, 0, 1);
    esym = elfsym(sym);
    esym->st_shndx = sh_num;
    esym->st_value = value;
    if (is_local != 2)
        sym->type.t &= ~VT_EXTERN;
    return sym;
}

static Sym* asm_new_label(PECCState *s1, int label, int is_local)
{
    return asm_new_label1(s1, label, is_local, cur_text_section->sh_num, ind);
}

/* Set the value of LABEL to that of some expression (possibly
   involving other symbols).  LABEL can be overwritten later still.  */
static Sym* set_symbol(PECCState *s1, int label)
{
    int64_t n;
    ExprValue e;
    Sym *sym;
    ElfSym *esym;
    next();
    asm_expr(s1, &e);
    n = e.v;
    esym = elfsym(e.sym);
    if (esym)
        n += esym->st_value;
    sym = asm_new_label1(s1, label, 2, esym ? esym->st_shndx : SHN_ABS, n);
    return sym;
}

static void use_section1(PECCState *s1, Section *sec)
{
    cur_text_section->data_offset = ind;
    cur_text_section = sec;
    ind = cur_text_section->data_offset;
}

static void use_section(PECCState *s1, const char *name)
{
    Section *sec;
    sec = find_section(s1, name);
    use_section1(s1, sec);
}

static void push_section(PECCState *s1, const char *name)
{
    Section *sec = find_section(s1, name);
    sec->prev = cur_text_section;
    use_section1(s1, sec);
}

static void pop_section(PECCState *s1)
{
    Section *prev = cur_text_section->prev;
    if (!prev)
        pecc_error(".popsection without .pushsection");
    cur_text_section->prev = NULL;
    use_section1(s1, prev);
}

/* the type of a section named .init_array or the like (.init_array.5 too), or
   of the word after its @; 0: another */
static int asm_array_type(const char *name)
{
    static const struct { const char *name; int type; } arrays[] = {
        { "init_array", SHT_INIT_ARRAY }, { "fini_array", SHT_FINI_ARRAY },
        { "preinit_array", SHT_PREINIT_ARRAY },
    };
    int i;
    for (i = 0; i < 3; i++) {
        int n = strlen(arrays[i].name);
        if (!strncmp(name, arrays[i].name, n) && (!name[n] || name[n] == '.'))
            return arrays[i].type;
    }
    return 0;
}

static void asm_parse_directive(PECCState *s1, int global)
{
    int n, offset, v, size, tok1, c;
    Section *sec;
    uint8_t *ptr;

    /* assembler directive */
    sec = cur_text_section;
    switch (tok) {
    case TOK_ASMDIR_align:
    case TOK_ASMDIR_balign:
    case TOK_ASMDIR_p2align:
    case TOK_ASMDIR_skip:
    case TOK_ASMDIR_space:
        tok1 = tok;
        next();
        n = asm_int_expr(s1);
        if (tok1 == TOK_ASMDIR_p2align)
        {
            if (n < 0 || n > 30)
                pecc_error("invalid p2align, must be between 0 and 30");
            n = 1 << n;
            tok1 = TOK_ASMDIR_align;
        }
        if (tok1 == TOK_ASMDIR_align || tok1 == TOK_ASMDIR_balign) {
            if (n <= 0 || (n & (n-1)) != 0)
                pecc_error("alignment must be a positive power of two");
            offset = (ind + n - 1) & -n;
            size = offset - ind;
            /* the section must have a compatible alignment */
            if (sec->sh_addralign < n)
                sec->sh_addralign = n;
            c = sec->sh_flags & SHF_EXECINSTR;
        } else {
            if (n < 0)
                n = 0;
            size = n, c = 0;
        }
        v = 0;
        if (tok == ',') {
            next();
            v = asm_int_expr(s1), c = 0;
        }
    zero_pad:
        if ((uint64_t)ind + size >= 1<<30)
            pecc_error("too much data");
        if (sec->sh_type != SHT_NOBITS) {
            if (c) {
                gen_fill_nops(size);
                break;
            }
            sec->data_offset = ind;
            ptr = section_ptr_add(sec, size);
            if (size) /* (an empty section has no data yet) */
                memset(ptr, v, size);
        }
        ind += size;
        break;
    case TOK_ASMDIR_quad:
#if PTR_SIZE == 8
        size = 8;
        goto asm_data;
#else
        next();
        for (;;) {
            uint64_t vl;
            const char *p;

            p = tokc.str.data;
            if (tok != TOK_PPNUM) {
            error_constant:
                pecc_error("64 bit constant");
            }
            vl = strtoll(p, (char **)&p, 0);
            if (*p != '\0')
                goto error_constant;
            next();
            if (sec->sh_type != SHT_NOBITS) {
                /* XXX: endianness */
                gen_le32(vl);
                gen_le32(vl >> 32);
            } else {
                ind += 8;
            }
            if (tok != ',')
                break;
            next();
        }
        break;
#endif
    case TOK_ASMDIR_byte:
        size = 1;
        goto asm_data;
    case TOK_ASMDIR_word:
    case TOK_ASMDIR_short:
        size = 2;
        goto asm_data;
    case TOK_ASMDIR_long:
    case TOK_ASMDIR_int:
        size = 4;
    asm_data:
        next();
        for (;;) {
            ExprValue e;
            asm_expr(s1, &e);
            if (sec->sh_type != SHT_NOBITS) {
                if (size == 4) {
                    gen_expr32(&e);
#if PTR_SIZE == 8
                } else if (size == 8) {
                    gen_expr64(&e);
#endif
                } else {
                    if (e.sym)
                        expect("constant");
                    if (size == 1)
                        g(e.v);
                    else
                        gen_le16(e.v);
                }
            } else {
                ind += size;
            }
            if (tok != ',')
                break;
            next();
        }
        break;
    case TOK_ASMDIR_fill:
        {
            int repeat, size, val, i, j;
            uint8_t repeat_buf[8];
            next();
            repeat = asm_int_expr(s1);
            if (repeat < 0) {
                pecc_error("repeat < 0; .fill ignored");
                break;
            }
            size = 1;
            val = 0;
            if (tok == ',') {
                next();
                size = asm_int_expr(s1);
                if (size < 0) {
                    pecc_error("size < 0; .fill ignored");
                    break;
                }
                if (size > 8)
                    size = 8;
                if (tok == ',') {
                    next();
                    val = asm_int_expr(s1);
                }
            }
            /* XXX: endianness */
            repeat_buf[0] = val;
            repeat_buf[1] = val >> 8;
            repeat_buf[2] = val >> 16;
            repeat_buf[3] = val >> 24;
            repeat_buf[4] = 0;
            repeat_buf[5] = 0;
            repeat_buf[6] = 0;
            repeat_buf[7] = 0;
            for (i = 0; i < repeat; i++) {
                for (j = 0; j < size; j++) {
                    g(repeat_buf[j]);
                }
            }
        }
        break;
    case TOK_ASMDIR_rept:
        {
            int repeat, depth = 1;
            TokenString *init_str;
            next();
            repeat = asm_int_expr(s1);
            init_str = tok_str_alloc();
            for (;;) {
                next();
                if (tok == CH_EOF)
                    pecc_error("we at end of file, .endr not found");
                /* (one .rept inside another: its own .endr) */
                if (tok == TOK_ASMDIR_rept)
                    depth++;
                else if (tok == TOK_ASMDIR_endr && --depth == 0)
                    break;
                tok_str_add_tok(init_str);
            }
            tok_str_add(init_str, TOK_EOF);
            begin_macro(init_str, 1);
            while (repeat-- > 0) {
                pecc_assemble_internal(s1, (parse_flags & PARSE_FLAG_PREPROCESS),
                                      global);
                macro_ptr = init_str->str;
            }
            end_macro();
            next();
            break;
        }
    case TOK_ASMDIR_org:
        {
            ExprValue e;
            ElfSym *esym;
            next();
            asm_expr(s1, &e);
            n = e.v;
            esym = elfsym(e.sym);
            if (esym) {
                if (esym->st_shndx != cur_text_section->sh_num)
                  expect("constant or same-section symbol");
                n += esym->st_value;
            }
            if (n < ind)
                pecc_error("attempt to .org backwards");
            v = c = 0;
            size = n - ind;
            goto zero_pad;
        }
        break;
    case TOK_ASMDIR_set:
        next();
        tok1 = tok;
        next();
        /* Also accept '.set stuff', but don't do anything with this.
           It's used in GAS to set various features like '.set mips16'.  */
        if (tok == ',')
            set_symbol(s1, tok1);
        break;
    case TOK_ASMDIR_globl:
    case TOK_ASMDIR_global:
    case TOK_ASMDIR_weak:
    case TOK_ASMDIR_hidden:
        tok1 = tok;
        do {
            Sym *sym;
            next();
            if (tok < TOK_IDENT)
                expect("identifier");
            sym = get_asm_sym(tok, NULL);
            if (tok1 != TOK_ASMDIR_hidden)
                sym->type.t &= ~VT_STATIC;
            if (tok1 == TOK_ASMDIR_weak)
                sym->a.weak = 1;
            else if (tok1 == TOK_ASMDIR_hidden)
                sym->a.visibility = STV_HIDDEN;
            update_storage(sym);
            next();
        } while (tok == ',');
        break;
    case TOK_ASMDIR_string:
    case TOK_ASMDIR_ascii:
    case TOK_ASMDIR_asciz:
        {
            const char *p;
            int i, size, t;

            t = tok;
            next();
            for (;;) {
                if (tok != TOK_STR)
                    expect("string constant");
                p = tokc.str.data;
                size = tokc.str.size;
                if (t == TOK_ASMDIR_ascii && size > 0)
                    size--;
                for (i = 0; i < size; i++)
                    g(p[i]);
                next();
                if (tok == ',') {
                    next();
                } else if (tok != TOK_STR) {
                    break;
                }
            }
        }
        break;
    case TOK_ASMDIR_incbin:
        {
            char fname[1024], buf[1024];
            FILE *f;
            long skip = 0, count = -1, len;
            int i;

            next();
            if (tok != TOK_STR)
                expect("string constant");
            pstrcpy(fname, sizeof fname, tokc.str.data);
            next();
            if (tok == ',') {
                next();
                skip = asm_int_expr(s1);
                if (tok == ',') {
                    next();
                    count = asm_int_expr(s1);
                }
            }
            /* like GAS: as given, then in the -I directories */
            f = fopen(fname, "rb");
            for (i = 0; !f && !IS_ABSPATH(fname) && i < s1->nb_include_paths; i++) {
                pstrcpy(buf, sizeof buf, s1->include_paths[i]);
                pstrcat(buf, sizeof buf, "/");
                pstrcat(buf, sizeof buf, fname);
                f = fopen(buf, "rb");
            }
            if (!f)
                pecc_error("could not open '%s'", fname);
            if (fseek(f, 0, SEEK_END) || (len = ftell(f)) < 0)
                pecc_error("could not read '%s'", fname);
            if (skip < 0 || skip > len || count < -1 || (count >= 0 && skip + count > len))
                pecc_error(".incbin: '%s' has %ld bytes", fname, len);
            len = count >= 0 ? count : len - skip;
            if ((uint64_t)ind + len >= 1<<30)
                pecc_error("too much data");
            if (sec->sh_type != SHT_NOBITS) {
                sec->data_offset = ind;
                ptr = section_ptr_add(sec, len);
                if (fseek(f, skip, SEEK_SET) || fread(ptr, 1, len, f) != (size_t)len)
                    pecc_error("could not read '%s'", fname);
            }
            ind += len;
            fclose(f);
        }
        break;
    case TOK_ASMDIR_text:
    case TOK_ASMDIR_data:
    case TOK_ASMDIR_bss:
        {
            char sname[64];
            tok1 = tok;
            n = 0;
            next();
            if (tok != ';' && tok != TOK_LINEFEED) {
                n = asm_int_expr(s1); /* (the end of the line is read) */
            }
            if (n)
                sprintf(sname, "%s%d", get_tok_str(tok1, NULL), n);
            else
                sprintf(sname, "%s", get_tok_str(tok1, NULL));
            use_section(s1, sname);
        }
        break;
    case TOK_ASMDIR_file:
        {
            const char *p;
            parse_flags &= ~PARSE_FLAG_TOK_STR;
            next();
            if (tok == TOK_PPNUM)
                next();
            if (tok == TOK_PPSTR && tokc.str.data[0] == '"') {
                tokc.str.data[tokc.str.size - 2] = 0;
                p = tokc.str.data + 1;
            } else if (tok >= TOK_IDENT) {
                p = get_tok_str(tok, &tokc);
            } else {
                parse_flags |= PARSE_FLAG_TOK_STR;
                skip_to_eol(0);
                break;
            }
            peccpp_putfile(p);
            parse_flags |= PARSE_FLAG_TOK_STR; /* (the strings after it are strings) */
            next();
        }
        break;
    case TOK_ASMDIR_ident:
        {
            char ident[256];

            ident[0] = '\0';
            next();
            if (tok == TOK_STR)
                pstrcat(ident, sizeof(ident), tokc.str.data);
            else
                pstrcat(ident, sizeof(ident), get_tok_str(tok, &tokc));
            pecc_warning_c(warn_unsupported)("ignoring .ident %s", ident);
            next();
        }
        break;
    case TOK_ASMDIR_size:
        {
            Sym *sym;
            ElfSym *esym;

            next();
            if (tok < TOK_IDENT)
                expect("identifier");
            sym = asm_label_find(tok);
            if (!sym)
                pecc_error("label not found: %s", get_tok_str(tok, NULL));
            /* XXX .size name,label2-label1 */
            pecc_warning_c(warn_unsupported)("ignoring .size %s,*", get_tok_str(tok, NULL));
            next();
            skip(',');
            n = asm_int_expr(s1);
            esym = elfsym(sym);
            if (esym) {
                esym->st_size = n;
            }
        }
        break;
    case TOK_ASMDIR_type:
        {
            Sym *sym;
            const char *newtype;
            int st_type;

            next();
            if (tok < TOK_IDENT)
                expect("identifier");
            sym = get_asm_sym(tok, NULL);
            next();
            skip(',');
            if (tok == TOK_STR) {
                newtype = tokc.str.data;
            } else {
                if (tok == '@' || tok == '%')
                    next();
                newtype = get_tok_str(tok, NULL);
            }

            if (!strcmp(newtype, "function") || !strcmp(newtype, "STT_FUNC")) {
                if (IS_ASM_SYM(sym))
                    sym->type.t |= VT_ASM_FUNC;
                st_type = STT_FUNC;
            set_st_type:
                if (sym->c) {
                    ElfSym *esym = elfsym(sym);
                    esym->st_info = ELFW(ST_INFO)(ELFW(ST_BIND)(esym->st_info), st_type);
                }
            } else if (!strcmp(newtype, "object") || !strcmp(newtype, "STT_OBJECT")) {
                st_type = STT_OBJECT;
                goto set_st_type;
            } else
                pecc_warning_c(warn_unsupported)("change type of '%s' from 0x%x to '%s' ignored",
                    get_tok_str(sym->v, NULL), sym->type.t, newtype);

            next();
        }
        break;
    case TOK_ASMDIR_pushsection:
    case TOK_ASMDIR_section:
        {
            char sname[256];
            int old_nb_section = s1->nb_sections;
            int flags = SHF_ALLOC, type = 0;

            tok1 = tok;
            /* XXX: support more options */
            next();
            sname[0] = '\0';
            while (tok != ';' && tok != TOK_LINEFEED && tok != ',') {
                if (tok == TOK_STR)
                    pstrcat(sname, sizeof(sname), tokc.str.data);
                else
                    pstrcat(sname, sizeof(sname), get_tok_str(tok, NULL));
                next();
            }
            if (tok == ',') {
                const char *p;
                /* skip section options */
                next();
                if (tok != TOK_STR)
                    expect("string constant");
                flags = 0;
                for (p = tokc.str.data; *p; ++p) {
                    if (*p == 'a')
                        flags |= SHF_ALLOC;
                    if (*p == 'w')
                        flags |= SHF_WRITE;
                    if (*p == 'x')
                        flags |= SHF_EXECINSTR;
                }
                next();
                if (tok == ',') {
                    next();
                    if (tok == '@' || tok == '%')
                        next();
                    p = get_tok_str(tok, NULL);
                    if (!strcmp(p, "nobits"))
                        type = SHT_NOBITS;
                    else if (!strcmp(p, "note"))
                        type = SHT_NOTE;
                    else if (!strcmp(p, "progbits"))
                        type = SHT_PROGBITS;
                    else
                        type = asm_array_type(p);
                    next();
                }
            }
            s1->last_text_section = cur_text_section;
            if (tok1 == TOK_ASMDIR_section)
                use_section(s1, sname);
            else
                push_section(s1, sname);
            /* If we just allocated a new section reset its alignment to
               1.  new_section normally acts for GCC compatibility and
               sets alignment to PTR_SIZE.  The assembler behaves different. */
            if (old_nb_section != s1->nb_sections) {
                cur_text_section->sh_addralign = 1;
                /* Make .init and .fini sections executable by default.
                   GAS does so, too, and musl relies on it. */
                if (!strcmp(sname, ".init") || !strcmp(sname, ".fini"))
                    flags |= SHF_EXECINSTR;
                cur_text_section->sh_flags = flags;
                if (!type && sname[0] == '.')
                    type = asm_array_type(sname + 1); /* as gas: by its name */
                if (type)
                    cur_text_section->sh_type = type;
            }
        }
        break;
    case TOK_ASMDIR_previous:
        {
            Section *sec;
            next();
            if (!s1->last_text_section)
                pecc_error("no previous section referenced");
            sec = cur_text_section;
            use_section1(s1, s1->last_text_section);
            s1->last_text_section = sec;
        }
        break;
    case TOK_ASMDIR_popsection:
        next();
        pop_section(s1);
        break;
#if PTR_SIZE == 8
    /* added for compatibility with GAS */
    case TOK_ASMDIR_code64:
        next();
        break;
#endif
    /* TODO: Implement symvar support. FreeBSD >= 14 needs this */
    case TOK_ASMDIR_symver:
        next();
        next();
        skip(',');
        next();
        skip('@');
        next();
        break;
    case TOK_ASMDIR_reloc:
        {
            ExprValue e;
            const char *reloc_name;
            int reloc_type = -1;

            next();
            asm_expr(s1, &e);
            skip(',');
            reloc_name = get_tok_str(tok, NULL);
#if defined(PECC_TARGET_ARM64)
            if (!strcmp(reloc_name, "R_AARCH64_CALL26"))
                reloc_type = R_AARCH64_CALL26;
#endif
            if (reloc_type < 0)
                pecc_error("unimp: reloc '%s' unknown", reloc_name);
            next();
            skip(',');
            greloca(cur_text_section, get_asm_sym(tok, NULL), e.v, reloc_type, 0);
            next();
        }
        break;
    default:
        pecc_error("unknown assembler directive '%s'", get_tok_str(tok, NULL));
        break;
    }
}

/* assemble a file */
static int pecc_assemble_internal(PECCState *s1, int do_preprocess, int global)
{
    int opcode;
    int saved_parse_flags = parse_flags;

    parse_flags = PARSE_FLAG_ASM_FILE | PARSE_FLAG_TOK_STR;
    if (do_preprocess)
        parse_flags |= PARSE_FLAG_PREPROCESS;
    for (;;) {
        next();
        if (tok == TOK_EOF)
            break;
        pecc_debug_line(s1);
        parse_flags |= PARSE_FLAG_LINEFEED; /* XXX: suppress that hack */
    redo:
#if !defined(PECC_TARGET_ARM64)
        if (tok == '#') {
            /* horrible gas comment (a macro's: others next() skips) */
            while (tok != TOK_LINEFEED && tok != TOK_EOF)
                next();
        } else
#endif
#if defined(PECC_TARGET_X86_64)
        if (tok == '{') {
            asm_pseudo_prefix();
            goto redo;
        } else
#endif
        if (tok >= TOK_ASMDIR_FIRST && tok <= TOK_ASMDIR_LAST) {
            asm_parse_directive(s1, global);
        } else if (tok == TOK_PPNUM) {
            const char *p;
            int n;
            p = tokc.str.data;
            n = strtoul(p, (char **)&p, 10);
            if (*p != '\0')
                expect("':'");
            /* new local label */
            asm_new_label(s1, asm_get_local_label_name(s1, n), 1);
            next();
            skip(':');
            goto redo;
        } else if (tok >= TOK_IDENT) {
            /* instruction or label */
            opcode = tok;
            next();
            if (tok == ':') {
                /* new label */
                asm_new_label(s1, opcode, 0);
                next();
                goto redo;
            } else if (tok == '=') {
                set_symbol(s1, opcode);
                goto redo;
            } else {
                asm_opcode(s1, opcode);
            }
        }
        /* end of line */
        if (tok != ';' && tok != TOK_LINEFEED)
            expect("end of line");
        parse_flags &= ~PARSE_FLAG_LINEFEED; /* XXX: suppress that hack */
    }

    parse_flags = saved_parse_flags;
    return 0;
}

/* a whole text: a file, or an asm's string */
static int asm_text(PECCState *s1, int do_preprocess, int global)
{
    int ret;
#if defined(PECC_TARGET_X86_64)
    asm_text_begin();
#endif
    ret = pecc_assemble_internal(s1, do_preprocess, global);
#if defined(PECC_TARGET_X86_64)
    asm_short_fixups(); /* loop, jrcxz to labels defined later */
#endif
    return ret;
}

/* Assemble the current file */
ST_FUNC int pecc_assemble(PECCState *s1, int do_preprocess)
{
    int ret;
    pecc_debug_start(s1);
    /* default section is text */
    cur_text_section = text_section;
    ind = cur_text_section->data_offset;
    nocode_wanted = 0;
    ret = asm_text(s1, do_preprocess, 1);
    cur_text_section->data_offset = ind;
    pecc_debug_end(s1);
    return ret;
}

/********************************************************************/
/* GCC inline asm support */

/* assemble the string 'str' in the current C compilation unit without
   C preprocessing. */
static void pecc_assemble_inline(PECCState *s1, const char *str, int len, int global)
{
    const int *saved_macro_ptr = macro_ptr;
    int dotid = set_idnum('.', IS_ID);
#if !defined(PECC_TARGET_X86_64)
    int dolid = set_idnum('$', 0);
#endif

    pecc_open_bf(s1, ":asm:", len);
    memcpy(file->buffer, str, len);
    macro_ptr = NULL;
    asm_text(s1, 0, global);
    pecc_close();

#if !defined(PECC_TARGET_X86_64)
    set_idnum('$', dolid);
#endif
    set_idnum('.', dotid);
    macro_ptr = saved_macro_ptr;
}

/* find a constraint by its number or id (gcc 3 extended
   syntax). return -1 if not found. Return in *pp in char after the
   constraint */
ST_FUNC int find_constraint(ASMOperand *operands, int nb_operands,
                           const char *name, const char **pp)
{
    int index;
    TokenSym *ts;
    const char *p;

    if (isnum(*name)) {
        index = 0;
        while (isnum(*name)) {
            index = (index * 10) + (*name) - '0';
            name++;
        }
        if ((unsigned)index >= nb_operands)
            index = -1;
    } else if (*name == '[') {
        name++;
        p = strchr(name, ']');
        if (p) {
            ts = tok_alloc(name, p - name);
            for (index = 0; index < nb_operands; index++) {
                if (operands[index].id == ts->tok)
                    goto found;
            }
            index = -1;
        found:
            name = p + 1;
        } else {
            index = -1;
        }
    } else {
        index = -1;
    }
    if (pp)
        *pp = name;
    return index;
}

#if defined(PECC_TARGET_X86_64)
/* the next | or } of an asm's string that is no %| or %}, or its end */
static const char *asm_choice_end(const char *str)
{
    for (; *str && *str != '|' && *str != '}'; str++)
        if (*str == '%' && str[1])
            str++;
    return str;
}
#endif

static void subst_asm_operands(ASMOperand *operands, int nb_operands,
                               CString *out_str, const char *str)
{
    int c, index, modifier;
    ASMOperand *op;
    SValue sv;
#if defined(PECC_TARGET_X86_64)
    int choice = 0;
#endif

    for (;;) {
        c = *str++;
#if defined(PECC_TARGET_X86_64)
        /* {AT&T's|Intel's}: the first of them. Braces with no | in them stay
           ({evex}, which gcc wants written %{evex%}) */
        if (c == '{' && !choice && *asm_choice_end(str) == '|') {
            choice = 1;
            continue;
        } else if (c == '|' && choice) {
            do
                str = asm_choice_end(str);
            while (*str && *str++ == '|');
            choice = 0;
            continue;
        }
#endif
        if (c == '%') {
            if (*str == '%') {
                str++;
                goto add_char;
            }
#if defined(PECC_TARGET_X86_64)
            if (*str == '{' || *str == '}' || *str == '|') {
                /* gcc drops bare braces, which choose among dialects */
                c = *str++;
                goto add_char;
            }
#endif
            modifier = 0;
            if (*str == 'c' || *str == 'n' ||
                *str == 'b' || *str == 'w' || *str == 'h' || *str == 'k' ||
                *str == 'q' || *str == 'l' ||
#ifdef PECC_TARGET_ARM64
                *str == 'x' || *str == 's' || *str == 'd' || *str == 'Z' ||
#endif
                /* P in GCC would add "@PLT" to symbol refs in PIC mode,
                   and make literal operands not be decorated with '$'.  */
                *str == 'P')
                modifier = *str++;
            index = find_constraint(operands, nb_operands, str, &str);
            if (index < 0)
        error:
                pecc_error("invalid operand reference after %%");
            op = &operands[index];
            if (modifier == 'l') {
                cstr_cat(out_str, get_tok_str(op->is_label, NULL), -1);
            } else {
                if (op->vt == NULL)
                    goto error;
                sv = *op->vt;
                if (op->reg >= 0) {
                    sv.r = op->reg;
                    if (op->is_memory)
                      sv.r |= VT_LVAL;
                }
                subst_asm_operand(out_str, &sv, modifier);
            }
        } else {
        add_char:
            cstr_ccat(out_str, c);
            if (c == '\0')
                break;
        }
    }
}

static void parse_asm_operands(ASMOperand *operands, int *nb_operands_ptr,
                               int is_output)
{
    ASMOperand *op;
    int nb_operands;
    char* astr;

    if (tok != ':') {
        nb_operands = *nb_operands_ptr;
        for (;;) {
            if (nb_operands >= MAX_ASM_OPERANDS)
                pecc_error("too many asm operands");
            op = &operands[nb_operands++];
            op->id = 0;
            if (tok == '[') {
                next();
                if (tok < TOK_IDENT)
                    expect("identifier");
                op->id = tok;
                next();
                skip(']');
            }
            astr = parse_mult_str("string constant")->data;
            pstrcpy(op->constraint, sizeof op->constraint, astr);
            skip('(');
            gexpr();
            if (is_output) {
                if (!(vtop->type.t & VT_ARRAY))
                    test_lvalue();
            } else {
                /* we want to avoid LLOCAL case, except when the 'm'
                   constraint is used. Note that it may come from
                   register storage, so we need to convert (reg)
                   case */
                if ((vtop->r & VT_LVAL) &&
                    ((vtop->r & VT_VALMASK) == VT_LLOCAL ||
                     (vtop->r & VT_VALMASK) < VT_CONST) &&
                    !strchr(op->constraint, 'm') && !strchr(op->constraint, 'o')
#ifdef PECC_TARGET_ARM64
                    && !strchr(op->constraint, 'Q')
                    && !strstr(op->constraint, "Ump")
#endif
                    ) {
                    gv(RC_INT);
                }
            }
            op->vt = vtop;
            op->vdepth = vtop - vstack_first();
            skip(')');
            if (tok == ',') {
                next();
            } else {
                break;
            }
        }
        *nb_operands_ptr = nb_operands;
    }
}

/* parse the GCC asm() instruction */
ST_FUNC void asm_instr(void)
{
    ir_bad = 1; /* the IR takes no inline assembly (OPTI_IR) */
    CString astr, *astr1;

    ASMOperand operands[MAX_ASM_OPERANDS];
    int nb_outputs, nb_operands, i, must_subst, out_reg, nb_labels;
    uint8_t clobber_regs[NB_ASM_REGS];
    Section *sec;

    /* since we always generate the asm() instruction, we can ignore
       volatile */
    while (tok == TOK_VOLATILE1 || tok == TOK_VOLATILE2 || tok == TOK_VOLATILE3
           || tok == TOK_GOTO) {
        next();
    }

    astr1 = parse_asm_str();
    cstr_new_s(&astr);
    cstr_cat(&astr, astr1->data, astr1->size);

    nb_operands = 0;
    nb_outputs = 0;
    nb_labels = 0;
    must_subst = 0;
    memset(clobber_regs, 0, sizeof(clobber_regs));
    if (tok == ':') {
        next();
        must_subst = 1;
        /* output args */
        parse_asm_operands(operands, &nb_operands, 1);
        nb_outputs = nb_operands;
        if (tok == ':') {
            next();
            if (tok != ')') {
                /* input args */
                parse_asm_operands(operands, &nb_operands, 0);
                if (tok == ':') {
                    /* clobber list */
                    /* XXX: handle registers */
                    next();
                    for (;;) {
                        if (tok == ':')
                          break;
                        asm_clobber(clobber_regs, parse_mult_str("string constant")->data);
                        if (tok == ',') {
                            next();
                        } else {
                            break;
                        }
                    }
                }
                if (tok == ':') {
                    /* goto labels */
                    next();
#ifdef PECC_REGVARS
                    if (rv_state == RV_SCAN) {
                        /* OPTI_REGVARS' pass 1: none in this function;
                           the labels are read, nothing is made of them */
                        rv_no_regs();
                        for (;;) {
                            if (tok < TOK_UIDENT)
                                expect("label identifier");
                            next();
                            if (tok != ',')
                                break;
                            next();
                        }
                    } else
#endif
                    for (;;) {
                        Sym *csym;
                        int asmname;
                        if (nb_operands + nb_labels >= MAX_ASM_OPERANDS)
                          pecc_error("too many asm operands");
                        if (tok < TOK_UIDENT)
                          expect("label identifier");
                        memset(operands + nb_operands + nb_labels, 0,
                               sizeof(operands[0]));
                        operands[nb_operands + nb_labels++].id = tok;

                        csym = label_find(tok);
                        if (!csym) {
                            csym = label_push(&global_label_stack, tok,
                                              LABEL_FORWARD);
                        } else {
                            if (csym->r == LABEL_DECLARED)
                              csym->r = LABEL_FORWARD;
                        }
                        next();
                        asmname = asm_get_prefix_name(pecc_state, "LG.",
                                                      ++asmgoto_n);
                        if (!csym->c)
                          put_extern_sym2(csym, SHN_UNDEF, 0, 0, 1);
                        get_asm_sym(asmname, csym);
                        operands[nb_operands + nb_labels - 1].is_label = asmname;

                        if (tok != ',')
                          break;
                        next();
                    }
                }
            }
        }
    }
    skip(')');
    /* NOTE: we do not eat the ';' so that we can restore the current
       token after the assembler parsing */
    if (tok != ';')
        expect("';'");
    /* the operands' values where they are now: parsing one may have moved
       the stack */
    for (i = 0; i < nb_operands; i++)
        if (operands[i].vt)
            operands[i].vt = vstack_first() + operands[i].vdepth;

#ifdef PECC_REGVARS
    if (rv_state == RV_SCAN) {
        /* OPTI_REGVARS' pass 1: what the statement means for register
           variables (rv_asm_scan); it is not assembled (no code, no
           symbols of its labels) */
        rv_asm_scan(operands, nb_operands, nb_outputs, clobber_regs);
        cstr_free_s(&astr);
        next();
        for (i=0;i<nb_operands;i++)
            vpop();
        return;
    }
#endif

    /* save all values in the memory */
    save_regs(0);

    /* compute constraints */
    asm_compute_constraints(operands, nb_operands, nb_outputs,
                            clobber_regs, &out_reg);

    /* substitute the operands in the asm string. No substitution is
       done if no operands (GCC behaviour) */
#ifdef ASM_DEBUG
    printf("asm: \"%s\"\n", (char *)astr.data);
#endif
    if (must_subst) {
        cstr_reset(astr1);
        cstr_cat(astr1, astr.data, astr.size);
        cstr_reset(&astr);
        subst_asm_operands(operands, nb_operands + nb_labels, &astr, astr1->data);
    }

#ifdef ASM_DEBUG
    printf("subst_asm: \"%s\"\n", (char *)astr.data);
#endif

    /* generate loads */
    asm_gen_code(operands, nb_operands, nb_outputs, 0,
                 clobber_regs, out_reg);

    /* We don't allow switching section within inline asm to
       bleed out to surrounding code.  */
    sec = cur_text_section;
    /* assemble the string with pecc internal assembler */
    pecc_assemble_inline(pecc_state, astr.data, astr.size - 1, 0);
    cstr_free_s(&astr);
    if (sec != cur_text_section) {
        pecc_warning("inline asm tries to change current section");
        use_section1(pecc_state, sec);
    }

    /* restore the current C token */
    next();

    /* store the output values if needed */
    asm_gen_code(operands, nb_operands, nb_outputs, 1,
                 clobber_regs, out_reg);

    /* free everything */
    for (i=0;i<nb_operands;i++) {
        vpop();
    }

}

ST_FUNC void asm_global_instr(void)
{
    CString *astr;
    int saved_nocode_wanted = nocode_wanted;

    /* Global asm blocks are always emitted.  */
    nocode_wanted = 0;
    next();
    astr = parse_asm_str();
    skip(')');
    /* NOTE: we do not eat the ';' so that we can restore the current
       token after the assembler parsing */
    if (tok != ';')
        expect("';'");

#ifdef ASM_DEBUG
    printf("asm_global: \"%s\"\n", (char *)astr->data);
#endif
    cur_text_section = text_section;
    ind = cur_text_section->data_offset;

    /* assemble the string with pecc internal assembler */
    pecc_assemble_inline(pecc_state, astr->data, astr->size - 1, 1);

    cur_text_section->data_offset = ind;

    /* restore the current C token */
    next();

    nocode_wanted = saved_nocode_wanted;
}

/********************************************************/
#else
ST_FUNC int pecc_assemble(PECCState *s1, int do_preprocess)
{
    pecc_error("asm not supported");
}

ST_FUNC void asm_instr(void)
{
    pecc_error("inline asm() not supported");
}

ST_FUNC void asm_global_instr(void)
{
    pecc_error("inline asm() not supported");
}
#endif /* CONFIG_PECC_ASM */
