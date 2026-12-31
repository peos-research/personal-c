/* PECC: debug information (DWARF) */
#include "pecc.h"

#ifndef SHF_PRIVATE
#define SHF_PRIVATE 0x80000000  /* peccelf.c's: not output */
#endif

/* the base types: pecc's type, size, DWARF encoding and name */

static const struct {
  int type;
  int size;
  int encoding;
  const char *name;
} default_debug[] = {
    {   VT_INT, 4, DW_ATE_signed, "int" },
    {   VT_BYTE, 1, DW_ATE_signed_char, "char" },
#if LONG_SIZE == 4
    {   VT_LONG | VT_INT, 4, DW_ATE_signed, "long int" },
#else
    {   VT_LLONG | VT_LONG, 8, DW_ATE_signed, "long int" },
#endif
    {   VT_INT | VT_UNSIGNED, 4, DW_ATE_unsigned, "unsigned int" },
#if LONG_SIZE == 4
    {   VT_LONG | VT_INT | VT_UNSIGNED, 4, DW_ATE_unsigned, "long unsigned int" },
#else
    {   VT_LLONG | VT_LONG | VT_UNSIGNED, 8, DW_ATE_unsigned, "long unsigned int" },
#endif
    {   VT_QLONG, 16, DW_ATE_signed, "__int128" },
    {   VT_QLONG | VT_UNSIGNED, 16, DW_ATE_unsigned, "__int128 unsigned" },
    {   VT_LLONG, 8, DW_ATE_signed, "long long int" },
    {   VT_LLONG | VT_UNSIGNED, 8, DW_ATE_unsigned, "long long unsigned int" },
    {   VT_SHORT, 2, DW_ATE_signed, "short int" },
    {   VT_SHORT | VT_UNSIGNED, 2, DW_ATE_unsigned, "short unsigned int" },
    {   VT_BYTE | VT_DEFSIGN, 1, DW_ATE_signed_char, "signed char" },
    {   VT_BYTE | VT_DEFSIGN | VT_UNSIGNED, 1, DW_ATE_unsigned_char, "unsigned char" },
    {   VT_FLOAT, 4, DW_ATE_float, "float" },
    {   VT_DOUBLE, 8, DW_ATE_float, "double" },
    {   VT_LDOUBLE, 16, DW_ATE_float, "long double" },
    {   -1, -1, -1, "_Float32" },
    {   -1, -1, -1, "_Float64" },
    {   -1, -1, -1, "_Float128" },
    {   -1, -1, -1, "_Float32x" },
    {   -1, -1, -1, "_Float64x" },
    {   -1, -1, -1, "_Decimal32" },
    {   -1, -1, -1, "_Decimal64" },
    {   -1, -1, -1, "_Decimal128" },
    /* if default char is unsigned */
    {   VT_BYTE | VT_UNSIGNED, 1, DW_ATE_unsigned_char, "unsigned char" },
    /* boolean type */
    {   VT_BOOL, 1, DW_ATE_boolean, "bool" },
#if LONG_SIZE == 4
    {   VT_VOID, 1, DW_ATE_unsigned_char, "void" },
#else
    /* bitfields use these */
    {   VT_LONG | VT_INT, 8, DW_ATE_signed, "long int" },
    {   VT_LONG | VT_INT | VT_UNSIGNED, 8, DW_ATE_unsigned, "long unsigned int" },
    {   VT_VOID, 1, DW_ATE_unsigned_char, "void" },
#endif
};

#define N_DEFAULT_DEBUG (sizeof (default_debug) / sizeof (default_debug[0]))

/* dwarf debug */

#define DWARF_LINE_BASE                         -5
#define DWARF_LINE_RANGE                        14
#define DWARF_OPCODE_BASE                       13

#if defined PECC_TARGET_ARM64
#define DWARF_MIN_INSTR_LEN                     4
#else
#define DWARF_MIN_INSTR_LEN                     1
#endif

#define DWARF_ABBREV_COMPILE_UNIT               1
#define DWARF_ABBREV_BASE_TYPE                  2
#define DWARF_ABBREV_VARIABLE_EXTERNAL          3
#define DWARF_ABBREV_VARIABLE_STATIC            4
#define DWARF_ABBREV_VARIABLE_LOCAL             5
#define DWARF_ABBREV_FORMAL_PARAMETER           6
#define DWARF_ABBREV_POINTER                    7
#define DWARF_ABBREV_ARRAY_TYPE                 8
#define DWARF_ABBREV_SUBRANGE_TYPE              9
#define DWARF_ABBREV_TYPEDEF                    10
#define DWARF_ABBREV_ENUMERATOR_SIGNED          11
#define DWARF_ABBREV_ENUMERATOR_UNSIGNED        12
#define DWARF_ABBREV_ENUMERATION_TYPE           13
#define DWARF_ABBREV_MEMBER                     14
#define DWARF_ABBREV_MEMBER_BF                  15
#define DWARF_ABBREV_STRUCTURE_TYPE             16
#define DWARF_ABBREV_STRUCTURE_EMPTY_TYPE       17
#define DWARF_ABBREV_UNION_TYPE                 18
#define DWARF_ABBREV_UNION_EMPTY_TYPE           19
#define DWARF_ABBREV_SUBPROGRAM_EXTERNAL        20
#define DWARF_ABBREV_SUBPROGRAM_STATIC          21
#define DWARF_ABBREV_LEXICAL_BLOCK              22
#define DWARF_ABBREV_LEXICAL_EMPTY_BLOCK        23
#define DWARF_ABBREV_SUBROUTINE_TYPE            24
#define DWARF_ABBREV_SUBROUTINE_EMPTY_TYPE      25
#define DWARF_ABBREV_FORMAL_PARAMETER2          26
#define DWARF_ABBREV_SUBRANGE_OPEN_TYPE         27 /* no upper bound */

/* all entries should have been generated with dwarf_uleb128 except
   has_children. All values are currently below 128 so this currently
   works.  */
static const unsigned char dwarf_abbrev_init[] = {
    DWARF_ABBREV_COMPILE_UNIT, DW_TAG_compile_unit, 1,
          DW_AT_producer, DW_FORM_strp,
          DW_AT_language, DW_FORM_data1,
          DW_AT_name, DW_FORM_line_strp,
          DW_AT_comp_dir, DW_FORM_line_strp,
          DW_AT_low_pc, DW_FORM_addr,
#if PTR_SIZE == 4
          DW_AT_high_pc, DW_FORM_data4,
#else
          DW_AT_high_pc, DW_FORM_data8,
#endif
          DW_AT_stmt_list, DW_FORM_sec_offset,
          0, 0,
    DWARF_ABBREV_BASE_TYPE, DW_TAG_base_type, 0,
          DW_AT_byte_size, DW_FORM_udata,
          DW_AT_encoding, DW_FORM_data1,
          DW_AT_name, DW_FORM_strp,
          0, 0,
    DWARF_ABBREV_VARIABLE_EXTERNAL, DW_TAG_variable, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_external, DW_FORM_flag,
          DW_AT_location, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_VARIABLE_STATIC, DW_TAG_variable, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_location, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_VARIABLE_LOCAL, DW_TAG_variable, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_location, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_FORMAL_PARAMETER, DW_TAG_formal_parameter, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_location, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_POINTER, DW_TAG_pointer_type, 0,
          DW_AT_byte_size, DW_FORM_data1,
          DW_AT_type, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_ARRAY_TYPE, DW_TAG_array_type, 1,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_sibling, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_SUBRANGE_TYPE, DW_TAG_subrange_type, 0,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_upper_bound, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_TYPEDEF, DW_TAG_typedef, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_ENUMERATOR_SIGNED, DW_TAG_enumerator, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_const_value, DW_FORM_sdata,
          0, 0,
    DWARF_ABBREV_ENUMERATOR_UNSIGNED, DW_TAG_enumerator, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_const_value, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_ENUMERATION_TYPE, DW_TAG_enumeration_type, 1,
          DW_AT_name, DW_FORM_strp,
          DW_AT_encoding, DW_FORM_data1,
          DW_AT_byte_size, DW_FORM_data1,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_sibling, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_MEMBER, DW_TAG_member, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_data_member_location, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_MEMBER_BF, DW_TAG_member, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_bit_size, DW_FORM_udata,
          DW_AT_data_bit_offset, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_STRUCTURE_TYPE, DW_TAG_structure_type, 1,
          DW_AT_name, DW_FORM_strp,
          DW_AT_byte_size, DW_FORM_udata,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_sibling, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_STRUCTURE_EMPTY_TYPE, DW_TAG_structure_type, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_byte_size, DW_FORM_udata,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_UNION_TYPE, DW_TAG_union_type, 1,
          DW_AT_name, DW_FORM_strp,
          DW_AT_byte_size, DW_FORM_udata,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_sibling, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_UNION_EMPTY_TYPE, DW_TAG_union_type, 0,
          DW_AT_name, DW_FORM_strp,
          DW_AT_byte_size, DW_FORM_udata,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          0, 0,
    DWARF_ABBREV_SUBPROGRAM_EXTERNAL, DW_TAG_subprogram, 1,
          DW_AT_external, DW_FORM_flag,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_low_pc, DW_FORM_addr,
#if PTR_SIZE == 4
          DW_AT_high_pc, DW_FORM_data4,
#else
          DW_AT_high_pc, DW_FORM_data8,
#endif
          DW_AT_sibling, DW_FORM_ref4,
          DW_AT_frame_base, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_SUBPROGRAM_STATIC, DW_TAG_subprogram, 1,
          DW_AT_name, DW_FORM_strp,
          DW_AT_decl_file, DW_FORM_udata,
          DW_AT_decl_line, DW_FORM_udata,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_low_pc, DW_FORM_addr,
#if PTR_SIZE == 4
          DW_AT_high_pc, DW_FORM_data4,
#else
          DW_AT_high_pc, DW_FORM_data8,
#endif
          DW_AT_sibling, DW_FORM_ref4,
          DW_AT_frame_base, DW_FORM_exprloc,
          0, 0,
    DWARF_ABBREV_LEXICAL_BLOCK, DW_TAG_lexical_block, 1,
          DW_AT_low_pc, DW_FORM_addr,
#if PTR_SIZE == 4
          DW_AT_high_pc, DW_FORM_data4,
#else
          DW_AT_high_pc, DW_FORM_data8,
#endif
          0, 0,
    DWARF_ABBREV_LEXICAL_EMPTY_BLOCK, DW_TAG_lexical_block, 0,
          DW_AT_low_pc, DW_FORM_addr,
#if PTR_SIZE == 4
          DW_AT_high_pc, DW_FORM_data4,
#else
          DW_AT_high_pc, DW_FORM_data8,
#endif
          0, 0,
    DWARF_ABBREV_SUBROUTINE_TYPE, DW_TAG_subroutine_type, 1,
          DW_AT_type, DW_FORM_ref4,
          DW_AT_sibling, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_SUBROUTINE_EMPTY_TYPE, DW_TAG_subroutine_type, 0,
          DW_AT_type, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_FORMAL_PARAMETER2, DW_TAG_formal_parameter, 0,
          DW_AT_type, DW_FORM_ref4,
          0, 0,
    DWARF_ABBREV_SUBRANGE_OPEN_TYPE, DW_TAG_subrange_type, 0,
          DW_AT_type, DW_FORM_ref4,
          0, 0,
  0
};

static const unsigned char dwarf_line_opcodes[] = {
    0 ,1 ,1 ,1 ,1 ,0 ,0 ,0 ,1 ,0 ,0 ,1
};

/* ------------------------------------------------------------------------- */
/* debug state */

#define N_STR_HASH (251)

struct dwarf_str_hash {
    int len;
    unsigned long data_offset;
    struct dwarf_str_hash *next;
};

struct _peccdbg {

    int last_line_num, new_file;

    /* pecc, the IR (PECC-IR.md): what a function's
       compilation put into the line program, kept so the program can be
       cut back to the function's start and written again for its new
       code (pecc_debug_ir_begin, pecc_debug_ir_replay) */
    struct {
        unsigned char on, noregs;
        int line_size, last_pc, last_line, last_file, cur_file, nfix, lln;
        Section *seq;
        int ndead, adead;
        struct ir_dbg_dead { int lo, hi; } *dead; /* frame bytes no longer kept */
        int n, a;
        struct ir_dbg_ev {
            unsigned char kind;     /* IR_DBG_ */
            int pc, file, line;
        } *ev;
    } ir;
    int section_sym;

    int debug_next_type;

    struct _debug_hash {
        int debug_type;
        Sym *type;
    } *debug_hash_global, *debug_hash_local;

    /* store forward structure/unions types */
    struct _debug_forw_hash {
        Sym *type;
        int n_debug_type;
        int *debug_type;
    } *debug_forw_hash_global, *debug_forw_hash_local;

    int n_debug_hash_global;
    int n_debug_hash_local;
    int n_debug_forw_hash_global;
    int n_debug_forw_hash_local;

    struct _debug_info {
        int start;
        int end;
        int last_debug_hash;
        int last_debug_forw_hash;
        int n_sym;
        struct debug_sym {
            int param;
            unsigned long value;
            char *str;
            int info;
        } *sym;
        struct _debug_info *child, *next, *last, *parent;
    } *debug_info, *debug_info_root;

