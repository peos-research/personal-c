/* -fopt-ir: byte loads put together as a number become one load
   (ir_combine_loads): big- and little-endian, 32 and 64 bits; and the
   shapes that must stay: a store between the loads, sign-extended bytes,
   bytes in another order, one byte twice */
#include <stdio.h>
#include <stdint.h>

static uint32_t __attribute__((noinline)) be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t __attribute__((noinline)) le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t __attribute__((noinline)) be64(const uint8_t *p)
{
    uint64_t v = 0;
    v |= (uint64_t)p[0] << 56; v |= (uint64_t)p[1] << 48; v |= (uint64_t)p[2] << 40;
    v |= (uint64_t)p[3] << 32; v |= (uint64_t)p[4] << 24; v |= (uint64_t)p[5] << 16;
    v |= (uint64_t)p[6] << 8; v |= (uint64_t)p[7];
    return v;
}

static uint32_t __attribute__((noinline)) stored(uint8_t *p)
{
    uint32_t a = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16;
    p[2] = 0x77;
    return a | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t __attribute__((noinline)) signs(const int8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)(p[1] << 16) | (uint32_t)(p[2] << 8) | (uint32_t)p[3];
}

static uint32_t __attribute__((noinline)) mixed(const uint8_t *p)
{
    return (uint32_t)p[1] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t __attribute__((noinline)) twice(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[2] << 8 | p[3];
}

int main(void)
{
    uint8_t b[12] = { 0x81, 0x92, 0xa3, 0xb4, 0xc5, 0xd6, 0xe7, 0xf8, 1, 2, 3, 4 };
    uint64_t s = 0;
    for (int i = 0; i < 9; i++)
        s = s * 31 + be32(b + i) + le32(b + i) * 3;
    printf("%x %x %llx %llx\n", be32(b + 1), le32(b + 2), (unsigned long long)be64(b + 1),
           (unsigned long long)s);
    printf("%x %x %x %x\n", stored(b + 4), signs((int8_t *)b), mixed(b), twice(b));
    return 0;
}
