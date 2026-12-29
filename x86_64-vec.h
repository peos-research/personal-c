/* x86_64 vector instructions for the PECC assembler */
/* The table x86-vec.c encodes from (the vector
   assembler): VEX and EVEX, and the legacy SSE and MMX encodings (and
   a few general-register instructions of the same 0F 38 shape: crc32,
   movbe). Included once for the flags; with VEC(name, spec, flags,
   opcode, ext, tuple, esz) defined, again for the rows.

   One row is one form of one mnemonic. The rows of a mnemonic are tried
   in table order and the first whose operands match is encoded.

   spec: the operands in AT&T order, separated by commas; each is a
   role and (except I) a kind.
     roles  R  ModRM.reg          V  VEX/EVEX.vvvv
            M  ModRM.rm, register or memory
            m  ModRM.rm, memory only      r  ModRM.rm, register only
            X  memory with a vector index (VSIB); the kind is the index's
            I  an 8-bit immediate         S  register in imm8[7:4] (is4)
            Z  register 0 of the kind, not encoded (blendvps's %xmm0)
     kinds  v  xmm/ymm/zmm, the instruction's vector length (VL)
            h  half of VL, at least xmm (vpmovzxbw's source)
            x, y, z  always xmm, ymm, zmm       q  %mm0-7
            g  32 or 64-bit register (VF_WG: 64-bit sets W)
            b, w, d, Q  8, 16 (prefix 66), 32, 64-bit register
            k  %k0-7
   Without R the reg field is ext (/digit); with VF_XI, ext is an
   immediate byte the mnemonic implies (vcmpeqps).

   VL: the first v register; else from {1toN}; else 512 for an h register
   of 256; else the one length the row allows. A row allows the lengths of VF_L128/256/512; none of them
   is a scalar (LIG) row, encoded with L = 0.

   VEX or EVEX: a row with both is VEX unless something only EVEX has is
   used (zmm, xmm16-31/ymm16-31, {k}, {z}, {1toN}, {sae}, a rounding
   mode): the shorter one, as gas chooses by default. The pseudo-prefixes
   {vex}, {vex3} and {evex} ask for one of them.

   Legacy SSE: a VEX row with VF_SSE has a legacy twin, the mnemonic
   without its v: the same prefix (66, F3, F2 before REX), map and
   opcode, the V operand left out (the destination is also the first
   source), xmm0-15 at 128 bits or scalar, REX.W where the row has VEX.W
   (or VF_WG and a 64-bit register). VF_MMX: the twin also takes %mm0-7
   in every vector operand, without the prefix 66 (paddb %mm1, %mm2).
   A VF_LEG row is legacy only, under its own name (pshufw, blendvps,
   crc32); with a w operand it has the operand-size prefix 66 first.

   tuple, esz: EVEX's disp8*N (Intel SDM vol. 2, 2.7.5): N is VL/8 bytes
   (T_FV, T_FVM), half (T_HV, T_HVM), a quarter (T_QVM), an eighth
   (T_OVM), esz (T_FIX), 4 or 8 by W (T_FIXG), 8 at 128 bits else VL/8
   (T_DUP). T_FV and T_HV take {1toN} with esz-byte elements, and then N
   is esz. */

#ifndef X86_64_VEC_FLAGS
#define X86_64_VEC_FLAGS

/* mandatory prefix (VEX/EVEX.pp) */
#define VF_NP   0
#define VF_66   1
#define VF_F3   2
#define VF_F2   3
#define VF_PP   3
/* opcode map (VEX.m-mmmm, EVEX.mm) */
#define VF_0F   (1 << 2)
#define VF_0F38 (2 << 2)
#define VF_0F3A (3 << 2)
#define VF_MAP  (3 << 2)
/* encodings the row has */
#define VF_VEX  (1 << 4)
#define VF_EVEX (1 << 5)
#define VF_VB   (VF_VEX | VF_EVEX)
#define VF_VW1  (1 << 6)   /* VEX.W = 1 */
#define VF_EW1  (1 << 7)   /* EVEX.W = 1 */
#define VF_W1   (VF_VW1 | VF_EW1)
#define VF_WG   (1 << 8)   /* W = 1 with 64-bit g operands; suffix l, q */
#define VF_L128 (1 << 9)
#define VF_L256 (1 << 10)
#define VF_L512 (1 << 11)
#define VF_LV   (VF_L128 | VF_L256)
#define VF_LALL (VF_L128 | VF_L256 | VF_L512)
#define VF_L2   (VF_L256 | VF_L512)
#define VF_LMASK VF_LALL
#define VF_NK   (1 << 12)  /* EVEX without {k} */
#define VF_SW   (1 << 13)  /* register to register, only rm in 8-15: the
                              next row (operands as given), for VEX's two
                              bytes, as gas */
#define VF_XI   (1 << 14)  /* ext is an implied imm8 */
#define VF_KREQ (1 << 15)  /* EVEX: {k} required, no {z} (gathers) */
#define VF_SSE  (1 << 16)  /* a legacy SSE twin without the v */
#define VF_MMX  (1 << 17)  /* the twin also on %mm0-7 */
#define VF_SM   (VF_SSE | VF_MMX)
#define VF_LEG  (1 << 18)  /* a legacy-only row */
/* EVEX register forms with the operand {sae} or {rn-sae}, {rd-sae},
   {ru-sae}, {rz-sae}: packed ones at 512 bits, and scalar ones */
#define VF_SAE  (1 << 19)  /* {sae} */
#define VF_RC   (2 << 19)  /* a rounding mode */
#define VF_RCQ  (3 << 19)  /* a rounding mode, with a 64-bit g only */
#define VF_ER   (3 << 19)
#define VF_K2   (1 << 21)  /* R is a pair of mask registers, an even one first */

enum { T_NONE, T_FV, T_HV, T_FVM, T_HVM, T_QVM, T_OVM, T_FIX, T_FIXG, T_DUP };

/* a row for who has an instruction's encoding (x86_64-ir.c): vec_form()
   in x86-vec.c */
typedef struct VecForm {
    const char *spec;
    unsigned flags;
    unsigned char opc, ext, tup, esz;
} VecForm;

#endif /* X86_64_VEC_FLAGS */

#ifdef VEC

/* row helpers: E = EVEX-only, X = VEX-only */
#define VX_(n, s, f, o)          VEC(n, s, (f) | VF_VEX, o, 0, T_NONE, 0)
#define VXI_(n, s, f, o, e)      VEC(n, s, (f) | VF_VEX, o, e, T_NONE, 0)