    struct {
        int info;
        int abbrev;
        int line;
        int str;
        int line_str;
    } dwarf_sym;

    struct {
        int start;
        int dir_size;
        char **dir_table;
        int filename_size;
        struct dwarf_filename_struct {
            int dir_entry;
            char *name;
        } *filename_table;
        int line_size;
        int line_max_size;
        unsigned char *line_data;
        int cur_file;
        int last_file;
        int last_pc;
        int last_line;
        /* -ffunction-sections: one sequence per section, from
           DW_LNE_set_address (to fix[].sym + fix[].addend, at fix[].offset
           in line_data) to DW_LNE_end_sequence; seq is the section of the
           sequence open, NULL if none */
        Section *seq;
        struct dwarf_line_fix {
            int offset, sym;
            addr_t addend;
        } *fix;
        int nfix;
    } dwarf_line;

    struct {
        int start;
        Sym *func;
        int line;
        int base_type_used[N_DEFAULT_DEBUG];
        int func_sym; /* the section symbol of the function's code */
        int ranges; /* -ffunction-sections: the unit's DW_AT_ranges list */
    } dwarf_info;

    /* the section symbols made for code sections, by section number */
    int *code_sec_sym;
    int n_code_sec_sym;

    struct dwarf_str_hash *dwarf_str[N_STR_HASH];
    struct dwarf_str_hash *dwarf_line_str[N_STR_HASH];
};

#define last_line_num             s1->dState->last_line_num
#define new_file                  s1->dState->new_file
#define section_sym               s1->dState->section_sym
#define debug_next_type           s1->dState->debug_next_type
#define debug_hash_global         s1->dState->debug_hash_global
#define debug_hash_local          s1->dState->debug_hash_local
#define debug_forw_hash_global    s1->dState->debug_forw_hash_global
#define debug_forw_hash_local     s1->dState->debug_forw_hash_local
#define n_debug_hash_global       s1->dState->n_debug_hash_global
#define n_debug_hash_local        s1->dState->n_debug_hash_local
#define n_debug_forw_hash_global  s1->dState->n_debug_forw_hash_global
#define n_debug_forw_hash_local   s1->dState->n_debug_forw_hash_local
#define debug_info                s1->dState->debug_info
#define debug_info_root           s1->dState->debug_info_root
#define dwarf_sym                 s1->dState->dwarf_sym
#define dwarf_line                s1->dState->dwarf_line
#define dwarf_info                s1->dState->dwarf_info
#define dwarf_str                 s1->dState->dwarf_str
#define dwarf_line_str            s1->dState->dwarf_line_str
#define code_sec_sym                   s1->dState->code_sec_sym
#define n_code_sec_sym                 s1->dState->n_code_sec_sym
/* -ffunction-sections with DWARF: code in many sections */
#define DWARF_SECTIONS            (s1->dwarf && s1->function_sections)

#define FDE_ENCODING        (DW_EH_PE_udata4 | DW_EH_PE_signed | DW_EH_PE_pcrel)

/* ------------------------------------------------------------------------- */
ST_FUNC void pecc_debug_new(PECCState *s1)
{
    int shf = 0;
    if (!s1->dState)
        s1->dState = pecc_mallocz(sizeof *s1->dState);

    if (s1->dwarf) {
        int i;
        /* The sections below are just to make reloctions with
           R_DATA_32DW work correctly. See peccelf.c */
        static const char *const debug[] = {
            ".debug_macro",
            ".debug_loc",
            ".debug_ranges",
            ".debug_loclists",
            ".debug_rnglists",
            ".debug_str_offsets",
            ".debug_addr"
        };

        s1->dwlo = s1->nb_sections;
        dwarf_info_section =
            new_section(s1, ".debug_info", SHT_PROGBITS, shf);
        dwarf_abbrev_section =
            new_section(s1, ".debug_abbrev", SHT_PROGBITS, shf);
        dwarf_line_section =
            new_section(s1, ".debug_line", SHT_PROGBITS, shf);
        dwarf_aranges_section =
            new_section(s1, ".debug_aranges", SHT_PROGBITS, shf);
        for (i = 0; i < sizeof(debug)/sizeof(debug[0]); i++)
            new_section(s1, debug[i], SHT_PROGBITS, 0)->sh_addralign = 1;
        shf |= SHF_MERGE | SHF_STRINGS;
        dwarf_str_section =
            new_section(s1, ".debug_str", SHT_PROGBITS, shf);
        dwarf_str_section->sh_entsize = 1;
        dwarf_info_section->sh_addralign =
        dwarf_abbrev_section->sh_addralign =
        dwarf_line_section->sh_addralign =
        dwarf_aranges_section->sh_addralign =
        dwarf_str_section->sh_addralign = 1;
        if (s1->dwarf >= 5) {
            dwarf_line_str_section =
                new_section(s1, ".debug_line_str", SHT_PROGBITS, shf);
            dwarf_line_str_section->sh_entsize = 1;
            dwarf_line_str_section->sh_addralign = 1;
        }
        s1->dwhi = s1->nb_sections;
    }
}

/* ------------------------------------------------------------------------- */
#define dwarf_data1(s,data) \
        (*(uint8_t*)section_ptr_add((s), 1) = (data))
#define dwarf_data2(s,data) \
        write16le(section_ptr_add((s), 2), (data))
#define dwarf_data4(s,data) \
        write32le(section_ptr_add((s), 4), (data))
#define dwarf_data8(s,data) \
        write64le(section_ptr_add((s), 8), (data))

static int dwarf_get_section_sym(Section *s)
{
    PECCState *s1 = s->s1;
    return put_elf_sym(symtab_section, 0, 0,
                       ELFW(ST_INFO)(STB_LOCAL, STT_SECTION), 0,
                       s->sh_num, NULL);
}

/* -ffunction-sections: section s's symbol, one per section */
static int dwarf_code_sym(PECCState *s1, Section *s)
{
    if (s->sh_num >= n_code_sec_sym) {
        int n = s->sh_num + 64;
        code_sec_sym = pecc_realloc(code_sec_sym, n * sizeof *code_sec_sym);
        memset(code_sec_sym + n_code_sec_sym, 0, (n - n_code_sec_sym) * sizeof *code_sec_sym);
        n_code_sec_sym = n;
    }
    if (!code_sec_sym[s->sh_num])
        code_sec_sym[s->sh_num] = dwarf_get_section_sym(s);
    return code_sec_sym[s->sh_num];
}

/* pecc: a relocation of the field at the end of s to sym + value;
   returns what the field holds. Where relocations are RELA the value is
   the addend and the field 0, as the ABI has it: GNU ld and other linkers take
   the addend and ignore the field (pecc's linker adds the two). */
static addr_t dwarf_reloc(Section *s, int sym, int rel, addr_t value)
{
    PECCState *s1 = s->s1;
#if SHT_RELX == SHT_RELA
    put_elf_reloca(symtab_section, s, s->data_offset, rel, sym, value);
    return 0;
#else
    put_elf_reloca(symtab_section, s, s->data_offset, rel, sym, 0);
    return value;
#endif
}

/* pecc: the field itself, size 4 or 8 (not inside dwarf_data4/8's
   argument: their section_ptr_add may come first) */
static void dwarf_reloc_data(Section *s, int sym, int rel, addr_t value, int size)
{
    addr_t field = dwarf_reloc(s, sym, rel, value);
    if (size == 8)
        dwarf_data8(s, field);
    else
        dwarf_data4(s, field);
}

static void free_str(struct dwarf_str_hash **str)
{
    int i;

    for (i = 0; i < N_STR_HASH; i++) {
       while (str[i]) {
           struct dwarf_str_hash *next = str[i]->next;

           pecc_free(str[i]);
           str[i] = next;
       }
    }
}

static unsigned str_hash(const char *s)
{
    unsigned h = 5381;

    while (*s)
       h += (*s++ & 0xffu) + h * 31;
    return h;
}

static void dwarf_string(Section *s, Section *dw, int sym, const char *str)
{
    PECCState *s1 = s->s1;
    int len, hash = str_hash(str) % N_STR_HASH;
    char *ptr;
    struct dwarf_str_hash *new_hash;
    struct dwarf_str_hash **dw_hash =
        dw == dwarf_str_section ? dwarf_str : dwarf_line_str;

    len = strlen(str) + 1;
    new_hash = dw_hash[hash];
    while (new_hash) {
        if (new_hash->len == len &&
            !memcmp(str, dw->data + new_hash->data_offset, len))
            break;
        new_hash = new_hash->next;
    }
    if (new_hash == NULL) {
        unsigned long offset = dw->data_offset;

        new_hash = dw_hash[hash];
        while (new_hash) {
            unsigned long n = new_hash->data_offset + new_hash->len - len;

            if (new_hash->len > len &&
                !memcmp(str, dw->data + n, len)) {
                offset = n;
                break;
            }
            new_hash = new_hash->next;
        }
        if (new_hash == NULL) {
            ptr = section_ptr_add(dw, len);
            memmove(ptr, str, len);
        }
        new_hash = (struct dwarf_str_hash *)
            pecc_malloc(sizeof(struct dwarf_str_hash));
        new_hash->len = len;
        new_hash->data_offset = offset;
        new_hash->next = dw_hash[hash];
        dw_hash[hash] = new_hash;
    }
    put_elf_reloca(symtab_section, s, s->data_offset, R_DATA_32DW, sym,
                   PTR_SIZE == 4 ? 0 : new_hash->data_offset);
    dwarf_data4(s, PTR_SIZE == 4 ? new_hash->data_offset : 0);
}

static void dwarf_strp(Section *s, const char *str)
{
    PECCState *s1 = s->s1;
    dwarf_string(s, dwarf_str_section, dwarf_sym.str, str);
}

static void dwarf_line_strp(Section *s, const char *str)
{
    PECCState *s1 = s->s1;
    dwarf_string(s, dwarf_line_str_section, dwarf_sym.line_str, str);
}

static void dwarf_line_op(PECCState *s1, unsigned char op)
{
    if (dwarf_line.line_size >= dwarf_line.line_max_size) {
        dwarf_line.line_max_size += 1024;
        dwarf_line.line_data =
            (unsigned char *)pecc_realloc(dwarf_line.line_data,
                                         dwarf_line.line_max_size);
    }
    dwarf_line.line_data[dwarf_line.line_size++] = op;
}

static void dwarf_file(PECCState *s1)
{
    int i, j;
    char *filename;
    int index_offset = s1->dwarf < 5;

    if (!strcmp(file->filename, "<command line>")) {
        dwarf_line.cur_file = 1;
        return;
    }
    filename = strrchr(file->filename, '/');
    if (filename == NULL) {
        for (i = 1; i < dwarf_line.filename_size; i++)
            if (dwarf_line.filename_table[i].dir_entry == 0 &&
                strcmp(dwarf_line.filename_table[i].name,
                       file->filename) == 0) {
                    dwarf_line.cur_file = i + index_offset;
                    return;
                }
        i = -index_offset;
        filename = file->filename;
    } else {
        char *undo = filename;
        char *dir = file->filename;

        *filename++ = '\0';
        for (i = 0; i < dwarf_line.dir_size; i++)
            if (strcmp(dwarf_line.dir_table[i], dir) == 0) {
                for (j = 1; j < dwarf_line.filename_size; j++)
                    if (dwarf_line.filename_table[j].dir_entry - index_offset
                        == i &&
                        strcmp(dwarf_line.filename_table[j].name,
                               filename) == 0) {
                        *undo = '/';
                        dwarf_line.cur_file = j + index_offset;
                        return;
                    }
                break;
            }
        if (i == dwarf_line.dir_size) {
            dwarf_line.dir_size++;
            dwarf_line.dir_table =
                (char **) pecc_realloc(dwarf_line.dir_table,
                                      dwarf_line.dir_size *
                                      sizeof (char *));
            dwarf_line.dir_table[i] = pecc_strdup(dir);
        }
        *undo = '/';
    }
    dwarf_line.filename_table =
        (struct dwarf_filename_struct *)
        pecc_realloc(dwarf_line.filename_table,
                    (dwarf_line.filename_size + 1) *
                    sizeof (struct dwarf_filename_struct));
    dwarf_line.filename_table[dwarf_line.filename_size].dir_entry =
        i + index_offset;
    dwarf_line.filename_table[dwarf_line.filename_size].name =
        pecc_strdup(filename);
    dwarf_line.cur_file = dwarf_line.filename_size++ + index_offset;
    return;
}

#if 0
static int dwarf_uleb128_size (unsigned long long value)
{
    int size =  0;

    do {
        value >>= 7;
        size++;
    } while (value != 0);
    return size;
}
#endif

static int dwarf_sleb128_size (long long value)
{
    int size =  0;
    long long end = value >> 63;
    unsigned char last = end & 0x40;
    unsigned char byte;

    do {
        byte = value & 0x7f;
        value >>= 7;
        size++;
    } while (value != end || (byte & 0x40) != last);
    return size;
}

