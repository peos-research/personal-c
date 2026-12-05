/* C23 auto: the type of the initializer */
#include <stdio.h>
struct S { int a; double b; };
enum E { EA = 3 };
static int arr[5] = {1, 2, 3, 4, 5};
static int f(int x) { return x * 2; }
auto g_auto = 2.5f;
int main(void) {
    auto a = 1.5;
    auto b = 'c';
    auto c = 10ULL;
    auto d = arr;
    auto e = f;
    static auto s = (struct S){ 1, 2.0 };
    const auto k = 7;
    auto en = EA;
    auto np = nullptr;
    auto str = "hello";
    printf("%zu %zu %zu %zu %d %g %zu %d %d\n", sizeof a, sizeof b, sizeof c, sizeof d, d[4], s.b, sizeof g_auto, e(k), en);
    printf("%d %d %d %d\n", _Generic(a, double: 1, default: 0), _Generic(d, int *: 1, default: 0),
           _Generic(e, int (*)(int): 1, default: 0), _Generic(np, typeof(nullptr): 1, default: 0));
    printf("%s\n", str);
    int sum = 0;
    for (auto i = 0; i < 4; i++) sum += i;
    printf("%d\n", sum);
    return 0;
}
