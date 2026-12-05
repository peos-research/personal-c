/* A load read only by the extension after it (efuse): made where the load
   is, while its address's values live. Made at the extension, an index
   whose life ended at the load had its register given to the base
   (movswq (%r11,%r11,2)), and this program from pgen (seed 8204955, the
   fuzz of the third batch) crashed at -O2. The expected output is gcc's. */
/* pgen 8204955 (PECC-RELIABILITY.md CR6) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((noreturn, noinline)) static void die(int line)
{
    printf("pgen: an identity failed at line %d\n", line);
    exit(3);
}
#define CHECK(c) ((c) ? (void)0 : die(__LINE__))

struct s0 { uint32_t f0; int64_t f1; uint32_t f2; int32_t f3; };
struct s1 { int32_t f0; };
struct s2 { uint64_t f0; int32_t f1; uint64_t f2; };
static double gd0 = 0x1.4cp+6;
static uint32_t g0 = (uint32_t)0x2fb53696ULL;
static uint32_t g1 = (uint32_t)0x44b975d5ULL;
static uint32_t g2 = (uint32_t)0x8e2533cULL;
static int16_t g3 = (int16_t)0x8a65ULL;
static int16_t a0[32] = { (int16_t)0xccdaULL, (int16_t)0x3466ULL, (int16_t)0x25a7ULL, (int16_t)0x8b8eULL, (int16_t)0x5c54ULL, (int16_t)0x9e66ULL, (int16_t)0x1cb4ULL, (int16_t)0x4afeULL, (int16_t)0xe81cULL, (int16_t)0xd19cULL, (int16_t)0x2e6fULL, (int16_t)0xa7a0ULL, (int16_t)0x421dULL, (int16_t)0xcfeaULL, (int16_t)0xba39ULL, (int16_t)0x2f8cULL, (int16_t)0xfa2ULL, (int16_t)0x170ULL, (int16_t)0x1f57ULL, (int16_t)0x3bbeULL, (int16_t)0x60a3ULL, (int16_t)0xf251ULL, (int16_t)0xf4c1ULL, (int16_t)0x8c7dULL, (int16_t)0x359eULL, (int16_t)0x6075ULL, (int16_t)0x5e40ULL, (int16_t)0xf006ULL, (int16_t)0x21b8ULL, (int16_t)0xd757ULL, (int16_t)0x2ae0ULL, (int16_t)0x6de0ULL };

__attribute__((noinline)) static uint8_t f0(uint8_t l0, int64_t l1);
static inline struct s2 f1(int16_t l0, uint64_t l1, int64_t l2, struct s2 sp);

static inline struct s2 f1(int16_t l0, uint64_t l1, int64_t l2, struct s2 sp)
{
    uint16_t l3 = (uint16_t)0x3601ULL;
    l3 = (uint16_t)((uint32_t)(!((uint32_t)((int32_t)((uint32_t)(((uint32_t)0x6ULL) < ((uint32_t)g1))) <= (int32_t)((uint32_t)((int32_t)((uint32_t)l0) >> (((uint32_t)0xa0f2ULL) & 31)))))));
    {
        static void *const L0_t[4] = { &&L0_0, &&L0_1, &&L0_2, &&L0_3 };
        goto *L0_t[(((uint64_t)((int64_t)((uint64_t)sp.f1) < (int64_t)((uint64_t)g2))) ? (((uint64_t)0xf32bULL) ? ((uint64_t)0x7ULL) : ((uint64_t)0x1ULL)) : ((uint64_t)(((uint64_t)sp.f0) >> (((uint64_t)sp.f0) & 63)))) & 3u];
    L0_0:
        l3 = (uint16_t)((uint32_t)(((uint32_t)(!((uint32_t)((int32_t)((uint32_t)l1) >> (((uint32_t)l2) & 31))))) <= ((uint32_t)((int32_t)((uint32_t)((uint64_t)sp.f0)) < (int32_t)((uint32_t)(((uint32_t)0xfffffffdULL) | ((uint32_t)0xffffff73ULL)))))));
        CHECK((((uint64_t)(((uint64_t)(((uint64_t)g2) | ((uint64_t)l0))) != ((uint64_t)((int64_t)((uint64_t)sp.f1) >> (((uint64_t)a0[((uint32_t)(((uint32_t)sp.f2) << (((uint32_t)l1) & 31))) & 31u]) & 63))))) | ((uint64_t)(((uint64_t)(((uint64_t)g2) % (((uint64_t)a0[((uint32_t)(((uint32_t)sp.f2) << (((uint32_t)l1) & 31))) & 31u]) | 1u))) == ((uint64_t)(((uint64_t)l1) % (((uint64_t)g1) | 1u)))))) >= ((uint64_t)(((uint64_t)(((uint64_t)g2) | ((uint64_t)l0))) != ((uint64_t)((int64_t)((uint64_t)sp.f1) >> (((uint64_t)a0[((uint32_t)(((uint32_t)sp.f2) << (((uint32_t)l1) & 31))) & 31u]) & 63))))));
        goto L0_e;
    L0_1:
        l3 = (uint16_t)((uint32_t)l1);
        goto L0_e;
    L0_2:
        l3 = (uint16_t)((uint32_t)(((uint32_t)(~((uint32_t)(((uint32_t)sp.f1) / (((uint32_t)0xffffff4bULL) | 1u))))) != ((uint32_t)(((uint32_t)(((uint32_t)a0[((uint32_t)((uint64_t)l2)) & 31u]) < ((uint32_t)l1))) ^ ((uint32_t)l2)))));
        a0[((uint32_t)((uint64_t)(((uint64_t)sp.f2) & ((uint64_t)l3)))) & 31u] = (int16_t)((uint64_t)(((uint64_t)(-((uint64_t)((uint32_t)sp.f2)))) <= ((uint64_t)(((uint64_t)(~((uint64_t)sp.f0))) * (((uint64_t)0x800000000000000ULL) ? ((uint64_t)sp.f2) : ((uint64_t)0x7ULL))))));
        goto L0_e;
    L0_3:
        l3 = (uint16_t)((uint64_t)(((uint64_t)(((uint64_t)(((uint64_t)0x7ULL) / (((uint64_t)0xbaceULL) | 1u))) < (((uint64_t)sp.f1) ? ((uint64_t)sp.f0) : ((uint64_t)g0)))) & ((uint64_t)g0)));
        goto L0_e;
    L0_e:;
    }
    CHECK(((uint32_t)((uint64_t)(-((uint64_t)l3)))) % (((uint32_t)(((uint32_t)((int32_t)((uint32_t)l2) >> (((uint32_t)sp.f0) & 31))) <= ((uint32_t)l3))) | 1u) < (((uint32_t)(((uint32_t)((int32_t)((uint32_t)l2) >> (((uint32_t)sp.f0) & 31))) <= ((uint32_t)l3))) | 1u));
    l3 = (uint16_t)((uint64_t)((int64_t)((uint64_t)l2) >> (((uint64_t)a0[((uint32_t)(((uint32_t)0x6ULL) & ((uint32_t)l0))) & 31u]) & 63)));
    if (__builtin_expect(!!((uint32_t)l2), 0)) {
        switch ((int)(((uint32_t)(((uint32_t)(((uint32_t)sp.f0) >> (((uint32_t)g2) & 31))) << ((((uint32_t)l3) ? ((uint32_t)l3) : ((uint32_t)l3)) & 31))) & 7u)) {
        case 1:
            if (((uint32_t)(((uint32_t)((uint64_t)(((uint64_t)sp.f0) ^ ((uint64_t)0xffffffffffffffffULL)))) * ((uint32_t)g1)))) {
                l3 = (uint16_t)((uint64_t)((uint32_t)l0));
                {
                    double t0 = 0x1.32p+7;
                    double t1 = -0x1p-4 * (double)(int32_t)((uint32_t)(((uint32_t)((uint64_t)(((uint64_t)l3) << (((uint64_t)sp.f0) & 63)))) | (((uint32_t)l1) ? ((uint32_t)(!((uint32_t)l0))) : ((uint32_t)(((uint32_t)a0[((uint32_t)((int32_t)((uint32_t)g3) < (int32_t)((uint32_t)l2))) & 31u]) * ((uint32_t)sp.f1))))));
                    double t2 = 0x1.8p-2 * gd0;
                    gd0 = t0 + t1 + t2;
                }
                l3 = (uint16_t)((uint32_t)(((uint32_t)0x4000ULL) ^ ((uint32_t)((uint64_t)((int64_t)((uint64_t)a0[((uint32_t)(~((uint32_t)g3))) & 31u]) <= (int64_t)((uint64_t)a0[((uint32_t)(((uint32_t)0xfffffffdULL) != ((uint32_t)sp.f0))) & 31u]))))));
            } else {
                if (__builtin_expect(!!((uint64_t)((uint32_t)l3)), 0)) {
                    g3 = (int16_t)((uint32_t)(((uint32_t)(((uint32_t)(~((uint32_t)l2))) <= ((uint32_t)((uint64_t)g3)))) & ((uint32_t)(((uint32_t)(!((uint32_t)a0[((uint32_t)(((uint32_t)a0[((uint32_t)(((uint32_t)l2) >> (((uint32_t)g2) & 31))) & 31u]) & ((uint32_t)0x8ULL))) & 31u]))) != ((uint32_t)(((uint32_t)l0) & ((uint32_t)sp.f2)))))));
                    g3 = (int16_t)((uint32_t)l0);
                } else {
                    CHECK((uint64_t)((((uint64_t)(((uint64_t)(-((uint64_t)g1))) - ((uint64_t)(!((uint64_t)0xffffffffffffff82ULL))))) + ((uint64_t)(((uint32_t)0x9a6eULL) ? ((uint32_t)l0) : ((uint32_t)0x3197b8cbULL)))) - ((uint64_t)(((uint32_t)0x9a6eULL) ? ((uint32_t)l0) : ((uint32_t)0x3197b8cbULL)))) == ((uint64_t)(((uint64_t)(-((uint64_t)g1))) - ((uint64_t)(!((uint64_t)0xffffffffffffff82ULL))))));
                    return (struct s2){ (uint64_t)((uint64_t)((uint32_t)(!((uint32_t)0x40000000ULL)))), (int32_t)((uint32_t)((uint64_t)0x20ULL)), (uint64_t)((uint64_t)(((uint32_t)g0) ? ((uint32_t)0xf2aa4b4dULL) : ((uint32_t)sp.f0))) };
                }
                if (((uint32_t)(((uint32_t)(((uint32_t)(((uint32_t)0xe3adULL) - ((uint32_t)0x3322d4f8ULL))) >> ((((uint32_t)0xffffffa0ULL) ? ((uint32_t)a0[((uint32_t)(-((uint32_t)l3))) & 31u]) : ((uint32_t)g1)) & 31))) << (((uint32_t)((uint64_t)((int64_t)((uint64_t)g0) <= (int64_t)((uint64_t)l3)))) & 31)))) {
                    sp.f2 = (uint64_t)((uint64_t)g3);
                    {
                        double t0 = 0x1.8p-2 * gd0;
                        gd0 = t0;
                    }
                } else {
                    g1 = (uint32_t)(((uint32_t)sp.f1) ? ((uint32_t)(((uint32_t)((int32_t)((uint32_t)0x40000ULL) < (int32_t)((uint32_t)l0))) * ((uint32_t)(((uint32_t)0x20000000ULL) % (((uint32_t)0x289ebd21ULL) | 1u))))) : ((uint32_t)0x49830c74ULL));
                    return (struct s2){ (uint64_t)((uint64_t)g1), (int32_t)((uint32_t)((uint64_t)(((uint64_t)g1) & ((uint64_t)l3)))), (uint64_t)((uint64_t)((((uint64_t)a0[((uint32_t)sp.f2) & 31u]) ? ((uint64_t)a0[((uint32_t)((int32_t)((uint32_t)sp.f0) < (int32_t)((uint32_t)l1))) & 31u]) : ((uint64_t)sp.f1)) * ((uint64_t)(((uint64_t)l3) * ((uint64_t)l1))))) };
                }
            }
            break;
        case 4:
            l2 = (int64_t)((uint64_t)((int64_t)((uint64_t)((int64_t)((uint64_t)(((uint64_t)l3) * ((uint64_t)l2))) <= (int64_t)((uint64_t)(((uint64_t)0xffffffffffffffbfULL) + ((uint64_t)0x65d0580983fc3785ULL))))) < (int64_t)((uint64_t)(((uint64_t)(((uint64_t)0xfffffffffffffffeULL) | ((uint64_t)0xb319ULL))) & ((uint64_t)l3)))));
            return (struct s2){ (uint64_t)((uint64_t)(((uint64_t)(((uint64_t)0x2ULL) <= ((uint64_t)sp.f0))) * ((uint64_t)((uint32_t)0x0ULL)))), (int32_t)((uint32_t)0xbULL), (uint64_t)(((uint64_t)((int64_t)((uint64_t)0x976b423de21574cdULL) >> (((uint64_t)g0) & 63))) ? ((uint64_t)((int64_t)((uint64_t)0xffffffffffffffbbULL) < (int64_t)((uint64_t)a0[(((uint32_t)l0) ? ((uint32_t)l3) : ((uint32_t)sp.f1)) & 31u]))) : ((uint64_t)g0)) };
            break;
        case 5:
            a0[((uint32_t)(((uint64_t)0xfffffffffffffffcULL) ? ((uint64_t)l0) : ((uint64_t)a0[((uint32_t)(((uint32_t)l2) >> (((uint32_t)0xbc31ULL) & 31))) & 31u]))) & 31u] = (int16_t)((uint32_t)l0);
            CHECK((uint64_t)(((uint64_t)((int64_t)((uint64_t)l2) >> (((uint64_t)(((uint64_t)0x4a437562a73a989eULL) % (((uint64_t)0x51eULL) | 1u))) & 63))) << 16) >> 16 == (((uint64_t)((int64_t)((uint64_t)l2) >> (((uint64_t)(((uint64_t)0x4a437562a73a989eULL) % (((uint64_t)0x51eULL) | 1u))) & 63))) & (uint64_t)(~(uint64_t)0 >> 16)));
            break;
        case 6:
            if (((uint32_t)(((uint32_t)(~((uint32_t)((int32_t)((uint32_t)sp.f0) <= (int32_t)((uint32_t)l2))))) / (((uint32_t)l3) | 1u)))) {
                return (struct s2){ (uint64_t)((uint64_t)sp.f2), (int32_t)((uint32_t)(((uint32_t)g0) + ((uint32_t)(((uint32_t)0xffffffffULL) % (((uint32_t)l2) | 1u))))), (uint64_t)((uint64_t)(((uint32_t)g3) ? ((uint32_t)l2) : ((uint32_t)l1))) };
            } else {
                g2 = (uint32_t)((uint64_t)(((uint64_t)((int64_t)((uint64_t)((uint32_t)0x1ULL)) >> (((uint64_t)(((uint64_t)l1) != ((uint64_t)l2))) & 63))) != ((uint64_t)(((uint64_t)(!((uint64_t)l3))) / (((uint64_t)l2) | 1u)))));
                l3 = (uint16_t)((uint64_t)((uint32_t)(((uint32_t)((uint64_t)sp.f1)) < ((uint32_t)0xfffffffdULL))));
                CHECK(((uint32_t)(((uint32_t)(((uint32_t)a0[((uint32_t)(((uint32_t)l3) == ((uint32_t)g1))) & 31u]) != ((uint32_t)a0[((uint32_t)(-((uint32_t)0x10ULL))) & 31u]))) | ((uint32_t)(((uint32_t)sp.f2) ^ ((uint32_t)l0))))) % (((uint32_t)(((uint32_t)(!((uint32_t)l2))) <= ((uint32_t)(((uint32_t)sp.f1) != ((uint32_t)sp.f1))))) | 1u) < (((uint32_t)(((uint32_t)(!((uint32_t)l2))) <= ((uint32_t)(((uint32_t)sp.f1) != ((uint32_t)sp.f1))))) | 1u));
            }
            break;
        default:
            break;
        }
        switch ((int)(((uint32_t)(((uint32_t)(((uint32_t)l1) != ((uint32_t)sp.f2))) <= ((uint32_t)(((uint32_t)l2) & ((uint32_t)a0[((uint32_t)((uint64_t)l0)) & 31u]))))) & 7u)) {
        case 1:
            if (__builtin_expect(!!((uint32_t)((int32_t)((uint32_t)(((uint32_t)(((uint32_t)l1) * ((uint32_t)sp.f2))) - ((uint32_t)a0[((uint32_t)((int32_t)((uint32_t)l1) >> (((uint32_t)l2) & 31))) & 31u]))) < (int32_t)((uint32_t)(!((uint32_t)(!((uint32_t)l0))))))), 1)) {
                l3 = (uint16_t)(((uint32_t)l3) ? (((uint32_t)l0) ? ((uint32_t)a0[((uint32_t)a0[((uint32_t)sp.f2) & 31u]) & 31u]) : ((uint32_t)g1)) : ((uint32_t)g0));
            } else {
                l3 = (uint16_t)((uint32_t)0x100000ULL);
            }
            break;
        case 2:
            g3 = (int16_t)((uint32_t)l3);
            CHECK((uint32_t)((((uint32_t)l1) ^ (((uint32_t)l0) ? ((uint32_t)(((uint32_t)0xffffffc4ULL) == ((uint32_t)l3))) : ((uint32_t)l0))) ^ (((uint32_t)l0) ? ((uint32_t)(((uint32_t)0xffffffc4ULL) == ((uint32_t)l3))) : ((uint32_t)l0))) == ((uint32_t)l1));
            break;
        case 3:
            g2 = (uint32_t)((uint32_t)((int32_t)((uint32_t)(((uint32_t)(((uint32_t)sp.f1) <= ((uint32_t)sp.f2))) * ((uint32_t)((uint64_t)l0)))) >> (((uint32_t)(~((uint32_t)(((uint32_t)l3) >> (((uint32_t)0xfffffffeULL) & 31))))) & 31)));
            break;
        case 4:
            g0 = (uint32_t)((uint32_t)(((uint32_t)(~((uint32_t)((int32_t)((uint32_t)0xdULL) < (int32_t)((uint32_t)0x8ULL))))) / (((uint32_t)l1) | 1u)));
        case 5:
            l3 = (uint16_t)((uint32_t)((int32_t)((uint32_t)(((uint32_t)((int32_t)((uint32_t)0xcc11a52eULL) < (int32_t)((uint32_t)sp.f1))) % (((uint32_t)((uint64_t)sp.f0)) | 1u))) <= (int32_t)((uint32_t)(((uint32_t)0xffffff90ULL) >> ((((uint32_t)g1) ? ((uint32_t)sp.f0) : ((uint32_t)a0[((uint32_t)(((uint32_t)sp.f0) % (((uint32_t)l1) | 1u))) & 31u])) & 31)))));
            break;
        default:
            break;
        }
        return (struct s2){ (uint64_t)((uint64_t)(((uint64_t)((int64_t)((uint64_t)a0[((uint32_t)(~((uint32_t)g3))) & 31u]) >> (((uint64_t)l0) & 63))) ^ ((uint64_t)0x64abb15a3fe48f3fULL))), (int32_t)((uint32_t)(((uint32_t)l3) >> (((uint32_t)((uint64_t)l2)) & 31))), (uint64_t)((uint64_t)sp.f2) };
    }
    return (struct s2){ (uint64_t)((uint64_t)(((uint64_t)(((uint64_t)a0[(((uint32_t)sp.f2) ? ((uint32_t)0xde9244d4ULL) : ((uint32_t)0x4cc78023ULL)) & 31u]) * ((uint64_t)l0))) % (((uint64_t)(-((uint64_t)(((uint64_t)a0[((uint32_t)g0) & 31u]) | ((uint64_t)g2))))) | 1u))), (int32_t)((uint32_t)sp.f0), (uint64_t)((uint64_t)((uint32_t)(~((uint32_t)0x4000000ULL)))) };
}

__attribute__((noinline)) static uint8_t f0(uint8_t l0, int64_t l1)
{
    uint8_t l2 = (uint8_t)0xe9ULL;
    uint32_t l3 = (uint32_t)0x6059d2edULL;
    int8_t l4 = (int8_t)0xeULL;
    l2 = (uint8_t)({ struct s2 t_ = f1((int16_t)((uint32_t)g0), (uint64_t)((uint64_t)(((uint64_t)(((uint64_t)0xbULL) >> (((uint64_t)g3) & 63))) >> (((uint64_t)(((uint64_t)0x40ULL) / (((uint64_t)g2) | 1u))) & 63))), (int64_t)((uint64_t)((uint32_t)((int32_t)((uint32_t)l1) < (int32_t)((uint32_t)l1)))), (struct s2){ (uint64_t)((uint32_t)(((uint32_t)0xd09ULL) % (((uint32_t)(!((uint32_t)0x4ULL))) | 1u))), (int32_t)((uint64_t)(((uint64_t)g1) % (((uint64_t)(((uint64_t)g3) + ((uint64_t)g1))) | 1u))), (uint64_t)(((uint64_t)(((uint64_t)0xfffffffffffffffeULL) << (((uint64_t)0xfffffffffffffffdULL) & 63))) ? ((uint64_t)0x8ULL) : ((uint64_t)g1)) }); (uint64_t)t_.f0 ^ (uint64_t)t_.f1 ^ (uint64_t)t_.f2; });
    if (((uint32_t)0x2ULL)) {
        {
            static void *const L1_t[4] = { &&L1_0, &&L1_1, &&L1_2, &&L1_3 };
            goto *L1_t[((uint32_t)(((uint32_t)(((uint32_t)g2) | ((uint32_t)0xfffffffdULL))) & ((uint32_t)(((uint32_t)l3) / (((uint32_t)a0[((uint32_t)0xf3bfULL) & 31u]) | 1u))))) & 3u];
        L1_0:
            l3 = (uint32_t)((uint32_t)(((uint32_t)(~((uint32_t)(-((uint32_t)0xfffffffdULL))))) == ((uint32_t)(((uint32_t)(((uint32_t)g2) | ((uint32_t)l0))) < ((uint32_t)(((uint32_t)l0) >> (((uint32_t)l3) & 31)))))));
            CHECK((uint32_t)((((uint32_t)(((uint32_t)l0) | ((uint32_t)(!((uint32_t)g1))))) ^ ((uint32_t)0x8000000ULL)) ^ ((uint32_t)0x8000000ULL)) == ((uint32_t)(((uint32_t)l0) | ((uint32_t)(!((uint32_t)g1))))));
            goto L1_e;
        L1_1:
            l3 = (uint32_t)((uint32_t)(((uint32_t)((int32_t)((uint32_t)(~((uint32_t)l3))) <= (int32_t)((uint32_t)(((uint32_t)g0) | ((uint32_t)l4))))) / (((uint32_t)(((uint32_t)0x451ULL) <= ((uint32_t)g3))) | 1u)));
            goto L1_e;
        L1_2:
            return (uint8_t)((uint32_t)(~((uint32_t)((uint64_t)0xaULL))));
            l0 = (uint8_t)((uint32_t)(((((uint32_t)0x145ULL) ? ((uint32_t)g0) : ((uint32_t)l1)) ? ((uint32_t)0x40000ULL) : ((uint32_t)l2)) & ((uint32_t)((int32_t)((uint32_t)a0[((uint32_t)(((uint32_t)g1) & ((uint32_t)g3))) & 31u]) >> (((uint32_t)((int32_t)((uint32_t)l2) >> (((uint32_t)l2) & 31))) & 31)))));
            goto L1_e;
        L1_3:
            l3 = (uint32_t)((uint32_t)l2);
            l3 = (uint32_t)((uint64_t)(((uint64_t)a0[(((uint32_t)l2) ? ((uint32_t)g0) : ((uint32_t)l1)) & 31u]) <= ((uint64_t)(~((uint64_t)(((uint64_t)g0) * ((uint64_t)0x40000000000000ULL)))))));
            goto L1_e;
        L1_e:;
        }
    }
    CHECK(((uint32_t)(((uint32_t)(((uint32_t)g2) + ((uint32_t)l3))) >> (((uint32_t)l3) & 31))) % (((uint32_t)0xffffff8fULL) | 1u) < (((uint32_t)0xffffff8fULL) | 1u));
    l4 = (int8_t)(int32_t)gd0;
    l4 = (int8_t)(((uint64_t)((uint32_t)l1)) ? ((((uint64_t)0x8ULL) ? ((uint64_t)0x7f78ULL) : ((uint64_t)l0)) ? ((uint64_t)(~((uint64_t)a0[((uint32_t)a0[((uint32_t)l1) & 31u]) & 31u]))) : ((uint64_t)0xfffffffffffffffcULL)) : ((uint64_t)(((uint64_t)(((uint64_t)l2) + ((uint64_t)a0[((uint32_t)(((uint32_t)g1) != ((uint32_t)g3))) & 31u]))) / (((uint64_t)(((uint64_t)0xd00fULL) < ((uint64_t)l0))) | 1u))));
    {
        static void *const L2_t[4] = { &&L2_0, &&L2_1, &&L2_2, &&L2_3 };
        goto *L2_t[((uint32_t)(((uint32_t)((int32_t)((uint32_t)g3) >> (((uint32_t)g3) & 31))) / (((uint32_t)0x40000ULL) | 1u))) & 3u];
    L2_0:
        l1 = (int64_t)((uint32_t)(((uint32_t)((((uint32_t)0xef4134bbULL) ? ((uint32_t)0xffffffd3ULL) : ((uint32_t)l0)) >> (((uint32_t)((int32_t)((uint32_t)0x8ULL) <= (int32_t)((uint32_t)l0))) & 31))) != ((uint32_t)a0[((uint32_t)(((uint32_t)l3) <= ((uint32_t)g3))) & 31u])));
        l4 = (int8_t)((uint32_t)0xdc75ULL);
        goto L2_e;
    L2_1:
        l4 = (int8_t)({ struct s2 t_ = f1((int16_t)(((uint64_t)(((uint64_t)0xe231ULL) << (((uint64_t)0xffffffffffffffa3ULL) & 63))) ? ((uint64_t)0x1000000000000ULL) : ((uint64_t)(((uint64_t)0x36d3ULL) < ((uint64_t)l1)))), (uint64_t)((uint32_t)((((uint32_t)g2) ? ((uint32_t)0xfffffffeULL) : ((uint32_t)0x16d3e0edULL)) & ((uint32_t)g2))), (int64_t)((uint32_t)(((uint32_t)(((uint32_t)l0) << (((uint32_t)0x1ULL) & 31))) != ((uint32_t)(!((uint32_t)a0[((uint32_t)(((uint32_t)0xffffffffULL) == ((uint32_t)l1))) & 31u]))))), (struct s2){ (uint64_t)((uint32_t)(((uint32_t)(((uint32_t)0xcULL) * ((uint32_t)0xffffffbdULL))) < ((uint32_t)(((uint32_t)l2) != ((uint32_t)g1))))), (int32_t)((uint32_t)(!(((uint32_t)l1) ? ((uint32_t)l3) : ((uint32_t)g0)))), (uint64_t)((uint32_t)a0[((uint32_t)((uint64_t)g2)) & 31u]) }); (uint64_t)t_.f0 ^ (uint64_t)t_.f1 ^ (uint64_t)t_.f2; });
        CHECK((uint64_t)(((uint64_t)((uint32_t)(((uint32_t)l3) & ((uint32_t)a0[((uint32_t)(((uint32_t)a0[((uint32_t)(((uint32_t)g1) | ((uint32_t)0x80ULL))) & 31u]) + ((uint32_t)g0))) & 31u])))) << 1) >> 1 == (((uint64_t)((uint32_t)(((uint32_t)l3) & ((uint32_t)a0[((uint32_t)(((uint32_t)a0[((uint32_t)(((uint32_t)g1) | ((uint32_t)0x80ULL))) & 31u]) + ((uint32_t)g0))) & 31u])))) & (uint64_t)(~(uint64_t)0 >> 1)));
        goto L2_e;
    L2_2:
        l2 = (uint8_t)((uint64_t)((int64_t)((uint64_t)((int64_t)((uint64_t)l4) >> (((uint64_t)(((uint64_t)l3) == ((uint64_t)l0))) & 63))) <= (int64_t)((uint64_t)(((uint64_t)(((uint64_t)0xffffffffffffff79ULL) <= ((uint64_t)l4))) * ((uint64_t)((uint32_t)l2))))));
        goto L2_e;
    L2_3:
        g0 = (uint32_t)({ struct s2 t_ = f1((int16_t)((uint32_t)((int32_t)((uint32_t)(((uint32_t)g2) / (((uint32_t)g3) | 1u))) <= (int32_t)((uint32_t)g3))), (uint64_t)((uint64_t)(((uint64_t)(((uint64_t)0xcc7ULL) + ((uint64_t)0x2ad013385b510490ULL))) == ((uint64_t)0x93899a0706cde9d4ULL))), (int64_t)((uint64_t)(((uint64_t)0x4f4aULL) <= ((uint64_t)(((uint64_t)a0[((uint32_t)(((uint32_t)g0) << (((uint32_t)0x331be412ULL) & 31))) & 31u]) <= ((uint64_t)0xfd03ULL))))), (struct s2){ (uint64_t)((uint64_t)((uint32_t)(((uint32_t)l3) | ((uint32_t)l1)))), (int32_t)((uint32_t)(((uint32_t)(((uint32_t)l2) >> (((uint32_t)0xfffffffeULL) & 31))) + ((uint32_t)(((uint32_t)l4) & ((uint32_t)l0))))), (uint64_t)((uint32_t)(((uint32_t)l2) - ((uint32_t)l1))) }); (uint64_t)t_.f0 ^ (uint64_t)t_.f1 ^ (uint64_t)t_.f2; });
        a0[((uint32_t)(((uint32_t)(((uint32_t)l2) ^ ((uint32_t)0x400000ULL))) | ((uint32_t)a0[((uint32_t)(((uint32_t)g3) * ((uint32_t)0x515eULL))) & 31u]))) & 31u] = (int16_t)((uint32_t)(((uint32_t)((int32_t)((uint32_t)l0) >> (((uint32_t)(((uint32_t)g1) - ((uint32_t)g0))) & 31))) == ((uint32_t)((uint64_t)(((uint64_t)g0) << (((uint64_t)l2) & 63))))));
        goto L2_e;
    L2_e:;
    }
    return (uint8_t)(((uint32_t)(((uint32_t)(((uint32_t)0x61fa7ec5ULL) == ((uint32_t)g3))) ^ ((uint32_t)(((uint32_t)l2) / (((uint32_t)0xfffffffeULL) | 1u))))) ? ((uint32_t)(-((uint32_t)((int32_t)((uint32_t)a0[((uint32_t)(((uint32_t)g2) ^ ((uint32_t)l1))) & 31u]) <= (int32_t)((uint32_t)g0))))) : ((uint32_t)(((uint32_t)(((uint32_t)0xffffffd1ULL) | ((uint32_t)a0[((uint32_t)0xfac944c4ULL) & 31u]))) | (((uint32_t)0xffffff3aULL) ? ((uint32_t)g2) : ((uint32_t)a0[((uint32_t)l2) & 31u])))));
}

static uint64_t mix(uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001b3ULL; }

int main(void)
{
    uint64_t h = 0xcbf29ce484222325ULL, r;
    int i;
    r = (uint64_t)f0((uint8_t)0x1234, (int64_t)0x9876543210ULL);
    h = mix(h, r);
    h = mix(h, (uint64_t)g0);
    h = mix(h, (uint64_t)g1);
    h = mix(h, (uint64_t)g2);
    h = mix(h, (uint64_t)g3);
    for (i = 0; i < 32; i++)
        h = mix(h, (uint64_t)a0[i]);
    { uint64_t u; memcpy(&u, &gd0, 8); h = mix(h, u); }
#ifdef PGEN_DUMP
    printf("r %016llx\n", (unsigned long long)r);
    printf("g0 %016llx\n", (unsigned long long)(uint64_t)g0);
    printf("g1 %016llx\n", (unsigned long long)(uint64_t)g1);
    printf("g2 %016llx\n", (unsigned long long)(uint64_t)g2);
    printf("g3 %016llx\n", (unsigned long long)(uint64_t)g3);
    for (i = 0; i < 32; i++)
        printf("a0[%d] %016llx\n", i, (unsigned long long)(uint64_t)a0[i]);
    { uint64_t u; memcpy(&u, &gd0, 8); printf("gd0 %016llx\n", (unsigned long long)u); }
#endif
    if (h != 0x4a6c1073b597534bULL) {
        printf("pgen: checksum %016llx, expected %016llx\n", (unsigned long long)h, 0x4a6c1073b597534bULL);
        return 1;
    }
    printf("pgen: ok %016llx\n", (unsigned long long)h);
    return 0;
}