static void dwarf_uleb128 (Section *s, unsigned long long value)
{
    do {
        unsigned char byte = value & 0x7f;

        value >>= 7;
        dwarf_data1(s, byte | (value ? 0x80 : 0));
    } while (value != 0);
}

static void dwarf_sleb128 (Section *s, long long value)
{
    int more;
    long long end = value >> 63;
    unsigned char last = end & 0x40;

    do {
        unsigned char byte = value & 0x7f;

        value >>= 7;
        more = value != end || (byte & 0x40) != last;
        dwarf_data1(s, byte | (0x80 * more));
    } while (more);
}

static void dwarf_uleb128_op (PECCState *s1, unsigned long long value)
{
    do {
        unsigned char byte = value & 0x7f;

        value >>= 7;
        dwarf_line_op(s1, byte | (value ? 0x80 : 0));
    } while (value != 0);
}

static void dwarf_sleb128_op (PECCState *s1, long long value)
{
    int more;
    long long end = value >> 63;
    unsigned char last = end & 0x40;

    do {
        unsigned char byte = value & 0x7f;

        value >>= 7;
        more = value != end || (byte & 0x40) != last;
        dwarf_line_op(s1, byte | (0x80 * more));
    } while (more);
}

/* -ffunction-sections: the open sequence ends at end, an offset in its
   section (one past its code) */
static void dwarf_line_end_seq(PECCState *s1, addr_t end)
{
    if (!dwarf_line.seq)
        return;
    if (end > dwarf_line.last_pc) {
        dwarf_line_op(s1, DW_LNS_advance_pc);
        dwarf_uleb128_op(s1, (end - dwarf_line.last_pc) / DWARF_MIN_INSTR_LEN);
    }
    dwarf_line_op(s1, 0); // extended
    dwarf_uleb128_op(s1, 1); // extended size
    dwarf_line_op(s1, DW_LNE_end_sequence);
    dwarf_line.seq = NULL;
}

/* the IR: an event of the line program at pc (offset in the section) */
enum { IR_DBG_SEQ, IR_DBG_ROW, IR_DBG_PROLOGUE, IR_DBG_EPILOGUE };
static void ir_dbg_note(PECCState *s1, int kind, int pc, int file, int line)
{
    struct ir_dbg_ev *e;
    if (!s1->dState->ir.on)
        return;
    if (s1->dState->ir.n >= s1->dState->ir.a) {
        s1->dState->ir.a = s1->dState->ir.a ? 2 * s1->dState->ir.a : 64;
        s1->dState->ir.ev = pecc_realloc(s1->dState->ir.ev,
                                         s1->dState->ir.a * sizeof *s1->dState->ir.ev);
    }
    e = &s1->dState->ir.ev[s1->dState->ir.n++];
    e->kind = kind, e->pc = pc, e->file = file, e->line = line;
}

/* -ffunction-sections: a sequence from ind in cur_text_section, the one
   open ended where its section's code ends now */
static void dwarf_line_begin_seq(PECCState *s1)
{
    struct dwarf_line_fix *fx;
    int i;

    ir_dbg_note(s1, IR_DBG_SEQ, ind, 0, 0);
    if (dwarf_line.seq)
        dwarf_line_end_seq(s1, dwarf_line.seq->data_offset);
    dwarf_line_op(s1, 0); // extended
    dwarf_uleb128_op(s1, 1 + PTR_SIZE); // extended size
    dwarf_line_op(s1, DW_LNE_set_address);
    dwarf_line.fix = pecc_realloc(dwarf_line.fix,
                                  (dwarf_line.nfix + 1) * sizeof *dwarf_line.fix);
    fx = &dwarf_line.fix[dwarf_line.nfix++];
    fx->offset = dwarf_line.line_size;
    fx->sym = dwarf_code_sym(s1, cur_text_section);
    fx->addend = ind;
    for (i = 0; i < PTR_SIZE; i++)
        dwarf_line_op(s1, 0);
    dwarf_line.seq = cur_text_section;
    /* the state machine's registers start again */
    dwarf_line.last_pc = ind;
    dwarf_line.last_line = 1;
    dwarf_line.last_file = 0;
    last_line_num = 0;
}

#if PECC_EH_FRAME
ST_FUNC void pecc_eh_frame_start(PECCState *s1)
{
    if (!s1->unwind_tables)
        return;
    eh_frame_section = new_section(s1, ".eh_frame", SHT_PROGBITS, SHF_ALLOC);

    s1->eh_start = eh_frame_section->data_offset;
    dwarf_data4(eh_frame_section, 0); // length
    dwarf_data4(eh_frame_section, 0); // CIE ID
    dwarf_data1(eh_frame_section, 1); // Version
    dwarf_data1(eh_frame_section, 'z'); // Augmentation String
    dwarf_data1(eh_frame_section, 'R');
    dwarf_data1(eh_frame_section, 0);
#if defined PECC_TARGET_X86_64
    dwarf_uleb128(eh_frame_section, 1); // code_alignment_factor
    dwarf_sleb128(eh_frame_section, -8); // data_alignment_factor
    dwarf_uleb128(eh_frame_section, 16); // return address column
    dwarf_uleb128(eh_frame_section, 1); // Augmentation len
    dwarf_data1(eh_frame_section, FDE_ENCODING);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa);
    dwarf_uleb128(eh_frame_section, 7); // r7 (rsp)
    dwarf_uleb128(eh_frame_section, 8); // ofs 8
    dwarf_data1(eh_frame_section, DW_CFA_offset + 16); // r16 (rip)
    dwarf_uleb128(eh_frame_section, 1); // cfa-8
#elif defined PECC_TARGET_ARM64
    dwarf_uleb128(eh_frame_section, 4); // code_alignment_factor
    dwarf_sleb128(eh_frame_section, -8); // data_alignment_factor
    dwarf_uleb128(eh_frame_section, 30); // return address column
    dwarf_uleb128(eh_frame_section, 1); // Augmentation len
    dwarf_data1(eh_frame_section, FDE_ENCODING);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa);
    dwarf_uleb128(eh_frame_section, 31); // x31 (sp)
    dwarf_uleb128(eh_frame_section, 0); // ofs 0
#endif
    while ((eh_frame_section->data_offset - s1->eh_start) & 3)
        dwarf_data1(eh_frame_section, DW_CFA_nop);
    write32le(eh_frame_section->data + s1->eh_start, // length
              eh_frame_section->data_offset - s1->eh_start - 4);
}

#if defined PECC_TARGET_X86_64
/* Whether the function's code ends with leave, ret, where the last row of
   its FDE (the CFA rsp + 8 at the ret) belongs. The one-pass code's does;
   the IR's ends where its last block does: a call that does not return
   (abort, pthread_exit, the stack protector's failure) or a jump, and the
   frame's rules then hold to the end. The row there gave the unwinder no
   frame for such a call (it reads the row of the call's last byte):
   pthread_exit through one crashed, a debugger's backtrace from abort
   stopped. The last two bytes say it: no other instruction a function
   ends with (a call, a jump, ud2) ends in c9 c3 */
static int cfi_ends_ret(PECCState *s1, int size)
{
    unsigned char *p = cur_text_section->data + func_ind + size;
    return !ir_rewritten || (size >= 2 && p[-1] == 0xc3 && p[-2] == 0xc9);
}
#endif

static void pecc_debug_frame_end(PECCState *s1, int size)
{
    int eh_section_sym;
    unsigned long fde_start;

    if (!eh_frame_section)
        return;
    /* -ffunction-sections: against the function's own section */
    eh_section_sym = dwarf_get_section_sym(
        s1->function_sections && cur_text_section ? cur_text_section : text_section);
    fde_start = eh_frame_section->data_offset;
    dwarf_data4(eh_frame_section, 0); // length
    dwarf_data4(eh_frame_section,
                fde_start - s1->eh_start + 4); // CIE Pointer
#if defined PECC_TARGET_X86_64
    dwarf_reloc_data(eh_frame_section, eh_section_sym, R_X86_64_PC32,
                     func_ind, 4); // PC Begin
#elif defined PECC_TARGET_ARM64
    dwarf_reloc_data(eh_frame_section, eh_section_sym, R_AARCH64_PREL32,
                     func_ind, 4); // PC Begin
#endif
    dwarf_data4(eh_frame_section, size); // PC Range
    dwarf_data1(eh_frame_section, 0); // Augmentation Length
#if defined PECC_TARGET_X86_64
    if (ir_noframe)
        goto cfa_done; /* -fopt-irleaf: the CIE's rsp + 8 throughout */
    if (ir_wrap_pro) {
        /* -fopt-irwrap: the CIE's rsp + 8 up to the push */
        dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
        dwarf_data4(eh_frame_section, ir_wrap_pro);
    }
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc + 1);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa_offset);
    dwarf_uleb128(eh_frame_section, 16);
    dwarf_data1(eh_frame_section, DW_CFA_offset + 6); // r6 (rbp)
    dwarf_uleb128(eh_frame_section, 2); // cfa-16
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc + 3);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa_register);
    dwarf_uleb128(eh_frame_section, 6); // r6 (rbp)
    if (ir_wrap_pro) {
        /* -fopt-irwrap: the return without the frame as the entry's, then
           the frame's rules again; the last leave's ret, when the function
           ends with it */
        int at = ir_wrap_pro + 4;
        dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
        dwarf_data4(eh_frame_section, ir_wrap_r0 - at);
        dwarf_data1(eh_frame_section, DW_CFA_remember_state);
        dwarf_data1(eh_frame_section, DW_CFA_def_cfa);
        dwarf_uleb128(eh_frame_section, 7); // r7 (rsp)
        dwarf_uleb128(eh_frame_section, 8); // ofs 8
        dwarf_data1(eh_frame_section, DW_CFA_restore + 6); // r6 (rbp)
        dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
        dwarf_data4(eh_frame_section, ir_wrap_r1 - ir_wrap_r0);
        dwarf_data1(eh_frame_section, DW_CFA_restore_state);
        if (ir_wrap_r1 + 1 >= size || !cfi_ends_ret(s1, size))
            goto cfa_done;
        dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
        dwarf_data4(eh_frame_section, size - 1 - ir_wrap_r1);
        goto wrap_end;
    }
#ifdef PECC_REGVARS
    {
        /* pecc, OPTI_REGVARS: the callee-saved registers of the
           register variables, in the frame from after their saves (before,
           and while saving, each still holds its value) to leave (their
           loads back end right before it) */
        int slots[16], at, i;
        unsigned m = ir_rewritten ? 0 : rv_cfi(slots, &at); /* the IR: never written */
        if (m) {
            dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
            dwarf_data4(eh_frame_section, at - 4);
            for (i = 0; i < 16; i++)
                if (m >> i & 1) {
                    dwarf_data1(eh_frame_section, DW_CFA_offset + i);
                    dwarf_uleb128(eh_frame_section, (16 - slots[i]) / 8); // cfa+slot-16
                }
            dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
            dwarf_data4(eh_frame_section, size - 2 - at);
            for (i = 0; i < 16; i++)
                if (m >> i & 1)
                    dwarf_data1(eh_frame_section, DW_CFA_restore + i);
            dwarf_data1(eh_frame_section, DW_CFA_advance_loc + 1);
            goto rv_cfi_done;
        }
    }
#endif
    if (!cfi_ends_ret(s1, size))
        goto cfa_done; /* (the frame's rules to the end) */
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
    dwarf_data4(eh_frame_section, size - 5);
#ifdef PECC_REGVARS
  rv_cfi_done:
#endif
  wrap_end:
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa);
    dwarf_uleb128(eh_frame_section, 7); // r7 (rsp)
    dwarf_uleb128(eh_frame_section, 8); // ofs 8
#elif defined PECC_TARGET_ARM64
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc + 1);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa_offset);
    dwarf_uleb128(eh_frame_section, 224);
    dwarf_data1(eh_frame_section, DW_CFA_offset + 29); // x29 (fp)
    dwarf_uleb128(eh_frame_section, 28); // cfa-224
    dwarf_data1(eh_frame_section, DW_CFA_offset + 30); // x30 (lr)
    dwarf_uleb128(eh_frame_section, 27); // cfa-216
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc + 3);
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa_offset);
    dwarf_uleb128(eh_frame_section, 224 + ((-loc + 15) & ~15));
    dwarf_data1(eh_frame_section, DW_CFA_advance_loc4);
    dwarf_data4(eh_frame_section, size / 4 - 5);
    dwarf_data1(eh_frame_section, DW_CFA_restore + 30); // x30 (lr)
    dwarf_data1(eh_frame_section, DW_CFA_restore + 29); // x29 (fp)
    dwarf_data1(eh_frame_section, DW_CFA_def_cfa_offset);
    dwarf_uleb128(eh_frame_section, 0);
#endif
#if defined PECC_TARGET_X86_64
  cfa_done:
#endif
    while ((eh_frame_section->data_offset - fde_start) & 3)
        dwarf_data1(eh_frame_section, DW_CFA_nop);
    write32le(eh_frame_section->data + fde_start, // length
              eh_frame_section->data_offset - fde_start - 4);
}

#if defined PECC_TARGET_X86_64
/* OPTI_IRPROFILE (PECC-IR.md 9): a function's cold part, size
   bytes at off in section s, run inside the function's frame: the CFA
   rbp + 16, rbp saved at CFA - 16 (the return address at CFA - 8, the CIE's) */
