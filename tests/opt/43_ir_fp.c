/* Scalar floating point in VEX's three-operand forms (PECC-IR.md IR.14,
   -fopt-irvex): arithmetic with operands in registers, slots and
   .rodata, square roots, conversions both ways, fabs, results kept
   across calls; a curve flattened as an outline's is */
#include <stdio.h>

static __attribute__((noinline)) double keep(double x) { return x; }

static float curve(const float *xs, const float *ys, int n, float *area)
{
    float len = 0.0f, a = 0.0f;
    int i;
    for (i = 0; i + 2 < n; i += 2) {
        float x0 = xs[i] * 100.0f, y0 = ys[i] * 30.0f;
        float x1 = xs[i + 1] * 100.0f, y1 = ys[i + 1] * 30.0f;
        float x2 = xs[i + 2] * 100.0f, y2 = ys[i + 2] * 30.0f;
        float ddx = x0 - 2.0f * x1 + x2, ddy = y0 - 2.0f * y1 + y2;
        int steps = (int)(__builtin_sqrtf(ddx * ddx + ddy * ddy) * 0.25f) + 1, k;
        float px = x0, py = y0, step;
        if (steps > 16)
            steps = 16;
        step = 1.0f / (float)steps;
        for (k = 1; k <= steps; k++) {
            float t = (float)k * step, u = 1.0f - t;
            float qx = u * u * x0 + 2.0f * u * t * x1 + t * t * x2;
            float qy = u * u * y0 + 2.0f * u * t * y1 + t * t * y2;
            float dx = qx - px, dy = qy - py;
            len += __builtin_sqrtf(dx * dx + dy * dy);
            if ((py < 50.0f) != (qy < 50.0f))
                a += __builtin_fabsf(dx) * 0.5f;
            px = qx, py = qy;
        }
    }
    *area = a;
    return len;
}

static double mixed(int n)
{
    double s = 0.0, t = 1.0;
    long i;
    for (i = 1; i <= n; i++) {
        double d = (double)i / 3.0 - (double)(int)(i * 7 % 11);
        t = keep(t * 0.999 + __builtin_fabs(d) / (double)(i + 1));
        s += __builtin_sqrt(t + (double)(long)(s * 0.01)) - (double)(float)d;
        s = s * (double)(i & 1 ? 1.0f : -1.0f) + (double)(int)(s / 1e6);
    }
    return s + t;
}

int main(void)
{
    float xs[64], ys[64], area;
    int i;
    for (i = 0; i < 64; i++) {
        xs[i] = (float)((i * 29) % 64) / 64.0f;
        ys[i] = (float)((i * 13 + 5) % 64) / 32.0f;
    }
    float len = curve(xs, ys, 64, &area);
    printf("%.6g %.6g\n", len, area);
    printf("%.12g\n", mixed(500));
    return 0;
}
