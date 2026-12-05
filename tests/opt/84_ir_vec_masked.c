/* The IR's vector loops of an if without else (IR.7): a store under a
   condition writes only the lanes the condition takes (vpmaskmovd/q),
   never the others, and a load of the if's arm reads only those lanes'
   memory (a masked load) unless the same place is read every round: here
   the elements the condition excludes lie in a page that may not be
   written, or read, so a store or load of a whole vector faults. Elements
   of 32 and 64 bits, ints, floats and doubles, the condition true or
   false taking the arm, from a comparison of 32 bits for 64-bit lanes,
   the arm's value computed in it, the store over its own loads, counts
   that are no multiple of the lanes. The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

__attribute__((noinline)) static void pos(int *restrict d, const int *restrict s, int n) { for (int i = 0; i < n; i++) if (s[i] > 0) d[i] = s[i]; }
__attribute__((noinline)) static void notthree(int64_t *d, const int *s, const int64_t *t, int n) { for (int i = 0; i < n; i++) if (s[i] != 3) d[i] = t[i] * 2 + s[i]; }
__attribute__((noinline)) static void odd(uint32_t *d, const uint32_t *s, const uint32_t *t, unsigned n) { for (unsigned i = 0; i < n; i++) if (s[i] & 1) d[i] += t[i]; }
__attribute__((noinline)) static void fl(float *d, const int *c, const float *a, long n) { for (long i = 0; i < n; i++) if (!(c[i] <= 5)) d[i] = a[i] * 0.5f + 1.0f; }
__attribute__((noinline)) static void dbl(double *d, const int64_t *c, const double *a, int n) { for (int i = 0; i < n; i++) if (c[i] < 0) d[i] = a[i] - d[i]; }
__attribute__((noinline)) static void shift(int *d, const int *s, int n) { for (int i = 0; i < n; i++) if (s[i] < 100) d[i] = s[i + 1] - 1; }

static uint64_t h;
static void mix(const void *p, size_t n)
{
    const unsigned char *b = p;
    while (n--)
        h = (h ^ *b++) * 0x100000001b3ULL;
}

int main(void)
{
    /* two pages, the second no access: an array ends at the first's end */
    long pg = 4096;
    char *m = mmap(NULL, 2 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    static int s[300], ci[300], d[300];
    static int64_t t64[300], d64[300], c64[300];
    static uint32_t u[300], ut[300], ud[300];
    static float fa[300], fd[300];
    static double da[300], dd[300];
    if (m == MAP_FAILED)
        return 1;
    for (int n = 0; n < 80; n++) {
        h = 0;
        for (int i = 0; i < 300; i++) {
            s[i] = (i * 37 + n) % 11 - 5, ci[i] = (i * 13 + n) % 9, d[i] = i;
            t64[i] = (int64_t)i * n - 7, d64[i] = -i, c64[i] = (i % 5) - 2;
            u[i] = (uint32_t)(i * 7 + n), ut[i] = (uint32_t)(i ^ n), ud[i] = (uint32_t)i;
            fa[i] = (float)i * 0.25f, fd[i] = 1.0f, da[i] = i * 0.125, dd[i] = 2.0;
        }
        pos(d + 1, s + n % 3, n); mix(d, sizeof d);
        notthree(d64, s, t64, n); mix(d64, sizeof d64);
        odd(ud, u, ut, (unsigned)n); mix(ud, sizeof ud);
        fl(fd, ci, fa, n); mix(fd, sizeof fd);
        dbl(dd, c64, da, n); mix(dd, sizeof dd);
        odd(ud + 2, ud, ud + 1, (unsigned)n); mix(ud, sizeof ud);
        shift(d, d, n); mix(d, sizeof d);
        {
            /* the guard: n ints end at the page's end; where s is 0 from
               k on, d and t past k are in the page no one may touch */
            int k = n / 2, *gd, *gs = (int *)m;
            int64_t *gt;
            mprotect(m, 2 * pg, PROT_READ | PROT_WRITE);
            memset(m, 0, 2 * pg);
            for (int i = 0; i < n; i++)
                gs[i] = i < k ? (i % 3) + 1 : 0;
            gd = (int *)(m + pg) - k;   /* d[k...] in the second page */
            mprotect(m + pg, pg, PROT_NONE);
            pos(gd, gs, n);
            mprotect(m + pg, pg, PROT_READ | PROT_WRITE);
            mix(gd, k * sizeof *gd);
            /* a load of the arm: t's elements past k unreadable (s 3
               there: not taken) */
            for (int i = 0; i < n; i++)
                gs[i] = i < k ? i % 3 : 3;
            gt = (int64_t *)(m + pg) - k;
            for (int i = 0; i < k; i++)
                gt[i] = i * 3;
            mprotect(m + pg, pg, PROT_NONE);
            {
                static int64_t out[300];
                notthree(out, gs, gt, n);
                mix(out, sizeof out);
            }
            mprotect(m + pg, pg, PROT_READ | PROT_WRITE);
        }
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    return 0;
}
