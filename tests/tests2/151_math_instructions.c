/* sqrt, sqrtf, fabs, fabsf made their instructions (peccgen.c's
   math_call): IEEE results, -0.0 and NaN included, constants folded,
   __builtin_ names, and the functions still there through a pointer */
#include <math.h>
#include <stdio.h>
#include <string.h>

static double vd(double x) { volatile double v = x; return v; }
static float vf(float x) { volatile float v = x; return v; }

static void show(const char *what, double x)
{
    if (x != x)
        printf("%s nan\n", what);
    else
        printf("%s %a%s\n", what, x, signbit(x) ? " (neg)" : "");
}

int main(void)
{
    show("sqrt(2)", sqrt(vd(2.0)));
    show("sqrt(2) folded", sqrt(2.0));
    show("sqrt(-0)", sqrt(vd(-0.0)));
    show("sqrt(-1)", sqrt(vd(-1.0)));
    show("sqrt(inf)", sqrt(vd(1.0 / vd(0.0))));
    show("sqrtf(2)", sqrtf(vf(2.0f)));
    show("sqrtf(3) folded", sqrtf(3.0f));
    show("fabs(-1.5)", fabs(vd(-1.5)));
    show("fabs(-0)", fabs(vd(-0.0)));
    show("fabs(-nan)", fabs(-vd(0.0 / vd(0.0))));
    show("fabsf(-2.25)", fabsf(vf(-2.25f)));
    show("fabs folded", fabs(-7.0));
    show("__builtin_sqrt(9)", __builtin_sqrt(vd(9.0)));
    show("__builtin_fabsf(-1)", __builtin_fabsf(vf(-1.0f)));
    /* in expressions, an int argument converted */
    double a = vd(3.0), b = vd(4.0);
    show("hypot", sqrt(a * a + b * b));
    show("sqrt(int 16)", sqrt((int)vd(16.0)));
    /* the functions themselves */
    double (*f)(double) = sqrt;
    show("through a pointer", f(vd(25.0)));
    show("(sqrt)(36)", (sqrt)(vd(36.0)));
    unsigned long long bits;
    double m = fabs(vd(-0.0));
    memcpy(&bits, &m, 8);
    printf("fabs(-0) bits %llx\n", bits);
    return 0;
}
