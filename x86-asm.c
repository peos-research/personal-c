/* x86 (x86_64) specific functions for PECC assembler */
#define USING_GLOBALS
#include "pecc.h"

#define MAX_OPERANDS 3

#define TOK_ASM_first TOK_ASM_clc
#define TOK_ASM_last TOK_ASM_emms
#define TOK_ASM_alllast TOK_ASM_lretq

#define OPC_B          0x01  /* only used with OPC_WL */
#define OPC_WL         0x02  /* accepts w, l or no suffix */
#define OPC_BWL        (OPC_B | OPC_WL) /* accepts b, w, l or no suffix */
#define OPC_REG        0x04 /* register is added to opcode */
#define OPC_MODRM      0x08 /* modrm encoding */

#define OPCT_MASK      0x70
#define OPC_FWAIT      0x10 /* add fwait opcode */
#define OPC_SHIFT      0x20 /* shift opcodes */
#define OPC_ARITH      0x30 /* arithmetic opcodes */
#define OPC_FARITH     0x40 /* FPU arithmetic opcodes */
#define OPC_TEST       0x50 /* test opcodes */
#define OPC_0F01       0x60 /* 0x0f01XX (group 7, XX is 2nd opcode,
                               no operands and unstructured mod/rm) */
#define OPCT_IS(v,i) (((v) & OPCT_MASK) == (i))

#define OPC_0F        0x100 /* Is secondary map (0x0f prefix) */
#define OPC_48        0x200 /* Always has REX prefix */
#define OPC_0F38      0x400 /* with OPC_0F: three-byte map 0x0f 0x38 */
#define OPC_0F3A      0x800 /* with OPC_0F: three-byte map 0x0f 0x3a */
# define OPC_WLQ     0x1000  /* accepts w, l, q or no suffix */
# define OPC_BWLQ    (OPC_B | OPC_WLQ) /* accepts b, w, l, q or no suffix */
# define OPC_WLX     OPC_WLQ
# define OPC_BWLX    OPC_BWLQ

#define OPC_GROUP_SHIFT 13

/* in order to compress the operand type, we use specific operands and
   we or only with EA  */
enum {
    OPT_REG8=0, /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_REG16,  /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_REG32,  /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_REG64,  /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_MMX,    /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_SSE,    /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_CR,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_TR,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_DB,     /* warning: value is hardcoded from TOK_ASM_xxx */
    OPT_SEG,
    OPT_ST,
    OPT_REG8_LOW, /* %spl,%bpl,%sil,%dil, encoded like ah,ch,dh,bh, but
                     with REX prefix, not used in insn templates */
    OPT_IM8,
    OPT_IM8S,
    OPT_IM16,
    OPT_IM32,
    OPT_IM64,
    OPT_EAX,    /* %al, %ax, %eax or %rax register */
    OPT_ST0,    /* %st(0) register */
    OPT_CL,     /* %cl register */
    OPT_DX,     /* %dx register */
    OPT_ADDR,   /* OP_EA with only offset */
    OPT_INDIR,  /* *(expr) */
    /* composite types */
    OPT_COMPOSITE_FIRST,
    OPT_IM,     /* IM8 | IM16 | IM32 */
    OPT_REG,    /* REG8 | REG16 | REG32 | REG64 */
    OPT_REGW,   /* REG16 | REG32 | REG64 */
    OPT_IMW,    /* IM16 | IM32 */
    OPT_MMXSSE, /* MMX | SSE */
    OPT_DISP,   /* Like OPT_ADDR, but emitted as displacement (for jumps) */
    OPT_DISP8,  /* Like OPT_ADDR, but only 8bit (short jumps) */
    /* can be ored with any OPT_xxx */
    OPT_EA = 0x80
};

#define OP_REG8   (1 << OPT_REG8)
#define OP_REG16  (1 << OPT_REG16)
#define OP_REG32  (1 << OPT_REG32)
#define OP_MMX    (1 << OPT_MMX)
#define OP_SSE    (1 << OPT_SSE)
#define OP_CR     (1 << OPT_CR)
#define OP_TR     (1 << OPT_TR)
#define OP_DB     (1 << OPT_DB)
#define OP_SEG    (1 << OPT_SEG)
#define OP_ST     (1 << OPT_ST)
#define OP_IM8    (1 << OPT_IM8)
#define OP_IM8S   (1 << OPT_IM8S)
#define OP_IM16   (1 << OPT_IM16)
#define OP_IM32   (1 << OPT_IM32)
#define OP_EAX    (1 << OPT_EAX)
#define OP_ST0    (1 << OPT_ST0)
#define OP_CL     (1 << OPT_CL)
#define OP_DX     (1 << OPT_DX)
#define OP_ADDR   (1 << OPT_ADDR)
#define OP_INDIR  (1 << OPT_INDIR)
# define OP_REG64 (1 << OPT_REG64)
# define OP_REG8_LOW (1 << OPT_REG8_LOW)
# define OP_IM64  (1 << OPT_IM64)
# define OP_EA32  (OP_EA << 1)

#define OP_EA     0x40000000u
#define OP_REG    (OP_REG8 | OP_REG16 | OP_REG32 | OP_REG64)

/* pecc, phase XS (x86-vec.c): bits no instruction table entry
   names, so legacy instructions never match these operands; %xmm8-31
   are OP_SSE with reg 8-31 */
# define OP_YMM   (1u << 23) /* %ymm0-31 */
# define OP_ZMM   (1u << 24) /* %zmm0-31 */
# define OP_KREG  (1u << 25) /* %k0-7 */
/* a memory operand whose index (reg2) is a vector register (VSIB) */
# define OP_VSIBX (1u << 26)
# define OP_VSIBY (1u << 27)
# define OP_VSIBZ (1u << 28)
# define OP_VSIB  (OP_VSIBX | OP_VSIBY | OP_VSIBZ)

# define TREG_XAX   TREG_RAX
# define TREG_XCX   TREG_RCX
# define TREG_XDX   TREG_RDX
# define TOK_ASM_xax TOK_ASM_rax

typedef struct ASMInstr {
    uint16_t sym;
    uint16_t opcode;
    uint16_t instr_type;
    uint8_t nb_ops;
    uint8_t op_type[MAX_OPERANDS]; /* see OP_xxx */
} ASMInstr;

typedef struct Operand {
    uint32_t type;
    int8_t  reg; /* register, -1 if none */
    int8_t  reg2; /* second register, -1 if none */
    uint8_t shift;
    ExprValue e;
} Operand;

static const uint8_t reg_to_size[9] = {
/*
    [OP_REG8] = 0,
    [OP_REG16] = 1,
    [OP_REG32] = 2,
#ifdef PECC_TARGET_X86_64
    [OP_REG64] = 3,
#endif
*/
    0, 0, 1, 0, 2, 0, 0, 0, 3
};

#define NB_TEST_OPCODES 30

static const uint8_t test_bits[NB_TEST_OPCODES] = {
 0x00, /* o */
 0x01, /* no */
 0x02, /* b */
 0x02, /* c */
 0x02, /* nae */
 0x03, /* nb */
 0x03, /* nc */
 0x03, /* ae */
 0x04, /* e */
 0x04, /* z */
 0x05, /* ne */
 0x05, /* nz */
 0x06, /* be */
 0x06, /* na */
 0x07, /* nbe */
 0x07, /* a */
 0x08, /* s */
 0x09, /* ns */
 0x0a, /* p */
 0x0a, /* pe */
 0x0b, /* np */
 0x0b, /* po */
 0x0c, /* l */
 0x0c, /* nge */
 0x0d, /* nl */
 0x0d, /* ge */
 0x0e, /* le */
 0x0e, /* ng */
 0x0f, /* nle */
 0x0f, /* g */
};

static const uint8_t segment_prefixes[] = {
 0x26, /* es */
 0x2e, /* cs */
 0x36, /* ss */
 0x3e, /* ds */
 0x64, /* fs */
 0x65  /* gs */
};

static const ASMInstr asm_instrs[] = {
#define ALT(x) x
/* This removes a 0x0f in the second byte */
#define O(o) ((uint64_t) ((((o) & 0xff00) == 0x0f00) ? ((((o) >> 8) & ~0xff) | ((o) & 0xff)) : (o)))
/* This constructs instr_type from opcode, type and group.  */
#define T(o,i,g) ((i) | ((g) << OPC_GROUP_SHIFT) | ((((o) & 0xff00) == 0x0f00) ? OPC_0F : 0))
#define DEF_ASM_OP0(name, opcode)
#define DEF_ASM_OP0L(name, opcode, group, instr_type) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 0, { 0 } },
#define DEF_ASM_OP1(name, opcode, group, instr_type, op0) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 1, { op0 }},
#define DEF_ASM_OP2(name, opcode, group, instr_type, op0, op1) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 2, { op0, op1 }},
#define DEF_ASM_OP3(name, opcode, group, instr_type, op0, op1, op2) { TOK_ASM_ ## name, O(opcode), T(opcode, instr_type, group), 3, { op0, op1, op2 }},
# include "x86_64-asm.h"
    /* last operation */
    { 0, },
};

static const uint16_t op0_codes[] = {
#define ALT(x)
#define DEF_ASM_OP0(x, opcode) opcode,
#define DEF_ASM_OP0L(name, opcode, group, instr_type)
#define DEF_ASM_OP1(name, opcode, group, instr_type, op0)
#define DEF_ASM_OP2(name, opcode, group, instr_type, op0, op1)
#define DEF_ASM_OP3(name, opcode, group, instr_type, op0, op1, op2)
# include "x86_64-asm.h"
};

