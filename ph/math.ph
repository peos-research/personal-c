/* <math.h> for Personal C (PERSONALC.md 4.11): functions of numbers only,
 * no pointers and no state but errno (each thread's own), so safe code
 * calls them from any thread. */
#ifndef PC_MATH_PH
#define PC_MATH_PH

#include <math.h>

safe double sqrt(double x);
safe double cbrt(double x);
safe double hypot(double x, double y);
safe double sin(double x);
safe double cos(double x);
safe double tan(double x);
safe double asin(double x);
safe double acos(double x);
safe double atan(double x);
safe double atan2(double y, double x);
safe double sinh(double x);
safe double cosh(double x);
safe double tanh(double x);
safe double exp(double x);
safe double exp2(double x);
safe double expm1(double x);
safe double log(double x);
safe double log2(double x);
safe double log10(double x);
safe double log1p(double x);
safe double pow(double x, double y);
safe double fabs(double x);
safe double floor(double x);
safe double ceil(double x);
safe double round(double x);
safe double trunc(double x);
safe double fmod(double x, double y);
safe double fmin(double x, double y);
safe double fmax(double x, double y);
safe double copysign(double x, double y);

safe float sqrtf(float x);
safe float fabsf(float x);
safe float floorf(float x);
safe float ceilf(float x);
safe float roundf(float x);
safe float truncf(float x);
safe float sinf(float x);
safe float cosf(float x);
safe float powf(float x, float y);
safe float expf(float x);
safe float logf(float x);
safe float fminf(float x, float y);
safe float fmaxf(float x, float y);

#endif
