# Tests from slimcc

From https://github.com/fuhsnn/slimcc, commit
e33cf6d098e5df2d20e3d96f124feb1f2c098f4e (`test/`), under its MIT licence
(Rui Ueyama and Hsiang-Ying Fu; its text is in PECC's `LICENSE`). Run by
`run-tests.sh` (its suite `slimcc`), with `-std=c23`.

* `test.h` and `common.c` (slimcc's `test/host/common.c`) are the
  harness: `ASSERT(expected, expression)` prints the line and exits on a
  mismatch; each test ends by printing `OK`. Here `common.c` is built by
  pecc too.
* Taken: the 65 tests pecc passes. Many use GNU statement expressions,
  which pecc has. slimcc is for x86_64, so they are built with
  `-fsigned-char`; `float2` (the x87 long double's bytes) runs on x86_64
  only.
* Changed for pecc, each change marked in the file with "removed for pecc":
  `autotype` (`__auto_type` written `auto`), `complit2` (a constexpr
  compound literal initialized from another compound literal),
  `constexpr2` (address casts to `_Bool` and expressions that fold but are
  not integer constant expressions, a 4 GiB array), `constexpr_var`
  (`const` objects in constant expressions), `enum2` (enum forward
  declarations without a fixed type, bit-fields of enum type, `_Generic`
  associations after `enum E : T`, `_BitInt` enums), `function2` (GNU
  `__FUNCTION__` outside functions, incomplete parameter structs, C2y
  `_Countof`), `macro2` (GNU `, ## __VA_ARGS__`), `static_assertion`
  (`static_assert` as an expression, slimcc only), `tag_compat` (struct
  parameters completed in the body, enums of local `extern` declarations).
* Left out, and why:
  * GNU, C2y or slimcc only: `asm`, `inline_asm` (`asm inline`,
    `movabsq`), `attr_aligned`, `attr_cleanup`, `typedef2` (GNU attribute
    places), `attribute2` (`__has_attribute`), `builtin2`
    (`__has_builtin`), `builtin_return_address`, `vla2` (`__auto_type`),
    `stmtexpr2`, `alignof2` (`_Alignof expr`), `bitfield2`,
    `initializer2`, `string2` (GNU initializer leniency), `countof`,
    `xxxof_vmtype` (`_Countof`), `cond_decl_ext`, `labeled_loop_sw`,
    `dead_elim` (C2y), `defer` (TS), `macro_va_tail` (proposal),
    `unicode2` (C2y delimited escapes), `generic2`, `vla_dealloc`, `line`
    (slimcc's behaviour), `bitint` (widths over 64; pecc's `_BitInt` stops
    at 64: `tests/c23`).
  * pecc bugs or limits that are not C23 (the compiler's test
    suite): `alignas2` (over-aligned structs passed by value),
    `alignof` (16-byte alignment of local arrays of 16 bytes or more),
    `atomic`, `atomic2` (`++` on `_Atomic` is not atomic), `control2`
    (`__label__` with `&&label`), `decl2` (a tentative definition of an
    array of unknown size), `gibberish` (redundant parentheses in abstract
    declarators), `initializer` (designators into nested arrays),
    `macro` (a backtick in a macro argument), `macro_rescan` (a rescan
    corner case), `pragma_pack` (`_Pragma` in a struct), `qualifiers`
    (`c ? "a" : (void *)(void *)0`), `union2` (designators into anonymous
    members), `variable` (`char (x[3])[4]`), `vla_params`.