static inline int get_reg_shift(PECCState *s1)
{
    int shift, v;
    v = asm_int_expr(s1);
    switch (v) {
    case 1:
        shift = 0;
        break;
    case 2:
        shift = 1;
        break;
    case 4:
        shift = 2;
        break;
    case 8:
        shift = 3;
        break;
    default:
        expect("1, 2, 4 or 8 constant");
        shift = 0;
        break;
    }
    return shift;
}

static int asm_parse_numeric_reg(int t, unsigned int *type)
{
    int reg = -1;
    if (t >= TOK_IDENT && t < tok_ident) {
        const char *s = table_ident[t - TOK_IDENT]->str;
        char c;
        *type = OP_REG64;
        if (*s == 'c') {
            s++;
            *type = OP_CR;
        }
        if (*s++ != 'r')
          return -1;
        /* Don't allow leading '0'.  */
        if ((c = *s++) >= '1' && c <= '9')
          reg = c - '0';
        else
          return -1;
        if ((c = *s) >= '0' && c <= '5')
          s++, reg = reg * 10 + c - '0';
        if (reg > 15)
          return -1;
        if ((c = *s) == 0)
          ;
        else if (*type != OP_REG64)
          return -1;
        else if (c == 'b' && !s[1])
          *type = OP_REG8;
        else if (c == 'w' && !s[1])
          *type = OP_REG16;
        else if (c == 'd' && !s[1])
          *type = OP_REG32;
        else
          return -1;
    }
    return reg;
}

/* pecc, phase XS: %xmm8-31 (%xmm0-7 are tokens), %ymm0-31,
   %zmm0-31, %k0-7 */
static int asm_parse_vec_reg(int t, unsigned int *type)
{
    const char *s;
    int reg = 0, n = 0;

    if (t < TOK_IDENT || t >= tok_ident)
        return -1;
    s = table_ident[t - TOK_IDENT]->str;
    if (s[0] == 'k') {
        *type = OP_KREG;
        s++;
    } else {
        if (s[1] != 'm' || s[2] != 'm')
            return -1;
        if (s[0] == 'x')
            *type = OP_SSE;
        else if (s[0] == 'y')
            *type = OP_YMM, vec_ymm = 1; /* (an asm statement's: vzeroupper after) */
        else if (s[0] == 'z')
            *type = OP_ZMM, vec_ymm = 1;
        else
            return -1;
        s += 3;
    }
    if (*s < '0' || *s > '9' || (*s == '0' && s[1]))
        return -1;
    for (; *s >= '0' && *s <= '9' && n < 3; s++, n++)
        reg = reg * 10 + *s - '0';
    if (*s || reg > (*type == OP_KREG ? 7 : 31))
        return -1;
    return reg;
}

static int asm_parse_reg(unsigned int *type)
{
    int reg = 0;
    *type = 0;
    if (tok != '%')
        goto error_32;
    next();
    if (tok >= TOK_ASM_eax && tok <= TOK_ASM_edi) {
        reg = tok - TOK_ASM_eax;
        *type = OP_REG32;
    } else if (tok >= TOK_ASM_rax && tok <= TOK_ASM_rdi) {
        reg = tok - TOK_ASM_rax;
        *type = OP_REG64;
    } else if (tok == TOK_ASM_rip) {
        reg = -2; /* Probably should use different escape code. */
        *type = OP_REG64;
    } else if ((reg = asm_parse_numeric_reg(tok, type)) >= 0
               && (*type == OP_REG32 || *type == OP_REG64)) {
        ;
    } else {
    error_32:
        expect("register");
    }
    next();
    return reg;
}

static void parse_operand(PECCState *s1, Operand *op)
{
    ExprValue e;
    int reg, indir;
    const char *p;

    indir = 0;
    if (tok == '*') {
        next();
        indir = OP_INDIR;
    }

    if (tok == '%') {
        next();
        if (tok >= TOK_ASM_al && tok <= TOK_ASM_db7) {
            reg = tok - TOK_ASM_al;
            op->type = 1 << (reg >> 3); /* WARNING: do not change constant order */
            op->reg = reg & 7;
            if ((op->type & OP_REG) && op->reg == TREG_XAX)
                op->type |= OP_EAX;
            else if (op->type == OP_REG8 && op->reg == TREG_XCX)
                op->type |= OP_CL;
            else if (op->type == OP_REG16 && op->reg == TREG_XDX)
                op->type |= OP_DX;
        } else if (tok >= TOK_ASM_dr0 && tok <= TOK_ASM_dr7) {
            op->type = OP_DB;
            op->reg = tok - TOK_ASM_dr0;
        } else if (tok >= TOK_ASM_es && tok <= TOK_ASM_gs) {
            op->type = OP_SEG;
            op->reg = tok - TOK_ASM_es;
        } else if (tok == TOK_ASM_st) {
            op->type = OP_ST;
            op->reg = 0;
            next();
            if (tok == '(') {
                next();
                if (tok != TOK_PPNUM)
                    goto reg_error;
                p = tokc.str.data;
                reg = p[0] - '0';
                if ((unsigned)reg >= 8 || p[1] != '\0')
                    goto reg_error;
                op->reg = reg;
                next();
                skip(')');
            }
            if (op->reg == 0)
                op->type |= OP_ST0;
            goto no_skip;
        } else if (tok >= TOK_ASM_spl && tok <= TOK_ASM_dil) {
            op->type = OP_REG8 | OP_REG8_LOW;
            op->reg = 4 + tok - TOK_ASM_spl;
        } else if ((op->reg = asm_parse_numeric_reg(tok, &op->type)) >= 0) {
            ;
        } else if ((op->reg = asm_parse_vec_reg(tok, &op->type)) >= 0) {
            ;
        } else {
        reg_error:
            pecc_error("unknown register %%%s", get_tok_str(tok, &tokc));
        }
        next();
    no_skip: ;
    } else if (tok == '$') {
        /* constant value */
        next();
        asm_expr(s1, &e);
        op->type = OP_IM32;
        op->e = e;
        if (!op->e.sym) {
            if (op->e.v == (uint8_t)op->e.v)
                op->type |= OP_IM8;
            if (op->e.v == (int8_t)op->e.v)
                op->type |= OP_IM8S;
            if (op->e.v == (uint16_t)op->e.v)
                op->type |= OP_IM16;
            if (op->e.v != (int32_t)op->e.v && op->e.v != (uint32_t)op->e.v)
                op->type = OP_IM64;
        }
    } else {
        /* address(reg,reg2,shift) with all variants */
        op->type = OP_EA;
        op->reg = -1;
        op->reg2 = -1;
        op->shift = 0;
        if (tok != '(') {
            asm_expr(s1, &e);
            op->e = e;
        } else {
            next();
            /* pecc: also (,%index,scale), as gas */
            if (tok == '%' || tok == ',') {
                unget_tok('(');
                op->e.v = 0;
                op->e.sym = NULL;
            } else {
                /* bracketed offset expression */
                asm_expr(s1, &e);
                if (tok != ')')
                    expect(")");
                next();
                op->e.v = e.v;
                op->e.sym = e.sym;
            }
            op->e.pcrel = 0;
        }
        if (tok == '(') {
            unsigned int type = 0;
            next();
            if (tok != ',') {
                op->reg = asm_parse_reg(&type);
            }
            if (tok == ',') {
                next();
                if (tok != ',') {
                    /* pecc, phase XS: a vector index (VSIB) */
                    unsigned int vtype = 0;
                    int vreg = -1;
                    if (tok == '%') {
                        next();
                        if (tok >= TOK_ASM_xmm0 && tok <= TOK_ASM_xmm7)
                            vreg = tok - TOK_ASM_xmm0, vtype = OP_SSE;
                        else if ((vreg = asm_parse_vec_reg(tok, &vtype)) >= 0
                                 && vtype == OP_KREG)
                            vreg = -1;
                        if (vreg >= 0)
                            next();
                        else
                            unget_tok('%');
                    }
                    if (vreg >= 0) {
                        op->reg2 = vreg;
                        op->type |= vtype == OP_SSE ? OP_VSIBX
                            : vtype == OP_YMM ? OP_VSIBY : OP_VSIBZ;
                    } else
                    op->reg2 = asm_parse_reg(&type);
                }
                if (tok == ',') {
                    next();
                    op->shift = get_reg_shift(s1);
                }
            }
            if (type & OP_REG32)
                op->type |= OP_EA32;
            skip(')');
        }
        if (op->reg == -1 && op->reg2 == -1)
            op->type |= OP_ADDR;
    }
    op->type |= indir;
}

/* XXX: unify with C code output ? */
ST_FUNC void gen_expr32(ExprValue *pe)
{
    if (pe->pcrel)
        /* If PC-relative, always set VT_SYM, even without symbol,
           so as to force a relocation to be emitted.  */
        gen_addrpc32(VT_SYM, pe->sym, pe->v + (ind + 4));
    else
        gen_addr32(pe->sym ? VT_SYM : 0, pe->sym, pe->v);
}

/* XXX: unify with C code output ? */
static void gen_disp32(ExprValue *pe)
{
    Sym *sym = pe->sym;
    ElfSym *esym = elfsym(sym);
    if (esym && esym->st_shndx == cur_text_section->sh_num) {
        /* same section: we can output an absolute value. Note
           that the PECC compiler behaves differently here because
           it always outputs a relocation to ease (future) code
           elimination in the linker */
        gen_le32(pe->v + esym->st_value - ind - 4);
    } else {
        greloca(cur_text_section, sym, ind, R_X86_64_PLT32, pe->v - 4);
        gen_le32(0);
    }
}

