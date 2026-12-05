/* The IR's vector loops of floating sums without #pragma omp simd (IR.7):
   the products, quotients and differences lane by lane, each lane's
   value added to the sum one by one in the source's order (no
   reassociation: the result is the scalar loop's bit for bit), s + x and
   x + s (a NaN's payload is the first operand's), sums a different order
   would change (large and small terms, cancellation), -0.0 and 0 starts,
   infinities and NaNs among the terms, floats and doubles, maps of
   floats stored, counts no multiple of the lanes. Bits printed. The
   expected output is gcc's (-O2 vectorizes the products and adds in order
   too). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

__attribute__((noinline)) static double dot(const double *a, const double *b, int n) { double s = 0; for (int i = 0; i < n; i++) s += a[i] * b[i]; return s; }
__attribute__((noinline)) static double dotr(const double *a, const double *b, long n) { double s = -0.0; for (long i = 0; i < n; i++) s = a[i] * b[i] + s; return s; }
__attribute__((noinline)) static float fdot(const float *a, const float *b, unsigned n) { float s = 1.0f; for (unsigned i = 0; i < n; i++) s += a[i] * b[i]; return s; }
__attribute__((noinline)) static float fquot(const float *a, int n) { float s = -0.0f; for (int i = 0; i < n; i++) s = (a[i] / 3.0f - 0.25f) + s; return s; }
__attribute__((noinline)) static double dsum2(const double *a, const double *b, double k, int n)
{
    double s = 0, t = 1;
    for (int i = 0; i < n; i++)
        s += a[i] - k, t += b[i] * k;
    return s * 3 + t;
}
__attribute__((noinline)) static void fmap(float *d, const float *a, const float *b, float k, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * k - b[i] / 7.0f; }
__attribute__((noinline)) static void dmap(double *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = (a[i] + 0.5) * a[i]; }

static uint64_t h;
static void mixd(double x) { uint64_t u; memcpy(&u, &x, 8); h = (h ^ u) * 0x100000001b3ULL; }
static void mixf(float x) { uint32_t u; memcpy(&u, &x, 4); h = (h ^ u) * 0x100000001b3ULL; }

int main(void)
{
    static double a[300], b[300], d[300];
    static float fa[300], fb[300], fd[300];
    for (int n = 0; n < 70; n++) {
        h = 0;
        for (int i = 0; i < 300; i++) {
            /* (terms of very different sizes: their order shows) */
            a[i] = (i % 7 == 3 ? 1e16 : 1.0) * ((i * 37 + n) % 19 - 9) + 0.1 * i;
            b[i] = (i % 5 == 2 ? -1.0 : 1.0) / (i + 1);
            fa[i] = (float)a[i] * (i % 4 == 1 ? 1e7f : 1.0f);
            fb[i] = (float)b[i];
            d[i] = 0, fd[i] = 0;
        }
        mixd(dot(a, b, n));
        mixd(dotr(a, b, n));
        mixf(fdot(fa, fb, (unsigned)n));
        mixf(fquot(fa, n));
        mixd(dsum2(a, b, 0.3, n));
        fmap(fd, fa, fb, 1.5f, n);
        dmap(d, a, n);
        for (int i = 0; i < 300; i++)
            mixf(fd[i]), mixd(d[i]);
        /* infinities and NaNs among the terms */
        if (n > 5) {
            a[n / 2] = 1.0 / 0.0, fa[n / 3] = -1.0f / 0.0f;
            mixd(dot(a, b, n)), mixf(fdot(fa, fb, (unsigned)n));
            a[n / 2 + 1] = -1.0 / 0.0;
            mixd(dot(a, b, n)), mixd(dotr(a, b, n));
        }
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    return 0;
}
