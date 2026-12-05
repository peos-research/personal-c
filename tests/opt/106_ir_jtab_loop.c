/* A dense switch in a loop on its own value (DOOM's G_Ticker): a value no
   case takes goes round with the same value, so the chain of tests ends
   at its own head. The head is no link of its chain: xj_chain took it
   again as one, its jump through the table was never made and
   xs_jtab_put wrote entries it had not set (pecc -O2 crashed). The
   expected output is gcc's. */
#include <stdio.h>

enum { A_NONE, A_ONE, A_TWO, A_THREE, A_FOUR, A_FIVE, A_SIX, A_SEVEN, A_EIGHT, A_NINE };
int action, steps;

__attribute__((noinline)) static void step(int next)
{
    steps++;
    action = next;
}

__attribute__((noinline)) void tick(void)
{
    while (action != A_NONE) {
        switch (action) {
        case A_ONE: step(A_TWO); break;
        case A_TWO: step(A_THREE); break;
        case A_THREE: step(A_FOUR); break;
        case A_FOUR: step(A_FIVE); break;
        case A_FIVE: step(A_SIX); break;
        case A_SIX: step(A_SEVEN); break;
        case A_SEVEN: step(A_EIGHT); break;
        case A_EIGHT: step(A_NINE); break;
        case A_NINE: steps += 100; action = A_NONE; break;
        case A_NONE: break;
        }
    }
}

/* the same on a local whose cases change it (no call): the loop's value
   a parameter of the head */
__attribute__((noinline)) static int walk(int a)
{
    int n = 0;
    while (a != 0) {
        switch (a) {
        case 1: a = 0; n += 1; break;
        case 2: a = 5; n += 2; break;
        case 3: a = 1; n += 3; break;
        case 4: a = 2; n += 4; break;
        case 5: a = 9; n += 5; break;
        case 6: a = 3; n += 6; break;
        case 7: a = 4; n += 7; break;
        case 8: a = 6; n += 8; break;
        case 9: a = 1; n += 9; break;
        case 0: break;
        }
    }
    return n;
}

int main(void)
{
    int k;
    for (k = 0; k < 10; k++) {
        action = k;
        steps = 0;
        tick();
        printf("tick %d: %d %d\n", k, steps, action);
    }
    for (k = 0; k < 10; k++)
        printf("walk %d: %d\n", k, walk(k));
    return 0;
}