/* generate the modrm operand */
static inline int asm_modrm(int reg, Operand *op)
{
    int mod, reg1, reg2, sib_reg1;

    if (op->type & (OP_REG | OP_MMX | OP_SSE)) {
        g(0xc0 + (reg << 3) + op->reg);
    } else if (op->reg == -1 && op->reg2 == -1) {
        /* displacement only */
        g(0x04 + (reg << 3));
        g(0x25);
        gen_expr32(&op->e);
    } else if (op->reg == -2) {
        ExprValue *pe = &op->e;
        g(0x05 + (reg << 3));
        /* pecc: N(%rip) is the displacement N, as in gas (it was
           N - 4); sym(%rip) is relative to the instruction's end, which
           immediates after the displacement move (asm_pcrel_end) */
        if (!pe->sym) {
            gen_le32(pe->v);
            return 0;
        }
        gen_addrpc32(VT_SYM, pe->sym, pe->v);
        return ind;
    } else {
        sib_reg1 = op->reg;
        /* fist compute displacement encoding */
        if (sib_reg1 == -1) {
            sib_reg1 = 5;
            mod = 0x00;
        } else if (op->e.v == 0 && !op->e.sym && op->reg != 5) {
            mod = 0x00;
        } else if (op->e.v == (int8_t)op->e.v && !op->e.sym) {
            mod = 0x40;
        } else {
            mod = 0x80;
        }
        /* compute if sib byte needed */
        reg1 = op->reg;
        if (op->reg2 != -1)
            reg1 = 4;
        g(mod + (reg << 3) + reg1);
        if (reg1 == 4) {
            /* add sib byte */
            reg2 = op->reg2;
            if (reg2 == -1)
                reg2 = 4; /* indicate no index */
            g((op->shift << 6) + (reg2 << 3) + sib_reg1);
        }
        /* add offset */
        if (mod == 0x40) {
            g(op->e.v);
        } else if (mod == 0x80 || op->reg == -1) {
            gen_expr32(&op->e);
        }
    }
    return 0;
}

/* pecc: the immediates after a sym(%rip) displacement (which
   ended at pc) move the instruction's end, from which the CPU counts:
   into the relocation's addend, as gas does (it went into the section's
   bytes, which only pecc's own linker adds; other linkers read the addend) */
static void asm_pcrel_end(int pc)
{
    Section *sr = cur_text_section->reloc;
    ElfW_Rel *rel;

    if (pc == ind)
        return;
    for (rel = (ElfW_Rel *)(sr->data + sr->data_offset) - 1;
         (unsigned char *)rel >= sr->data; rel--) {
        if (rel->r_offset == pc - 4) {
            rel->r_addend -= ind - pc;
            return;
        }
    }
    pecc_internal_error("pc-relative relocation not found");
}

#define REX_W 0x48
#define REX_R 0x44
#define REX_X 0x42
#define REX_B 0x41

static void asm_rex(int width64, Operand *ops, int nb_ops, int *op_type,
                    int regi, int rmi)
{
  unsigned char rex = width64 ? 0x48 : 0;
  int saw_high_8bit = 0;
  int i;
  if (rmi == -1) {
      /* No mod/rm byte, but we might have a register op nevertheless
         (we will add it to the opcode later).  */
      for (i = 0; i < nb_ops; i++) {
          if (op_type[i] & (OP_REG | OP_ST)) {
              if (ops[i].reg >= 8) {
                  rex |= REX_B;
                  ops[i].reg -= 8;
              } else if (ops[i].type & OP_REG8_LOW)
                  rex |= 0x40;
              else if (ops[i].type & OP_REG8 && ops[i].reg >= 4)
                  /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
                  saw_high_8bit = ops[i].reg;
              break;
          }
      }
  } else {
      if (regi != -1) {
          if (ops[regi].reg >= 8) {
              rex |= REX_R;
              ops[regi].reg -= 8;
          } else if (ops[regi].type & OP_REG8_LOW)
              rex |= 0x40;
          else if (ops[regi].type & OP_REG8 && ops[regi].reg >= 4)
              /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
              saw_high_8bit = ops[regi].reg;
      }
      if (ops[rmi].type & (OP_REG | OP_MMX | OP_SSE | OP_CR | OP_EA)) {
          if (ops[rmi].reg >= 8) {
              rex |= REX_B;
              ops[rmi].reg -= 8;
          } else if (ops[rmi].type & OP_REG8_LOW)
              rex |= 0x40;
          else if (ops[rmi].type & OP_REG8 && ops[rmi].reg >= 4)
              /* An 8 bit reg >= 4 without REG8 is ah/ch/dh/bh */
              saw_high_8bit = ops[rmi].reg;
      }
      if (ops[rmi].type & OP_EA && ops[rmi].reg2 >= 8) {
          rex |= REX_X;
          ops[rmi].reg2 -= 8;
      }
  }
  if (rex) {
      if (saw_high_8bit)
          pecc_error("can't encode register %%%ch when REX prefix is required",
                    "acdb"[saw_high_8bit-4]);
      g(rex);
  }
}

/* rep, repe, repne and lock are instructions of their own (rep; stosb):
   their bytes, just emitted, are taken back by the next instruction and
   put where gas has them, after a segment, 67 and 66 prefix */
static Section *asm_pfx_sec;
static int asm_pfx_end = -1, asm_pfx_n;
static uint8_t asm_pfx[4], asm_pfx_held;

static void asm_pfx_take(void)
{
    asm_pfx_held = 0;
    if (asm_pfx_sec == cur_text_section && asm_pfx_end == ind && asm_pfx_n) {
        ind -= asm_pfx_n;
        memcpy(asm_pfx, cur_text_section->data + ind, asm_pfx_n);
        asm_pfx_held = asm_pfx_n;
    }
    asm_pfx_n = 0;
    asm_pfx_end = -1;
}

static void asm_pfx_put(void)
{
    int i;

    for (i = 0; i < asm_pfx_held; i++)
        g(asm_pfx[i]);
    asm_pfx_held = 0;
}

/* pecc, phase XS: asm_vec_opcode(), the VEX and EVEX instructions,
   and asm_leg_opcode(), legacy SSE and MMX */
# include "x86-vec.c"

/* short jumps (loop, jrcxz) to labels not yet defined: their byte is
   written when the assembly ends (asm_short_fixups) */
typedef struct ShortFixup {
    Section *sec;
    int at;
    Sym *sym;
    int addend;
} ShortFixup;
static ShortFixup *asm_short;
static int asm_short_n, asm_short_max;

static void asm_short_add(ExprValue *pe)
{
    ShortFixup *f;

    if (asm_short_n == asm_short_max) {
        asm_short_max = asm_short_max ? asm_short_max * 2 : 16;
        asm_short = pecc_realloc(asm_short, asm_short_max * sizeof *asm_short);
    }
    f = &asm_short[asm_short_n++];
    f->sec = cur_text_section;
    f->at = ind;
    f->sym = pe->sym;
    f->addend = pe->v;
    g(0);
}

/* a new text: nothing is left of one before, which an error ended */
ST_FUNC void asm_text_begin(void)
{
    asm_short_n = 0;
    asm_pfx_n = asm_pfx_held = 0;
    asm_pfx_end = -1;
}

ST_FUNC void asm_short_fixups(void)
{
    ShortFixup *f;
    ElfSym *esym;
    int i, d;

    for (i = 0; i < asm_short_n; i++) {
        f = &asm_short[i];
        esym = elfsym(f->sym);
        if (!esym || esym->st_shndx != f->sec->sh_num)
            pecc_error("short jump to '%s', not a label of this section",
                       get_tok_str(f->sym->v, NULL));
        d = (int)esym->st_value + f->addend - (f->at + 1);
        if (d != (int8_t)d)
            pecc_error("short jump to '%s' out of range",
                       get_tok_str(f->sym->v, NULL));
        f->sec->data[f->at] = (uint8_t)d;
    }
    asm_short_n = 0;
}

/* movabs: a 64-bit immediate into a register, or %al..%rax from and to a
   64-bit address. Returns 1 if done */
static int asm_movabs(VecOps *vo, const char *name)
{
    Operand *a = &vo->op[0], *b = &vo->op[1];
    int s, rex;

    if (strncmp(name, "movabs", 6) || (name[6] && (!strchr("bwlq", name[6]) || name[7])))
        return 0;
    if (vo->nb != 2)
        pecc_error("incorrect number of operands");
    s = name[6] == 'b' ? 0 : name[6] == 'w' ? 1 : name[6] == 'l' ? 2 : name[6] == 'q' ? 3 : -1;
    asm_pfx_put();
    if ((a->type & (OP_IM8 | OP_IM16 | OP_IM32 | OP_IM64)) && (b->type & OP_REG64)
        && (s < 0 || s == 3)) {
        rex = 0x48 | (b->reg >= 8);
        g(rex);
        g(0xb8 + (b->reg & 7));
        gen_expr64(&a->e);
        return 1;
    }
    if ((a->type & OP_ADDR) && !(a->type & OP_INDIR) && (b->type & OP_EAX)) {
        if (s < 0)
            s = reg_to_size[b->type & OP_REG];
    } else if ((b->type & OP_ADDR) && (a->type & OP_EAX)) {
        if (s < 0)
            s = reg_to_size[a->type & OP_REG];
    } else {
        pecc_error("bad operand with opcode '%s'", name);
    }
    if (vo->seg)
        g(vo->seg);
    if (s == 1)
        g(0x66);
    if (s == 3)
        g(0x48);
    g(((b->type & OP_ADDR) ? 0xa2 : 0xa0) + (s != 0));
    gen_expr64((b->type & OP_ADDR) ? &b->e : &a->e);
    return 1;
}

