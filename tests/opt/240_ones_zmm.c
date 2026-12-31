/* A product of 64 bytes at x86-64-v4 (igen's program 60): the mask it needs
   is vpternlogd $0xff, all ones whatever it reads. The optimizer gave the
   operand nobody asked for as one in memory, 4 KiB above the frame, which is
   past the stack where the callers' frames are small: a fault. So the code
   is looked at too: that instruction (62 .. .. 48 25) has registers only. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t bytes __attribute__((vector_size(64)));

static unsigned char from[128], to[64];

__attribute__((noinline)) void products(void)
{
    bytes v, w;
    memcpy(&v, from, 64);
    memcpy(&w, from + 64, 64);
    v = (v - w) * v;
    memcpy(to, &v, 64);
}
__attribute__((noinline)) void after(void)
{
    from[0]++;
}

int main(void)
{
    int i, wrong = 0, in_memory = 0;
    for (i = 0; i < 128; i++)
        from[i] = (unsigned char)(i * 37 + (i >> 3));
    products();
    for (i = 0; i < 64; i++)
        wrong += to[i] != (unsigned char)((from[i] - from[i + 64]) * from[i]);
#if defined __x86_64__ && defined __AVX512BW__
    const unsigned char *code = (const unsigned char *)(uintptr_t)products, *end = (const unsigned char *)(uintptr_t)after;
    if (end < code || end > code + 4096)
        end = code + 64;
    for (; code + 6 < end; code++)
        in_memory += code[0] == 0x62 && code[3] == 0x48 && code[4] == 0x25 && code[5] >> 6 != 3;
#endif
    after();
    printf("%d wrong, %d in memory\n", wrong, in_memory);
    return 0;
}
