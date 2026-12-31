/* AVX-512 (x86-64-v4 only): loops that choose by one bit of an and, tested in place and both ways round. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
int printf(const char *, ...);
#define N 64
static u8 a8[N], b8[N], c8[N];
static u32 a32[N], b32[N], c32[N], r32[N];
static _Bool z[N], y[N];

__attribute__((noinline)) static void t1(void)
{
    for (int i = 0; i < N; i++)
        r32[i] = (a32[i] & 1) ? b32[i] : c32[i];
}
__attribute__((noinline)) static void t2(void)
{
    for (int i = 0; i < N; i++) {
        u32 x = a32[i] & 1;
        r32[i] = x ? b32[i] + 3 : c32[i] * 5;
    }
}
__attribute__((noinline)) static void t3(void)
{
    for (int i = 0; i < N; i++) {
        _Bool x = a32[i] & 1;
        if (x)
            r32[i] = b32[i];
    }
}
__attribute__((noinline)) static void t4(void)
{
    for (int i = 0; i < N; i++)
        r32[i] = (a32[i] & b32[i] & 1) ? b32[i] : c32[i];
}
__attribute__((noinline)) static void t5(void)
{
    for (int i = 0; i < N; i++)
        c8[i] = (a8[i] & b8[i] & 1) ? b8[i] : c8[i];
}
__attribute__((noinline)) static void t6(void)
{
    for (int i = 0; i < N; i++)
        c8[i] = ((a8[i] & 1) & z[i]) ? b8[i] : c8[i];
}
__attribute__((noinline)) static void t7(void)
{
    for (int i = 0; i < N; i++)
        c8[i] = (z[i] & y[i]) ? b8[i] : a8[i];
}
__attribute__((noinline)) static void t8(void)
{
    for (int i = 0; i < N; i++)
        c8[i] = (z[i] & 1) ? b8[i] : a8[i];
}
__attribute__((noinline)) static void t9(void)
{
    for (int i = 0; i < N; i++) {
        _Bool x = (a32[i] >> 3) & 1;
        r32[i] = !x ? b32[i] : c32[i];
    }
}
static void out(int n)
{
    u64 h = n;
    for (int i = 0; i < N; i++)
        h = h * 1000003 + r32[i] + c8[i];
    printf("%d %llx\n", n, h);
}
int main(void)
{
    for (int i = 0; i < N; i++) {
        a32[i] = i * 2654435761u >> 5, b32[i] = i * 40503u, c32[i] = i * 77 + 1;
        a8[i] = a32[i] >> 3, b8[i] = i * 37, c8[i] = i * 11;
        z[i] = i % 3 == 0, y[i] = i % 5 < 2;
    }
    t1(); out(1); t2(); out(2); t3(); out(3); t4(); out(4); t5(); out(5);
    t6(); out(6); t7(); out(7); t8(); out(8); t9(); out(9);
    return 0;
}