/* ---- AVX: SSE floating point ---- */
/* vaddps, vaddpd, vaddss, vaddsd */
#define FP4(n, o, er) \
    VEC("v" n "ps", "Mv,Vv,Rv", VF_0F | VF_VB | VF_SSE | VF_LALL | (er), o, 0, T_FV, 4) \
    VEC("v" n "pd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1 | (er), o, 0, T_FV, 8) \
    VEC("v" n "ss", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_VB | VF_SSE | (er), o, 0, T_FIX, 4) \
    VEC("v" n "sd", "Mx,Vx,Rx", VF_F2 | VF_0F | VF_VB | VF_SSE | VF_EW1 | (er), o, 0, T_FIX, 8)
FP4("add", 0x58, VF_RC)
FP4("mul", 0x59, VF_RC)
FP4("sub", 0x5c, VF_RC)
FP4("min", 0x5d, VF_SAE)
FP4("div", 0x5e, VF_RC)
FP4("max", 0x5f, VF_SAE)
VEC("vsqrtps", "Mv,Rv", VF_0F | VF_VB | VF_SSE | VF_RC | VF_LALL, 0x51, 0, T_FV, 4)
VEC("vsqrtpd", "Mv,Rv", VF_66 | VF_0F | VF_VB | VF_SSE | VF_RC | VF_LALL | VF_EW1, 0x51, 0, T_FV, 8)
VEC("vsqrtss", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_VB | VF_SSE | VF_RC, 0x51, 0, T_FIX, 4)
VEC("vsqrtsd", "Mx,Vx,Rx", VF_F2 | VF_0F | VF_VB | VF_SSE | VF_RC | VF_EW1, 0x51, 0, T_FIX, 8)
/* bitwise (EVEX: AVX512DQ) */
#define FPLOG(n, o) \
    VEC("v" n "ps", "Mv,Vv,Rv", VF_0F | VF_VB | VF_SSE | VF_LALL, o, 0, T_FV, 4) \
    VEC("v" n "pd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1, o, 0, T_FV, 8)
FPLOG("and", 0x54)
FPLOG("andn", 0x55)
FPLOG("or", 0x56)
FPLOG("xor", 0x57)
FPLOG("unpckl", 0x14)
FPLOG("unpckh", 0x15)
VX_("vrcpps", "Mv,Rv", VF_0F | VF_LV | VF_SSE, 0x53)
VX_("vrsqrtps", "Mv,Rv", VF_0F | VF_LV | VF_SSE, 0x52)
VX_("vrcpss", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_SSE, 0x53)
VX_("vrsqrtss", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_SSE, 0x52)
VX_("vaddsubps", "Mv,Vv,Rv", VF_F2 | VF_0F | VF_LV | VF_SSE, 0xd0)
VX_("vaddsubpd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_LV | VF_SSE, 0xd0)
VX_("vhaddps", "Mv,Vv,Rv", VF_F2 | VF_0F | VF_LV | VF_SSE, 0x7c)
VX_("vhaddpd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_LV | VF_SSE, 0x7c)
VX_("vhsubps", "Mv,Vv,Rv", VF_F2 | VF_0F | VF_LV | VF_SSE, 0x7d)
VX_("vhsubpd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_LV | VF_SSE, 0x7d)
VX_("vdpps", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x40)
VX_("vdppd", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_L128 | VF_SSE, 0x41)
VX_("vroundps", "I,Mv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x08)
VX_("vroundpd", "I,Mv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x09)
VX_("vroundss", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_SSE, 0x0a)
VX_("vroundsd", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_SSE, 0x0b)
VEC("vshufps", "I,Mv,Vv,Rv", VF_0F | VF_VB | VF_LALL | VF_SSE, 0xc6, 0, T_FV, 4)
VEC("vshufpd", "I,Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_EW1 | VF_SSE, 0xc6, 0, T_FV, 8)
VX_("vblendps", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x0c)
VX_("vblendpd", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x0d)
VX_("vblendvps", "Sv,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV, 0x4a)
VX_("vblendvpd", "Sv,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV, 0x4b)
VEC("vucomiss", "Mx,Rx", VF_0F | VF_VB | VF_NK | VF_SSE | VF_SAE, 0x2e, 0, T_FIX, 4)
VEC("vcomiss", "Mx,Rx", VF_0F | VF_VB | VF_NK | VF_SSE | VF_SAE, 0x2f, 0, T_FIX, 4)
VEC("vucomisd", "Mx,Rx", VF_66 | VF_0F | VF_VB | VF_NK | VF_EW1 | VF_SSE | VF_SAE, 0x2e, 0, T_FIX, 8)
VEC("vcomisd", "Mx,Rx", VF_66 | VF_0F | VF_VB | VF_NK | VF_EW1 | VF_SSE | VF_SAE, 0x2f, 0, T_FIX, 8)
VX_("vtestps", "Mv,Rv", VF_66 | VF_0F38 | VF_LV, 0x0e)
VX_("vtestpd", "Mv,Rv", VF_66 | VF_0F38 | VF_LV, 0x0f)
VX_("vmovmskps", "rv,Rd", VF_0F | VF_LV | VF_SSE, 0x50)
VX_("vmovmskps", "rv,RQ", VF_0F | VF_LV | VF_SSE, 0x50)
VX_("vmovmskpd", "rv,Rd", VF_66 | VF_0F | VF_LV | VF_SSE, 0x50)
VX_("vmovmskpd", "rv,RQ", VF_66 | VF_0F | VF_LV | VF_SSE, 0x50)
VEC("vpermilps", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL, 0x0c, 0, T_FV, 4)
VEC("vpermilps", "I,Mv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL, 0x04, 0, T_FV, 4)
VEC("vpermilpd", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_EW1, 0x0d, 0, T_FV, 8)
VEC("vpermilpd", "I,Mv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_EW1, 0x05, 0, T_FV, 8)
VEC("vpermps", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_L2, 0x16, 0, T_FV, 4)
VEC("vpermpd", "I,Mv,Rv", VF_66 | VF_0F3A | VF_VB | VF_L2 | VF_W1, 0x01, 0, T_FV, 8)
VEC("vpermpd", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2 | VF_EW1, 0x16, 0, T_FV, 8)
VX_("vperm2f128", "I,My,Vy,Ry", VF_66 | VF_0F3A | VF_L256, 0x06)
VX_("vinsertf128", "I,Mx,Vy,Ry", VF_66 | VF_0F3A | VF_L256, 0x18)
VX_("vextractf128", "I,Ry,Mx", VF_66 | VF_0F3A | VF_L256, 0x19)
VEC("vinsertps", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x21, 0, T_FIX, 4)
VEC("vextractps", "I,Rx,Md", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x17, 0, T_FIX, 4)
VEC("vextractps", "I,Rx,rQ", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x17, 0, T_NONE, 0)

/* compares: the predicate as an immediate, or in the mnemonic
   (vcmpeqps); EVEX writes a mask register */
VEC("vcmpps", "I,Mv,Vv,Rv", VF_0F | VF_VEX | VF_SSE | VF_LV, 0xc2, 0, T_NONE, 0)
VEC("vcmpps", "I,Mv,Vv,Rk", VF_0F | VF_EVEX | VF_LALL | VF_SAE, 0xc2, 0, T_FV, 4)
VEC("vcmppd", "I,Mv,Vv,Rv", VF_66 | VF_0F | VF_VEX | VF_SSE | VF_LV, 0xc2, 0, T_NONE, 0)
VEC("vcmppd", "I,Mv,Vv,Rk", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_SAE, 0xc2, 0, T_FV, 8)
VEC("vcmpss", "I,Mx,Vx,Rx", VF_F3 | VF_0F | VF_VEX | VF_SSE, 0xc2, 0, T_NONE, 0)
VEC("vcmpss", "I,Mx,Vx,Rk", VF_F3 | VF_0F | VF_EVEX | VF_SAE, 0xc2, 0, T_FIX, 4)
VEC("vcmpsd", "I,Mx,Vx,Rx", VF_F2 | VF_0F | VF_VEX | VF_SSE, 0xc2, 0, T_NONE, 0)
VEC("vcmpsd", "I,Mx,Vx,Rk", VF_F2 | VF_0F | VF_EVEX | VF_EW1 | VF_SAE, 0xc2, 0, T_FIX, 8)
#define VCMP(p, i, s) \
    VEC("vcmp" p "ps", "Mv,Vv,Rv", VF_0F | VF_VEX | (s) | VF_LV | VF_XI, 0xc2, i, T_NONE, 0) \
    VEC("vcmp" p "ps", "Mv,Vv,Rk", VF_0F | VF_EVEX | VF_LALL | VF_XI | VF_SAE, 0xc2, i, T_FV, 4) \
    VEC("vcmp" p "pd", "Mv,Vv,Rv", VF_66 | VF_0F | VF_VEX | (s) | VF_LV | VF_XI, 0xc2, i, T_NONE, 0) \
    VEC("vcmp" p "pd", "Mv,Vv,Rk", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_XI | VF_SAE, 0xc2, i, T_FV, 8) \
    VEC("vcmp" p "ss", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_VEX | (s) | VF_XI, 0xc2, i, T_NONE, 0) \
    VEC("vcmp" p "ss", "Mx,Vx,Rk", VF_F3 | VF_0F | VF_EVEX | VF_XI | VF_SAE, 0xc2, i, T_FIX, 4) \
    VEC("vcmp" p "sd", "Mx,Vx,Rx", VF_F2 | VF_0F | VF_VEX | (s) | VF_XI, 0xc2, i, T_NONE, 0) \
    VEC("vcmp" p "sd", "Mx,Vx,Rk", VF_F2 | VF_0F | VF_EVEX | VF_EW1 | VF_XI | VF_SAE, 0xc2, i, T_FIX, 8)
/* the predicates' names: Intel's and gas's other ones */
VCMP("eq", 0, VF_SSE) VCMP("lt", 1, VF_SSE) VCMP("le", 2, VF_SSE) VCMP("unord", 3, VF_SSE)
VCMP("neq", 4, VF_SSE) VCMP("nlt", 5, VF_SSE) VCMP("nle", 6, VF_SSE) VCMP("ord", 7, VF_SSE)
VCMP("eq_uq", 8, 0) VCMP("nge", 9, 0) VCMP("ngt", 10, 0) VCMP("false", 11, 0)
VCMP("neq_oq", 12, 0) VCMP("ge", 13, 0) VCMP("gt", 14, 0) VCMP("true", 15, 0)
VCMP("eq_os", 16, 0) VCMP("lt_oq", 17, 0) VCMP("le_oq", 18, 0) VCMP("unord_s", 19, 0)
VCMP("neq_us", 20, 0) VCMP("nlt_uq", 21, 0) VCMP("nle_uq", 22, 0) VCMP("ord_s", 23, 0)
VCMP("eq_us", 24, 0) VCMP("nge_uq", 25, 0) VCMP("ngt_uq", 26, 0) VCMP("false_os", 27, 0)
VCMP("neq_os", 28, 0) VCMP("ge_oq", 29, 0) VCMP("gt_oq", 30, 0) VCMP("true_us", 31, 0)
VCMP("eq_oq", 0, 0) VCMP("lt_os", 1, 0) VCMP("le_os", 2, 0) VCMP("unord_q", 3, 0)
VCMP("neq_uq", 4, 0) VCMP("nlt_us", 5, 0) VCMP("nle_us", 6, 0) VCMP("ord_q", 7, 0)
VCMP("nge_us", 9, 0) VCMP("ngt_us", 10, 0) VCMP("false_oq", 11, 0)
VCMP("ge_os", 13, 0) VCMP("gt_os", 14, 0) VCMP("true_uq", 15, 0)

/* ---- moves ---- */
#define MOVE(n, f, ol, os, t) \
    VEC(n, "Mv,Rv", (f) | VF_SW, ol, 0, t, 0) \
    VEC(n, "Rv,Mv", f, os, 0, t, 0)
MOVE("vmovaps", VF_0F | VF_VB | VF_SSE | VF_LALL, 0x28, 0x29, T_FVM)
MOVE("vmovapd", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1, 0x28, 0x29, T_FVM)
MOVE("vmovups", VF_0F | VF_VB | VF_SSE | VF_LALL, 0x10, 0x11, T_FVM)
MOVE("vmovupd", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1, 0x10, 0x11, T_FVM)
MOVE("vmovdqa", VF_66 | VF_0F | VF_VEX | VF_SSE | VF_LV, 0x6f, 0x7f, T_NONE)
MOVE("vmovdqu", VF_F3 | VF_0F | VF_VEX | VF_SSE | VF_LV, 0x6f, 0x7f, T_NONE)
MOVE("vmovdqa32", VF_66 | VF_0F | VF_EVEX | VF_LALL, 0x6f, 0x7f, T_FVM)
MOVE("vmovdqa64", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x6f, 0x7f, T_FVM)
MOVE("vmovdqu8", VF_F2 | VF_0F | VF_EVEX | VF_LALL, 0x6f, 0x7f, T_FVM)
MOVE("vmovdqu16", VF_F2 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x6f, 0x7f, T_FVM)
MOVE("vmovdqu32", VF_F3 | VF_0F | VF_EVEX | VF_LALL, 0x6f, 0x7f, T_FVM)
MOVE("vmovdqu64", VF_F3 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x6f, 0x7f, T_FVM)
VEC("vmovntdq", "Rv,mv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_NK | VF_SSE, 0xe7, 0, T_FVM, 0)
VEC("vmovntdqa", "mv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_NK | VF_SSE, 0x2a, 0, T_FVM, 0)
VEC("vmovntps", "Rv,mv", VF_0F | VF_VB | VF_LALL | VF_NK | VF_SSE, 0x2b, 0, T_FVM, 0)
VEC("vmovntpd", "Rv,mv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_NK | VF_EW1 | VF_SSE, 0x2b, 0, T_FVM, 0)
VX_("vlddqu", "mv,Rv", VF_F2 | VF_0F | VF_LV | VF_SSE, 0xf0)
VX_("vmaskmovdqu", "rx,Rx", VF_66 | VF_0F | VF_L128 | VF_SSE, 0xf7)
VEC("vmovss", "mx,Rx", VF_F3 | VF_0F | VF_VB | VF_SSE, 0x10, 0, T_FIX, 4)
VEC("vmovss", "Rx,mx", VF_F3 | VF_0F | VF_VB | VF_SSE, 0x11, 0, T_FIX, 4)
VEC("vmovss", "rx,Vx,Rx", VF_F3 | VF_0F | VF_VB | VF_SW | VF_SSE, 0x10, 0, T_FIX, 4)
VEC("vmovss", "Rx,Vx,rx", VF_F3 | VF_0F | VF_VB | VF_SSE, 0x11, 0, T_FIX, 4)
VEC("vmovsd", "mx,Rx", VF_F2 | VF_0F | VF_VB | VF_EW1 | VF_SSE, 0x10, 0, T_FIX, 8)
VEC("vmovsd", "Rx,mx", VF_F2 | VF_0F | VF_VB | VF_EW1 | VF_SSE, 0x11, 0, T_FIX, 8)
VEC("vmovsd", "rx,Vx,Rx", VF_F2 | VF_0F | VF_VB | VF_EW1 | VF_SW | VF_SSE, 0x10, 0, T_FIX, 8)
VEC("vmovsd", "Rx,Vx,rx", VF_F2 | VF_0F | VF_VB | VF_EW1 | VF_SSE, 0x11, 0, T_FIX, 8)
VEC("vmovd", "Md,Rx", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x6e, 0, T_FIX, 4)
VEC("vmovd", "Rx,Md", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x7e, 0, T_FIX, 4)
VEC("vmovd", "rQ,Rx", VF_66 | VF_0F | VF_VEX | VF_SSE | VF_NK | VF_L128 | VF_VW1, 0x6e, 0, T_NONE, 0)
VEC("vmovd", "Rx,rQ", VF_66 | VF_0F | VF_VEX | VF_SSE | VF_NK | VF_L128 | VF_VW1, 0x7e, 0, T_NONE, 0)
/* EVEX loads and stores memory as gas does: 6E and 7E, the general
   register forms */
VEC("vmovq", "Mx,Rx", VF_F3 | VF_0F | VF_VEX | VF_SSE | VF_NK | VF_L128 | VF_SW, 0x7e, 0, T_NONE, 0)
VEC("vmovq", "Rx,Mx", VF_66 | VF_0F | VF_VEX | VF_SSE | VF_NK | VF_L128, 0xd6, 0, T_NONE, 0)
VEC("vmovq", "rx,Rx", VF_F3 | VF_0F | VF_EVEX | VF_NK | VF_L128 | VF_EW1, 0x7e, 0, T_NONE, 0)
VEC("vmovq", "mx,Rx", VF_66 | VF_0F | VF_EVEX | VF_NK | VF_L128 | VF_EW1, 0x6e, 0, T_FIX, 8)
VEC("vmovq", "Rx,mx", VF_66 | VF_0F | VF_EVEX | VF_NK | VF_L128 | VF_EW1, 0x7e, 0, T_FIX, 8)
VEC("vmovq", "rQ,Rx", VF_66 | VF_0F | VF_VB | VF_SSE | VF_NK | VF_L128 | VF_W1, 0x6e, 0, T_FIX, 8)
VEC("vmovq", "Rx,rQ", VF_66 | VF_0F | VF_VB | VF_SSE | VF_NK | VF_L128 | VF_W1, 0x7e, 0, T_FIX, 8)
VEC("vmovhps", "mx,Vx,Rx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x16, 0, T_FIX, 8)
VEC("vmovhps", "Rx,mx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x17, 0, T_FIX, 8)
VEC("vmovhpd", "mx,Vx,Rx", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_EW1 | VF_SSE, 0x16, 0, T_FIX, 8)
VEC("vmovhpd", "Rx,mx", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_EW1 | VF_SSE, 0x17, 0, T_FIX, 8)
VEC("vmovlps", "mx,Vx,Rx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x12, 0, T_FIX, 8)
VEC("vmovlps", "Rx,mx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x13, 0, T_FIX, 8)
VEC("vmovlpd", "mx,Vx,Rx", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_EW1 | VF_SSE, 0x12, 0, T_FIX, 8)
VEC("vmovlpd", "Rx,mx", VF_66 | VF_0F | VF_VB | VF_NK | VF_L128 | VF_EW1 | VF_SSE, 0x13, 0, T_FIX, 8)
VEC("vmovhlps", "rx,Vx,Rx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x12, 0, T_NONE, 0)
VEC("vmovlhps", "rx,Vx,Rx", VF_0F | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x16, 0, T_NONE, 0)
VEC("vmovsldup", "Mv,Rv", VF_F3 | VF_0F | VF_VB | VF_LALL | VF_SSE, 0x12, 0, T_FVM, 0)
VEC("vmovshdup", "Mv,Rv", VF_F3 | VF_0F | VF_VB | VF_LALL | VF_SSE, 0x16, 0, T_FVM, 0)
VEC("vmovddup", "Mv,Rv", VF_F2 | VF_0F | VF_VB | VF_LALL | VF_EW1 | VF_SSE, 0x12, 0, T_DUP, 0)
VX_("vmaskmovps", "mv,Vv,Rv", VF_66 | VF_0F38 | VF_LV, 0x2c)
VX_("vmaskmovps", "Rv,Vv,mv", VF_66 | VF_0F38 | VF_LV, 0x2e)
VX_("vmaskmovpd", "mv,Vv,Rv", VF_66 | VF_0F38 | VF_LV, 0x2d)
VX_("vmaskmovpd", "Rv,Vv,mv", VF_66 | VF_0F38 | VF_LV, 0x2f)
VX_("vpmaskmovd", "mv,Vv,Rv", VF_66 | VF_0F38 | VF_LV, 0x8c)
VX_("vpmaskmovd", "Rv,Vv,mv", VF_66 | VF_0F38 | VF_LV, 0x8e)
VX_("vpmaskmovq", "mv,Vv,Rv", VF_66 | VF_0F38 | VF_LV | VF_VW1, 0x8c)
VX_("vpmaskmovq", "Rv,Vv,mv", VF_66 | VF_0F38 | VF_LV | VF_VW1, 0x8e)

/* ---- broadcasts ---- */
VEC("vbroadcastss", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL, 0x18, 0, T_FIX, 4)
VEC("vbroadcastsd", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_L2 | VF_EW1, 0x19, 0, T_FIX, 8)
VX_("vbroadcastf128", "mx,Ry", VF_66 | VF_0F38 | VF_L256, 0x1a)
VX_("vbroadcasti128", "mx,Ry", VF_66 | VF_0F38 | VF_L256, 0x5a)
VEC("vpbroadcastb", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL, 0x78, 0, T_FIX, 1)
VEC("vpbroadcastb", "rd,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x7a, 0, T_NONE, 0)
VEC("vpbroadcastw", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL, 0x79, 0, T_FIX, 2)
VEC("vpbroadcastw", "rd,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x7b, 0, T_NONE, 0)
VEC("vpbroadcastd", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL, 0x58, 0, T_FIX, 4)
VEC("vpbroadcastd", "rd,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x7c, 0, T_NONE, 0)
VEC("vpbroadcastq", "Mx,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_EW1, 0x59, 0, T_FIX, 8)
VEC("vpbroadcastq", "rQ,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, 0x7c, 0, T_NONE, 0)
VEC("vbroadcastf32x2", "Mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2, 0x19, 0, T_FIX, 8)
VEC("vbroadcasti32x2", "Mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x59, 0, T_FIX, 8)
VEC("vbroadcastf32x4", "mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2, 0x1a, 0, T_FIX, 16)
VEC("vbroadcastf64x2", "mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2 | VF_EW1, 0x1a, 0, T_FIX, 16)
VEC("vbroadcasti32x4", "mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2, 0x5a, 0, T_FIX, 16)
VEC("vbroadcasti64x2", "mx,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2 | VF_EW1, 0x5a, 0, T_FIX, 16)
VEC("vbroadcastf32x8", "my,Rz", VF_66 | VF_0F38 | VF_EVEX | VF_L512, 0x1b, 0, T_FIX, 32)
VEC("vbroadcastf64x4", "my,Rz", VF_66 | VF_0F38 | VF_EVEX | VF_L512 | VF_EW1, 0x1b, 0, T_FIX, 32)
VEC("vbroadcasti32x8", "my,Rz", VF_66 | VF_0F38 | VF_EVEX | VF_L512, 0x5b, 0, T_FIX, 32)
VEC("vbroadcasti64x4", "my,Rz", VF_66 | VF_0F38 | VF_EVEX | VF_L512 | VF_EW1, 0x5b, 0, T_FIX, 32)

/* ---- integer (AVX, AVX2; EVEX: AVX512F, BW) ---- */
/* bytes and words: no {1toN} */
#define IBW(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | (x), o, 0, T_FVM, 0)
#define IBW38(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | (x), o, 0, T_FVM, 0)
/* doublewords and quadwords */
#define ID(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | (x), o, 0, T_FV, 4)
#define IQ(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | (x) | VF_EW1, o, 0, T_FV, 8)
#define ID38(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | (x), o, 0, T_FV, 4)
#define IQ38(n, o, x) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | (x) | VF_EW1, o, 0, T_FV, 8)
/* AVX-512 only */
#define ED38(n, o) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, o, 0, T_FV, 4)
#define EQ38(n, o) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, o, 0, T_FV, 8)
#define EBW38(n, o, w) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), o, 0, T_FVM, 0)
/* AVX and AVX2 only */
#define IX(n, o, x) VX_("v" n, "Mv,Vv,Rv", VF_66 | VF_0F | VF_LV | (x), o)
#define IX38(n, o, x) VX_("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_LV | (x), o)
IBW("paddb", 0xfc, VF_SM) IBW("paddw", 0xfd, VF_SM) ID("paddd", 0xfe, VF_SM) IQ("paddq", 0xd4, VF_SM)
IBW("paddsb", 0xec, VF_SM) IBW("paddsw", 0xed, VF_SM) IBW("paddusb", 0xdc, VF_SM) IBW("paddusw", 0xdd, VF_SM)
IBW("psubb", 0xf8, VF_SM) IBW("psubw", 0xf9, VF_SM) ID("psubd", 0xfa, VF_SM) IQ("psubq", 0xfb, VF_SM)
IBW("psubsb", 0xe8, VF_SM) IBW("psubsw", 0xe9, VF_SM) IBW("psubusb", 0xd8, VF_SM) IBW("psubusw", 0xd9, VF_SM)
IBW("pavgb", 0xe0, VF_SM) IBW("pavgw", 0xe3, VF_SM)
IBW("pmaxsw", 0xee, VF_SM) IBW("pmaxub", 0xde, VF_SM) IBW("pminsw", 0xea, VF_SM) IBW("pminub", 0xda, VF_SM)
IBW("pmullw", 0xd5, VF_SM) IBW("pmulhw", 0xe5, VF_SM) IBW("pmulhuw", 0xe4, VF_SM) IBW("pmaddwd", 0xf5, VF_SM)
IQ("pmuludq", 0xf4, VF_SM)
VEC("vpsadbw", "Mv,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_NK | VF_SM, 0xf6, 0, T_FVM, 0)
IBW("packsswb", 0x63, VF_SM) IBW("packuswb", 0x67, VF_SM) ID("packssdw", 0x6b, VF_SM)
IBW("punpcklbw", 0x60, VF_SM) IBW("punpcklwd", 0x61, VF_SM) ID("punpckldq", 0x62, VF_SM) IQ("punpcklqdq", 0x6c, VF_SSE)
IBW("punpckhbw", 0x68, VF_SM) IBW("punpckhwd", 0x69, VF_SM) ID("punpckhdq", 0x6a, VF_SM) IQ("punpckhqdq", 0x6d, VF_SSE)
IX("pand", 0xdb, VF_SM) IX("pandn", 0xdf, VF_SM) IX("por", 0xeb, VF_SM) IX("pxor", 0xef, VF_SM)
#define ELOG(n, o) \
    VEC("v" n "d", "Mv,Vv,Rv", VF_66 | VF_0F | VF_EVEX | VF_LALL, o, 0, T_FV, 4) \
    VEC("v" n "q", "Mv,Vv,Rv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, o, 0, T_FV, 8)
ELOG("pand", 0xdb) ELOG("pandn", 0xdf) ELOG("por", 0xeb) ELOG("pxor", 0xef)
/* compares: VEX into a vector, EVEX into a mask register */
#define PCMP(n, f, o, t, e, x) \
    VX_("v" n, "Mv,Vv,Rv", VF_66 | (f) | VF_LV | (x), o) \
    VEC("v" n, "Mv,Vv,Rk", VF_66 | (f) | VF_EVEX | VF_LALL | ((e) == 8 ? VF_EW1 : 0), o, 0, t, e)
PCMP("pcmpeqb", VF_0F, 0x74, T_FVM, 0, VF_SM) PCMP("pcmpeqw", VF_0F, 0x75, T_FVM, 0, VF_SM)
PCMP("pcmpeqd", VF_0F, 0x76, T_FV, 4, VF_SM) PCMP("pcmpeqq", VF_0F38, 0x29, T_FV, 8, VF_SSE)
PCMP("pcmpgtb", VF_0F, 0x64, T_FVM, 0, VF_SM) PCMP("pcmpgtw", VF_0F, 0x65, T_FVM, 0, VF_SM)
PCMP("pcmpgtd", VF_0F, 0x66, T_FV, 4, VF_SM) PCMP("pcmpgtq", VF_0F38, 0x37, T_FV, 8, VF_SSE)
/* SSSE3, SSE4.1 */
IBW38("pshufb", 0x00, VF_SM) IBW38("pmaddubsw", 0x04, VF_SM) IBW38("pmulhrsw", 0x0b, VF_SM)
IX38("phaddw", 0x01, VF_SM) IX38("phaddd", 0x02, VF_SM) IX38("phaddsw", 0x03, VF_SM)
IX38("phsubw", 0x05, VF_SM) IX38("phsubd", 0x06, VF_SM) IX38("phsubsw", 0x07, VF_SM)
IX38("psignb", 0x08, VF_SM) IX38("psignw", 0x09, VF_SM) IX38("psignd", 0x0a, VF_SM)
VEC("vpabsb", "Mv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SM, 0x1c, 0, T_FVM, 0)
VEC("vpabsw", "Mv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SM, 0x1d, 0, T_FVM, 0)
VEC("vpabsd", "Mv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SM, 0x1e, 0, T_FV, 4)
VEC("vpabsq", "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, 0x1f, 0, T_FV, 8)
IQ38("pmuldq", 0x28, VF_SSE)
IBW38("pminsb", 0x38, VF_SSE) ID38("pminsd", 0x39, VF_SSE) IBW38("pminuw", 0x3a, VF_SSE) ID38("pminud", 0x3b, VF_SSE)
IBW38("pmaxsb", 0x3c, VF_SSE) ID38("pmaxsd", 0x3d, VF_SSE) IBW38("pmaxuw", 0x3e, VF_SSE) ID38("pmaxud", 0x3f, VF_SSE)
EQ38("pminsq", 0x39) EQ38("pminuq", 0x3b) EQ38("pmaxsq", 0x3d) EQ38("pmaxuq", 0x3f)
ID38("pmulld", 0x40, VF_SSE) EQ38("pmullq", 0x40)
VEC("vpackusdw", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SSE, 0x2b, 0, T_FV, 4)
VX_("vphminposuw", "Mx,Rx", VF_66 | VF_0F38 | VF_L128 | VF_SSE, 0x41)
VX_("vptest", "Mv,Rv", VF_66 | VF_0F38 | VF_LV | VF_SSE, 0x17)
VX_("vmpsadbw", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x42)
/* SSE4.2 string compares (%ecx or %xmm0 implicit) */
VX_("vpcmpestri", "I,Mx,Rx", VF_66 | VF_0F3A | VF_L128 | VF_SSE, 0x61)
VX_("vpcmpestrm", "I,Mx,Rx", VF_66 | VF_0F3A | VF_L128 | VF_SSE, 0x60)
VX_("vpcmpistri", "I,Mx,Rx", VF_66 | VF_0F3A | VF_L128 | VF_SSE, 0x63)
VX_("vpcmpistrm", "I,Mx,Rx", VF_66 | VF_0F3A | VF_L128 | VF_SSE, 0x62)
/* widening */
#define PMOVX(n, o, t, s) VEC("v" n, s, VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SSE, o, 0, t, 0)
#define PMOVXH(n, o) PMOVX(n, o, T_HVM, "Mh,Rv")
#define PMOVXQ(n, o, t) PMOVX(n, o, t, "Mx,Rv")
PMOVXH("pmovsxbw", 0x20) PMOVXQ("pmovsxbd", 0x21, T_QVM) PMOVXQ("pmovsxbq", 0x22, T_OVM)
PMOVXH("pmovsxwd", 0x23) PMOVXQ("pmovsxwq", 0x24, T_QVM) PMOVXH("pmovsxdq", 0x25)
PMOVXH("pmovzxbw", 0x30) PMOVXQ("pmovzxbd", 0x31, T_QVM) PMOVXQ("pmovzxbq", 0x32, T_OVM)
PMOVXH("pmovzxwd", 0x33) PMOVXQ("pmovzxwq", 0x34, T_QVM) PMOVXH("pmovzxdq", 0x35)
/* narrowing (AVX-512) */
#define PMOVN(n, o, t, s) VEC("v" n, s, VF_F3 | VF_0F38 | VF_EVEX | VF_LALL, o, 0, t, 0)
#define PMOVNH(n, o) PMOVN(n, o, T_HVM, "Rv,Mh")
#define PMOVNQ(n, o, t) PMOVN(n, o, t, "Rv,Mx")
PMOVNH("pmovwb", 0x30) PMOVNH("pmovswb", 0x20) PMOVNH("pmovuswb", 0x10)
PMOVNQ("pmovdb", 0x31, T_QVM) PMOVNQ("pmovsdb", 0x21, T_QVM) PMOVNQ("pmovusdb", 0x11, T_QVM)
PMOVNH("pmovdw", 0x33) PMOVNH("pmovsdw", 0x23) PMOVNH("pmovusdw", 0x13)
PMOVNQ("pmovqb", 0x32, T_OVM) PMOVNQ("pmovsqb", 0x22, T_OVM) PMOVNQ("pmovusqb", 0x12, T_OVM)
PMOVNQ("pmovqw", 0x34, T_QVM) PMOVNQ("pmovsqw", 0x24, T_QVM) PMOVNQ("pmovusqw", 0x14, T_QVM)
PMOVNH("pmovqd", 0x35) PMOVNH("pmovsqd", 0x25) PMOVNH("pmovusqd", 0x15)
/* masks to and from vectors (AVX512BW, DQ) */
#define PMOVM(n, o, w) \
    VEC("vpmovm2" n, "rk,Rv", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK | (w), o, 0, T_NONE, 0) \
    VEC("vpmov" n "2m", "rv,Rk", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK | (w), o + 1, 0, T_NONE, 0)
PMOVM("b", 0x28, 0) PMOVM("w", 0x28, VF_EW1) PMOVM("d", 0x38, 0) PMOVM("q", 0x38, VF_EW1)
#define PTESTM(n, pp, o, t, e, w) \
    VEC("v" n, "Mv,Vv,Rk", pp | VF_0F38 | VF_EVEX | VF_LALL | (w), o, 0, t, e)
PTESTM("ptestmb", VF_66, 0x26, T_FVM, 0, 0) PTESTM("ptestmw", VF_66, 0x26, T_FVM, 0, VF_EW1)
PTESTM("ptestmd", VF_66, 0x27, T_FV, 4, 0) PTESTM("ptestmq", VF_66, 0x27, T_FV, 8, VF_EW1)
PTESTM("ptestnmb", VF_F3, 0x26, T_FVM, 0, 0) PTESTM("ptestnmw", VF_F3, 0x26, T_FVM, 0, VF_EW1)
PTESTM("ptestnmd", VF_F3, 0x27, T_FV, 4, 0) PTESTM("ptestnmq", VF_F3, 0x27, T_FV, 8, VF_EW1)
/* compares with a predicate (AVX-512) */
#define VPCMP(n, o, t, e, w) \
    VEC("vpcmp" n, "I,Mv,Vv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | (w), o, 0, t, e)
#define VPCMPP(p, i, n, o, t, e, w) \
    VEC("vpcmp" p n, "Mv,Vv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_XI | (w), o, i, t, e)
#define VPCMPS(n, o, t, e, w) VPCMP(n, o, t, e, w) \
    VPCMPP("lt", 1, n, o, t, e, w) VPCMPP("le", 2, n, o, t, e, w) \
    VPCMPP("neq", 4, n, o, t, e, w) VPCMPP("nlt", 5, n, o, t, e, w) VPCMPP("nle", 6, n, o, t, e, w)
#define VPCMPU(n, o, t, e, w) VPCMPS(n, o, t, e, w) VPCMPP("eq", 0, n, o, t, e, w)
VPCMPS("b", 0x3f, T_FVM, 0, 0) VPCMPU("ub", 0x3e, T_FVM, 0, 0)
VPCMPS("w", 0x3f, T_FVM, 0, VF_EW1) VPCMPU("uw", 0x3e, T_FVM, 0, VF_EW1)
VPCMPS("d", 0x1f, T_FV, 4, 0) VPCMPU("ud", 0x1e, T_FV, 4, 0)
VPCMPS("q", 0x1f, T_FV, 8, VF_EW1) VPCMPU("uq", 0x1e, T_FV, 8, VF_EW1)

/* ---- shifts ---- */
/* count in xmm/m128, and by an immediate (VEX: register source only) */
#define SHIFT(n, oc, oi, d, ti, ei, w) \
    VEC("v" n, "Mx,Vv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_SM | (w), oc, 0, T_FIX, 16) \
    VXI_("v" n, "I,rv,Vv", VF_66 | VF_0F | VF_LV | VF_SM, oi, d) \
    VEC("v" n, "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | (w), oi, d, ti, ei)
SHIFT("psllw", 0xf1, 0x71, 6, T_FVM, 0, 0)
SHIFT("pslld", 0xf2, 0x72, 6, T_FV, 4, 0)
SHIFT("psllq", 0xf3, 0x73, 6, T_FV, 8, VF_EW1)
SHIFT("psraw", 0xe1, 0x71, 4, T_FVM, 0, 0)
SHIFT("psrad", 0xe2, 0x72, 4, T_FV, 4, 0)
SHIFT("psrlw", 0xd1, 0x71, 2, T_FVM, 0, 0)
SHIFT("psrld", 0xd2, 0x72, 2, T_FV, 4, 0)
SHIFT("psrlq", 0xd3, 0x73, 2, T_FV, 8, VF_EW1)
VEC("vpsraq", "Mx,Vv,Rv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0xe2, 0, T_FIX, 16)
VEC("vpsraq", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x72, 4, T_FV, 8)
VXI_("vpslldq", "I,rv,Vv", VF_66 | VF_0F | VF_LV | VF_SSE, 0x73, 7)
VEC("vpslldq", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_NK, 0x73, 7, T_FVM, 0)
VXI_("vpsrldq", "I,rv,Vv", VF_66 | VF_0F | VF_LV | VF_SSE, 0x73, 3)
VEC("vpsrldq", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_NK, 0x73, 3, T_FVM, 0)
/* two registers shifted as one (VBMI2) */
#define SHD(n, o) \
    VEC("v" n "w", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1, o, 0, T_FVM, 0) \
    VEC("v" n "d", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL, o + 1, 0, T_FV, 4) \
    VEC("v" n "q", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1, o + 1, 0, T_FV, 8) \
    EBW38(n "vw", o, VF_EW1) ED38(n "vd", o + 1) EQ38(n "vq", o + 1)
SHD("pshld", 0x70) SHD("pshrd", 0x72)
/* per-element counts (AVX2; words, rotates: AVX-512) */
ID38("psllvd", 0x47, 0)
VEC("vpsllvq", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_W1, 0x47, 0, T_FV, 8)
ID38("psrlvd", 0x45, 0)
VEC("vpsrlvq", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_W1, 0x45, 0, T_FV, 8)
ID38("psravd", 0x46, 0) EQ38("psravq", 0x46)
EBW38("psllvw", 0x12, VF_EW1) EBW38("psrlvw", 0x10, VF_EW1) EBW38("psravw", 0x11, VF_EW1)
ED38("prolvd", 0x15) EQ38("prolvq", 0x15) ED38("prorvd", 0x14) EQ38("prorvq", 0x14)
VEC("vprold", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL, 0x72, 1, T_FV, 4)
VEC("vprolq", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x72, 1, T_FV, 8)
VEC("vprord", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL, 0x72, 0, T_FV, 4)
VEC("vprorq", "I,Mv,Vv", VF_66 | VF_0F | VF_EVEX | VF_LALL | VF_EW1, 0x72, 0, T_FV, 8)

/* ---- shuffles, permutes, blends ---- */
VEC("vpshufd", "I,Mv,Rv", VF_66 | VF_0F | VF_VB | VF_LALL | VF_SSE, 0x70, 0, T_FV, 4)
VEC("vpshufhw", "I,Mv,Rv", VF_F3 | VF_0F | VF_VB | VF_LALL | VF_SSE, 0x70, 0, T_FVM, 0)
VEC("vpshuflw", "I,Mv,Rv", VF_F2 | VF_0F | VF_VB | VF_LALL | VF_SSE, 0x70, 0, T_FVM, 0)
VEC("vpalignr", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_SM, 0x0f, 0, T_FVM, 0)
VEC("vpermd", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_L2, 0x36, 0, T_FV, 4)
VEC("vpermq", "I,Mv,Rv", VF_66 | VF_0F3A | VF_VB | VF_L2 | VF_W1, 0x00, 0, T_FV, 8)
VEC("vpermq", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_L2 | VF_EW1, 0x36, 0, T_FV, 8)
EBW38("permw", 0x8d, VF_EW1) EBW38("permb", 0x8d, 0)
VX_("vperm2i128", "I,My,Vy,Ry", VF_66 | VF_0F3A | VF_L256, 0x46)
#define PERM2(n, o) \
    EBW38(n "b", o, 0) EBW38(n "w", o, VF_EW1) ED38(n "d", o + 1) EQ38(n "q", o + 1) \
    ED38(n "ps", o + 2) EQ38(n "pd", o + 2)
PERM2("permi2", 0x75) PERM2("permt2", 0x7d)
VX_("vpblendd", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV, 0x02)
VX_("vpblendw", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV | VF_SSE, 0x0e)
VX_("vpblendvb", "Sv,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_LV, 0x4c)
EBW38("pblendmb", 0x66, 0) EBW38("pblendmw", 0x66, VF_EW1)
ED38("pblendmd", 0x64) EQ38("pblendmq", 0x64) ED38("blendmps", 0x65) EQ38("blendmpd", 0x65)
VEC("vpternlogd", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL, 0x25, 0, T_FV, 4)
VEC("vpternlogq", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1, 0x25, 0, T_FV, 8)
VEC("valignd", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL, 0x03, 0, T_FV, 4)
VEC("valignq", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1, 0x03, 0, T_FV, 8)
#define SHUF4(n, o) \
    VEC("v" n "32x4", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_L2, o, 0, T_FV, 4) \
    VEC("v" n "64x2", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_L2 | VF_EW1, o, 0, T_FV, 8)
SHUF4("shuff", 0x23) SHUF4("shufi", 0x43)
#define PACK(n, oc, oe, w, e) \
    VEC("vcompress" n, "Rv,Mv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), oc, 0, T_FIX, e) \
    VEC("vexpand" n, "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), oe, 0, T_FIX, e)
#define PPACK(n, oc, oe, w, e) \
    VEC("vpcompress" n, "Rv,Mv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), oc, 0, T_FIX, e) \
    VEC("vpexpand" n, "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), oe, 0, T_FIX, e)
PPACK("d", 0x8b, 0x89, 0, 4) PPACK("q", 0x8b, 0x89, VF_EW1, 8)
PPACK("b", 0x63, 0x62, 0, 1) PPACK("w", 0x63, 0x62, VF_EW1, 2)
PACK("ps", 0x8a, 0x88, 0, 4) PACK("pd", 0x8a, 0x88, VF_EW1, 8)
VEC("vdbpsadbw", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL, 0x42, 0, T_FVM, 0)
EQ38("pmultishiftqb", 0x83)
VEC("vpshufbitqmb", "Mv,Vv,Rk", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x8f, 0, T_FVM, 0)

/* ---- gathers and scatters (VSIB): AVX2's mask is a vector (vvvv),
   AVX-512's a mask register ---- */
#define GATHER(n, o, w, sv, se, e) \
    VX_(n, sv, VF_66 | VF_0F38 | VF_LV | ((w) ? VF_VW1 : 0), o) \
    VEC(n, se, VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_KREQ | ((w) ? VF_EW1 : 0), o, 0, T_FIX, e)
GATHER("vpgatherdd", 0x90, 0, "Vv,Xv,Rv", "Xv,Rv", 4)
GATHER("vpgatherdq", 0x90, 1, "Vv,Xh,Rv", "Xh,Rv", 8)
GATHER("vpgatherqd", 0x91, 0, "Vh,Xv,Rh", "Xv,Rh", 4)
GATHER("vpgatherqq", 0x91, 1, "Vv,Xv,Rv", "Xv,Rv", 8)
GATHER("vgatherdps", 0x92, 0, "Vv,Xv,Rv", "Xv,Rv", 4)
GATHER("vgatherdpd", 0x92, 1, "Vv,Xh,Rv", "Xh,Rv", 8)
GATHER("vgatherqps", 0x93, 0, "Vh,Xv,Rh", "Xv,Rh", 4)
GATHER("vgatherqpd", 0x93, 1, "Vv,Xv,Rv", "Xv,Rv", 8)
#define SCATTER(n, o, w, s, e) \
    VEC(n, s, VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_KREQ | ((w) ? VF_EW1 : 0), o, 0, T_FIX, e)
SCATTER("vpscatterdd", 0xa0, 0, "Rv,Xv", 4) SCATTER("vpscatterdq", 0xa0, 1, "Rv,Xh", 8)
SCATTER("vpscatterqd", 0xa1, 0, "Rh,Xv", 4) SCATTER("vpscatterqq", 0xa1, 1, "Rv,Xv", 8)
SCATTER("vscatterdps", 0xa2, 0, "Rv,Xv", 4) SCATTER("vscatterdpd", 0xa2, 1, "Rv,Xh", 8)
SCATTER("vscatterqps", 0xa3, 0, "Rh,Xv", 4) SCATTER("vscatterqpd", 0xa3, 1, "Rv,Xv", 8)

/* ---- lanes: insert and extract ---- */
VX_("vinserti128", "I,Mx,Vy,Ry", VF_66 | VF_0F3A | VF_L256, 0x38)
VX_("vextracti128", "I,Ry,Mx", VF_66 | VF_0F3A | VF_L256, 0x39)
#define LANES(n, o) \
    VEC("vinsert" n "32x4", "I,Mx,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_L2, o, 0, T_FIX, 16) \
    VEC("vinsert" n "64x2", "I,Mx,Vv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_L2 | VF_EW1, o, 0, T_FIX, 16) \
    VEC("vinsert" n "32x8", "I,My,Vz,Rz", VF_66 | VF_0F3A | VF_EVEX | VF_L512, o + 2, 0, T_FIX, 32) \
    VEC("vinsert" n "64x4", "I,My,Vz,Rz", VF_66 | VF_0F3A | VF_EVEX | VF_L512 | VF_EW1, o + 2, 0, T_FIX, 32) \
    VEC("vextract" n "32x4", "I,Rv,Mx", VF_66 | VF_0F3A | VF_EVEX | VF_L2, o + 1, 0, T_FIX, 16) \
    VEC("vextract" n "64x2", "I,Rv,Mx", VF_66 | VF_0F3A | VF_EVEX | VF_L2 | VF_EW1, o + 1, 0, T_FIX, 16) \
    VEC("vextract" n "32x8", "I,Rz,My", VF_66 | VF_0F3A | VF_EVEX | VF_L512, o + 3, 0, T_FIX, 32) \
    VEC("vextract" n "64x4", "I,Rz,My", VF_66 | VF_0F3A | VF_EVEX | VF_L512 | VF_EW1, o + 3, 0, T_FIX, 32)
LANES("f", 0x18) LANES("i", 0x38)
VEC("vpextrb", "I,Rx,Md", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x14, 0, T_FIX, 1)
VEC("vpextrb", "I,Rx,rQ", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x14, 0, T_FIX, 1)
VEC("vpextrw", "I,rx,Rd", VF_66 | VF_0F | VF_VB | VF_SM | VF_NK | VF_L128, 0xc5, 0, T_NONE, 0)
VEC("vpextrw", "I,rx,RQ", VF_66 | VF_0F | VF_VB | VF_SM | VF_NK | VF_L128, 0xc5, 0, T_NONE, 0)
VEC("vpextrw", "I,Rx,md", VF_66 | VF_0F3A | VF_VB | VF_SSE | VF_NK | VF_L128, 0x15, 0, T_FIX, 2)
VEC("vpextrd", "I,Rx,Md", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x16, 0, T_FIX, 4)
VEC("vpextrq", "I,Rx,MQ", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_W1 | VF_SSE, 0x16, 0, T_FIX, 8)
VEC("vpinsrb", "I,Md,Vx,Rx", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x20, 0, T_FIX, 1)
VEC("vpinsrb", "I,rQ,Vx,Rx", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x20, 0, T_NONE, 0)
VEC("vpinsrw", "I,Md,Vx,Rx", VF_66 | VF_0F | VF_VB | VF_SM | VF_NK | VF_L128, 0xc4, 0, T_FIX, 2)
VEC("vpinsrw", "I,rQ,Vx,Rx", VF_66 | VF_0F | VF_VB | VF_SM | VF_NK | VF_L128, 0xc4, 0, T_NONE, 0)
VEC("vpinsrd", "I,Md,Vx,Rx", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_SSE, 0x22, 0, T_FIX, 4)
VEC("vpinsrq", "I,MQ,Vx,Rx", VF_66 | VF_0F3A | VF_VB | VF_NK | VF_L128 | VF_W1 | VF_SSE, 0x22, 0, T_FIX, 8)
VX_("vpmovmskb", "rv,Rd", VF_66 | VF_0F | VF_LV | VF_SM, 0xd7)
VX_("vpmovmskb", "rv,RQ", VF_66 | VF_0F | VF_LV | VF_SM, 0xd7)

/* ---- conversions ---- */
#define CVT(n, s, f, o, t, e) VEC("v" n, s, (f) | VF_VB | VF_LALL, o, 0, t, e)
/* narrowing ones: x or y says the length of a memory source */
#define CVTN(n, f, o, t, e) \
    VEC("v" n, "Mv,Rh", f, o, 0, t, e) \
    VEC("v" n "x", "Mv,Rh", ((f) & ~(VF_LMASK | VF_SSE | VF_ER)) | VF_L128, o, 0, t, e) \
    VEC("v" n "y", "Mv,Rh", ((f) & ~(VF_LMASK | VF_SSE | VF_ER)) | VF_L256, o, 0, t, e)
CVT("cvtdq2ps", "Mv,Rv", VF_0F | VF_SSE | VF_RC, 0x5b, T_FV, 4)
CVT("cvtps2dq", "Mv,Rv", VF_66 | VF_0F | VF_SSE | VF_RC, 0x5b, T_FV, 4)
CVT("cvttps2dq", "Mv,Rv", VF_F3 | VF_0F | VF_SSE | VF_SAE, 0x5b, T_FV, 4)
CVT("cvtdq2pd", "Mh,Rv", VF_F3 | VF_0F | VF_SSE, 0xe6, T_HV, 4)
CVT("cvtps2pd", "Mh,Rv", VF_0F | VF_SSE | VF_SAE, 0x5a, T_HV, 4)
CVTN("cvtpd2dq", VF_F2 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1 | VF_RC, 0xe6, T_FV, 8)
CVTN("cvttpd2dq", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1 | VF_SAE, 0xe6, T_FV, 8)
CVTN("cvtpd2ps", VF_66 | VF_0F | VF_VB | VF_SSE | VF_LALL | VF_EW1 | VF_RC, 0x5a, T_FV, 8)
VEC("vcvtss2sd", "Mx,Vx,Rx", VF_F3 | VF_0F | VF_VB | VF_SSE | VF_SAE, 0x5a, 0, T_FIX, 4)
VEC("vcvtsd2ss", "Mx,Vx,Rx", VF_F2 | VF_0F | VF_VB | VF_EW1 | VF_SSE | VF_RC, 0x5a, 0, T_FIX, 8)
VEC("vcvtsi2ss", "Mg,Vx,Rx", VF_F3 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_RC, 0x2a, 0, T_FIXG, 0)
VEC("vcvtsi2sd", "Mg,Vx,Rx", VF_F2 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_RCQ, 0x2a, 0, T_FIXG, 0)
VEC("vcvtss2si", "Mx,Rg", VF_F3 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_RC, 0x2d, 0, T_FIX, 4)
VEC("vcvttss2si", "Mx,Rg", VF_F3 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_SAE, 0x2c, 0, T_FIX, 4)
VEC("vcvtsd2si", "Mx,Rg", VF_F2 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_RC, 0x2d, 0, T_FIX, 8)
VEC("vcvttsd2si", "Mx,Rg", VF_F2 | VF_0F | VF_VB | VF_NK | VF_WG | VF_SSE | VF_SAE, 0x2c, 0, T_FIX, 8)
/* F16C */
VEC("vcvtph2ps", "Mh,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SAE, 0x13, 0, T_HVM, 0)
VEC("vcvtps2ph", "I,Rv,Mh", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_SAE, 0x1d, 0, T_HVM, 0)
/* AVX-512 */
#define ECVT(n, s, f, o, t, e) VEC("v" n, s, (f) | VF_EVEX | VF_LALL, o, 0, t, e)
ECVT("cvtudq2ps", "Mv,Rv", VF_F2 | VF_0F | VF_RC, 0x7a, T_FV, 4)
ECVT("cvtps2udq", "Mv,Rv", VF_0F | VF_RC, 0x79, T_FV, 4)
ECVT("cvttps2udq", "Mv,Rv", VF_0F | VF_SAE, 0x78, T_FV, 4)
ECVT("cvtudq2pd", "Mh,Rv", VF_F3 | VF_0F, 0x7a, T_HV, 4)
ECVT("cvtqq2pd", "Mv,Rv", VF_F3 | VF_0F | VF_EW1 | VF_RC, 0xe6, T_FV, 8)
ECVT("cvtuqq2pd", "Mv,Rv", VF_F3 | VF_0F | VF_EW1 | VF_RC, 0x7a, T_FV, 8)
ECVT("cvtpd2qq", "Mv,Rv", VF_66 | VF_0F | VF_EW1 | VF_RC, 0x7b, T_FV, 8)
ECVT("cvttpd2qq", "Mv,Rv", VF_66 | VF_0F | VF_EW1 | VF_SAE, 0x7a, T_FV, 8)
ECVT("cvtpd2uqq", "Mv,Rv", VF_66 | VF_0F | VF_EW1 | VF_RC, 0x79, T_FV, 8)
ECVT("cvttpd2uqq", "Mv,Rv", VF_66 | VF_0F | VF_EW1 | VF_SAE, 0x78, T_FV, 8)
ECVT("cvtps2qq", "Mh,Rv", VF_66 | VF_0F | VF_RC, 0x7b, T_HV, 4)
ECVT("cvttps2qq", "Mh,Rv", VF_66 | VF_0F | VF_SAE, 0x7a, T_HV, 4)
ECVT("cvtps2uqq", "Mh,Rv", VF_66 | VF_0F | VF_RC, 0x79, T_HV, 4)
ECVT("cvttps2uqq", "Mh,Rv", VF_66 | VF_0F | VF_SAE, 0x78, T_HV, 4)
CVTN("cvtpd2udq", VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_RC, 0x79, T_FV, 8)
CVTN("cvttpd2udq", VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_SAE, 0x78, T_FV, 8)
CVTN("cvtqq2ps", VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_RC, 0x5b, T_FV, 8)
CVTN("cvtuqq2ps", VF_F2 | VF_0F | VF_EVEX | VF_LALL | VF_EW1 | VF_RC, 0x7a, T_FV, 8)
VEC("vcvtusi2ss", "Mg,Vx,Rx", VF_F3 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_RC, 0x7b, 0, T_FIXG, 0)
VEC("vcvtusi2sd", "Mg,Vx,Rx", VF_F2 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_RCQ, 0x7b, 0, T_FIXG, 0)
VEC("vcvtss2usi", "Mx,Rg", VF_F3 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_RC, 0x79, 0, T_FIX, 4)
VEC("vcvttss2usi", "Mx,Rg", VF_F3 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_SAE, 0x78, 0, T_FIX, 4)
VEC("vcvtsd2usi", "Mx,Rg", VF_F2 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_RC, 0x79, 0, T_FIX, 8)
VEC("vcvttsd2usi", "Mx,Rg", VF_F2 | VF_0F | VF_EVEX | VF_NK | VF_WG | VF_SAE, 0x78, 0, T_FIX, 8)
/* approximations and rounding (AVX-512) */
VEC("vrcp14ps", "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x4c, 0, T_FV, 4)
VEC("vrcp14pd", "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, 0x4c, 0, T_FV, 8)
VEC("vrsqrt14ps", "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, 0x4e, 0, T_FV, 4)
VEC("vrsqrt14pd", "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, 0x4e, 0, T_FV, 8)
VEC("vrcp14ss", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX, 0x4d, 0, T_FIX, 4)
VEC("vrcp14sd", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX | VF_EW1, 0x4d, 0, T_FIX, 8)
VEC("vrsqrt14ss", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX, 0x4f, 0, T_FIX, 4)
VEC("vrsqrt14sd", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX | VF_EW1, 0x4f, 0, T_FIX, 8)
VEC("vrndscaleps", "I,Mv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_SAE, 0x08, 0, T_FV, 4)
VEC("vrndscalepd", "I,Mv,Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1 | VF_SAE, 0x09, 0, T_FV, 8)
VEC("vrndscaless", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_EVEX | VF_SAE, 0x0a, 0, T_FIX, 4)
VEC("vrndscalesd", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_EVEX | VF_EW1 | VF_SAE, 0x0b, 0, T_FIX, 8)

/* an instruction on ps and pd (opcode o1; m: its vvvv operand, if it has
   one) and on ss and sd (o1 + 1), with an immediate (EFPI) and without */
#define EFPI(n, m, o1, er) \
    VEC("v" n "ps", "I,Mv" m ",Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | (er), o1, 0, T_FV, 4) \
    VEC("v" n "pd", "I,Mv" m ",Rv", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | VF_EW1 | (er), o1, 0, T_FV, 8) \
    VEC("v" n "ss", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_EVEX | (er), o1 + 1, 0, T_FIX, 4) \
    VEC("v" n "sd", "I,Mx,Vx,Rx", VF_66 | VF_0F3A | VF_EVEX | VF_EW1 | (er), o1 + 1, 0, T_FIX, 8)
EFPI("getmant", "", 0x26, VF_SAE) EFPI("reduce", "", 0x56, VF_SAE)
EFPI("range", ",Vv", 0x50, VF_SAE) EFPI("fixupimm", ",Vv", 0x54, VF_SAE)
#define EFP(n, m, o1, er) \
    VEC("v" n "ps", "Mv" m ",Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (er), o1, 0, T_FV, 4) \
    VEC("v" n "pd", "Mv" m ",Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1 | (er), o1, 0, T_FV, 8) \
    VEC("v" n "ss", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX | (er), o1 + 1, 0, T_FIX, 4) \
    VEC("v" n "sd", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_EVEX | VF_EW1 | (er), o1 + 1, 0, T_FIX, 8)
EFP("getexp", "", 0x42, VF_SAE) EFP("scalef", ",Vv", 0x2c, VF_RC)
/* x, y, z: the length of a memory operand */
#define FPCLASS(n, w, e) \
    VEC("vfpclass" n, "I,Mv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_LALL | (w), 0x66, 0, T_FV, e) \
    VEC("vfpclass" n "x", "I,Mv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_L128 | (w), 0x66, 0, T_FV, e) \
    VEC("vfpclass" n "y", "I,Mv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_L256 | (w), 0x66, 0, T_FV, e) \
    VEC("vfpclass" n "z", "I,Mv,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_L512 | (w), 0x66, 0, T_FV, e)
FPCLASS("ps", 0, 4) FPCLASS("pd", VF_EW1, 8)
VEC("vfpclassss", "I,Mx,Rk", VF_66 | VF_0F3A | VF_EVEX, 0x67, 0, T_FIX, 4)
VEC("vfpclasssd", "I,Mx,Rk", VF_66 | VF_0F3A | VF_EVEX | VF_EW1, 0x67, 0, T_FIX, 8)

/* ---- AVX-512 CD, VNNI, IFMA, BITALG, VPOPCNTDQ, VP2INTERSECT, BF16 ---- */
#define E1D(n, o) VEC("v" n, "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL, o, 0, T_FV, 4)
#define E1Q(n, o) VEC("v" n, "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | VF_EW1, o, 0, T_FV, 8)
#define E1BW(n, o, w) VEC("v" n, "Mv,Rv", VF_66 | VF_0F38 | VF_EVEX | VF_LALL | (w), o, 0, T_FVM, 0)
E1D("plzcntd", 0x44) E1Q("plzcntq", 0x44) E1D("pconflictd", 0xc4) E1Q("pconflictq", 0xc4)
VEC("vpbroadcastmb2q", "rk,Rv", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK | VF_EW1, 0x2a, 0, T_NONE, 0)
VEC("vpbroadcastmw2d", "rk,Rv", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK, 0x3a, 0, T_NONE, 0)
ED38("pdpbusd", 0x50) ED38("pdpbusds", 0x51) ED38("pdpwssd", 0x52) ED38("pdpwssds", 0x53)
EQ38("pmadd52luq", 0xb4) EQ38("pmadd52huq", 0xb5)
E1BW("popcntb", 0x54, 0) E1BW("popcntw", 0x54, VF_EW1) E1D("popcntd", 0x55) E1Q("popcntq", 0x55)
VEC("vp2intersectd", "Mv,Vv,Rk", VF_F2 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK | VF_K2, 0x68, 0, T_FV, 4)
VEC("vp2intersectq", "Mv,Vv,Rk", VF_F2 | VF_0F38 | VF_EVEX | VF_LALL | VF_NK | VF_K2 | VF_EW1, 0x68, 0, T_FV, 8)
VEC("vdpbf16ps", "Mv,Vv,Rv", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL, 0x52, 0, T_FV, 4)
VEC("vcvtne2ps2bf16", "Mv,Vv,Rv", VF_F2 | VF_0F38 | VF_EVEX | VF_LALL, 0x72, 0, T_FV, 4)
CVTN("cvtneps2bf16", VF_F3 | VF_0F38 | VF_EVEX | VF_LALL, 0x72, T_FV, 4)

/* ---- FMA3 ---- */
#define FMAP(n, o) \
    VEC("v" n "ps", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_RC, o, 0, T_FV, 4) \
    VEC("v" n "pd", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_W1 | VF_RC, o, 0, T_FV, 8)
#define FMAS(n, o) \
    VEC("v" n "ss", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_VB | VF_RC, o, 0, T_FIX, 4) \
    VEC("v" n "sd", "Mx,Vx,Rx", VF_66 | VF_0F38 | VF_VB | VF_W1 | VF_RC, o, 0, T_FIX, 8)
#define FMA(n, o) \
    FMAP(n "132", o) FMAP(n "213", o + 0x10) FMAP(n "231", o + 0x20) \
    FMAS(n "132", o + 1) FMAS(n "213", o + 0x11) FMAS(n "231", o + 0x21)
FMA("fmadd", 0x98) FMA("fmsub", 0x9a) FMA("fnmadd", 0x9c) FMA("fnmsub", 0x9e)
FMAP("fmaddsub132", 0x96) FMAP("fmaddsub213", 0xa6) FMAP("fmaddsub231", 0xb6)
FMAP("fmsubadd132", 0x97) FMAP("fmsubadd213", 0xa7) FMAP("fmsubadd231", 0xb7)

/* ---- AES, carry-less multiplication (VAES, VPCLMULQDQ) ---- */
#define VAES(n, o) VEC("v" n, "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_NK, o, 0, T_FVM, 0)
VAES("aesenc", 0xdc) VAES("aesenclast", 0xdd) VAES("aesdec", 0xde) VAES("aesdeclast", 0xdf)
VX_("vaesimc", "Mx,Rx", VF_66 | VF_0F38 | VF_L128, 0xdb)
VX_("vaeskeygenassist", "I,Mx,Rx", VF_66 | VF_0F3A | VF_L128, 0xdf)
VEC("vpclmulqdq", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_NK, 0x44, 0, T_FVM, 0)
#define PCLMUL(n, i) \
    VEC("vpclmul" n, "Mv,Vv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_NK | VF_XI | VF_SSE, 0x44, i, T_FVM, 0)
PCLMUL("lqlqdq", 0x00) PCLMUL("hqlqdq", 0x01) PCLMUL("lqhqdq", 0x10) PCLMUL("hqhqdq", 0x11)

/* ---- GFNI ---- */
VEC("vgf2p8mulb", "Mv,Vv,Rv", VF_66 | VF_0F38 | VF_VB | VF_LALL | VF_SSE, 0xcf, 0, T_FVM, 0)
VEC("vgf2p8affineqb", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_W1, 0xce, 0, T_FV, 8)
VEC("vgf2p8affineinvqb", "I,Mv,Vv,Rv", VF_66 | VF_0F3A | VF_VB | VF_LALL | VF_W1, 0xcf, 0, T_FV, 8)

/* ---- state ---- */
VX_("vzeroupper", "", VF_0F | VF_L128, 0x77)
VX_("vzeroall", "", VF_0F | VF_L256, 0x77)
VXI_("vldmxcsr", "md", VF_0F | VF_L128, 0xae, 2)
VXI_("vstmxcsr", "md", VF_0F | VF_L128, 0xae, 3)

/* ---- opmask registers (AVX512F, BW, DQ) ---- */
/* b: 66 W0, w: W0, d: 66 W1, q: W1 */
#define KOP(n, s, f, o) \
    VX_("k" n "b", s, VF_66 | VF_0F | (f), o) VX_("k" n "w", s, VF_0F | (f), o) \
    VX_("k" n "d", s, VF_66 | VF_0F | VF_VW1 | (f), o) VX_("k" n "q", s, VF_0F | VF_VW1 | (f), o)
KOP("and", "rk,Vk,Rk", VF_L256, 0x41) KOP("andn", "rk,Vk,Rk", VF_L256, 0x42)
KOP("or", "rk,Vk,Rk", VF_L256, 0x45) KOP("xnor", "rk,Vk,Rk", VF_L256, 0x46)
KOP("xor", "rk,Vk,Rk", VF_L256, 0x47) KOP("add", "rk,Vk,Rk", VF_L256, 0x4a)
KOP("not", "rk,Rk", VF_L128, 0x44) KOP("ortest", "rk,Rk", VF_L128, 0x98)
KOP("test", "rk,Rk", VF_L128, 0x99)
VX_("kunpckbw", "rk,Vk,Rk", VF_66 | VF_0F | VF_L256, 0x4b)
VX_("kunpckwd", "rk,Vk,Rk", VF_0F | VF_L256, 0x4b)
VX_("kunpckdq", "rk,Vk,Rk", VF_0F | VF_VW1 | VF_L256, 0x4b)
#define KMOV(n, f, fg, g) \
    VX_("kmov" n, "Mk,Rk", (f) | VF_0F | VF_L128, 0x90) \
    VX_("kmov" n, "Rk,mk", (f) | VF_0F | VF_L128, 0x91) \
    VX_("kmov" n, "r" g ",Rk", (fg) | VF_0F | VF_L128, 0x92) \
    VX_("kmov" n, "rk,R" g, (fg) | VF_0F | VF_L128, 0x93)
KMOV("b", VF_66, VF_66, "d") KMOV("w", VF_NP, VF_NP, "d")
KMOV("d", VF_66 | VF_VW1, VF_F2, "d") KMOV("q", VF_VW1, VF_F2 | VF_VW1, "Q")
#define KSHIFT(n, o) \
    VX_("kshift" n "b", "I,rk,Rk", VF_66 | VF_0F3A | VF_L128, o) \
    VX_("kshift" n "w", "I,rk,Rk", VF_66 | VF_0F3A | VF_L128 | VF_VW1, o) \
    VX_("kshift" n "d", "I,rk,Rk", VF_66 | VF_0F3A | VF_L128, o + 1) \
    VX_("kshift" n "q", "I,rk,Rk", VF_66 | VF_0F3A | VF_L128 | VF_VW1, o + 1)
KSHIFT("l", 0x32) KSHIFT("r", 0x30)

/* ---- BMI1, BMI2 (general registers; suffix l or q) ---- */
#define BMI(n, s, f, o, d) VXI_(n, s, (f) | VF_WG, o, d)
BMI("andn", "Mg,Vg,Rg", VF_0F38, 0xf2, 0)
BMI("bextr", "Vg,Mg,Rg", VF_0F38, 0xf7, 0)
BMI("blsi", "Mg,Vg", VF_0F38, 0xf3, 3)
BMI("blsmsk", "Mg,Vg", VF_0F38, 0xf3, 2)
BMI("blsr", "Mg,Vg", VF_0F38, 0xf3, 1)
BMI("bzhi", "Vg,Mg,Rg", VF_0F38, 0xf5, 0)
BMI("mulx", "Mg,Vg,Rg", VF_F2 | VF_0F38, 0xf6, 0)
BMI("pdep", "Mg,Vg,Rg", VF_F2 | VF_0F38, 0xf5, 0)
BMI("pext", "Mg,Vg,Rg", VF_F3 | VF_0F38, 0xf5, 0)
BMI("rorx", "I,Mg,Rg", VF_F2 | VF_0F3A, 0xf0, 0)
BMI("sarx", "Vg,Mg,Rg", VF_F3 | VF_0F38, 0xf7, 0)
BMI("shlx", "Vg,Mg,Rg", VF_66 | VF_0F38, 0xf7, 0)
BMI("shrx", "Vg,Mg,Rg", VF_F2 | VF_0F38, 0xf7, 0)

/* ---- legacy only (VF_LEG): SSE and MMX forms whose VEX twin differs
   or that have none, and crc32 and movbe ---- */
#define LG(n, s, f, o) VEC(n, s, (f) | VF_LEG, o, 0, T_NONE, 0)
/* SSE4.1 blends by %xmm0, written or not */
#define BLENDV(n, o) \
    LG(n, "Zx,Mx,Rx", VF_66 | VF_0F38, o) LG(n, "Mx,Rx", VF_66 | VF_0F38, o)
BLENDV("blendvps", 0x14) BLENDV("blendvpd", 0x15) BLENDV("pblendvb", 0x10)
/* MMX forms named apart from their SSE2 twins */
LG("pshufw", "I,Mq,Rq", VF_0F, 0x70)
LG("maskmovq", "rq,Rq", VF_0F, 0xf7)
LG("movntq", "Rq,mq", VF_0F, 0xe7)
/* GFNI without the REX.W its VEX forms have */
LG("gf2p8affineqb", "I,Mx,Rx", VF_66 | VF_0F3A, 0xce)
LG("gf2p8affineinvqb", "I,Mx,Rx", VF_66 | VF_0F3A, 0xcf)
/* between MMX and SSE registers */
LG("movdq2q", "rx,Rq", VF_F2 | VF_0F, 0xd6)
LG("movq2dq", "rq,Rx", VF_F3 | VF_0F, 0xd6)
LG("cvtpi2ps", "Mq,Rx", VF_0F, 0x2a)
LG("cvtps2pi", "Mx,Rq", VF_0F, 0x2d)
LG("cvttps2pi", "Mx,Rq", VF_0F, 0x2c)
LG("cvtpi2pd", "Mq,Rx", VF_66 | VF_0F, 0x2a)
LG("cvtpd2pi", "Mx,Rq", VF_66 | VF_0F, 0x2d)
LG("cvttpd2pi", "Mx,Rq", VF_66 | VF_0F, 0x2c)
/* SSE4.2 crc32: the source's size in the suffix or its register */
LG("crc32b", "Mb,Rg", VF_F2 | VF_0F38 | VF_WG, 0xf0)
LG("crc32w", "Mw,Rd", VF_F2 | VF_0F38, 0xf1)
LG("crc32l", "Md,Rd", VF_F2 | VF_0F38, 0xf1)
LG("crc32q", "MQ,RQ", VF_F2 | VF_0F38 | VF_VW1, 0xf1)
LG("crc32", "rb,Rg", VF_F2 | VF_0F38 | VF_WG, 0xf0)
LG("crc32", "rw,Rd", VF_F2 | VF_0F38, 0xf1)
LG("crc32", "rd,Rd", VF_F2 | VF_0F38, 0xf1)
LG("crc32", "rQ,RQ", VF_F2 | VF_0F38 | VF_VW1, 0xf1)
/* movbe: memory and a register of 16, 32 or 64 bits */
#define MOVBE(n, k, f) \
    LG(n, "m" k ",R" k, VF_0F38 | (f), 0xf0) LG(n, "R" k ",m" k, VF_0F38 | (f), 0xf1)
MOVBE("movbe", "w", 0) MOVBE("movbe", "d", 0) MOVBE("movbe", "Q", VF_VW1)
MOVBE("movbew", "w", 0) MOVBE("movbel", "d", 0) MOVBE("movbeq", "Q", VF_VW1)

#undef LG
#undef BLENDV
#undef MOVBE
#undef VX_
#undef VXI_
#undef FP4
#undef FPLOG
#undef VCMP
#undef MOVE
#undef IBW
#undef IBW38
#undef ID
#undef IQ
#undef ID38
#undef IQ38
#undef ED38
#undef EQ38
#undef EBW38
#undef IX
#undef IX38
#undef ELOG
#undef PCMP
#undef PMOVX
#undef PMOVXH
#undef PMOVXQ
#undef PMOVN
#undef PMOVNH
#undef PMOVNQ
#undef PMOVM
#undef PTESTM
#undef VPCMP
#undef VPCMPP
#undef VPCMPS
#undef VPCMPU
#undef SHIFT
#undef SHD
#undef PACK
#undef PPACK
#undef EFPI
#undef EFP
#undef FPCLASS
#undef E1D
#undef E1Q
#undef E1BW
#undef PCLMUL
#undef PERM2
#undef SHUF4
#undef GATHER
#undef SCATTER
#undef LANES
#undef CVT
#undef CVTN
#undef ECVT
#undef FMAP
#undef FMAS
#undef FMA
#undef VAES
#undef KOP
#undef KMOV
#undef KSHIFT
#undef BMI

#endif /* VEC */