ST_FUNC void asm_opcode(PECCState *s1, int opcode)
{
    const ASMInstr *pa;
    int i, modrm_index, modreg_index, reg, v, op1, seg_prefix, pc, p;
    int nb_ops, s;
    Operand ops[MAX_OPERANDS], *pop;
    VecOps vo;
    int leg;
    int short_fix = 0;
    int pfx_inline;
    int op_type[3]; /* decoded op type */
    int alltypes;   /* OR of all operand types */
    int autosize;
    int p66;
    int rex64;

    /* force synthetic ';' after prefix instruction, so we can handle */
    /* one-line things like "rep stosb" instead of only "rep\nstosb" */
    pfx_inline = 0;
    if (opcode == TOK_ASM_wait || (opcode >= TOK_ASM_lock && opcode <= TOK_ASM_repnz)) {
        /* rep movsw: the prefix goes where gas has it (rep alone on a
           line, or before a ';', is an instruction of its own) */
        pfx_inline = tok != ';' && tok != TOK_LINEFEED;
        unget_tok(';');
    }
    asm_pfx_take();
    vec_parse(s1, &vo);
    /* pecc, phase XS: VEX and EVEX instructions (x86-vec.c) */
    if (asm_vec_opcode(s1, opcode, &vo))
        return;
    /* legacy SSE, MMX, crc32 and movbe (x86-vec.c) */
    leg = asm_leg_opcode(s1, opcode, &vo);
    if (leg > 0)
        return;
    if (asm_movabs(&vo, get_tok_str(opcode, NULL)))
        return;

    /* the operands for the table below */
    nb_ops = vo.nb;
    seg_prefix = vo.seg;
    if (nb_ops > MAX_OPERANDS || vo.mask || vo.zero || vo.er)
        pecc_error("incorrect number of operands");
    if (vo.enc)
        pecc_error("no VEX or EVEX encoding of '%s'", get_tok_str(opcode, NULL));
    for (i = 0; i < nb_ops; i++) {
        pop = &vo.op[i];
        if (vo.bcst[i])
            pecc_error("{1toN} needs an EVEX instruction");
        /* pecc, phase XS: SSE encodings reach %xmm0-15 only */
        if ((pop->type & (OP_YMM | OP_ZMM | OP_KREG | OP_VSIB))
            || ((pop->type & OP_SSE) && pop->reg >= 16))
            pecc_error("register needs a VEX or EVEX instruction with '%s'",
                      get_tok_str(opcode, NULL));
        ops[i] = *pop;
    }
    alltypes = 0;

    /* pecc: Intel's movzx and movsx, the sizes from the registers */
    if ((opcode == TOK_ASM_movzx || opcode == TOK_ASM_movsx) && nb_ops == 2
        && (ops[0].type & OP_REG) && (ops[1].type & OP_REG)) {
        static const char *const ext[2][3] = {
            { "movzbw", "movzbl", "movzbq" }, { "movsbw", "movsbl", "movsbq" } };
        int sx = opcode == TOK_ASM_movsx, d = reg_to_size[ops[1].type & OP_REG];
        if ((ops[0].type & OP_REG8) && d >= 1)
            opcode = tok_alloc_const(ext[sx][d - 1]);
        else if ((ops[0].type & OP_REG16) && d >= 2)
            opcode = d == 2 ? (sx ? TOK_ASM_movswl : TOK_ASM_movzwl)
                            : (sx ? TOK_ASM_movswq : TOK_ASM_movzwq);
        else if (sx && (ops[0].type & OP_REG32) && d == 3)
            opcode = TOK_ASM_movslq;
    }

    /* pecc, phase TO crypto: sha256rnds2 reads %xmm0 without
       naming it; gas also takes it written as a first operand */
    if (nb_ops == 3 && opcode == TOK_ASM_sha256rnds2) {
        if (!(ops[0].type & OP_SSE) || ops[0].reg != 0)
            pecc_error("'%s' takes %%xmm0 as its first operand", get_tok_str(opcode, NULL));
        ops[0] = ops[1];
        ops[1] = ops[2];
        nb_ops = 2;
    }
    /* the 32 bits of the shorter form are sign-extended */
    if ((opcode == TOK_ASM_mov || opcode == TOK_ASM_movq) && nb_ops == 2
        && (ops[0].type & OP_IM32) && !ops[0].e.sym
        && ops[0].e.v != (int32_t)ops[0].e.v && (ops[1].type & OP_REG64))
        ops[0].type = OP_IM64;
    s = 0; /* avoid warning */

again:
    /* optimize matching by using a lookup table (no hashing is needed
       !) */
    for (pa = asm_instrs; pa->sym != 0; pa++) {
        int it = pa->instr_type & OPCT_MASK;
        s = 0;
        if (it == OPC_FARITH) {
            v = opcode - pa->sym;
            if (!((unsigned)v < 8 * 6 && (v % 6) == 0))
                continue;
        } else if (it == OPC_ARITH) {
            if (!(opcode >= pa->sym && opcode < pa->sym + 8*NBWLX))
                continue;
            s = (opcode - pa->sym) % NBWLX;
            if ((pa->instr_type & OPC_BWLX) == OPC_WLX)
              {
                /* We need to reject the xxxb opcodes that we accepted above.
                   Note that pa->sym for WLX opcodes is the 'w' token,
                   to get the 'b' token subtract one.  */
                if (((opcode - pa->sym + 1) % NBWLX) == 0)
                    continue;
                s++;
              }
        } else if (it == OPC_SHIFT) {
            if (!(opcode >= pa->sym && opcode < pa->sym + 8*NBWLX))
                continue;
            s = (opcode - pa->sym) % NBWLX;
        } else if (it == OPC_TEST) {
            if (!(opcode >= pa->sym && opcode < pa->sym + NB_TEST_OPCODES))
                continue;
            /* cmovxx is a test opcode but accepts multiple sizes.
               The suffixes aren't encoded in the table, instead we
               simply force size autodetection always and deal with suffixed
               variants below when we don't find e.g. "cmovzl".  */
            if (pa->instr_type & OPC_WLX)
                s = NBWLX - 1;
        } else if (pa->instr_type & OPC_B) {
            /* Some instructions don't have the full size but only
               bwl form.  insb e.g. */
            if ((pa->instr_type & OPC_WLQ) != OPC_WLQ
                && !(opcode >= pa->sym && opcode < pa->sym + NBWLX-1))
                continue;
            if (!(opcode >= pa->sym && opcode < pa->sym + NBWLX))
                continue;
            s = opcode - pa->sym;
        } else if (pa->instr_type & OPC_WLX) {
            if (!(opcode >= pa->sym && opcode < pa->sym + NBWLX-1))
                continue;
            s = opcode - pa->sym + 1;
        } else {
            if (pa->sym != opcode)
                continue;
        }
        if (pa->nb_ops != nb_ops)
            continue;
        /* Special case for moves.  Selecting the IM64->REG64 form
           should only be done if we really have an >32bit imm64, and that
           is hardcoded.  Ignore it here.  */
        if (pa->opcode == 0xb0 && ops[0].type != OP_IM64
            && (ops[1].type & OP_REG) == OP_REG64
            && !(pa->instr_type & OPC_0F))
            continue;
        /* now decode and check each operand */
        alltypes = 0;
        for (i = 0; i < nb_ops; i++) {
            int op1, op2;
            op1 = pa->op_type[i];
            op2 = op1 & 0x1f;
            switch (op2) {
            case OPT_IM:
                v = OP_IM8 | OP_IM16 | OP_IM32;
                break;
            case OPT_REG:
                v = OP_REG8 | OP_REG16 | OP_REG32 | OP_REG64;
                break;
            case OPT_REGW:
                v = OP_REG16 | OP_REG32 | OP_REG64;
                break;
            case OPT_IMW:
                v = OP_IM16 | OP_IM32;
                break;
            case OPT_MMXSSE:
                v = OP_MMX | OP_SSE;
                break;
            case OPT_DISP:
            case OPT_DISP8:
                v = OP_ADDR;
                break;
            default:
                v = 1 << op2;
                break;
            }
            if (op1 & OPT_EA)
                v |= OP_EA;
            op_type[i] = v;
            if ((ops[i].type & v) == 0)
                goto next;
            alltypes |= ops[i].type;
        }
        (void)alltypes; /* maybe unused */
        /* all is matching ! */
        break;
    next: ;
    }
    if (pa->sym == 0) {
        if (opcode >= TOK_ASM_first && opcode <= TOK_ASM_last && !nb_ops) {
            int b;
            b = op0_codes[opcode - TOK_ASM_first];
            if (opcode != TOK_ASM_lock && (opcode < TOK_ASM_rep || opcode > TOK_ASM_repnz))
                asm_pfx_put();
            else if (asm_pfx_held)
                pecc_error("too many prefixes");
            if (b & 0xff00)
                g(b >> 8);
            g(b);
            if ((opcode == TOK_ASM_lock || (opcode >= TOK_ASM_rep && opcode <= TOK_ASM_repnz))
                && pfx_inline) {
                /* a prefix: the next instruction places it */
                asm_pfx_sec = cur_text_section;
                asm_pfx_end = ind;
                asm_pfx_n = 1;
            }
            return;
        } else if (opcode <= TOK_ASM_alllast || leg < 0) {
            pecc_error("bad operand with opcode '%s'",
                  get_tok_str(opcode, NULL));
        } else {
            /* Special case for cmovcc, we accept size suffixes but ignore
               them, but we don't want them to blow up our tables.  */
            TokenSym *ts = table_ident[opcode - TOK_IDENT];
            if (ts->len >= 6
                && strchr("wlq", ts->str[ts->len-1])
                && !memcmp(ts->str, "cmov", 4)) {
                opcode = tok_alloc(ts->str, ts->len-1)->tok;
                goto again;
            }
            pecc_error("unknown opcode '%s'", ts->str);
        }
    }
    /* if the size is unknown, then evaluate it (OPC_B or OPC_WL case) */
    autosize = NBWLX-1;
    /* XXX the autosize should rather be zero, to not have to adjust this
       all the time.  */
    if ((pa->instr_type & OPC_BWLQ) == OPC_B)
        autosize = NBWLX-2;
    if (s == autosize) {
        /* Check for register operands providing hints about the size.
           Start from the end, i.e. destination operands.  This matters
           only for opcodes accepting different sized registers, lar and lsl
           are such opcodes.  */
        for (i = nb_ops - 1; s == autosize && i >= 0; i--) {
            if ((ops[i].type & OP_REG) && !(op_type[i] & (OP_CL | OP_DX)))
                s = reg_to_size[ops[i].type & OP_REG];
        }
        if (s == autosize) {
            if ((opcode == TOK_ASM_push || opcode == TOK_ASM_pop) &&
                (ops[0].type & (OP_SEG | OP_IM8S | OP_IM32)))
                s = 2;
            else if ((opcode == TOK_ASM_push || opcode == TOK_ASM_pop) &&
                     (ops[0].type & OP_EA))
                s = NBWLX - 2;
            else if (alltypes & OP_SEG)
                s = 2; /* mov of a segment register: always 16 bits */
            else
                pecc_error("cannot infer opcode suffix");
        }
    }

    rex64 = 0;
    if (pa->instr_type & OPC_48)
        rex64 = 1;
    else if (s == 3 || (alltypes & OP_REG64)) {
        /* generate REX prefix */
        int default64 = 0;
        for (i = 0; i < nb_ops; i++) {
            if (op_type[i] == OP_REG64 && pa->opcode != 0xb8) {
                /* If only 64bit regs are accepted in one operand
                   this is a default64 instruction without need for
                   REX prefixes, except for movabs(0xb8).  */
                default64 = 1;
                break;
            }
        }
        /* XXX find better encoding for the default64 instructions.  */
        if (((opcode != TOK_ASM_push && opcode != TOK_ASM_pop
              && opcode != TOK_ASM_pushw && opcode != TOK_ASM_pushl
              && opcode != TOK_ASM_pushq && opcode != TOK_ASM_popw
              && opcode != TOK_ASM_popl && opcode != TOK_ASM_popq
              && opcode != TOK_ASM_call && opcode != TOK_ASM_jmp
              && opcode != TOK_ASM_callq && opcode != TOK_ASM_jmpq))
            && !default64)
            rex64 = 1;
    }
    if (pa->opcode == 0x8e && !(pa->instr_type & OPC_0F))
        rex64 = 0; /* mov to a segment register: no REX.W either */

    /* now generates the operation */
    if (OPCT_IS(pa->instr_type, OPC_FWAIT))
        g(0x9b);
    if (seg_prefix)
        g(seg_prefix);
    /* Generate addr32 prefix if needed */
    for (i = 0; i < nb_ops; i++) {
        if (ops[i].type & OP_EA32) {
            g(0x67);
            break;
        }
    }
    /* generate data16 prefix if needed */
    p66 = 0;
    if (s == 1)
        p66 = 1;
    else {
        /* accepting mmx+sse in all operands --> needs 0x66 to
           switch to sse mode.  Accepting only sse in an operand --> is
           already SSE insn and needs 0x66/f2/f3 handling.  */
        for (i = 0; i < nb_ops; i++)
            if ((op_type[i] & (OP_MMX | OP_SSE)) == (OP_MMX | OP_SSE)
                && ops[i].type & OP_SSE)
                p66 = 1;
    }
    if (p66 && (pa->opcode == 0x8e || (pa->opcode == 0x8c && ops[1].type & OP_EA))
        && !(pa->instr_type & OPC_0F))
        p66 = 0; /* mov to a segment register, or of one to memory: gas has no 66 */
    if (p66)
        g(0x66);
    asm_pfx_put();

    v = pa->opcode;
    if (OPCT_IS(pa->instr_type, OPC_SHIFT) && v == 0xc0 && !ops[0].e.sym
        && ops[0].e.v == 1) {
        /* by $1: the form without an immediate, as gas */
        v = 0xd0;
        op_type[0] = 0;
    }
    p = v >> 8;  /* possibly prefix byte(s) */
    switch (p) {
        case 0: break;  /* no prefix */
        case 0x48: break; /* REX, handled elsewhere */
        case 0x66:
        case 0x67:
        case 0xf2:
        case 0xf3: v = v & 0xff; g(p); break;
        case 0xd8: case 0xd9: case 0xda: case 0xdb: /* x87, no normal prefix */
        case 0xdc: case 0xdd: case 0xde: case 0xdf: break;
        default: /* cover: cannot happen: x86_64-asm.h has no other prefix */
            pecc_error("bad prefix 0x%2x in opcode table", p);
    }
    if (pa->instr_type & OPC_0F)
        v = ((v & ~0xff) << 8) | 0x0f00 | (v & 0xff);
    if (pa->instr_type & (OPC_0F38 | OPC_0F3A))
        v = 0x0f0000 | (pa->instr_type & OPC_0F38 ? 0x3800 : 0x3a00) | (v & 0xff);
    if ((v == 0x69 || v == 0x6b) && nb_ops == 2) {
        /* kludge for imul $im, %reg */
        nb_ops = 3;
        ops[2] = ops[1];
        op_type[2] = op_type[1];
    } else if (v == 0xcd && ops[0].e.v == 3 && !ops[0].e.sym) {
        v--; /* int $3 case */
        nb_ops = 0;
    } else if ((v == 0x06 || v == 0x07)) {
        if (ops[0].reg >= 4) {
            /* push/pop %fs or %gs */
            v = 0x0fa0 + (v - 0x06) + ((ops[0].reg - 4) << 3);
        } else {
            pecc_error("bad operand with opcode '%s'", /* (not in 64-bit code) */
                      get_tok_str(opcode, NULL));
        }
        nb_ops = 0;
    } else if (v <= 0x05) {
        /* arith case */
        v += ((opcode - TOK_ASM_addb) / NBWLX) << 3;
    } else if ((pa->instr_type & (OPCT_MASK | OPC_MODRM)) == OPC_FARITH) {
        /* fpu arith case */
        v += ((opcode - pa->sym) / 6) << 3;
    }

    /* search which operand will be used for modrm */
    modrm_index = -1;
    modreg_index = -1;
    if (pa->instr_type & OPC_MODRM) {
        if (!nb_ops) {
            /* A modrm opcode without operands is a special case (e.g. mfence).
               It has a group and acts as if there's an register operand 0 */
            i = 0;
            ops[i].type = OP_REG;
            if (pa->sym == TOK_ASM_endbr64)
              ops[i].reg = 2; // dx
            else if (pa->sym >= TOK_ASM_lfence && pa->sym <= TOK_ASM_sfence)
              ops[i].reg = 0; // ax
            else
              pecc_error("bad MODR/M opcode without operands");
            goto modrm_found;
        }
        /* first look for an ea operand */
        for (i = 0;i < nb_ops; i++) {
            if (op_type[i] & OP_EA)
                goto modrm_found;
        }
        /* then if not found, a register or indirection (shift instructions) */
        for (i = 0;i < nb_ops; i++) {
            if (op_type[i] & (OP_REG | OP_MMX | OP_SSE | OP_INDIR))
                goto modrm_found;
        }
#ifdef ASM_DEBUG
        pecc_error("bad op table");
#endif
    modrm_found:
        modrm_index = i;
        /* if a register is used in another operand then it is
           used instead of group */
        for (i = 0;i < nb_ops; i++) {
            int t = op_type[i];
            if (i != modrm_index &&
                (t & (OP_REG | OP_MMX | OP_SSE | OP_CR | OP_TR | OP_DB | OP_SEG))) {
                modreg_index = i;
                break;
            }
        }
    }
    asm_rex (rex64, ops, nb_ops, op_type, modreg_index, modrm_index);

    if (pa->instr_type & OPC_REG) {
        /* mov $im, %reg case */
        if (v == 0xb0 && s >= 1)
            v += 7;
        for (i = 0; i < nb_ops; i++) {
            if (op_type[i] & (OP_REG | OP_ST)) {
                v += ops[i].reg;
                break;
            }
        }
    }
    if (pa->instr_type & OPC_B)
        v += s >= 1;
    if (nb_ops == 1 && pa->op_type[0] == OPT_DISP8) {
        ElfSym *esym;
        int jmp_disp;

        /* see if we can really generate the jump with a byte offset */
        esym = elfsym(ops[0].e.sym);
        if (!esym || esym->st_shndx != cur_text_section->sh_num)
            goto no_short_jump;
        jmp_disp = ops[0].e.v + esym->st_value - ind - 2 - (v >= 0xff);
        if (jmp_disp == (int8_t)jmp_disp) {
            /* OK to generate jump */
            ops[0].e.sym = 0;
            ops[0].e.v = jmp_disp;
            op_type[0] = OP_IM8S;
        } else {
        no_short_jump:
            /* long jump will be allowed. need to modify the
               opcode slightly */
            if (v == 0xeb) /* jmp */
                v = 0xe9;
            else if (v == 0x70) /* jcc */
                v += 0x0f10;
            else if (v >= 0xe0 && v <= 0xe3 && ops[0].e.sym
                     && (!esym || esym->st_shndx == SHN_UNDEF)) {
                /* loop, jrcxz: a label further on, its byte written at
                   the end (asm_short_fixups) */
                short_fix = 1;
                op_type[0] = 0;
            } else
                pecc_error("invalid displacement");
        }
    }
    if (OPCT_IS(pa->instr_type, OPC_TEST))
        v += test_bits[opcode - pa->sym];
    else if (OPCT_IS(pa->instr_type, OPC_0F01))
        v |= 0x0f0100;
    op1 = v >> 16;
    if (op1)
        g(op1);
    op1 = (v >> 8) & 0xff;
    if (op1)
        g(op1);
    g(v);
    if (short_fix)
        asm_short_add(&ops[0].e);

    if (OPCT_IS(pa->instr_type, OPC_SHIFT)) {
        reg = (opcode - pa->sym) / NBWLX;
        if (reg == 6)
            reg = 7; /* sar */
        else if (reg == 7)
            reg = 4; /* sal: shl */
    } else if (OPCT_IS(pa->instr_type, OPC_ARITH)) {
        reg = (opcode - pa->sym) / NBWLX;
    } else if (OPCT_IS(pa->instr_type, OPC_FARITH)) {
        reg = (opcode - pa->sym) / 6;
    } else {
        reg = (pa->instr_type >> OPC_GROUP_SHIFT) & 7;
    }

    pc = 0;
    if (pa->instr_type & OPC_MODRM) {
        /* if a register is used in another operand then it is
           used instead of group */
        if (modreg_index >= 0)
            reg = ops[modreg_index].reg;
        pc = asm_modrm(reg, &ops[modrm_index]);
    }

    /* emit constants */
    for (i = 0;i < nb_ops; i++) {
        v = op_type[i];
        if (v & (OP_IM8 | OP_IM16 | OP_IM32 | OP_IM64 | OP_IM8S | OP_ADDR)) {
            /* if multiple sizes are given it means we must look
               at the op size */
            if ((v | OP_IM8 | OP_IM64) == (OP_IM8 | OP_IM16 | OP_IM32 | OP_IM64)) {
                if (s == 0)
                    v = OP_IM8;
                else if (s == 1)
                    v = OP_IM16;
                else if (s == 2 || (v & OP_IM64) == 0)
                    v = OP_IM32;
                else
                    v = OP_IM64;
            }

            if ((v & (OP_IM8 | OP_IM8S | OP_IM16)) && ops[i].e.sym)
                pecc_error("cannot relocate");

            if (v & (OP_IM8 | OP_IM8S)) {
                g(ops[i].e.v);
            } else if (v & OP_IM16) {
                gen_le16(ops[i].e.v);
            } else if (v & OP_IM64) {
                gen_expr64(&ops[i].e);
            } else if (pa->op_type[i] == OPT_DISP || pa->op_type[i] == OPT_DISP8) {
                gen_disp32(&ops[i].e);
            } else {
                if ((rex64 || pa->opcode == 0x68) && !ops[i].e.sym && ops[i].e.v != (int32_t)ops[i].e.v)
                    pecc_error("$0x%llx does not fit 32 bits that are sign-extended",
                              (unsigned long long)ops[i].e.v);
                gen_expr32(&ops[i].e);
            }
        }
    }

    /* after immediate operands, adjust pc-relative address */
    if (pc)
        asm_pcrel_end(pc);
}