ST_FUNC void pecc_debug_frame_cold(PECCState *s1, Section *s, int off, int size)
{
    unsigned long fde_start;
    int sym;
    if (!eh_frame_section)
        return;
    sym = dwarf_get_section_sym(s);
    fde_start = eh_frame_section->data_offset;
    dwarf_data4(eh_frame_section, 0); // length
    dwarf_data4(eh_frame_section, fde_start - s1->eh_start + 4); // CIE Pointer
    dwarf_reloc_data(eh_frame_section, sym, R_X86_64_PC32, off, 4); // PC Begin
    dwarf_data4(eh_frame_section, size); // PC Range
    dwarf_data1(eh_frame_section, 0); // Augmentation Length
    if (!ir_noframe) { /* (-fopt-irleaf: the CIE's rsp + 8) */
        dwarf_data1(eh_frame_section, DW_CFA_def_cfa);
        dwarf_uleb128(eh_frame_section, 6); // r6 (rbp)
        dwarf_uleb128(eh_frame_section, 16);
        dwarf_data1(eh_frame_section, DW_CFA_offset + 6); // r6 (rbp)
        dwarf_uleb128(eh_frame_section, 2); // cfa-16
    }
    while ((eh_frame_section->data_offset - fde_start) & 3)
        dwarf_data1(eh_frame_section, DW_CFA_nop);
    write32le(eh_frame_section->data + fde_start, // length
              eh_frame_section->data_offset - fde_start - 4);
}
#endif

ST_FUNC void pecc_eh_frame_end(PECCState *s1)
{
    if (!eh_frame_section)
        return;
    dwarf_data4(eh_frame_section, 0);
}

struct eh_search_table {
    uint32_t pc_offset;
    uint32_t fde_offset;
};

static int sort_eh_table(const void *a, const void *b)
{
    uint32_t pc1 = ((const struct eh_search_table *)a)->pc_offset;
    uint32_t pc2 = ((const struct eh_search_table *)b)->pc_offset;

    return pc1 < pc2 ? -1 : pc1 > pc2 ? 1 : 0;
}

ST_FUNC void pecc_eh_frame_hdr(PECCState *s1, int final)
{
    int count = 0, offset;
    unsigned long count_offset, tab_offset;
    unsigned char *ln, *end;
    unsigned int last_cie_offset = 0xffffffff;

    if (!eh_frame_section || !eh_frame_section->data_offset)
        return;
    if (final && !eh_frame_hdr_section)
        return;
    if (final == 0)
        eh_frame_hdr_section =
            new_section(s1, ".eh_frame_hdr", SHT_PROGBITS, SHF_ALLOC);
    eh_frame_hdr_section->data_offset = 0;
    dwarf_data1(eh_frame_hdr_section, 1); // Version
    // Pointer Encoding Format
    dwarf_data1(eh_frame_hdr_section, DW_EH_PE_sdata4 | DW_EH_PE_pcrel);
    // Count Encoding Format
    dwarf_data1(eh_frame_hdr_section, DW_EH_PE_udata4 | DW_EH_PE_absptr);
    // Table Encoding Format
    dwarf_data1(eh_frame_hdr_section, DW_EH_PE_sdata4 | DW_EH_PE_datarel);
    offset = eh_frame_section->sh_addr -
             eh_frame_hdr_section->sh_addr -
             eh_frame_hdr_section->data_offset;
    dwarf_data4(eh_frame_hdr_section, offset); // eh_frame_ptr
    // Count
    count_offset = eh_frame_hdr_section->data_offset;
    dwarf_data4(eh_frame_hdr_section, 0);
    tab_offset = eh_frame_hdr_section->data_offset;
    ln = eh_frame_section->data;
    end = eh_frame_section->data + eh_frame_section->data_offset;
    while (ln < end) {
        unsigned char *fde = ln, *rd = ln;
        unsigned int cie_offset, version, length = dwarf_read_4(rd, end);
        unsigned int pc_offset, fde_offset;

        if (length == 0)
            goto next;
        cie_offset = dwarf_read_4(rd, end);
        if (cie_offset == 0)
            goto next;
        if (cie_offset != last_cie_offset) {
            unsigned char *cie = rd - cie_offset + 4;

            if (cie < eh_frame_section->data)
                goto next;
            version = dwarf_read_1(cie, end);
            if ((version == 1 || version == 3) &&
                dwarf_read_1(cie, end) == 'z' && // Augmentation String
                dwarf_read_1(cie, end) == 'R' &&
                dwarf_read_1(cie, end) == 0) {
                dwarf_read_uleb128(&cie, end); // code_alignment_factor
                dwarf_read_sleb128(&cie, end); // data_alignment_factor
                dwarf_read_1(cie, end); // return address column
                if (dwarf_read_uleb128(&cie, end) == 1 &&
                    dwarf_read_1(cie, end) == FDE_ENCODING) {
                    last_cie_offset = cie_offset;
                } else
                    goto next;
            } else
                goto next;
        }
        count++;
        fde_offset = eh_frame_section->sh_addr +
                     (fde - eh_frame_section->data) -
                     eh_frame_hdr_section->sh_addr;
        pc_offset = dwarf_read_4(rd, end) + fde_offset + 8;
        dwarf_data4(eh_frame_hdr_section, pc_offset);
        dwarf_data4(eh_frame_hdr_section, fde_offset);
next:
        ln += length + 4;
    }
    add32le(eh_frame_hdr_section->data + count_offset, count);
    qsort(eh_frame_hdr_section->data + tab_offset, count,
          sizeof(struct eh_search_table), sort_eh_table);
}
#endif

/* start of translation unit info */
ST_FUNC void pecc_debug_start(PECCState *s1)
{
    int i;
    char buf[512];
    char *filename;

    /* we might currently #include the <command-line> */
    filename = file->prev ? file->prev->filename : file->filename;

    /* an elf symbol of type STT_FILE must be put so that STB_LOCAL
       symbols can be safely used */
    put_elf_sym(symtab_section, 0, 0,
                ELFW(ST_INFO)(STB_LOCAL, STT_FILE), 0,
                SHN_ABS, filename);

    if (s1->do_debug) {
        /* put a "mapping symbol" '$a' for llvm-objdump etc. tools needed
           to make them disassemble again when crt1.o had a '$d' before */
        put_elf_sym(symtab_section, text_section->data_offset, 0,
            ELFW(ST_INFO)(STB_LOCAL, STT_NOTYPE), 0,
            text_section->sh_num, "$a");

        new_file = last_line_num = 0;
        debug_next_type = N_DEFAULT_DEBUG;
        debug_hash_global = NULL;
        debug_hash_local = NULL;
        debug_forw_hash_global = NULL;
        debug_forw_hash_local = NULL;
        n_debug_hash_global = 0;
        n_debug_hash_local = 0;
        n_debug_forw_hash_global = 0;
        n_debug_forw_hash_local = 0;

        pecc_getcwd(buf, sizeof(buf));

        if (s1->dwarf) {
            int start_abbrev;
            unsigned char *ptr;
            char *undo;

            /* dwarf_abbrev */
            start_abbrev = dwarf_abbrev_section->data_offset;
            ptr = section_ptr_add(dwarf_abbrev_section, sizeof(dwarf_abbrev_init));
            memcpy(ptr, dwarf_abbrev_init, sizeof(dwarf_abbrev_init));
            if (DWARF_SECTIONS) {
                /* the unit's code is in many sections: DW_AT_ranges
                   (.debug_rnglists, before DWARF 5 .debug_ranges) where
                   DW_AT_high_pc was, DW_AT_low_pc 0 their base */
                unsigned char *a = ptr + 3;
                while (a[0] != DW_AT_high_pc)
                    a += 2;
                a[0] = DW_AT_ranges;
                a[1] = DW_FORM_sec_offset;
            }

            if (s1->dwarf < 5) {
                while (*ptr) {
                    ptr += 3;
                    while (*ptr) {
                        if (ptr[1] == DW_FORM_line_strp)
                            ptr[1] = DW_FORM_strp;
                        if (s1->dwarf < 4) {
                            /* These are compatable for DW_TAG_compile_unit
                               DW_AT_stmt_list. */
                            if  (ptr[1] == DW_FORM_sec_offset)
                                 ptr[1] = DW_FORM_data4;
                            /* This code uses only size < 0x80 so these are
                               compatible. */
                            if  (ptr[1] == DW_FORM_exprloc)
                                 ptr[1] = DW_FORM_block1;
                        }
                        ptr += 2;
                    }
                    ptr += 2;
                }
            }

            dwarf_sym.info = dwarf_get_section_sym(dwarf_info_section);
            dwarf_sym.abbrev = dwarf_get_section_sym(dwarf_abbrev_section);
            dwarf_sym.line = dwarf_get_section_sym(dwarf_line_section);
            dwarf_sym.str = dwarf_get_section_sym(dwarf_str_section);
            if (pecc_state->dwarf >= 5)
                dwarf_sym.line_str = dwarf_get_section_sym(dwarf_line_str_section);
            else {
                dwarf_line_str_section = dwarf_str_section;
                dwarf_sym.line_str = dwarf_sym.str;
            }
            section_sym = dwarf_get_section_sym(text_section);
            pecc_free(code_sec_sym);
            code_sec_sym = NULL;
            n_code_sec_sym = 0;
            dwarf_info.func_sym = section_sym;

            /* dwarf_info */
            dwarf_info.start = dwarf_info_section->data_offset;
            dwarf_data4(dwarf_info_section, 0); // size
            dwarf_data2(dwarf_info_section, s1->dwarf); // version
            if (s1->dwarf >= 5) {
                dwarf_data1(dwarf_info_section, DW_UT_compile); // unit type
                dwarf_data1(dwarf_info_section, PTR_SIZE);
                dwarf_reloc_data(dwarf_info_section, dwarf_sym.abbrev,
                                 R_DATA_32DW, start_abbrev, 4);
            } else {
                dwarf_reloc_data(dwarf_info_section, dwarf_sym.abbrev,
                                 R_DATA_32DW, start_abbrev, 4);
                dwarf_data1(dwarf_info_section, PTR_SIZE);
            }

            dwarf_data1(dwarf_info_section, DWARF_ABBREV_COMPILE_UNIT);
            dwarf_strp(dwarf_info_section, "pecc " PECC_VERSION);
            dwarf_data1(dwarf_info_section, s1->cversion >= 201112 ? DW_LANG_C11 : DW_LANG_C99);
            dwarf_line_strp(dwarf_info_section, filename);
            dwarf_line_strp(dwarf_info_section, buf);
            if (DWARF_SECTIONS) {
                Section *rs = find_section(s1, s1->dwarf >= 5 ? ".debug_rnglists"
                                                              : ".debug_ranges");
#if PTR_SIZE == 4
                dwarf_data4(dwarf_info_section, 0); // low pc
#else
                dwarf_data8(dwarf_info_section, 0); // low pc
#endif
                /* the list, made at the end, is the section's first
                   (after the header of .debug_rnglists) */
                dwarf_info.ranges = rs->data_offset + (s1->dwarf >= 5 ? 12 : 0);
                dwarf_reloc_data(dwarf_info_section, dwarf_get_section_sym(rs),
                                 R_DATA_32DW, dwarf_info.ranges, 4); // ranges
            } else {
            dwarf_reloc_data(dwarf_info_section, section_sym, R_DATA_PTR,
                             ind, PTR_SIZE); // low pc
#if PTR_SIZE == 4
            dwarf_data4(dwarf_info_section, 0); // high pc
#else
            dwarf_data8(dwarf_info_section, 0); // high pc
#endif
            }
            dwarf_reloc_data(dwarf_info_section, dwarf_sym.line, R_DATA_32DW,
                             dwarf_line_section->data_offset, 4); // stmt_list

            /* dwarf_line */
            dwarf_line.start = dwarf_line_section->data_offset;
            dwarf_data4(dwarf_line_section, 0); // length
            dwarf_data2(dwarf_line_section, s1->dwarf); // version
            if (s1->dwarf >= 5) {
                dwarf_data1(dwarf_line_section, PTR_SIZE); // address size
                dwarf_data1(dwarf_line_section, 0); // segment selector
            }
            dwarf_data4(dwarf_line_section, 0); // prologue Length
            dwarf_data1(dwarf_line_section, DWARF_MIN_INSTR_LEN);
            if (s1->dwarf >= 4)
                dwarf_data1(dwarf_line_section, 1); // maximum ops per instruction
            dwarf_data1(dwarf_line_section, 1); // Initial value of 'is_stmt'
            dwarf_data1(dwarf_line_section, DWARF_LINE_BASE);
            dwarf_data1(dwarf_line_section, DWARF_LINE_RANGE);
            dwarf_data1(dwarf_line_section, DWARF_OPCODE_BASE);
            ptr = section_ptr_add(dwarf_line_section, sizeof(dwarf_line_opcodes));
            memcpy(ptr, dwarf_line_opcodes, sizeof(dwarf_line_opcodes));
            undo = strrchr(filename, '/');
            if (undo)
                *undo = 0;
            dwarf_line.dir_size = 1 + (undo != NULL);
            dwarf_line.dir_table = (char **) pecc_malloc(sizeof (char *) *
                                                        dwarf_line.dir_size);
            dwarf_line.dir_table[0] = pecc_strdup(buf);
            if (undo)
                dwarf_line.dir_table[1] = pecc_strdup(filename);
            dwarf_line.filename_size = 2;
            dwarf_line.filename_table =
                (struct dwarf_filename_struct *)
                pecc_malloc(2*sizeof (struct dwarf_filename_struct));
            dwarf_line.filename_table[0].dir_entry = 0;
            if (undo) {
                dwarf_line.filename_table[0].name = pecc_strdup(undo + 1);
                dwarf_line.filename_table[1].dir_entry = 1;
                dwarf_line.filename_table[1].name = pecc_strdup(undo + 1);
                *undo = '/';
            } else {
                dwarf_line.filename_table[0].name = pecc_strdup(filename);
                dwarf_line.filename_table[1].dir_entry = 0;
                dwarf_line.filename_table[1].name = pecc_strdup(filename);
            }
            dwarf_line.line_size = dwarf_line.line_max_size = 0;
            dwarf_line.line_data = NULL;
            dwarf_line.cur_file = 1;
            dwarf_line.last_file = 0;
            dwarf_line.last_pc = 0;
            dwarf_line.last_line = 1;
            dwarf_line.seq = NULL;
            dwarf_line.fix = NULL;
            dwarf_line.nfix = 0;
            if (!DWARF_SECTIONS) {
            dwarf_line_op(s1, 0); // extended
            dwarf_uleb128_op(s1, 1 + PTR_SIZE); // extended size
            dwarf_line_op(s1, DW_LNE_set_address);
            for (i = 0; i < PTR_SIZE; i++)
                dwarf_line_op(s1, 0);
            }
            memset(&dwarf_info.base_type_used, 0, sizeof(dwarf_info.base_type_used));
        }
        /* we're currently 'including' the <command line> */
        pecc_debug_bincl(s1);
    }
}

