/* The flags a comparison needs are often there already: a comparison with 0
   is a test, == 0 or != 0 of an add, sub, and, or, xor right after it reads
   that operation's ZF, and a branch on a comparison's result right after
   its setcc reads the flags the setcc read. What must stay a comparison: a
   signed one after a sub (its overflow), one of another width than the
   operation's, one with code between that changes the flags. And what a
   value that is 0 or 1 makes plain: != 0 of it and its sign extension are
   the value, a mask over a narrower mask is no code, the comparison a
   block's only way in just made is not made again, and a select on such a
   value is a test and a cmov. The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
typedef long long i64;
typedef unsigned u32;

#define NI __attribute__((noinline)) static

static u64 seen;
NI void note(u64 k) { seen = seen * 0x9e3779b97f4a7c15ull + k + 1; }

/* a comparison with 0 */
NI int z_eq(int a) { if (a == 0) note(1); return a; }
NI int z_lt(i64 a) { if (a < 0) note(2); return (int)a; }
NI int z_le(int a) { if (a <= 0) note(3); return a; }
NI int z_gt(i64 a) { if (a > 0) note(4); return (int)a; }
NI int z_sel(int a, int x, int y) { return a != 0 ? x : y; }

/* == 0 and != 0 of the operation before */
NI int add_z(int a, int b) { int c = (int)((u32)a + (u32)b); if (c == 0) note(5); return c; }
NI u32 and_nz(u32 a, u32 b) { u32 c = a & b; if (c) note(c); return c + 3; }
NI i64 sub_nz(i64 a, i64 b) { i64 c = (i64)((u64)a - (u64)b); if (c != 0) note(7); return c; }
NI u64 xor_z(u64 a, u64 b) { u64 c = a ^ b; if (!c) note(8); return c; }
NI u32 or_z(u32 a, u32 b) { u32 c = a | b; if (c == 0) note(9); return c; }
NI u32 imm_nz(u32 a) { u32 c = a & 0xff00; if (c) note(10); return c; }

/* not these: the sub's flags are not its result's sign where it overflows */
NI i64 sub_gt(i64 a, i64 b) { i64 c = (i64)((u64)a - (u64)b); if (c > 0) note(11); return c; }
NI i64 sub_lt(i64 a, i64 b) { i64 c = (i64)((u64)a - (u64)b); if (c < 0) note(12); return c; }
NI int add_le(int a, int b) { int c = (int)((u32)a + (u32)b); if (c <= 0) note(13); return c; }
/* nor another width's zero */
NI u64 wide_low(u64 a, u64 b) { u64 c = a + b; if ((u32)c == 0) note(14); return c; }
NI u64 low_wide(u32 a, u32 b) { u64 c = (u64)a + b; if (c == 0) note(15); return c; }
NI u32 byte_z(u32 a, u32 b) { unsigned char c = (unsigned char)(a + b); if (c == 0) note(16); return c; }
NI u32 short_z(u32 a, u32 b) { unsigned short c = (unsigned short)(a - b); if (c != 0) note(17); return c; }

/* a branch on a comparison's result that is kept */
NI int keep_st(int a, int b, int *p) { int c = a < b; *p = c; if (c) note(18); return 8; }
NI int keep_ret(int a, int b) { int c = a < b; if (c) note(19); return 8 + c; }
NI int keep_u(u64 a, u64 b, int *p) { int c = a >= b; *p = c; if (!c) note(20); return 5; }
NI int keep_eq(i64 a, i64 b) { int c = a == b; if (c) note(21); return c * 3; }
/* code between that changes the flags */
NI int keep_add(int a, int b, int x) { int c = a < b; int d = (int)((u32)c + (u32)x); if (c) note((u64)d); return d; }
NI int keep_two(int a, int b, int x, int y) { int c = a < b, e = x > y; if (c) note(22); if (e) note(23); return c + 2 * e; }

/* a value that is 0 or 1 (a comparison's result, a parameter that is
   passed 0 or 1 on every way): tested, extended, selected on */