/* return the constraint priority (we allocate first the lowest
   numbered constraints) */
static inline int constraint_priority(const char *str)
{
    int priority, c, pr;

    /* we take the lowest priority */
    priority = 0;
    for (;;) {
        c = *str;
        if (c == '\0')
            break;
        str++;
        switch (c) {
        case 'A':
            pr = 0;
            break;
        case 'a':
        case 'b':
        case 'c':
        case 'd':
        case 'S':
        case 'D':
            pr = 1;
            break;
        case 'q': case 'Q':
            pr = 2;
            break;
        case 'r':
        case 'R':
        case 'p':
            pr = 3;
            break;
        case 'N':
        case 'M':
        case 'I':
        case 'n':
        case 'e':
        case 'i':
        case 'm': case 'o':
        case 'g':
            pr = 4;
            break;
        default:
            pecc_error("unknown constraint '%c'", c);
            pr = 0;
        }
        if (pr > priority)
            priority = pr;
    }
    return priority;
}

static const char *skip_constraint_modifiers(const char *p)
{
    while (*p == '=' || *p == '&' || *p == '+' || *p == '%')
        p++;
    return p;
}

/* If t (a token) is of the form "%reg" or "reg" return the register number and
   type, otherwise return -1. With GCC the % is optional, too. */
