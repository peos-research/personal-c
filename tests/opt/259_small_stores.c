/* AVX-512's narrowing stores of 2, 4, 8 and 16 bytes, with a mask that leaves nothing out and with one that does:
 * nothing beside them is written. */
#include <immintrin.h>
#include <stdio.h>
typedef unsigned char u8;
static u8 room[48];
#define FAR __attribute__((noinline, noclone))
FAR void s0(void *p, __m128i a) { _mm_mask_cvtepi64_storeu_epi8(p, 255, a); }
FAR void s1(void *p, __m128i a) { _mm_mask_cvtepi64_storeu_epi8(p, 2, a); }
FAR void s2(void *p, __m128i a) { _mm_mask_cvtepi32_storeu_epi8(p, 255, a); }
FAR void s3(void *p, __m128i a) { _mm_mask_cvtepi64_storeu_epi16(p, 255, a); }
FAR void s4(void *p, __m128i a) { _mm_mask_cvtepi16_storeu_epi8(p, 255, a); }
FAR void s5(void *p, __m128i a) { _mm_mask_cvtepi64_storeu_epi32(p, 255, a); }
FAR void s6(void *p, __m128i a) { _mm256_mask_cvtepi64_storeu_epi8(p, 255, _mm256_set_m128i(a, a)); }
FAR void s7(void *p, __m128i a) { _mm512_mask_cvtepi64_storeu_epi8(p, 255, _mm512_broadcast_i32x4(a)); }
FAR void s8(void *p, __m128i a) { _mm512_mask_cvtepi32_storeu_epi8(p, -1, _mm512_broadcast_i32x4(a)); }
FAR void s9(void *p, __m128i a) { _mm256_mask_cvtepi32_storeu_epi16(p, 0x5a, _mm256_set_m128i(a, a)); }
int main(void)
{
    static void (*const s[])(void *, __m128i) = { s0, s1, s2, s3, s4, s5, s6, s7, s8, s9 };
    int i, k;
    for (i = 0; i < 10; i++) {
        for (k = 0; k < 48; k++)
            room[k] = 0xee;
        s[i](room + 5, _mm_setr_epi32(0x04030201, 0x08070605, 0x14131211, 0x18171615));
        printf("%d", i);
        for (k = 0; k < 48; k++)
            printf(" %02x", room[k]);
        printf("\n");
    }
    return 0;
}
