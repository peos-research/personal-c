/* A static object initialized by a compound literal, or an element of a
   string, of another type: its value converted, not its bytes. */
int printf(const char *, ...);
static int z1 = (int){0};
static float z2 = (int){0};
static int s1 = "abc"[1];
static char s2 = "abc"[2];
static long s3 = L"xyz"[1];
static const char *p1 = (const char *){"text"};
static unsigned long p2 = (unsigned long)(const char *){"more"};
static long e1 = (long)(int){-5};
static double e2 = (double)(int){-5};
static int e3 = (int)(double){-7.75};
static int e4 = (signed char)(int){0x1ff};
static _Bool b1 = (double){0.25};
static __int128 q = (int){-1};
static long lq = (__int128){-12};
static long double ld = (long long){-3};
static int same = (int){44};
static _Bool n1 = (char *){0};
static struct {
    short a;
    double b[2];
    const char *c;
    unsigned bits : 3;
} st = { (long){-9}, { (int){2}, (float){2.5f} }, (char *){"in"}, (int){6} };

int main(void)
{
    static double in = (unsigned char){200};

    printf("%d %g %d %d %ld %s %s\n", z1, z2, s1, s2, s3, p1, (const char *)p2);
    printf("%ld %g %d %d %d %ld %ld %ld %g %d %d\n", e1, e2, e3, e4, b1, (long)q, (long)(q >> 64), lq, (double)ld,
           same, n1);
    printf("%d %g %g %s %d %g\n", st.a, st.b[0], st.b[1], st.c, st.bits, in);
    return 0;
}