static void fix_debug_forw_hash(PECCState *s1, int global, int start);

/* -ffunction-sections: a section of the unit's code (in its ranges,
   aranges): allocated and executable, not private (OPTI_COLD's), not
   empty */
static int dwarf_code_section(Section *s)
{
    return s && (s->sh_flags & (SHF_ALLOC | SHF_EXECINSTR)) == (SHF_ALLOC | SHF_EXECINSTR)
        && !(s->sh_flags & SHF_PRIVATE) && s->data_offset;
}

/* -ffunction-sections: the unit's DW_AT_ranges, a range per section of
   code, at dwarf_info.ranges (DWARF 5: .debug_rnglists, DW_RLE_start_length;
   before: .debug_ranges, begin and end, from the unit's base 0) */
static void dwarf_ranges(PECCState *s1)
{
    Section *rs = find_section(s1, s1->dwarf >= 5 ? ".debug_rnglists" : ".debug_ranges");
    int i, start = rs->data_offset;

    if (s1->dwarf >= 5) {
        dwarf_data4(rs, 0); // unit length
        dwarf_data2(rs, 5); // version
        dwarf_data1(rs, PTR_SIZE); // address size
        dwarf_data1(rs, 0); // segment selector size
        dwarf_data4(rs, 0); // offset entry count
    }
    if (rs->data_offset != dwarf_info.ranges)
        pecc_error_noabort("internal compiler error: %s written to (DWARF ranges)", rs->name);
    for (i = 1; i < s1->nb_sections; i++) {
        Section *cs = s1->sections[i];
        int sym;
        if (!dwarf_code_section(cs))
            continue;
        sym = dwarf_code_sym(s1, cs);
        if (s1->dwarf >= 5) {
            dwarf_data1(rs, DW_RLE_start_length);
            dwarf_reloc_data(rs, sym, R_DATA_PTR, 0, PTR_SIZE);
            dwarf_uleb128(rs, cs->data_offset);
        } else {
            dwarf_reloc_data(rs, sym, R_DATA_PTR, 0, PTR_SIZE);
            dwarf_reloc_data(rs, sym, R_DATA_PTR, cs->data_offset, PTR_SIZE);
        }
    }
    if (s1->dwarf >= 5) {
        dwarf_data1(rs, DW_RLE_end_of_list);
        write32le(rs->data + start, rs->data_offset - start - 4);
    } else {
#if PTR_SIZE == 4
        dwarf_data4(rs, 0);
        dwarf_data4(rs, 0);
#else
        dwarf_data8(rs, 0);
        dwarf_data8(rs, 0);
#endif
    }
}

/* put end of translation unit info */
ST_FUNC void pecc_debug_end(PECCState *s1)
{
    if (s1->dState) {
        /* the IR's kept events (OPTI_IR) */
        pecc_free(s1->dState->ir.ev);
        pecc_free(s1->dState->ir.dead);
        s1->dState->ir.ev = NULL, s1->dState->ir.n = s1->dState->ir.a = 0;
        s1->dState->ir.dead = NULL, s1->dState->ir.ndead = s1->dState->ir.adead = 0;
    }
    if (!s1->do_debug || debug_next_type == 0)
        return;

    if (debug_info_root)
        pecc_debug_funcend(s1, 0); /* free stuff in case of errors */

    if (s1->dwarf) {
        int i;
        int start_aranges;
        unsigned char *ptr;
        int text_size = text_section->data_offset;

        /* dwarf_info */
        fix_debug_forw_hash(s1, 0, 0);
        fix_debug_forw_hash(s1, 1, 0);
        dwarf_data1(dwarf_info_section, 0);
        ptr = dwarf_info_section->data + dwarf_info.start;
        write32le(ptr, dwarf_info_section->data_offset - dwarf_info.start - 4);
        if (DWARF_SECTIONS)
            dwarf_ranges(s1);
        else
        write32le(ptr + 25 + (s1->dwarf >= 5) + PTR_SIZE, text_size);

        /* dwarf_aranges */
        start_aranges = dwarf_aranges_section->data_offset;
        dwarf_data4(dwarf_aranges_section, 0); // size
        dwarf_data2(dwarf_aranges_section, 2); // version
        dwarf_reloc_data(dwarf_aranges_section, dwarf_sym.info, R_DATA_32DW,
                         dwarf_info.start, 4); // dwarf_info
#if PTR_SIZE == 4
        dwarf_data1(dwarf_aranges_section, 4); // address size
#else
        dwarf_data1(dwarf_aranges_section, 8); // address size
#endif
        dwarf_data1(dwarf_aranges_section, 0); // segment selector size
        dwarf_data4(dwarf_aranges_section, 0); // padding
        if (DWARF_SECTIONS) {
            /* one entry per section of code */
            for (i = 1; i < s1->nb_sections; i++) {
                Section *cs = s1->sections[i];
                if (!dwarf_code_section(cs))
                    continue;
                dwarf_reloc_data(dwarf_aranges_section, dwarf_code_sym(s1, cs),
                                 R_DATA_PTR, 0, PTR_SIZE); // Begin
#if PTR_SIZE == 4
                dwarf_data4(dwarf_aranges_section, cs->data_offset); // Length
#else
                dwarf_data8(dwarf_aranges_section, cs->data_offset); // Length
#endif
            }
#if PTR_SIZE == 4
            dwarf_data4(dwarf_aranges_section, 0); // End list
            dwarf_data4(dwarf_aranges_section, 0); // End list
#else
            dwarf_data8(dwarf_aranges_section, 0); // End list
            dwarf_data8(dwarf_aranges_section, 0); // End list
#endif
        } else {
        dwarf_reloc(dwarf_aranges_section, section_sym, R_DATA_PTR, 0);
#if PTR_SIZE == 4
        dwarf_data4(dwarf_aranges_section, 0); // Begin
        dwarf_data4(dwarf_aranges_section, text_size); // End
        dwarf_data4(dwarf_aranges_section, 0); // End list
        dwarf_data4(dwarf_aranges_section, 0); // End list
#else
        dwarf_data8(dwarf_aranges_section, 0); // Begin
        dwarf_data8(dwarf_aranges_section, text_size); // End
        dwarf_data8(dwarf_aranges_section, 0); // End list
        dwarf_data8(dwarf_aranges_section, 0); // End list
#endif
        }
        ptr = dwarf_aranges_section->data + start_aranges;
        write32le(ptr, dwarf_aranges_section->data_offset - start_aranges - 4);

        /* dwarf_line */
        if (s1->dwarf >= 5) {
            dwarf_data1(dwarf_line_section, 1); /* col */
            dwarf_uleb128(dwarf_line_section, DW_LNCT_path);
            dwarf_uleb128(dwarf_line_section, DW_FORM_line_strp);
            dwarf_uleb128(dwarf_line_section, dwarf_line.dir_size);
            for (i = 0; i < dwarf_line.dir_size; i++)
                dwarf_line_strp(dwarf_line_section, dwarf_line.dir_table[i]);
            dwarf_data1(dwarf_line_section, 2); /* col */
            dwarf_uleb128(dwarf_line_section, DW_LNCT_path);
            dwarf_uleb128(dwarf_line_section, DW_FORM_line_strp);
            dwarf_uleb128(dwarf_line_section, DW_LNCT_directory_index);
            dwarf_uleb128(dwarf_line_section, DW_FORM_udata);
            dwarf_uleb128(dwarf_line_section, dwarf_line.filename_size);
            for (i = 0; i < dwarf_line.filename_size; i++) {
                dwarf_line_strp(dwarf_line_section,
                                dwarf_line.filename_table[i].name);
                dwarf_uleb128(dwarf_line_section,
                              dwarf_line.filename_table[i].dir_entry);
            }
        } else {
            int len;

            for (i = 0; i < dwarf_line.dir_size; i++) {
                len = strlen(dwarf_line.dir_table[i]) + 1;
                ptr = section_ptr_add(dwarf_line_section, len);
                memmove(ptr, dwarf_line.dir_table[i], len);
            }
            dwarf_data1(dwarf_line_section, 0); /* end dir */
            for (i = 0; i < dwarf_line.filename_size; i++) {
                len = strlen(dwarf_line.filename_table[i].name) + 1;
                ptr = section_ptr_add(dwarf_line_section, len);
                memmove(ptr, dwarf_line.filename_table[i].name, len);
                dwarf_uleb128(dwarf_line_section,
                              dwarf_line.filename_table[i].dir_entry);
                dwarf_uleb128(dwarf_line_section, 0); /* time */
                dwarf_uleb128(dwarf_line_section, 0); /* size */
            }
            dwarf_data1(dwarf_line_section, 0); /* end file */
        }
        for (i = 0; i < dwarf_line.dir_size; i++)
            pecc_free(dwarf_line.dir_table[i]);
        pecc_free(dwarf_line.dir_table);
        for (i = 0; i < dwarf_line.filename_size; i++)
            pecc_free(dwarf_line.filename_table[i].name);
        pecc_free(dwarf_line.filename_table);

        if (DWARF_SECTIONS) {
            if (dwarf_line.seq)
                dwarf_line_end_seq(s1, dwarf_line.seq->data_offset);
        } else {
        dwarf_line_op(s1, 0); // extended
        dwarf_uleb128_op(s1, 1); // extended size
        dwarf_line_op(s1, DW_LNE_end_sequence);
        }
        i = (s1->dwarf >= 5) * 2;
        write32le(&dwarf_line_section->data[dwarf_line.start + 6 + i],
                  dwarf_line_section->data_offset - dwarf_line.start - (10 + i));
        if (DWARF_SECTIONS) {
            int base = dwarf_line_section->data_offset;
            if (dwarf_line.line_size) {
                ptr = section_ptr_add(dwarf_line_section, dwarf_line.line_size);
                memcpy(ptr, dwarf_line.line_data, dwarf_line.line_size);
            }
            /* each sequence's DW_LNE_set_address */
            for (i = 0; i < dwarf_line.nfix; i++) {
                struct dwarf_line_fix *fx = &dwarf_line.fix[i];
                addr_t a;
#if SHT_RELX == SHT_RELA
                put_elf_reloca(symtab_section, dwarf_line_section, base + fx->offset,
                               R_DATA_PTR, fx->sym, fx->addend);
                a = 0;
#else
                put_elf_reloca(symtab_section, dwarf_line_section, base + fx->offset,
                               R_DATA_PTR, fx->sym, 0);
                a = fx->addend;
#endif
#if PTR_SIZE == 4
                write32le(dwarf_line_section->data + base + fx->offset, a);
#else
                write64le(dwarf_line_section->data + base + fx->offset, a);
#endif
            }
            pecc_free(dwarf_line.fix);
            dwarf_line.fix = NULL;
            dwarf_line.nfix = 0;
        } else {
        section_ptr_add(dwarf_line_section, 3);
        dwarf_reloc(dwarf_line_section, section_sym, R_DATA_PTR, 0);
        ptr = section_ptr_add(dwarf_line_section, dwarf_line.line_size - 3);
        memmove(ptr - 3, dwarf_line.line_data, dwarf_line.line_size);
        }
        pecc_free(dwarf_line.line_data);
        write32le(dwarf_line_section->data + dwarf_line.start,
                  dwarf_line_section->data_offset - dwarf_line.start - 4);
    }
    free_str (dwarf_str);
    free_str (dwarf_line_str);
    pecc_free (debug_forw_hash_global);
    pecc_free (debug_forw_hash_local);
    pecc_free(debug_hash_global);
    pecc_free(debug_hash_local);
    debug_next_type = 0;
}

