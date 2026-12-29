/* x86-64 code generator for PECC: the EVEX encoding */
/* Included by x86_64-gen.c before the IR (x86_64-ir.c) and the vector
   code (x86_64-vgen.c), which both make AVX-512 instructions with it.
   The assembler has its own encoder (x86-vec.c), from operands.

   An EVEX instruction (Intel SDM vol. 2, 2.7) is 62, three payload
   bytes, the opcode, ModRM, SIB, a displacement (disp8 counts units of N
   bytes) and an immediate. Registers here are their numbers: 0-31 for
   xmm, ymm and zmm, 0-7 for k0-k7, 0-15 for a general register. */

/* what an EVEX instruction has beyond a VEX one */
typedef struct EvexDeco {
    unsigned char k;    /* the write mask, k1-k7; 0: none */
    unsigned char z;    /* {z}: the other elements zero (else the destination's) */
    unsigned char b;    /* the b bit: {1toN} of a memory operand; {sae} or a
                           rounding of registers, whose mode is then L */
} EvexDeco;

/* {rn-sae}, {rd-sae}, {ru-sae}, {rz-sae}: L with b set, registers only
   ({sae} alone: L 0; the operation is of 512 bits or scalar) */
enum { EVEX_RN, EVEX_RD, EVEX_RU, EVEX_RZ };

/* the prefix. L: 0 128 bits (or scalar), 1 256, 2 512; pp: 0 none, 1 66, 2 f3,
   3 f2; map: 1 0f, 2 0f38, 3 0f3a (5, 6: FP16's); reg ModRM.reg's register;
   vvvv the second source, -1 for none; x and b REX.X and REX.B as in VEX: of
   memory, its index's and base's bit 3; of a register rm, x its bit 4 and b
   its bit 3; vx: bit 4 of a VSIB index (else 0; vvvv is then -1) */
static void evex_prefix(int L, int pp, int map, int W, int reg, int vvvv, int x, int b,
                        int vx, const EvexDeco *d)
{
    int v = vvvv < 0 ? 0 : vvvv, vhi = (v >> 4 & 1) | vx;
    g(0x62);
    g(!(reg & 8) << 7 | !x << 6 | !b << 5 | !(reg & 16) << 4 | map);
    g(W << 7 | (~v & 15) << 3 | 4 | pp);
    g((d ? d->z : 0) << 7 | L << 5 | (d ? d->b : 0) << 4 | !vhi << 3 | (d ? d->k : 0));
}

/* op reg, vvvv, rm: registers */
static void evex_rr(int L, int pp, int map, int W, int opc, int reg, int vvvv, int rm,
                    const EvexDeco *d)
{
    evex_prefix(L, pp, map, W, reg, vvvv, rm >> 4 & 1, rm >> 3 & 1, 0, d);
    g(opc);
    g(0xc0 | (reg & 7) << 3 | (rm & 7));
}

/* whether a displacement is a disp8 of an instruction whose memory operand
   counts n bytes (disp8*N); *d8 the byte */
static int evex_disp8(int disp, int n, int *d8)
{
    if (disp % n || disp / n != (signed char)(disp / n))
        return 0;
    *d8 = disp / n;
    return 1;
}

/* ModRM, SIB and the displacement of [base + idx * scale + disp] with
   disp8*N (n; 1: VEX's); base and idx general registers (idx -1: none; a
   VSIB's: a vector register) */
static void evex_modrm(int reg, int base, int idx, int scale, int disp, int n)
{
    int ss = idx < 0 ? 0 : scale == 8 ? 3 : scale == 4 ? 2 : scale == 2 ? 1 : 0, d8 = 0, mod;
    mod = disp == 0 && (base & 7) != 5 ? 0 : evex_disp8(disp, n, &d8) ? 1 : 2;
    if (idx >= 0 || (base & 7) == 4) {
        g(mod << 6 | (reg & 7) << 3 | 4);
        g(ss << 6 | ((idx >= 0 ? idx : 4) & 7) << 3 | (base & 7));
    } else
        g(mod << 6 | (reg & 7) << 3 | (base & 7));
    if (mod == 1)
        g(d8);
    else if (mod == 2)
        gen_le32(disp);
}

/* op reg, vvvv, [base + idx * scale + disp]; n: the memory operand's bytes
   (the element's with a broadcast), disp8's unit */
static void evex_rm(int L, int pp, int map, int W, int opc, int reg, int vvvv,
                    int base, int idx, int scale, int disp, int n, const EvexDeco *d)
{
    evex_prefix(L, pp, map, W, reg, vvvv, idx >= 0 ? idx >> 3 & 1 : 0, base >> 3 & 1, 0, d);
    g(opc);
    evex_modrm(reg, base, idx, scale, disp, n);
}

/* moves between a mask register and a general one (VEX.L0, AVX512F's
   kmovw, DQ's kmovb, BW's kmovd and kmovq), bits 8, 16, 32 or 64 wide;
   the general register's upper bits are cleared by kmov to it */
static void evex_kmov_to(int k, int gr, int bits)
{
    int pp = bits == 8 ? 1 : bits == 16 ? 0 : 3, W = bits == 64, b = gr >> 3;
    if (W || b) {
        g(0xc4);
        g(0xc0 | (b ^ 1) << 5 | 1);
        g(W << 7 | 0x78 | pp);
    } else {
        g(0xc5);
        g(0xf8 | pp);
    }
    g(0x92);
    g(0xc0 | k << 3 | (gr & 7));
}

static void evex_kmov_from(int gr, int k, int bits)
{
    int pp = bits == 8 ? 1 : bits == 16 ? 0 : 3, W = bits == 64, r = gr >> 3;
    if (W) {
        g(0xc4);
        g((r ^ 1) << 7 | 0x60 | 1);
        g(0xf8 | pp);
    } else {
        g(0xc5);
        g((r ^ 1) << 7 | 0x78 | pp);
    }
    g(0x93);
    g(0xc0 | (gr & 7) << 3 | k);
}

/* op reg, vvvv, disp32(%rip): the instruction up to its displacement,
   which (and the relocation, an immediate after it) the caller writes */
static void evex_rip(int L, int pp, int map, int W, int opc, int reg, int vvvv, const EvexDeco *d)
{
    evex_prefix(L, pp, map, W, reg, vvvv, 0, 0, 0, d);
    g(opc);
    g(0x05 | (reg & 7) << 3);
}