ST_FUNC int asm_parse_regvar (int t)
{
    const char *s;
    Operand op;
    if (t < TOK_IDENT || (t & SYM_FIELD))
        return -1;
    s = table_ident[t - TOK_IDENT]->str;
    if (s[0] == '%')
        ++s;
    t = tok_alloc_const(s);
    unget_tok(t);
    /* Internally the % prefix is required. */
    unget_tok('%');
    parse_operand(pecc_state, &op);
    /* Accept only integer regs for now. */
    if (op.type & OP_REG)
        return op.reg;
    else
        return -1;
}

#define REG_OUT_MASK 0x01
#define REG_IN_MASK  0x02

#define is_reg_allocated(reg) (regs_allocated[reg] & reg_mask)

/* pecc: an operand of 16 bytes, which only a register pair holds */
static int asm_operand_is_pair(SValue *sv)
{
    return (sv->type.t & VT_BTYPE) == VT_QLONG;
}

/* pecc: the operand sv as what a general register holds of it: a
   float, double or struct its bits, a pair's lower half (a register
   variable as it is: load and store know where it is) */
static SValue asm_operand_bits(const SValue *sv)
{
    SValue v = *sv;
    int bt = v.type.t & VT_BTYPE, align;
#ifdef PECC_REGVARS
    if (rv_regmask && rv_reg_of(&v) >= 0)
        return v;
#endif
    if (bt == VT_FLOAT)
        v.type.t = VT_INT;
    else if (bt == VT_DOUBLE || bt == VT_QLONG)
        v.type.t = VT_LLONG;
    else if (bt == VT_STRUCT)
        switch (type_size(&v.type, &align)) {
        case 1: v.type.t = VT_BYTE; break;
        case 2: v.type.t = VT_SHORT; break;
        case 4: v.type.t = VT_INT; break;
        case 8: v.type.t = VT_LLONG; break;
        default: pecc_error("a struct of an asm operand in a register has 1, 2, 4 or 8 bytes");
        }
    else if (bt == VT_LDOUBLE || bt == VT_VECTOR || bt == VT_VOID)
        pecc_error("an asm operand of this type does not fit a general register");
    return v;
}