static BufferedFile* put_new_file(PECCState *s1)
{
    BufferedFile *f = file;
    /* use upper file if from inline ":asm:" */
    if (f->filename[0] == ':')
        f = f->prev;
    if (f && new_file) {
        new_file = last_line_num = 0;
        dwarf_file(s1);
    }
    return f;
}

/* put alternative filename */
ST_FUNC void pecc_debug_newfile(PECCState *s1)
{
    if (!s1->do_debug)
        return;
    dwarf_file(s1);
    new_file = 1;
}

/* begin of #include */
ST_FUNC void pecc_debug_bincl(PECCState *s1)
{
    if (!s1->do_debug)
        return;
    dwarf_file(s1);
    new_file = 1;
}

/* end of #include */
ST_FUNC void pecc_debug_eincl(PECCState *s1)
{
    if (!s1->do_debug)
        return;
    dwarf_file(s1);
    new_file = 1;
}

static void dwarf_line_row(PECCState *s1, int line_num);

/* generate line number info */
ST_FUNC void pecc_debug_line(PECCState *s1)
{
    BufferedFile *f;

    if (!s1->do_debug)
        return;
    if (DWARF_SECTIONS) {
        /* lines of code in any section of code, a sequence each */
        if (nocode_wanted || !cur_text_section
            || (cur_text_section->sh_flags & (SHF_ALLOC | SHF_EXECINSTR | SHF_PRIVATE))
               != (SHF_ALLOC | SHF_EXECINSTR))
            return;
    } else if (cur_text_section != text_section || nocode_wanted)
        return;
    f = put_new_file(s1);
    if (!f)
        return;
    if (DWARF_SECTIONS && dwarf_line.seq != cur_text_section)
        dwarf_line_begin_seq(s1);
    if (last_line_num == f->line_num)
        return;
    last_line_num = f->line_num;
#ifdef PECC_TARGET_X86_64
    opt_code_mark(ind); /* pecc: an address recorded (OPTI_INPLACE) */
#endif
    ir_dbg_note(s1, IR_DBG_ROW, ind, dwarf_line.cur_file, f->line_num);
    dwarf_line_row(s1, f->line_num);
}

/* a row of the line program: line of dwarf_line.cur_file at ind */
static void dwarf_line_row(PECCState *s1, int line_num)
{
    if (s1->dwarf) {
        int len_pc = (ind - dwarf_line.last_pc) / DWARF_MIN_INSTR_LEN;
        int len_line = line_num - dwarf_line.last_line;
        int n = len_pc * DWARF_LINE_RANGE + len_line + DWARF_OPCODE_BASE - DWARF_LINE_BASE;

        if (dwarf_line.cur_file != dwarf_line.last_file) {
            dwarf_line.last_file = dwarf_line.cur_file;
            dwarf_line_op(s1, DW_LNS_set_file);
            dwarf_uleb128_op(s1, dwarf_line.cur_file);
        }
        /* one row, whatever changed: also where neither did (line 1 at the
           start, another file), and none with only half of the change */
        if (len_line >= DWARF_LINE_BASE && len_line <= (DWARF_OPCODE_BASE + DWARF_LINE_BASE) &&
            n >= DWARF_OPCODE_BASE && n <= 255)
            dwarf_line_op(s1, n);
        else {
            if (len_pc) {
                dwarf_line_op(s1, DW_LNS_advance_pc);
                dwarf_uleb128_op(s1, len_pc);
            }
            if (len_line) {
                dwarf_line_op(s1, DW_LNS_advance_line);
                dwarf_sleb128_op(s1, len_line);
            }
            dwarf_line_op(s1, DW_LNS_copy);
        }
        dwarf_line.last_pc = ind;
        dwarf_line.last_line = line_num;
    }
}

/* the IR: from here to pecc_debug_ir_replay or _end, the line program's
   events are kept */
ST_FUNC void pecc_debug_ir_begin(PECCState *s1)
{
    if (!s1->do_debug)
        return;
    s1->dState->ir.on = 1;
    s1->dState->ir.n = 0;
    s1->dState->ir.line_size = dwarf_line.line_size;
    s1->dState->ir.last_pc = dwarf_line.last_pc;
    s1->dState->ir.last_line = dwarf_line.last_line;
    s1->dState->ir.last_file = dwarf_line.last_file;
    s1->dState->ir.cur_file = dwarf_line.cur_file;
    s1->dState->ir.nfix = dwarf_line.nfix;
    s1->dState->ir.seq = dwarf_line.seq;
    s1->dState->ir.lln = last_line_num;
}

/* the IR made the frame bytes [off, off + w) a value: a variable there
   loses its location */
ST_FUNC void pecc_debug_ir_dead(PECCState *s1, int off, int w)
{
    if (!s1->do_debug)
        return;
    if (s1->dState->ir.ndead >= s1->dState->ir.adead) {
        s1->dState->ir.adead = s1->dState->ir.adead ? 2 * s1->dState->ir.adead : 16;
        s1->dState->ir.dead = pecc_realloc(s1->dState->ir.dead,
                                           s1->dState->ir.adead * sizeof *s1->dState->ir.dead);
    }
    s1->dState->ir.dead[s1->dState->ir.ndead].lo = off;
    s1->dState->ir.dead[s1->dState->ir.ndead].hi = off + w;
    s1->dState->ir.ndead++;
}

/* whether a frame variable at off may hold bytes the IR made values: the
   frame regions holding off (its object's, ir_frame_note) overlap one */
static int ir_dbg_is_dead(PECCState *s1, long off)
{
    int i, k, lo = (int)off, hi = (int)off + 1;
    for (k = 0; k < ir_nregions; k++)
        if (off >= ir_regions[k].lo && off < ir_regions[k].hi) {
            if (ir_regions[k].lo < lo)
                lo = ir_regions[k].lo;
            if (ir_regions[k].hi > hi)
                hi = ir_regions[k].hi;
        }
    for (i = 0; i < s1->dState->ir.ndead; i++)
        if (lo < s1->dState->ir.dead[i].hi && hi > s1->dState->ir.dead[i].lo)
            return 1;
    return 0;
}

/* the function's code stays as it is */
ST_FUNC void pecc_debug_ir_end(PECCState *s1)
{
    if (s1->do_debug)
        s1->dState->ir.on = 0;
}

static void ir_dbg_remap(struct _debug_info *d, int (*map)(int, void *), void *u, int top)
{
    for (; d; d = d->next) {
        d->start = map(func_ind + d->start, u) - func_ind;
        if (!top)
            d->end = map(func_ind + d->end, u) - func_ind;
        ir_dbg_remap(d->child, map, u, 0);
        if (top)
            break;
    }
}

/* the function's code was written again: the line program from the
   function's start is made again from the events kept, each at map(pc),
   the lexical blocks' addresses mapped, and register variables lose their
   location (the code no longer keeps them there) */
ST_FUNC void pecc_debug_ir_replay(PECCState *s1, int (*map)(int pc, void *u), void *u)
{
    int i, saved_ind = ind;

    if (!s1->do_debug)
        return;
    s1->dState->ir.on = 0;
    dwarf_line.line_size = s1->dState->ir.line_size;
    dwarf_line.last_pc = s1->dState->ir.last_pc;
    dwarf_line.last_line = s1->dState->ir.last_line;
    dwarf_line.last_file = s1->dState->ir.last_file;
    dwarf_line.cur_file = s1->dState->ir.cur_file;
    dwarf_line.nfix = s1->dState->ir.nfix;
    dwarf_line.seq = s1->dState->ir.seq;
    last_line_num = s1->dState->ir.lln;
    for (i = 0; i < s1->dState->ir.n; i++) {
        struct ir_dbg_ev *e = &s1->dState->ir.ev[i];
        ind = map(e->pc, u);
        switch (e->kind) {
        case IR_DBG_SEQ:
            dwarf_line_begin_seq(s1);
            break;
        case IR_DBG_ROW:
            dwarf_line.cur_file = e->file;
            last_line_num = e->line;
            dwarf_line_row(s1, e->line);
            break;
        case IR_DBG_PROLOGUE:
            dwarf_line_op(s1, DW_LNS_set_prologue_end);
            break;
        case IR_DBG_EPILOGUE:
            dwarf_line_op(s1, DW_LNS_set_epilogue_begin);
            break;
        }
    }
    ind = saved_ind;
    if (debug_info)
        ir_dbg_remap(debug_info, map, u, 1);
    s1->dState->ir.noregs = 1;
}

/* a parameter or a local of the block being compiled: its name, frame
   offset (or register) and type (its DWARF entry) */
static void pecc_debug_local(PECCState *s1, const char *str, int param,
                             unsigned long value, int info)
{
    struct debug_sym *s;

    if (debug_info) {
        debug_info->sym =
            (struct debug_sym *)pecc_realloc (debug_info->sym,
                                             sizeof(struct debug_sym) *
                                             (debug_info->n_sym + 1));
        s = debug_info->sym + debug_info->n_sym++;
        s->param = param;
        s->value = value;
        s->str = pecc_strdup(str);
        s->info = info;
    }
}

