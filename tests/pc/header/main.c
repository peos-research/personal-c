/* Plain C calling Personal C through the generated api.h: a slice is a
 * pointer and a length, a borrow a plain pointer. */
#include <stdio.h>
#include <string.h>

#include "api.h"

int main(void)
{
    int v[5];
    fill(v, 5, 3);
    const char *text = "a banana";
    struct stats out = {0, 0, 0};
    struct stats st = measure(v, 5, &out);
    printf("%d %zu %d %d %ld %ld\n", sum(v, 5), count(text, strlen(text), 'a'), st.min, st.max,
           st.total, out.total);
    return 0;
}
