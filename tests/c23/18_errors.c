/* C23 constraints pecc diagnoses; run with -dt, one test_ at a time */
#include <stddef.h>

#if defined test_bool_is_keyword
int bool = 1;

#elif defined test_identifier_list
int f(a) int a; { return a; }

#elif defined test_empty_parens_is_void
int f();
int g(void) { return f(1); }

#elif defined test_constexpr_not_constant
int x;
constexpr int y = x;

#elif defined test_constexpr_not_exact
constexpr unsigned char c = 300;

#elif defined test_constexpr_float_to_int
constexpr int i = 1.5;

#elif defined test_constexpr_no_initializer
constexpr int i;

#elif defined test_constexpr_pointer
int x;
constexpr int *p = &x;

#elif defined test_nullptr_to_int
int i = nullptr;

#elif defined test_auto_no_initializer
void f(void) { auto x; }

#elif defined test_auto_declarator
void f(void) { auto *p = 0; }

#elif defined test_tag_conflict
struct T { int a; };
struct T { long a; };

#elif defined test_enum_conflict
enum E { A, B };
enum E { A, B = 2 };

#elif defined test_bitint_too_wide
_BitInt(65) x;

#elif defined test_bitint_signed_1
_BitInt(1) x;

#elif defined test_bitint_constant_too_wide
long long x = 0x1ffffffffffffffffwb;

#elif defined test_u8_char_two_units
int c = u8'é';

#elif defined test_string_prefixes
const void *p = u"a" U"b";

#elif defined test_digit_separator
int x = 0x'1;

#elif defined test_embed_not_found
const char d[] = {
#embed "no such file"
};

#elif defined test_embed_parameter
const char d[] = {
#embed "18_errors.c" bogus(1)
};

#elif defined test_va_opt_paren
#define X(...) __VA_OPT__ 1
int x = X(2);

#elif defined test_unknown_attribute
[[unknown_attr]] int x;
int main(void) { return x; }

#elif defined test_static_assert
static_assert(sizeof(int) == 3, "int is not 3 bytes");

#elif defined test_static_assert_no_message
static_assert(0);

#elif defined test_vla_initializer
void f(int n) { int a[n] = { 1 }; }

/* an error, not a crash, whatever is nested (stack_check) */
#elif defined test_nested_parentheses || defined test_nested_operators || defined test_nested_blocks \
   || defined test_nested_ifs || defined test_nested_initializers || defined test_nested_declarators \
   || defined test_nested_structs || defined test_nested_calls || defined test_nested_conditionals
#define T10(e) e e e e e e e e e e
#define T100(e) T10(T10(e))
#define T1000(e) T10(T100(e))
#define T20000(e) T1000(T10(e)) T1000(T10(e))
/* (P's '(' cannot be a macro's argument) */
#define P10 P P P P P P P P P P
#define P100 P10 P10 P10 P10 P10 P10 P10 P10 P10 P10
#define P1000 P100 P100 P100 P100 P100 P100 P100 P100 P100 P100
#define P10000 P1000 P1000 P1000 P1000 P1000 P1000 P1000 P1000 P1000 P1000
#if defined test_nested_parentheses
#define P (
int x = P10000 1;
#elif defined test_nested_operators
int f(int x) { return T20000(- ~ !) x; }
#elif defined test_nested_blocks
void f(void) { T20000({) T20000(}) }
#elif defined test_nested_ifs
void f(int x) { T20000(if (x) ; else) ; }
#elif defined test_nested_initializers
int x = T20000({) 1;
#elif defined test_nested_declarators
#define P (
int P10000 x;
#elif defined test_nested_structs
T20000(struct {) int x;
#elif defined test_nested_calls
#define P f(
int f(int);
int g(void) { return P10000 1; }
#elif defined test_nested_conditionals
int f(int x) { return T20000(x ? 1 :) 2; }
#endif

#endif