static void fix_debug_forw_hash(PECCState *s1, int global, int start)
{
    if (s1->dwarf) {
        int i, j, n_hash = global
                    ? n_debug_forw_hash_global : n_debug_forw_hash_local;
        struct _debug_forw_hash *hash = global
          ? debug_forw_hash_global : debug_forw_hash_local;

        for (i = start; i < n_hash; i++) {
            Sym *t = hash[i].type;
            int pos = dwarf_info_section->data_offset;

            dwarf_data1(dwarf_info_section,
                        IS_UNION (t->type.t) ? DWARF_ABBREV_UNION_EMPTY_TYPE
                                             : DWARF_ABBREV_STRUCTURE_EMPTY_TYPE);
            dwarf_strp(dwarf_info_section,
                       (t->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
                       ? "" : get_tok_str(t->v, NULL));
            dwarf_uleb128(dwarf_info_section, 0);
            dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
            dwarf_uleb128(dwarf_info_section, file->line_num);
            for (j = 0; j < hash[i].n_debug_type; j++)
                write32le(dwarf_info_section->data +
                          hash[i].debug_type[j],
                          pos - dwarf_info.start);
            pecc_free (hash[i].debug_type);
        }
    }
}

/* a block's start (open) or end, at value (from the function's start) */
ST_FUNC void pecc_debug_block(PECCState *s1, int open, int value)
{
    if (!s1->do_debug)
        return;
#ifdef PECC_TARGET_X86_64
    opt_code_mark(ind); /* pecc: an address recorded (OPTI_INPLACE) */
#endif
    if (open) {
        struct _debug_info *info =
            (struct _debug_info *) pecc_mallocz(sizeof (*info));

        info->start = value;
        info->last_debug_hash = n_debug_hash_local;
        info->last_debug_forw_hash = n_debug_forw_hash_local;
        info->parent = debug_info;
        if (debug_info) {
            if (debug_info->child) {
                if (debug_info->child->last)
                    debug_info->child->last->next = info;
                else
                    debug_info->child->next = info;
                debug_info->child->last = info;
            } else
                debug_info->child = info;
        } else
            debug_info_root = info;
        debug_info = info;
    } else {
        fix_debug_forw_hash(s1, 0, debug_info->last_debug_forw_hash);
        n_debug_hash_local = debug_info->last_debug_hash;
        n_debug_forw_hash_local = debug_info->last_debug_forw_hash;
        debug_info->end = value;
        debug_info = debug_info->parent;
    }
}

static int check_global(Sym *t)
{
    Sym *g = local_stack;

    while (g) {
        if (t == g)
            return 0;
        g = g->prev;
    }
    return 1;
}

static int pecc_debug_find(PECCState *s1, Sym *t)
{
    int i , g = check_global(t);
    int n_hash, *n_forw_hash;
    struct _debug_hash *hash;
    struct _debug_forw_hash **forw_hash;

    if ((t->type.t & VT_BTYPE) == VT_STRUCT && t->c == -1) {
        forw_hash = g ? &debug_forw_hash_global : &debug_forw_hash_local;
        n_forw_hash = g ? &n_debug_forw_hash_global : &n_debug_forw_hash_local;
        for (i = 0; i < *n_forw_hash; i++)
            if (t == (*forw_hash)[i].type)
                return 0;
        *forw_hash = (struct _debug_forw_hash *)
            pecc_realloc (*forw_hash,
                         (*n_forw_hash + 1) * sizeof(**forw_hash));
        (*forw_hash)[*n_forw_hash].n_debug_type = 0;
        (*forw_hash)[*n_forw_hash].debug_type = NULL;
        (*forw_hash)[(*n_forw_hash)++].type = t;
        return 0;
    }
    hash = g ? debug_hash_global : debug_hash_local;
    n_hash = g ? n_debug_hash_global : n_debug_hash_local;
    for (i = 0; i < n_hash; i++)
        if (t == hash[i].type)
            return hash[i].debug_type;
    return -1;
}

static int pecc_get_dwarf_info(PECCState *s1, Sym *s);

static void pecc_debug_check_forw(PECCState *s1, Sym *t, int debug_type)
{
    if ((t->type.t & VT_BTYPE) == VT_STRUCT && t->type.ref->c == -1) {
        int i, j, g = check_global(t);
        int n_forw_hash;
        struct _debug_forw_hash **forw_hash;

        for (i = g; i <= 1; i++) {
            forw_hash = i ? &debug_forw_hash_global : &debug_forw_hash_local;
            n_forw_hash = i ? n_debug_forw_hash_global : n_debug_forw_hash_local;
            for (j = 0; j < n_forw_hash; j++)
                if (t->type.ref == (*forw_hash)[j].type) {
                    (*forw_hash)[j].debug_type =
                        pecc_realloc((*forw_hash)[j].debug_type,
                                    ((*forw_hash)[j].n_debug_type + 1) * sizeof(int));
                    (*forw_hash)[j].debug_type[(*forw_hash)[j].n_debug_type++] =
                        debug_type;
                    return;
                }
        }
    }
}

ST_FUNC void pecc_debug_fix_forw(PECCState *s1, CType *t)
{
    if (!(s1->do_debug & 2))
        return;
    if ((t->t & VT_BTYPE) == VT_STRUCT && t->ref->c != -1) {
        int i, j, debug_type, g = check_global(t->ref);
        int *n_forw_hash;
        struct _debug_forw_hash **forw_hash;
        forw_hash = g ? &debug_forw_hash_global : &debug_forw_hash_local;
        n_forw_hash = g ? &n_debug_forw_hash_global : &n_debug_forw_hash_local;
        for (i = 0; i < *n_forw_hash; i++)
            if (t->ref == (*forw_hash)[i].type) {
                Sym sym = {0}; sym .type = *t ;

                debug_type = pecc_get_dwarf_info(s1, &sym);
                for (j = 0; j < (*forw_hash)[i].n_debug_type; j++)
                    write32le(dwarf_info_section->data +
                              (*forw_hash)[i].debug_type[j],
                              debug_type - dwarf_info.start);
                pecc_free((*forw_hash)[i].debug_type);
                (*n_forw_hash)--;
                for (; i < *n_forw_hash; i++)
                    (*forw_hash)[i] = (*forw_hash)[i + 1];
            }
    }
}

static int pecc_debug_add(PECCState *s1, Sym *t)
{
    int offset = dwarf_info_section->data_offset;
    int *n_hash, g = check_global(t);
    struct _debug_hash **hash;

    hash = g ? &debug_hash_global : &debug_hash_local;
    n_hash = g ? &n_debug_hash_global : &n_debug_hash_local;
    *hash = (struct _debug_hash *)
        pecc_realloc (*hash,
                     (*n_hash + 1) * sizeof(**hash));
    (*hash)[*n_hash].debug_type = offset;
    (*hash)[(*n_hash)++].type = t;
    return offset;
}

static int STRUCT_NODEBUG(Sym *s)
{
    return
    (s->a.nodebug ||
     ((s->v & ~SYM_FIELD) >= SYM_FIRST_ANOM &&
      ((s->type.t & VT_BTYPE) == VT_BYTE ||
       (s->type.t & VT_BTYPE) == VT_BOOL ||
       (s->type.t & VT_BTYPE) == VT_SHORT ||
       (s->type.t & VT_BTYPE) == VT_INT ||
       (s->type.t & VT_BTYPE) == VT_LLONG)));
}

static int remove_type_info(int type)
{
        type &= ~(VT_STORAGE | VT_QUAL | VT_VLA);
        if ((type & VT_BTYPE) != VT_BYTE)
            type &= ~VT_DEFSIGN;
        if (!(type & VT_BITFIELD) && (type & VT_STRUCT_MASK) > VT_ENUM)
            type &= ~VT_STRUCT_MASK;
        return type;
}

static int pecc_get_dwarf_info(PECCState *s1, Sym *s)
{
    int type;
    int debug_type = -1;
    Sym *e, *t = s;
    int i;
    int last_pos = -1;
    int retval;

    if (new_file)
        put_new_file(s1);
    for (;;) {
        type = remove_type_info (t->type.t);
        if (type == VT_PTR || type == (VT_PTR | VT_ARRAY))
            t = t->type.ref;
        else
            break;
    }
    if ((type & VT_BTYPE) == VT_STRUCT) {
        t = t->type.ref;
        debug_type = pecc_debug_find(s1, t);
        if (debug_type == -1) {
            int pos_sib = 0, i, *pos_type;

            debug_type = pecc_debug_add(s1, t);
            e = t;
            i = 0;
            while (e->next) {
                e = e->next;
                if (STRUCT_NODEBUG(e))
                    continue;
                i++;
            }
            pos_type = (int *) pecc_malloc(i * sizeof(int));
            dwarf_data1(dwarf_info_section,
                        IS_UNION (t->type.t)
                        ? t->next ? DWARF_ABBREV_UNION_TYPE
                                  : DWARF_ABBREV_UNION_EMPTY_TYPE
                        : t->next ? DWARF_ABBREV_STRUCTURE_TYPE
                                  : DWARF_ABBREV_STRUCTURE_EMPTY_TYPE);
            dwarf_strp(dwarf_info_section,
                       (t->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
                       ? "" : get_tok_str(t->v, NULL));
            dwarf_uleb128(dwarf_info_section, t->c);
            dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
            dwarf_uleb128(dwarf_info_section, file->line_num);
            if (t->next) {
                pos_sib = dwarf_info_section->data_offset;
                dwarf_data4(dwarf_info_section, 0);
            }
            e = t;
            i = 0;
            while (e->next) {
                e = e->next;
                if (STRUCT_NODEBUG(e))
                    continue;
                dwarf_data1(dwarf_info_section,
                            e->type.t & VT_BITFIELD ? DWARF_ABBREV_MEMBER_BF
                                                    : DWARF_ABBREV_MEMBER);
                dwarf_strp(dwarf_info_section,
                           (e->v & ~SYM_FIELD) >= SYM_FIRST_ANOM
                           ? "" : get_tok_str(e->v, NULL));
                dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
                dwarf_uleb128(dwarf_info_section, file->line_num);
                pos_type[i++] = dwarf_info_section->data_offset;
                dwarf_data4(dwarf_info_section, 0);
                if (e->type.t & VT_BITFIELD) {
                    int pos = e->c * 8 + BIT_POS(e->type.t);
                    int size = BIT_SIZE(e->type.t);

                    dwarf_uleb128(dwarf_info_section, size);
                    dwarf_uleb128(dwarf_info_section, pos);
                } else
                    dwarf_uleb128(dwarf_info_section, e->c);
            }
            if (t->next) {
                dwarf_data1(dwarf_info_section, 0);
                write32le(dwarf_info_section->data + pos_sib,
                          dwarf_info_section->data_offset - dwarf_info.start);
            }
            e = t;
            i = 0;
            while (e->next) {
                e = e->next;
                if (STRUCT_NODEBUG(e))
                    continue;
                type = pecc_get_dwarf_info(s1, e);
                pecc_debug_check_forw(s1, e, pos_type[i]);
                write32le(dwarf_info_section->data + pos_type[i++],
                          type - dwarf_info.start);
            }
            pecc_free(pos_type);
        }
    } else if (IS_ENUM(type)) {
        t = t->type.ref;
        debug_type = pecc_debug_find(s1, t);
        if (debug_type == -1) {
            int pos_sib, pos_type, align;
            Sym sym = {0}; sym.type.t = type & ~VT_STRUCT_MASK;

            pos_type = pecc_get_dwarf_info(s1, &sym);
            debug_type = pecc_debug_add(s1, t);
            dwarf_data1(dwarf_info_section, DWARF_ABBREV_ENUMERATION_TYPE);
            dwarf_strp(dwarf_info_section,
                       (t->v & ~SYM_STRUCT) >= SYM_FIRST_ANOM
                       ? "" : get_tok_str(t->v, NULL));
            dwarf_data1(dwarf_info_section,
                        type & VT_UNSIGNED ? DW_ATE_unsigned : DW_ATE_signed );
            dwarf_data1(dwarf_info_section, type_size(&sym.type, &align));
            dwarf_data4(dwarf_info_section, pos_type - dwarf_info.start);
            dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
            dwarf_uleb128(dwarf_info_section, file->line_num);
            pos_sib = dwarf_info_section->data_offset;
            dwarf_data4(dwarf_info_section, 0);
            e = t;
            while (e->next) {
                e = e->next;
                dwarf_data1(dwarf_info_section,
                        type & VT_UNSIGNED ? DWARF_ABBREV_ENUMERATOR_UNSIGNED
                                           : DWARF_ABBREV_ENUMERATOR_SIGNED);
                dwarf_strp(dwarf_info_section,
                           (e->v & ~SYM_FIELD) >= SYM_FIRST_ANOM
                           ? "" : get_tok_str(e->v, NULL));
                if (type & VT_UNSIGNED)
                    dwarf_uleb128(dwarf_info_section, e->enum_val);
                else
                    dwarf_sleb128(dwarf_info_section, e->enum_val);
            }
            dwarf_data1(dwarf_info_section, 0);
            write32le(dwarf_info_section->data + pos_sib,
                      dwarf_info_section->data_offset - dwarf_info.start);
        }
    } else if ((type & VT_BTYPE) == VT_VECTOR) {
        debug_type = pecc_get_dwarf_info(s1, t->type.ref); /* its elements' */
    } else if ((type & VT_BTYPE) != VT_FUNC) {
        type &= ~VT_STRUCT_MASK;
        for (i = 1; i <= N_DEFAULT_DEBUG; i++)
            if (default_debug[i - 1].type == type)
                break;
        if (i > N_DEFAULT_DEBUG)
            return 0;
        debug_type = dwarf_info.base_type_used[i - 1];
        if (debug_type == 0) {
            debug_type = dwarf_info_section->data_offset;
            dwarf_data1(dwarf_info_section, DWARF_ABBREV_BASE_TYPE);
            dwarf_uleb128(dwarf_info_section, default_debug[i - 1].size);
            dwarf_data1(dwarf_info_section, default_debug[i - 1].encoding);
            dwarf_strp(dwarf_info_section, default_debug[i - 1].name);
            dwarf_info.base_type_used[i - 1] = debug_type;
        }
    }
    retval = debug_type;
    e = NULL;
    t = s;
    for (;;) {
        type = remove_type_info (t->type.t);
        if (type == VT_PTR) {
            i = dwarf_info_section->data_offset;
            if (retval == debug_type)
                retval = i;
            dwarf_data1(dwarf_info_section, DWARF_ABBREV_POINTER);
            dwarf_data1(dwarf_info_section, PTR_SIZE);
            if (last_pos != -1) {
                pecc_debug_check_forw(s1, e, last_pos);
                write32le(dwarf_info_section->data + last_pos,
                          i - dwarf_info.start);
            }
            last_pos = dwarf_info_section->data_offset;
            e = t->type.ref;
            dwarf_data4(dwarf_info_section, 0);
        } else if (type == (VT_PTR | VT_ARRAY)
                   || (type & VT_BTYPE) == VT_VECTOR) {
            /* (a vector is described as an array of its elements) */
            int sib_pos, sub_type;
#if LONG_SIZE == 4
            Sym sym = {0}; sym.type.t = VT_LONG | VT_INT | VT_UNSIGNED;
#else
            Sym sym = {0}; sym.type.t = VT_LLONG | VT_LONG | VT_UNSIGNED;
#endif

            sub_type = pecc_get_dwarf_info(s1, &sym);
            i = dwarf_info_section->data_offset;
            if (retval == debug_type)
                retval = i;
            dwarf_data1(dwarf_info_section, DWARF_ABBREV_ARRAY_TYPE);
            if (last_pos != -1) {
                pecc_debug_check_forw(s1, e, last_pos);
                write32le(dwarf_info_section->data + last_pos,
                          i - dwarf_info.start);
            }
            last_pos = dwarf_info_section->data_offset;
            e = t->type.ref;
            dwarf_data4(dwarf_info_section, 0);
            sib_pos = dwarf_info_section->data_offset;
            dwarf_data4(dwarf_info_section, 0);
            for (;;) {
                /* no bound: int a[], int a[0], and int a[n], whose
                   ref->c is not a count */
                int bound = !(t->type.t & VT_VLA) && t->type.ref->c > 0;
                dwarf_data1(dwarf_info_section,
                            bound ? DWARF_ABBREV_SUBRANGE_TYPE
                                  : DWARF_ABBREV_SUBRANGE_OPEN_TYPE);
                dwarf_data4(dwarf_info_section, sub_type - dwarf_info.start);
                if (bound)
                    dwarf_uleb128(dwarf_info_section, t->type.ref->c - 1);
                s = t->type.ref;
                if (remove_type_info(s->type.t) != (VT_PTR | VT_ARRAY))
                    break;
                t = s;
            }
            dwarf_data1(dwarf_info_section, 0);
            write32le(dwarf_info_section->data + sib_pos,
                      dwarf_info_section->data_offset - dwarf_info.start);
        } else if (type == VT_FUNC) {
            int sib_pos = 0, ret_type, *pos_type;
            Sym *f;

            /* (the return type's entries go before this one) */
            ret_type = pecc_get_dwarf_info(s1, t->type.ref);
            i = dwarf_info_section->data_offset;
            if (retval == debug_type)
                retval = i;
            dwarf_data1(dwarf_info_section,
                        t->type.ref->next ? DWARF_ABBREV_SUBROUTINE_TYPE
                                          : DWARF_ABBREV_SUBROUTINE_EMPTY_TYPE);
            if (last_pos != -1) {
                pecc_debug_check_forw(s1, e, last_pos);
                write32le(dwarf_info_section->data + last_pos,
                          i - dwarf_info.start);
            }
            pecc_debug_check_forw(s1, t->type.ref,
                                  dwarf_info_section->data_offset);
            dwarf_data4(dwarf_info_section, ret_type - dwarf_info.start);
            if (t->type.ref->next) {
                sib_pos = dwarf_info_section->data_offset;
                dwarf_data4(dwarf_info_section, 0);
            }
            f = t->type.ref;
            i = 0;
            while (f->next) {
                f = f->next;
                i++;
            }
            pos_type = (int *) pecc_malloc(i * sizeof(int));
            f = t->type.ref;
            i = 0;
            while (f->next) {
                f = f->next;
                dwarf_data1(dwarf_info_section, DWARF_ABBREV_FORMAL_PARAMETER2);
                pos_type[i++] = dwarf_info_section->data_offset;
                dwarf_data4(dwarf_info_section, 0);
            }
            if (t->type.ref->next) {
                dwarf_data1(dwarf_info_section, 0);
                write32le(dwarf_info_section->data + sib_pos,
                          dwarf_info_section->data_offset - dwarf_info.start);
            }
            f = t->type.ref;
            i = 0;
            while (f->next) {
                f = f->next;
                type = pecc_get_dwarf_info(s1, f);
                pecc_debug_check_forw(s1, f, pos_type[i]);
                write32le(dwarf_info_section->data + pos_type[i++],
                          type - dwarf_info.start);
            }
            pecc_free(pos_type);
            break;
        } else {
            if (last_pos != -1) {
                pecc_debug_check_forw(s1, e, last_pos);
                write32le(dwarf_info_section->data + last_pos,
                          debug_type - dwarf_info.start);
            }
            break;
        }
        t = t->type.ref;
    }
    return retval;
}

/* the DW_TAG_lexical_block of a block */
static void pecc_debug_dwarf_block (PECCState *s1, struct _debug_info *cur,
                                   int children)
{
    dwarf_data1(dwarf_info_section,
                children ? DWARF_ABBREV_LEXICAL_BLOCK
                         : DWARF_ABBREV_LEXICAL_EMPTY_BLOCK);
    dwarf_reloc_data(dwarf_info_section, dwarf_info.func_sym, R_DATA_PTR,
                     func_ind + cur->start, PTR_SIZE);
#if PTR_SIZE == 4
    dwarf_data4(dwarf_info_section, cur->end - cur->start);
#else
    dwarf_data8(dwarf_info_section, cur->end - cur->start);
#endif
}

/* The blocks of a function, from its outermost (top: the function's own,
   whose symbols are its parameters, children of the subprogram). A block's
   variables are children of its lexical block, so sibling blocks' variables
   are not in scope in each other (with OPTI_STACKSHARE they share frame
   space) */
static void pecc_debug_finish (PECCState *s1, struct _debug_info *cur, int top)
{
    while (cur) {
        struct _debug_info *next = cur->next;
        int i;

        {
            int children = cur->child || (!top && cur->n_sym);

            if (!top)
                pecc_debug_dwarf_block(s1, cur, children);

            for (i = cur->n_sym - 1; i >= 0; i--) {
                struct debug_sym *s = &cur->sym[i];

                dwarf_data1(dwarf_info_section,
                            s->param
                            ? DWARF_ABBREV_FORMAL_PARAMETER
                            : DWARF_ABBREV_VARIABLE_LOCAL);
                dwarf_strp(dwarf_info_section, s->str);
                dwarf_data4(dwarf_info_section, s->info - dwarf_info.start);
#ifdef PECC_REGVARS
                if (RV_IS(s->value) && s1->dState->ir.noregs) {
                    /* the IR wrote the function again: no location */
                    dwarf_data1(dwarf_info_section, 0);
                } else if (RV_IS(s->value)) {
                    /* pecc, OPTI_REGVARS: a register variable is
                       in its register (DWARF numbers rsi and rdi other than pecc:
                       rv_dwarf_reg) */
                    dwarf_data1(dwarf_info_section, 1);
                    dwarf_data1(dwarf_info_section,
                                DW_OP_reg0 + rv_dwarf_reg((int)((s->value - RV_BASE) >> 16)));
                } else
#endif
                if (s1->dState->ir.noregs && ir_dbg_is_dead(s1, (long)s->value)) {
                    /* the IR made it values: no location */
                    dwarf_data1(dwarf_info_section, 0);
                } else {
                    /* param/local */
                    dwarf_data1(dwarf_info_section, dwarf_sleb128_size((long)s->value) + 1);
                    dwarf_data1(dwarf_info_section, DW_OP_fbreg);
                    dwarf_sleb128(dwarf_info_section, (long)s->value);
                }
                pecc_free (s->str);
            }
            pecc_free (cur->sym);
            if (top)
                pecc_debug_dwarf_block(s1, cur, children);
            pecc_debug_finish (s1, cur->child, 0);
            if (children)
                dwarf_data1(dwarf_info_section, 0);
        }
        pecc_free (cur);
        cur = next;
    }
}

ST_FUNC void pecc_add_debug_info(PECCState *s1, Sym *s, Sym *e)
{
    int param;

    if (!(s1->do_debug & 2))
        return;

    param = !e;
    for (; s != e; s = s->prev) {
        if (!s->v || (s->r & VT_VALMASK) != VT_LOCAL)
            continue;
        pecc_debug_local(s1, get_tok_str(s->v, NULL), param, s->c,
                         pecc_get_dwarf_info(s1, s));
    }
}

/* put function symbol */
ST_FUNC void pecc_debug_funcstart(PECCState *s1, Sym *sym)
{
    BufferedFile *f;

    if (!s1->do_debug)
        return;
    debug_info_root = NULL;
    debug_info = NULL;
    /* -ffunction-sections: the function's DIEs against its section */
    if (DWARF_SECTIONS)
        dwarf_info.func_sym = dwarf_code_sym(s1, cur_text_section);
    pecc_debug_block(s1, 1, ind - func_ind);
    f = put_new_file(s1);
    if (!f)
        return;

    pecc_debug_line(s1);
    dwarf_info.func = sym;
    dwarf_info.line = file->line_num;
}

ST_FUNC void pecc_debug_prolog_epilog(PECCState *s1, int value)
{
    if (!s1->do_debug)
        return;
    /* -ffunction-sections: in the function's sequence only */
    if (DWARF_SECTIONS && dwarf_line.seq != cur_text_section)
        return;
    ir_dbg_note(s1, value == 0 ? IR_DBG_PROLOGUE : IR_DBG_EPILOGUE, ind, 0, 0);
    dwarf_line_op(s1, value == 0 ? DW_LNS_set_prologue_end
                                 : DW_LNS_set_epilogue_begin);
}

/* put function size */
ST_FUNC void pecc_debug_funcend(PECCState *s1, int size)
{
    /* lldb does not like function end and next function start at same pc */
    int min_instr_len;

#if PECC_EH_FRAME
    pecc_debug_frame_end(s1, size);
#endif
    if (!s1->do_debug)
        return;
    min_instr_len = dwarf_line.last_pc == ind ? 0 : DWARF_MIN_INSTR_LEN;
    ind -= min_instr_len;
    pecc_debug_line(s1);
    ind += min_instr_len;
    /* -ffunction-sections: the function's sequence ends with it */
    if (DWARF_SECTIONS && dwarf_line.seq && dwarf_line.seq == cur_text_section)
        dwarf_line_end_seq(s1, ind);
    pecc_debug_block(s1, 0, size);
    {
        int func_sib = 0;
        Sym *sym = dwarf_info.func;
        int n_debug_info = pecc_get_dwarf_info(s1, sym->type.ref);

        dwarf_data1(dwarf_info_section,
            sym->type.t & VT_STATIC ? DWARF_ABBREV_SUBPROGRAM_STATIC
                                    : DWARF_ABBREV_SUBPROGRAM_EXTERNAL);
        if ((sym->type.t & VT_STATIC) == 0)
            dwarf_data1(dwarf_info_section, 1);
        dwarf_strp(dwarf_info_section, funcname);
        dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
        dwarf_uleb128(dwarf_info_section, dwarf_info.line);
        pecc_debug_check_forw(s1, sym->type.ref, dwarf_info_section->data_offset);
        dwarf_data4(dwarf_info_section, n_debug_info - dwarf_info.start);
        dwarf_reloc_data(dwarf_info_section, dwarf_info.func_sym, R_DATA_PTR,
                         func_ind, PTR_SIZE); // low_pc
#if PTR_SIZE == 4
        dwarf_data4(dwarf_info_section, size); // high_pc
#else
        dwarf_data8(dwarf_info_section, size); // high_pc
#endif
        func_sib = dwarf_info_section->data_offset;
        dwarf_data4(dwarf_info_section, 0); // sibling
        dwarf_data1(dwarf_info_section, 1);
#if defined(PECC_TARGET_X86_64)
        dwarf_data1(dwarf_info_section, DW_OP_reg6); // rbp
#elif defined PECC_TARGET_ARM64
        dwarf_data1(dwarf_info_section, DW_OP_reg29); // reg 29
#else
        dwarf_data1(dwarf_info_section, DW_OP_call_frame_cfa);
#endif
        pecc_debug_finish (s1, debug_info_root, 1);
        dwarf_data1(dwarf_info_section, 0);
        write32le(dwarf_info_section->data + func_sib,
                  dwarf_info_section->data_offset - dwarf_info.start);
    }
    debug_info_root = 0;
    s1->dState->ir.noregs = 0;
    s1->dState->ir.ndead = 0;
}

ST_FUNC void pecc_debug_extern_sym(PECCState *s1, Sym *sym, int sh_num, int sym_bind, int sym_type)
{
    if (!(s1->do_debug & 2))
        return;

    if (sym_type == STT_FUNC || sym->v >= SYM_FIRST_ANOM)
        return;
    {
        int debug_type;

        debug_type = pecc_get_dwarf_info(s1, sym);
        dwarf_data1(dwarf_info_section,
                    sym_bind == STB_GLOBAL
                    ? DWARF_ABBREV_VARIABLE_EXTERNAL
                    : DWARF_ABBREV_VARIABLE_STATIC);
        dwarf_strp(dwarf_info_section, get_tok_str(sym->v, NULL));
        dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
        dwarf_uleb128(dwarf_info_section, file->line_num);
        pecc_debug_check_forw(s1, sym, dwarf_info_section->data_offset);
        dwarf_data4(dwarf_info_section, debug_type - dwarf_info.start);
        if (sym_bind == STB_GLOBAL)
            dwarf_data1(dwarf_info_section, 1);
        dwarf_data1(dwarf_info_section, PTR_SIZE + 1);
        dwarf_data1(dwarf_info_section, DW_OP_addr);
        greloca(dwarf_info_section, sym, dwarf_info_section->data_offset,
                R_DATA_PTR, 0);
#if PTR_SIZE == 4
        dwarf_data4(dwarf_info_section, 0);
#else
        dwarf_data8(dwarf_info_section, 0);
#endif
    }
}

ST_FUNC void pecc_debug_typedef(PECCState *s1, Sym *sym)
{
    if (!(s1->do_debug & 2))
        return;

    {
        int debug_type;

        debug_type = pecc_get_dwarf_info(s1, sym);
        if (debug_type != -1) {
            dwarf_data1(dwarf_info_section, DWARF_ABBREV_TYPEDEF);
            dwarf_strp(dwarf_info_section, get_tok_str(sym->v, NULL));
            dwarf_uleb128(dwarf_info_section, dwarf_line.cur_file);
            dwarf_uleb128(dwarf_info_section, file->line_num);
            pecc_debug_check_forw(s1, sym, dwarf_info_section->data_offset);
            dwarf_data4(dwarf_info_section, debug_type - dwarf_info.start);
        }
    }
}

/* ------------------------------------------------------------------------- */
#undef last_line_num
#undef new_file
#undef section_sym
#undef debug_next_type
#undef debug_hash_global
#undef debug_hash_local
#undef n_debug_hash_global
#undef n_debug_hash_local
#undef debug_forw_hash_global
#undef debug_forw_hash_local
#undef n_debug_forw_hash_global
#undef n_debug_forw_hash_local
#undef debug_info
#undef debug_info_root
#undef dwarf_sym
#undef dwarf_line
#undef dwarf_info
#undef dwarf_str
#undef dwarf_line_str
#undef code_sec_sym
#undef n_code_sec_sym
#undef DWARF_SECTIONS