NI int modkey(u32 k, const unsigned char *p, int mode)
{
    _Bool mod = k >= 0xe0 && k <= 0xe7;
    _Bool now = (p[(k >> 3) & 31] & (1u << (k & 7))) != 0;
    if (mode == 0) {
        if (!mod)
            return 1;
    } else if (mode == 1) {
        if (mod || !now)
            return 2;
    }
    return now;
}
NI i64 sel_phi(int k, i64 x, i64 y)
{
    _Bool m = 0;
    if (k > 3) {
        note(40);
        m = 1;
    }
    note(41);
    return m ? x : y;
}
NI i64 sel_mem(const _Bool *m, i64 x, i64 y) { note(42); return *m ? x : y; }
NI int sel_int(const int *m, int x, int y) { note(43); return *m ? x : y; }
/* a mask over a mask */
NI u32 mask2(u32 k) { return 1u << ((k & 7) & 31); }
NI u32 mask_keep(u32 k) { return 1u << ((k & 0x47) & 31); }
NI u64 mask_load(const unsigned char *p) { return (u64)(*p & 0xff) << 3 & 0x7ff; }
/* the same comparison again on the only way in, and where there are two */
NI int cmp_again(u64 a, u64 b) { if (a == b) return 1; if (a >= b) note(44); return 0; }
NI int cmp_three(int a, int b) { if (a == b) return 0; if (a < b) return -1; note(45); return 1; }
NI int cmp_join(u64 a, u64 b, int k)
{
    if (k) {
        if (a == b)
            note(46);
    } else
        note(47);
    if (a < b)
        return 1;
    return 0;
}

/* in loops */
NI u32 loop_and(const unsigned char *p, int n)
{
    u32 k = 0;
    while (n) {
        k += *p++;
        n -= 1;
        if (k & 64)
            note(k);
    }
    return k;
}
NI int loop_cmp(const int *p, int n, int lim)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        int over = p[i] > lim;
        m += over;
        if (over)
            note((u64)i);
    }
    return m;
}

/* a count under a flag a loop carries (0 or 1 on every way round): the
   select between the count and the count + 1 is an add of the flag turned,
   and the flag is a block's parameter, no instruction */
NI u64 words(const unsigned char *p, u64 len)
{
    u64 n = 0, w = 0, i;
    int in = 0;
    for (i = 0; i < len; i++) {
        if (p[i] == ' ') {
            in = 0;
        } else {
            if (!in)
                w++;
            in = 1;
            n++;
        }
    }
    return w ? n + w - 1 : 0;
}
NI u64 runs(const unsigned char *p, u64 len)
{
    u64 r = 0, i;
    _Bool up = 0;
    for (i = 1; i < len; i++) {
        _Bool now = p[i] > p[i - 1];
        r = up ? r + now : r;
        up = now;
    }
    return r;
}

static u64 mix(u64 h) { h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ull; h ^= h >> 32; return h; }

