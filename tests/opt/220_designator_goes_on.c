/* What follows a designator of more than one step goes into the subobject that is next after the
   one it names, as deep in as that is (C23 6.7.11 p20), and only then on outside. A designator after
   an object whose braces are left out is of the one that has them. */
#include <stdio.h>
struct p { short x, y; };
struct s { int a; struct p z[3]; int e; };
struct u { union { struct p both; int all; } v; int w; };
struct n { int a; struct { int b; struct { int c, d; }; int : 5; }; union { int e; char f; }; int g; };
static struct p one[3] = { [1].x = 5, 6, 7 };
static struct p sized[] = { [0].x = 1, 2, 3, 4, 5 };
static struct s two[2] = { [0].z[1].x = 5, 6, 7, [1] = { .z[0].y = 3, 4, 5 } };
static struct s three[2] = { [0].z[2].x = 5, 6, 7, 8, 9 };
static struct u four[2] = { [0].v.both.x = 1, 2, 3, 4, 5, 6 };
static int five[2][3] = { [0][1] = 1, 2, 3, [1][0 ... 1] = 8, 9 };
static struct n six = { .c = 1, 2, 3, 4 }, seven = { .b = 1, 2, 3, 4, 5 }, eight = { .f = 1, 2 };
static struct s nine = { .z[0].x = 1, .z[2].x = 2, 3, .a = 4 }, ten = { .z = { [0].y = 1, 2 }, 9 };
static struct p eleven[3] = { 7, [2] = { 1, 2 }, [1].y = 3 }, twelve[] = { 1, 2, 3, [0].y = 4 };
static struct s thirteen = { 1, 2, 3, 4, .e = 5 }, fourteen = { 1, 2, e: 5 };
static void show(const struct s *s)
{
    printf("%d  %d %d  %d %d  %d %d  %d\n", s->a, s->z[0].x, s->z[0].y, s->z[1].x, s->z[1].y, s->z[2].x, s->z[2].y, s->e);
}
static void show_n(const struct n *n) { printf("%d %d %d %d %d %d\n", n->a, n->b, n->c, n->d, n->f, n->g); }
int main(void)
{
    int k = 1;
    struct p l[3] = { [0].x = k, k + 1, 3, 4 };
    struct s v = { .z[1].y = k + 7, 9, 10, 11 }, w = { .z[1] = { 1 }, 2 }, o = { z: { [1].x = 3, k }, e: 6 };
    for (int i = 0; i < 3; i++)
        printf("%d %d  %d %d  %d %d\n", one[i].x, one[i].y, l[i].x, l[i].y, sized[i].x, sized[i].y);
    show(&two[0]), show(&two[1]), show(&three[0]), show(&three[1]), show(&nine), show(&ten), show(&v), show(&w), show(&o);
    printf("%d %d %d  %d %d %d\n", four[0].v.both.x, four[0].v.both.y, four[0].w, four[1].v.both.x, four[1].v.both.y, four[1].w);
    printf("%d %d %d  %d %d %d  %d\n", five[0][0], five[0][1], five[0][2], five[1][0], five[1][1], five[1][2], (int)sizeof(sized));
    for (int i = 0; i < 3; i++)
        printf("%d %d  ", eleven[i].x, eleven[i].y);
    printf("%d %d %d %d %d\n", twelve[0].x, twelve[0].y, twelve[1].x, twelve[1].y, (int)sizeof(twelve));
    show(&thirteen), show(&fourteen);
    show_n(&six), show_n(&seven), show_n(&eight);
    return 0;
}
