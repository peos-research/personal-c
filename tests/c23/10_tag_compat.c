/* C23 tag compatibility: the same struct, union or enum defined again */
#include <stdio.h>
struct S { int a; struct S *next; char c : 3; };
struct S { int a; struct S *next; char c : 3; };
union U { int i; float f; };
union U { int i; float f; };
enum E { A, B = 5, C };
enum E { A, B = 5, C };
enum E { C = 6, A = 0, B = C - 1 };     /* (in any order) */
enum F : unsigned char { X = 1 };
enum F : unsigned char { X = 1 };
struct T { struct In { int z; } in; };
struct T { struct In { int z; } in; };
int main(void) {
    struct S s = { 1, 0, 2 };
    struct S *p = &s;
    s.next = p;
    union U u = { .i = 3 };
    enum E e = C;
    struct T t = { { 9 } };
    struct In in = t.in;
    printf("%d %d %d %d %d %zu %d\n", s.next->a, p->c, u.i, e, X, sizeof(enum F), in.z);
    return 0;
}
