/* C23 [[attributes]]: the standard ones, gnu:: ones (as __attribute__),
   others ignored; on declarations, declarators, tags, members,
   enumerators, statements and labels */
#include <stdio.h>
#include <stdlib.h>

struct [[gnu::packed]] P { char c; int i; };
struct Q { char c; [[gnu::aligned(16)]] int i; };
struct R { char c; int i [[gnu::aligned(8)]]; };
enum [[deprecated]] E { A [[deprecated]], B [[maybe_unused]] = 5, C };
[[noreturn]] static void die(int c) { exit(c); }
[[_Noreturn]] static void die2(int c) { exit(c); }
[[nodiscard("check it")]] static int f(int x [[maybe_unused]], int y) { return y; }
static int arr[3] [[maybe_unused]] = {1, 2, 3};
static int g(void) [[unsequenced]];
static int g(void) { return 4; }
[[reproducible]] static int h(void) { return 5; }
[[gnu::unused, __maybe_unused__]] static int u;
[[]] int empty_attr;
[[,,]] int commas;
[[vendor::whatever(1, (2), [3], {4})]] int vend;

int main(void)
{
    [[maybe_unused]] int z = 0;
    int s = 0;
    for (int i = 0; i < 3; i++) {
        switch (i) {
        case 0: s += 1; [[fallthrough]];
        case 1: s += 10; break;
        [[maybe_unused]] case 2: s += 100;
        }
    }
    [[maybe_unused]] lbl:
    printf("%zu %zu %zu\n", sizeof(struct P), sizeof(struct Q), sizeof(struct R));
    printf("%d %d %d %d %d %d\n", B, C, s, f(0, arr[2]), g(), h());
    if (s == 0)
        die(1);
    if (s == 1)
        die2(1);
    return 0;
}
