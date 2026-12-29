/* pecc's runtime: the CPU's instruction set extensions (pecc, track
   pecc/vec), x86_64 only.

   __builtin_cpu_supports("avx2") is __pecc_cpu_mask(1ull << 18) != 0, and
   a target_clones function's resolver asks __pecc_cpu_mask for each clone
   the features its target needs. The bits are pecc's own
   (lib/cpu.c), and so is the test: CPUID says the CPU has the
   extension and, for the vector ones, XGETBV that the system saves their
   registers (XCR0 bits 1-2 for AVX, 5-7 for AVX-512), as a C library's
   CPU test does. Read once; two threads asking at
   once compute the same bits.

   __pecc_cpu_and: the features a program may use, all by default; a test
   clears bits before the first ask to have the paths without them taken. */

typedef unsigned long long u64;
typedef unsigned int u32;

u64 __pecc_cpu_and = ~0ull;
static u64 have; /* the features, bit 0 set once computed */

static void cpuid(u32 leaf, u32 sub, u32 r[4])
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

static u64 xgetbv0(void)
{
    u32 lo, hi;
    __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=a"(lo), "=d"(hi) : "c"(0u)); /* xgetbv */
    return lo | (u64)hi << 32;
}

/* the CPU features, by bit */
enum {
    SSE3 = 1, SSSE3, SSE41, SSE42, POPCNT, AESNI, PCLMUL, RDRAND, RDSEED, SHA, ADX,
    BMI1, BMI2, GFNI, AVX, F16C, FMA, AVX2, VAES, VPCLMULQDQ,
    AVX512F, AVX512DQ, AVX512CD, AVX512BW, AVX512VL, AVX512VNNI, ERMS, FSRM, LZCNT, MOVBE,
    /* pecc's own (os.h has no such bits): cmpxchg16b, lahf and sahf in
       64-bit mode, xsave, the system's XSAVE on (osxsave) */
    CX16 = 40, LAHF, XSAVE, OSXSAVE,
    /* and AVX-512 beyond x86-64-v4 */
    AVX512VBMI, AVX512VBMI2, AVX512IFMA, AVX512BITALG, AVX512VPOPCNTDQ, AVX512BF16, AVX512VP2INTERSECT
};

#define BIT(f) (1ull << (f))

static u64 probe(void)
{
    u32 r[4], max, c1, b, c, d, n;
    u64 h = 1, xcr0;
    int avx, avx512;

    cpuid(0, 0, r);
    max = r[0];
    cpuid(1, 0, r);
    c1 = r[2];
    if (c1 & (1u << 0))  h |= BIT(SSE3);
    if (c1 & (1u << 9))  h |= BIT(SSSE3);
    if (c1 & (1u << 19)) h |= BIT(SSE41);
    if (c1 & (1u << 20)) h |= BIT(SSE42);
    if (c1 & (1u << 23)) h |= BIT(POPCNT);
    if (c1 & (1u << 25)) h |= BIT(AESNI);
    if (c1 & (1u << 1))  h |= BIT(PCLMUL);
    if (c1 & (1u << 30)) h |= BIT(RDRAND);
    if (c1 & (1u << 22)) h |= BIT(MOVBE);
    if (c1 & (1u << 13)) h |= BIT(CX16);
    if (c1 & (1u << 26)) h |= BIT(XSAVE);
    if (c1 & (1u << 27)) h |= BIT(OSXSAVE);
    xcr0 = (c1 & (1u << 27)) ? xgetbv0() : 0; /* OSXSAVE: XGETBV works */
    avx = (c1 & (1u << 28)) && (xcr0 & 6) == 6;
    avx512 = avx && (xcr0 & 0xe0) == 0xe0;
    if (avx) {
        h |= BIT(AVX);
        if (c1 & (1u << 12)) h |= BIT(FMA);
        if (c1 & (1u << 29)) h |= BIT(F16C);
    }
    if (max >= 7) {
        cpuid(7, 0, r);
        n = r[0], b = r[1], c = r[2], d = r[3];
        if (b & (1u << 3))  h |= BIT(BMI1);
        if (b & (1u << 8))  h |= BIT(BMI2);
        if (b & (1u << 18)) h |= BIT(RDSEED);
        if (b & (1u << 19)) h |= BIT(ADX);
        if (b & (1u << 29)) h |= BIT(SHA);
        if (c & (1u << 8))  h |= BIT(GFNI);
        if (avx) {
            if (b & (1u << 5))  h |= BIT(AVX2);
            if (c & (1u << 9))  h |= BIT(VAES);
            if (c & (1u << 10)) h |= BIT(VPCLMULQDQ);
        }
        if (avx512 && (b & (1u << 16))) {
            h |= BIT(AVX512F);
            if (b & (1u << 17)) h |= BIT(AVX512DQ);
            if (b & (1u << 28)) h |= BIT(AVX512CD);
            if (b & (1u << 30)) h |= BIT(AVX512BW);
            if (b & (1u << 31)) h |= BIT(AVX512VL);
            if (c & (1u << 11)) h |= BIT(AVX512VNNI);
            if (c & (1u << 1))  h |= BIT(AVX512VBMI);
            if (c & (1u << 6))  h |= BIT(AVX512VBMI2);
            if (b & (1u << 21)) h |= BIT(AVX512IFMA);
            if (c & (1u << 12)) h |= BIT(AVX512BITALG);
            if (c & (1u << 14)) h |= BIT(AVX512VPOPCNTDQ);
            if (d & (1u << 8))  h |= BIT(AVX512VP2INTERSECT);
            if (n >= 1) {
                cpuid(7, 1, r);
                if (r[0] & (1u << 5)) h |= BIT(AVX512BF16);
            }
        }
    }
    cpuid(0x80000000u, 0, r);
    if (r[0] >= 0x80000001u) {
        cpuid(0x80000001u, 0, r);
        if (r[2] & (1u << 5)) h |= BIT(LZCNT);
        if (r[2] & (1u << 0)) h |= BIT(LAHF);
    }
    return h;
}

/* 1 if the CPU has every feature of mask (and __pecc_cpu_and allows them) */
int __pecc_cpu_mask(u64 mask)
{
    u64 h = *(volatile u64 *)&have; /* (8 aligned bytes: one load, one store) */
    if (!h) {
        h = probe();
        *(volatile u64 *)&have = h;
    }
    h &= __pecc_cpu_and;
    return (h & mask) == mask;
}