ST_FUNC void asm_compute_constraints(ASMOperand *operands,
                                    int nb_operands, int nb_outputs,
                                    const uint8_t *clobber_regs,
                                    int *pout_reg)
{
    ASMOperand *op;
    int sorted_op[MAX_ASM_OPERANDS];
    int i, j, k, p1, p2, tmp, reg, c, reg_mask;
    const char *str;
    uint8_t regs_allocated[NB_ASM_REGS];

    /* init fields */
    for (i=0;i<nb_operands;i++) {
        op = &operands[i];
        op->input_index = -1;
        op->ref_index = -1;
        op->reg = -1;
        op->is_memory = 0;
        op->is_rw = 0;
    }
    /* compute constraint priority and evaluate references to output
       constraints if input constraints */
    for (i=0;i<nb_operands;i++) {
        op = &operands[i];
        str = op->constraint;
        str = skip_constraint_modifiers(str);
        if (isnum(*str) || *str == '[') {
            /* this is a reference to another constraint */
            k = find_constraint(operands, nb_operands, str, NULL);
            if ((unsigned)k >= i || i < nb_outputs)
                pecc_error("invalid reference in constraint %d ('%s')",
                      i, str);
            op->ref_index = k;
            if (operands[k].input_index >= 0)
                pecc_error("cannot reference twice the same operand");
            operands[k].input_index = i;
            op->priority = 5;
        } else if ((op->vt->r & VT_VALMASK) == VT_LOCAL
                   && op->vt->sym
                   && (reg = op->vt->sym->r & VT_VALMASK) < VT_CONST) {
            op->priority = 1;
            op->reg = reg;
        } else {
            op->priority = constraint_priority(str);
        }
    }

    /* sort operands according to their priority */
    for (i=0;i<nb_operands;i++)
        sorted_op[i] = i;
    for (i=0;i<nb_operands - 1;i++) {
        for (j=i+1;j<nb_operands;j++) {
            p1 = operands[sorted_op[i]].priority;
            p2 = operands[sorted_op[j]].priority;
            if (p2 < p1) {
                tmp = sorted_op[i];
                sorted_op[i] = sorted_op[j];
                sorted_op[j] = tmp;
            }
        }
    }

    for (i = 0;i < NB_ASM_REGS; i++) {
        if (clobber_regs[i])
            regs_allocated[i] = REG_IN_MASK | REG_OUT_MASK;
        else
            regs_allocated[i] = 0;
    }
    /* esp cannot be used */
    regs_allocated[4] = REG_IN_MASK | REG_OUT_MASK;
    /* ebp cannot be used yet */
    regs_allocated[5] = REG_IN_MASK | REG_OUT_MASK;
#ifdef PECC_REGVARS
    /* nor this function's register variables' (pecc, OPTI_REGVARS:
       rv_asm_scan kept enough others) */
    for (i = 0; i < NB_ASM_REGS; i++)
        if (rv_regmask >> i & 1)
            regs_allocated[i] = REG_IN_MASK | REG_OUT_MASK;
#endif

    /* allocate registers and generate corresponding asm moves */
    for (i=0;i<nb_operands;i++) {
        j = sorted_op[i];
        op = &operands[j];
        str = op->constraint;
        /* no need to allocate references */
        if (op->ref_index >= 0)
            continue;
        /* select if register is used for output, input or both */
        if (op->input_index >= 0) {
            reg_mask = REG_IN_MASK | REG_OUT_MASK;
        } else if (j < nb_outputs) {
            reg_mask = REG_OUT_MASK;
        } else {
            reg_mask = REG_IN_MASK;
        }
        if (op->reg >= 0) {
            if (is_reg_allocated(op->reg))
                pecc_error("asm regvar requests register that's taken already");
            reg = op->reg;
        }
    try_next:
        c = *str++;
        switch (c) {
        case '=':
            goto try_next;
        case '+':
            op->is_rw = 1;
            /* FALL THRU */
        case '&':
            if (j >= nb_outputs)
                pecc_error("'%c' modifier can only be applied to outputs", c);
            reg_mask = REG_IN_MASK | REG_OUT_MASK;
            goto try_next;
        case 'A':
            /* pecc: 16 bytes in rdx:rax; anything else in rax or, that
               one taken, in rdx, as gcc's x86-64 (it was the 32-bit pair
               edx:eax, whose upper half was stored 4 bytes on, past an
               object of 8 bytes) */
            if (!asm_operand_is_pair(op->vt)) {
                if ((reg = op->reg) < 0)
                    reg = is_reg_allocated(TREG_XAX) ? TREG_XDX : TREG_XAX;
                goto alloc_reg;
            }
            if (is_reg_allocated(TREG_XAX) ||
                is_reg_allocated(TREG_XDX))
                goto try_next;
            op->is_llong = 1;
            op->reg = TREG_XAX;
            regs_allocated[TREG_XAX] |= reg_mask;
            regs_allocated[TREG_XDX] |= reg_mask;
            break;
        case 'a':
            reg = TREG_XAX;
            goto alloc_reg;
        case 'b':
            reg = 3;
            goto alloc_reg;
        case 'c':
            reg = TREG_XCX;
            goto alloc_reg;
        case 'd':
            reg = TREG_XDX;
            goto alloc_reg;
        case 'S':
            reg = 6;
            goto alloc_reg;
        case 'D':
            reg = 7;
        alloc_reg:
            if (op->reg >= 0 && reg != op->reg)
                goto try_next;
            if (is_reg_allocated(reg))
                goto try_next;
            goto reg_found;
        case 'q': case 'Q':
            /* eax, ebx, ecx or edx */
            if (op->reg >= 0) {
                if ((reg = op->reg) < 4)
                    goto reg_found;
            } else for (reg = 0; reg < 4; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        case 'r':
        case 'R':
        case 'p': /* A general address, for x86(64) any register is acceptable*/
            /* any general register */
            if ((reg = op->reg) >= 0)
                goto reg_found;
            else for (reg = 0; reg < NB_ASM_REGS; reg++) {
                if (!is_reg_allocated(reg))
                    goto reg_found;
            }
            goto try_next;
        reg_found:
            /* now we can reload in the register */
            op->is_llong = 0;
            op->reg = reg;
            regs_allocated[reg] |= reg_mask;
            break;
        case 'e':
        case 'i':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL)) == VT_CONST))
                goto try_next;
            break;
        case 'I':
        case 'N':
        case 'M':
        case 'n':
            if (!((op->vt->r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST))
                goto try_next;
            break;
        case 'm': case 'o':
        case 'g':
            /* nothing special to do because the operand is already in
               memory, except if the pointer itself is stored in a
               memory variable (VT_LLOCAL case) */
            /* XXX: fix constant case */
            /* if it is a reference to a memory zone, it must lie
               in a register, so we reserve the register in the
               input registers and a load will be generated
               later */
            if (j < nb_outputs || c != 'g') {
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL) {
                    /* any general register */
                    for (reg = 0; reg < NB_ASM_REGS; reg++) {
                        if (!(regs_allocated[reg] & REG_IN_MASK))
                            goto reg_found1;
                    }
                    goto try_next;
                reg_found1:
                    /* now we can reload in the register */
                    regs_allocated[reg] |= REG_IN_MASK;
                    op->reg = reg;
                    op->is_memory = 1;
                }
            }
            break;
        default:
            pecc_error("asm constraint %d ('%s') could not be satisfied",
                  j, op->constraint);
            break;
        }
        /* if a reference is present for that operand, we assign it too */
        if (op->input_index >= 0) {
            operands[op->input_index].reg = op->reg;
            operands[op->input_index].is_llong = op->is_llong;
        }
    }

    /* compute out_reg. It is used to store outputs registers to memory
       locations references by pointers (VT_LLOCAL case) */
    *pout_reg = -1;
    for (i=0;i<nb_operands;i++) {
        op = &operands[i];
        if (op->reg >= 0 &&
            (op->vt->r & VT_VALMASK) == VT_LLOCAL  &&
            !op->is_memory) {
            for (reg = 0; reg < NB_ASM_REGS; reg++) {
                if (!(regs_allocated[reg] & REG_OUT_MASK))
                    goto reg_found2;
            }
            pecc_error("could not find free output register for reloading");
        reg_found2:
            *pout_reg = reg;
            break;
        }
    }

    /* print sorted constraints */
#ifdef ASM_DEBUG
    for (i=0;i<nb_operands;i++) {
        j = sorted_op[i];
        op = &operands[j];
        printf("%%%d [%s]: \"%s\" r=0x%04x reg=%d\n",
               j,
               op->id ? get_tok_str(op->id, NULL) : "",
               op->constraint,
               op->vt->r,
               op->reg);
    }
    if (*pout_reg >= 0)
        printf("out_reg=%d\n", *pout_reg);
#endif
}

#ifdef PECC_REGVARS
/* OPTI_REGVARS' pass 1 over an asm statement (peccasm.c's asm_instr), the
   operands parsed: an operand that may be memory (m, g; or one that is
   tied to such an output) is used at its address, which its variable then
   has; a clobbered register, rbx, rsi or rdi asked for by name (b, S, D;
   rsi and rdi OPTI_LEAFREGS gives) or rbx by a class
   that has only four registers (q, Q), is not given to a variable; and the
   registers the statement needs (clobbers, register operands, one for an
   address kept in the frame) stay free for it. */
ST_FUNC void rv_asm_scan(ASMOperand *operands, int nb_operands, int nb_outputs,
                         const uint8_t *clobber_regs)
{
    int i, k, n = 1, mem, nreg;
    const char *str;
    ASMOperand *op;

    for (i = 0; i < NB_ASM_REGS; i++)
        if (clobber_regs[i])
            n++, rv_reserve(i);
    for (i = 0; i < nb_operands; i++) {
        op = &operands[i];
        mem = nreg = 0;
        str = skip_constraint_modifiers(op->constraint);
        if (isnum(*str) || *str == '[') {
            /* tied to another operand: its constraint counts */
            k = find_constraint(operands, nb_operands, str, NULL);
            if (k >= 0 && k < nb_operands && k != i)
                str = operands[k].constraint;
        }
        for (; *str; str++) {
            switch (*str) {
            case 'm': case 'g': case 'o': case 'V': case 'X': case '<': case '>':
                mem = 1;
                break;
            case 'b': case 'q': case 'Q':
                rv_reserve(3);
                nreg = 1;
                break;
            case 'A':
                nreg = 2;
                break;
            case 'S': case 'D':
                /* rsi, rdi: OPTI_LEAFREGS gives them in a leaf */
                rv_reserve(*str == 'S' ? 6 : 7);
                if (!nreg)
                    nreg = 1;
                break;
            case 'a': case 'c': case 'd':
            case 'r': case 'R': case 'p':
                if (!nreg)
                    nreg = 1;
                break;
            }
        }
        if (mem && op->vt)
            rv_addr(op->vt);
        else if (i < nb_outputs && op->vt)
            rv_store_to(op->vt); /* stored by store(): its whole width? */
        n += nreg;
    }
    rv_asm(n);
}
#endif