int main(void)
{
    static const i64 v[] = { 0, 1, -1, 2, -2, 64, 255, 256, 65535, 65536, 0x7fffffff, -0x7fffffff - 1,
        0xffffffffll, 0x100000000ll, 0x7fffffffffffffffll, -0x7fffffffffffffffll - 1, 0x00ff00ff00ll, -65536 };
    static const unsigned char keys[32] = { 1, 0x80, 0, 0xff, 0x10, 0, 0, 3, [28] = 0x55, 0xaa, 0, 0x81 };
    static const _Bool yes = 1, no = 0;
    int n = sizeof v / sizeof v[0], i, j, t = 0, ib;
    u64 h = 0;
    for (i = 0; i < n; i++) {
        i64 a = v[i];
        h = mix(h ^ (u64)z_eq((int)a)), h = mix(h ^ (u64)z_lt(a)), h = mix(h ^ (u64)z_le((int)a)), h = mix(h ^ (u64)z_gt(a));
        h = mix(h ^ imm_nz((u32)a));
        h = mix(h ^ mask2((u32)a)), h = mix(h ^ mask_keep((u32)a)), h = mix(h ^ mask_load((const unsigned char *)&v[i]));
        for (j = 0; j < 3; j++)
            h = mix(h ^ (u64)modkey((u32)a & 0xff, keys, j)), h = mix(h ^ (u64)modkey(0xe0 + (u32)(i & 7), keys, j));
        for (j = 0; j < n; j++) {
            i64 b = v[j];
            h = mix(h ^ (u64)z_sel((int)a, (int)b, 7));
            h = mix(h ^ (u64)add_z((int)a, (int)b)), h = mix(h ^ and_nz((u32)a, (u32)b)), h = mix(h ^ (u64)sub_nz(a, b));
            h = mix(h ^ xor_z((u64)a, (u64)b)), h = mix(h ^ or_z((u32)a, (u32)b));
            h = mix(h ^ (u64)sub_gt(a, b)), h = mix(h ^ (u64)sub_lt(a, b)), h = mix(h ^ (u64)add_le((int)a, (int)b));
            h = mix(h ^ wide_low((u64)a, (u64)b)), h = mix(h ^ low_wide((u32)a, (u32)b));
            h = mix(h ^ byte_z((u32)a, (u32)b)), h = mix(h ^ short_z((u32)a, (u32)b));
            h = mix(h ^ (u64)keep_st((int)a, (int)b, &t)), h = mix(h ^ (u64)t), h = mix(h ^ (u64)keep_ret((int)a, (int)b));
            h = mix(h ^ (u64)keep_u((u64)a, (u64)b, &t)), h = mix(h ^ (u64)t), h = mix(h ^ (u64)keep_eq(a, b));
            h = mix(h ^ (u64)keep_add((int)a, (int)b, (int)(a ^ b)));
            h = mix(h ^ (u64)keep_two((int)a, (int)b, (int)b, (int)a));
            h = mix(h ^ (u64)cmp_again((u64)a, (u64)b)), h = mix(h ^ (u64)cmp_three((int)a, (int)b));
            h = mix(h ^ (u64)cmp_join((u64)a, (u64)b, i & 1)), h = mix(h ^ (u64)cmp_join((u64)a, (u64)b, 0));
            h = mix(h ^ (u64)sel_phi((int)a, b, a)), h = mix(h ^ (u64)sel_mem(&yes, a, b)), h = mix(h ^ (u64)sel_mem(&no, a, b));
            ib = (int)b;
            h = mix(h ^ (u64)sel_int(&ib, (int)a, 7));
        }
    }
    printf("hash %llx seen %llx\n", h, seen);
    {
        static const unsigned char s[12] = { 1, 2, 60, 1, 0, 64, 100, 200, 7, 9, 250, 3 };
        static const int w[8] = { 5, -3, 100, 7, 8, 0x7fffffff, -9, 8 };
        /* (each call its own statement: they all note, in this order) */
        u32 la = loop_and(s, 12);
        int c1 = loop_cmp(w, 8, 7), c2;
        i64 g, l;
        u64 wl, lw;
        u32 bz, sz;
        int al;
        c2 = loop_cmp(w, 8, -100);
        printf("%u %d %d\n", la, c1, c2);
        g = sub_gt(-0x7fffffffffffffffll - 1, 1);
        l = sub_lt(0x7fffffffffffffffll, -1);
        al = add_le(0x7fffffff, 1);
        printf("%lld %lld %d\n", g, l, al);
        wl = wide_low(0xffffffffull, 1);
        lw = low_wide(0xffffffffu, 1);
        bz = byte_z(255, 1);
        sz = short_z(65536, 0);
        printf("%llu %llu %u %u\n", wl, lw, bz, sz);
        printf("seen %llx\n", seen);
        printf("%llu %llu %llu %llu %llu\n", words((const unsigned char *)"ab  cd e ", 9),
            words((const unsigned char *)"   ", 3), words((const unsigned char *)"x", 1), words(s, 12), runs(s, 12));
    }
    return 0;
}