ST_FUNC void subst_asm_operand(CString *add_str,
                              SValue *sv, int modifier)
{
    int r, reg, size, align;
    long long val;

    r = sv->r;
#ifdef PECC_REGVARS
    if (rv_regmask && rv_reg_of(sv) >= 0)
        rv_no_memory(); /* a register variable as memory (OPTI_REGVARS) */
#endif
    if ((r & VT_VALMASK) == VT_CONST) {
        if (!(r & VT_LVAL) && modifier != 'c' && modifier != 'n' &&
            modifier != 'P')
            cstr_ccat(add_str, '$');
        if (r & VT_SYM) {
            const char *name = get_tok_str(sv->sym->v, NULL);
            if (sv->sym->v >= SYM_FIRST_ANOM) {
                /* In case of anonymous symbols ("L.42", used
                   for static data labels) we can't find them
                   in the C symbol table when later looking up
                   this name.  So enter them now into the asm label
                   list when we still know the symbol.  */
                get_asm_sym(tok_alloc_const(name), sv->sym);
            }
            if (pecc_state->leading_underscore)
              cstr_ccat(add_str, '_');
            cstr_cat(add_str, name, -1);
            if ((uint32_t)sv->c.i == 0)
                goto no_offset;
            cstr_ccat(add_str, '+');
        }
        /* pecc: all of a 64-bit constant (its low 32 bits were
           printed), and an address without a symbol as it is (it was
           N(%rip), N bytes on from the instruction) */
        val = sv->c.i;
        size = sv->type.t & VT_BTYPE;
        if (r & VT_LVAL) {
            if (!(r & VT_SYM) && val != (int)val)
                pecc_error("the address 0x%llx of an asm operand does not fit an instruction: "
                           "pass it in a register", val);
        } else if (!(r & VT_SYM) && size != VT_LLONG && size != VT_PTR && size != VT_FUNC)
            val = (int)val;
        if (modifier == 'n')
            val = -(unsigned long long)val;
        cstr_printf(add_str, "%lld", val);
    no_offset:;
        if ((r & (VT_LVAL | VT_SYM)) == (VT_LVAL | VT_SYM))
            cstr_cat(add_str, "(%rip)", -1);
    } else if ((r & VT_VALMASK) == VT_LOCAL) {
        cstr_printf(add_str, "%d(%%%s)", (int)sv->c.i, get_tok_str(TOK_ASM_xax + 5, NULL));
    } else if (r & VT_LVAL) {
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            pecc_internal_error("");
        if (reg >= 8)   /* (pecc: the names after rdi are not r8's) */
            cstr_printf(add_str, "(%%r%d)", reg);
        else
            cstr_printf(add_str, "(%%%s)", get_tok_str(TOK_ASM_xax + reg, NULL));
    } else {
        /* register case */
        reg = r & VT_VALMASK;
        if (reg >= VT_CONST)
            pecc_internal_error("");

        /* choose register operand size */
        if ((sv->type.t & VT_BTYPE) == VT_BYTE ||
            (sv->type.t & VT_BTYPE) == VT_BOOL)
            size = 1;
        else if ((sv->type.t & VT_BTYPE) == VT_SHORT)
            size = 2;
        else if ((sv->type.t & VT_BTYPE) == VT_LLONG ||
                 (sv->type.t & VT_BTYPE) == VT_DOUBLE ||
                 (sv->type.t & VT_BTYPE) == VT_QLONG ||
                 (sv->type.t & VT_BTYPE) == VT_PTR)
            size = 8;
        else if ((sv->type.t & VT_BTYPE) == VT_STRUCT)
            size = type_size(&sv->type, &align); /* (load: 1, 2, 4 or 8) */
        else
            size = 4;

        /* (pecc: a byte in rsi, rdi or r8-r15 by its own name, not
           the register's 32 bits, which `mov %1, (%0)` would all store) */
        if (modifier == 'b') {
            size = 1;
        } else if (modifier == 'h') {
            if (reg >= 4)
                pecc_error("cannot use byte register");
            size = -1;
        } else if (modifier == 'w') {
            size = 2;
        } else if (modifier == 'k') {
            size = 4;
        } else if (modifier == 'q') {
            size = 8;
        }

        if (reg >= 8) {
            cstr_printf(add_str, "%%r%d%c", reg, (size == 1) ? 'b' : ((size == 2) ? 'w' : ((size == 4) ? 'd' : ' ')));
            return;
        }
        switch (size) {
        case -1:
            reg = TOK_ASM_ah + reg;
            break;
        case 1:
            reg = reg >= 4 ? TOK_ASM_spl + reg - 4 : TOK_ASM_al + reg;
            break;
        case 2:
            reg = TOK_ASM_ax + reg;
            break;
        default:
            reg = TOK_ASM_eax + reg;
            break;
        case 8:
            reg = TOK_ASM_rax + reg;
            break;
        }
        cstr_printf(add_str, "%%%s", get_tok_str(reg, NULL));
    }
}

/* generate prolog and epilog code for asm statement */
ST_FUNC void asm_gen_code(ASMOperand *operands, int nb_operands,
                         int nb_outputs, int is_output,
                         uint8_t *clobber_regs,
                         int out_reg)
{
    uint8_t regs_allocated[NB_ASM_REGS];
    ASMOperand *op;
    int i, reg;

    /* Strictly speaking %Xbp and %Xsp should be included in the
       call-preserved registers, but currently it doesn't matter.  */
    static const uint8_t reg_saved[] = { 3, 12, 13, 14, 15 };

    /* mark all used registers */
    memcpy(regs_allocated, clobber_regs, sizeof(regs_allocated));
    for (i = 0; i < nb_operands;i++) {
        op = &operands[i];
        if (op->reg >= 0)
            regs_allocated[op->reg] = 1;
    }
    if (!is_output) {
        /* generate reg save code */
        for (i = 0; i < sizeof(reg_saved)/sizeof(reg_saved[0]); i++) {
            reg = reg_saved[i];
            if (regs_allocated[reg]) {
                if (reg >= 8)
                  g(0x41), reg-=8;
                g(0x50 + reg);
            }
        }

        /* generate load code */
        for (i = 0; i < nb_operands; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL &&
                    op->is_memory) {
                    /* memory reference case (for both input and
                       output cases) */
                    SValue sv;
                    sv = *op->vt;
                    sv.r = (sv.r & ~VT_VALMASK) | VT_LOCAL | VT_LVAL;
                    sv.type.t = VT_PTR;
                    load(op->reg, &sv);
                } else if (i >= nb_outputs || op->is_rw) {
                    /* load value in register */
                    SValue sv = asm_operand_bits(op->vt);
                    load(op->reg, &sv);
                    if (op->is_llong) {
                        /* the upper half: a constant's, at the pointer kept
                           in the frame, or in memory */
                        if ((sv.r & (VT_VALMASK | VT_LVAL | VT_SYM)) == VT_CONST) {
                            memcpy(&sv.c, (char *)&op->vt->c + 8, 8);
                            load(TREG_XDX, &sv);
                        } else if ((sv.r & VT_VALMASK) == VT_LLOCAL) {
                            sv.r = (sv.r & ~VT_VALMASK) | VT_LOCAL | VT_LVAL;
                            sv.type.t = VT_PTR;
                            load(TREG_XDX, &sv);
                            o(0x08528b48); /* mov 8(%rdx), %rdx */
                        } else {
                            sv.c.i += 8;
                            load(TREG_XDX, &sv);
                        }
                    }
                }
            }
        }
    } else {
        /* generate save code */
        for (i = 0 ; i < nb_outputs; i++) {
            op = &operands[i];
            if (op->reg >= 0) {
                if ((op->vt->r & VT_VALMASK) == VT_LLOCAL) {
                    if (!op->is_memory) {
                        SValue sv;
                        sv = *op->vt;
                        sv.r = (sv.r & ~VT_VALMASK) | VT_LOCAL;
                        sv.type.t = VT_PTR;
                        load(out_reg, &sv);

                        sv = asm_operand_bits(op->vt);
                        sv.r = (sv.r & ~VT_VALMASK) | out_reg;
                        store(op->reg, &sv);
                        if (op->is_llong) { /* mov %rdx, 8(out_reg) */
                            g(0x48 | out_reg >> 3);
                            g(0x89);
                            g(0x50 | (out_reg & 7));
                            if ((out_reg & 7) == 4)
                                g(0x24);
                            g(8);
                        }
                    }
                } else {
                    SValue sv = asm_operand_bits(op->vt);
                    store(op->reg, &sv);
                    if (op->is_llong) {
                        sv.c.i += 8;
                        store(TREG_XDX, &sv);
                    }
                }
            }
        }
        /* generate reg restore code */
        for (i = sizeof(reg_saved)/sizeof(reg_saved[0]) - 1; i >= 0; i--) {
            reg = reg_saved[i];
            if (regs_allocated[reg]) {
                if (reg >= 8)
                  g(0x41), reg-=8;
                g(0x58 + reg);
            }
        }
    }
}

ST_FUNC void asm_clobber(uint8_t *clobber_regs, const char *str)
{
    int reg;
    unsigned int type;

    if (!strcmp(str, "memory") ||
        !strcmp(str, "cc") ||
        !strcmp(str, "flags"))
        return;
    reg = tok_alloc_const(str + (*str == '%')); /* (gcc takes "%rax" too) */
    /* pecc, phase XS: vector and mask registers are taken and
       ignored: pecc keeps no value in them across an asm statement
       (asm_instr saves every register first) */
    if (asm_parse_vec_reg(reg, &type) >= 0
        || (reg >= TOK_ASM_mm0 && reg <= TOK_ASM_mm7))
        return;
    if (reg >= TOK_ASM_eax && reg <= TOK_ASM_edi) {
        reg -= TOK_ASM_eax;
    } else if (reg >= TOK_ASM_ax && reg <= TOK_ASM_di) {
        reg -= TOK_ASM_ax;
    } else if (reg >= TOK_ASM_rax && reg <= TOK_ASM_rdi) {
        reg -= TOK_ASM_rax;
    } else if ((reg = asm_parse_numeric_reg(reg, &type)) >= 0) {
        ;
    } else {
        pecc_error("invalid clobber register '%s'", str);
    }
    clobber_regs[reg] = 1;
}
