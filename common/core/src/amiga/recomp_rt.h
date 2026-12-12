#pragma once
/* Runtime of the statically recompiled 68000 code (tools/recomp).

   The recompiler turns every block of the original program into a C function "void B_xxxxxx(Ctx* c)" that works
   on this context: registers, condition codes, program counter, a clock in CPU cycles. Memory goes through
   rd8/rd16/rd32 and wr8/wr16/wr32: RAM directly, everything else (custom chips, CIAs) through the machine.

   This header is plain C99 and is also included by the C++ engine (inside namespace rc). The generated code is a
   C module that any C compiler can build: a port builds it on the player's computer at the first start, from the
   player's own copy of the game, and loads it at runtime (rc_get_program). Keep it C: no references, no bool, no
   default member initializers. RC_ABI changes whenever Ctx, BlockEntry or Program change (old modules are then
   rebuilt).

   With RC_SHADOW the same code is compiled against out-of-line memory functions: a test tool runs each block next
   to the 68000 interpreter and compares the results (see tools/gmverify.cpp in the ports). */
#ifdef RC_NO_STDINT                 /* modules built without the system headers (TinyCC shipped with a port) */
typedef unsigned char uint8_t; typedef unsigned short uint16_t; typedef unsigned int uint32_t; typedef unsigned long long uint64_t;
typedef signed char int8_t; typedef short int16_t; typedef int int32_t; typedef long long int64_t;
#else
#include <stdint.h>
#endif
#define RC_ABI 1

#ifdef __cplusplus
namespace rc {
#endif

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

typedef struct Ctx Ctx;
struct Ctx {                                     /* zero it, then srh = 0x27 */
    u32 d[8], a[8];
    u32 pc;
    u8 X, N, Z, V, C;                            /* condition codes, 0 or 1 */
    u8 srh;                                      /* high byte of SR (T, S, interrupt mask) */
    u8 stopped;                                  /* STOP: waiting for an interrupt */
    s64 clock;                                   /* CPU cycles */
    u32 icount;                                  /* instructions run by the last block (verification) */
    /* RAM */
    u8* chip; u32 chipMask;
    u8* exp; u32 expBase, expSize;
    u8* priv; u32 privBase, privSize;
    /* everything else */
    void* user;
    u8 (*slowR8)(Ctx*, u32);
    u16 (*slowR16)(Ctx*, u32);
    void (*slowW8)(Ctx*, u32, u8);
    void (*slowW16)(Ctx*, u32, u16);
    void (*fault)(Ctx*, const char*, u32);       /* illegal instruction, unknown address */
};

typedef void (*BlockFn)(Ctx*);
typedef struct BlockEntry { u32 addr; BlockFn fn; } BlockEntry;
/* the recompiled program, as the generated module exports it: the blocks (sorted by address, in parts ending
   with {0, 0}) and the code area */
typedef struct Program { u32 abi; const BlockEntry* const* parts; u32 partCount; u32 base, end; } Program;
#define RC_PROGRAM_SYMBOL "rc_get_program"
typedef const Program* (*GetProgramFn)(void);

#ifdef RC_SHADOW
#ifdef __cplusplus
extern "C" {
#endif
u8 sh_rd8(Ctx*, u32); u16 sh_rd16(Ctx*, u32);
void sh_wr8(Ctx*, u32, u8); void sh_wr16(Ctx*, u32, u16);
#ifdef __cplusplus
}
#endif
static inline u8 rd8(Ctx* c, u32 a) { return sh_rd8(c, a); }
static inline u16 rd16(Ctx* c, u32 a) { return sh_rd16(c, a); }
static inline void wr8(Ctx* c, u32 a, u8 v) { sh_wr8(c, a, v); }
static inline void wr16(Ctx* c, u32 a, u16 v) { sh_wr16(c, a, v); }
#else
static inline u8 rd8(Ctx* c, u32 a) {
    a &= 0xFFFFFF;
    if (a < 0x200000) return c->chip[a & c->chipMask];
    if (a - c->expBase < c->expSize) return c->exp[a - c->expBase];
    if (a - c->privBase < c->privSize) return c->priv[a - c->privBase];
    return c->slowR8(c, a);
}
static inline u16 rd16(Ctx* c, u32 a) {
    const u8* p;
    a &= 0xFFFFFE;
    if (a < 0x200000) p = c->chip + (a & c->chipMask);
    else if (a - c->expBase < c->expSize) p = c->exp + (a - c->expBase);
    else if (a - c->privBase < c->privSize) p = c->priv + (a - c->privBase);
    else return c->slowR16(c, a);
    return (u16)((p[0] << 8) | p[1]);
}
static inline void wr8(Ctx* c, u32 a, u8 v) {
    a &= 0xFFFFFF;
    if (a < 0x200000) { c->chip[a & c->chipMask] = v; return; }
    if (a - c->expBase < c->expSize) { c->exp[a - c->expBase] = v; return; }
    if (a - c->privBase < c->privSize) { c->priv[a - c->privBase] = v; return; }
    c->slowW8(c, a, v);
}
static inline void wr16(Ctx* c, u32 a, u16 v) {
    u8* p;
    a &= 0xFFFFFE;
    if (a < 0x200000) p = c->chip + (a & c->chipMask);
    else if (a - c->expBase < c->expSize) p = c->exp + (a - c->expBase);
    else if (a - c->privBase < c->privSize) p = c->priv + (a - c->privBase);
    else { c->slowW16(c, a, v); return; }
    p[0] = (u8)(v >> 8); p[1] = (u8)v;
}
#endif
static inline u32 rd32(Ctx* c, u32 a) { const u32 h = rd16(c, a); return (h << 16) | rd16(c, a + 2); }
static inline void wr32(Ctx* c, u32 a, u32 v) { wr16(c, a, (u16)(v >> 16)); wr16(c, a + 2, (u16)v); }

static inline u16 getSR(const Ctx* c) { return (u16)((c->srh << 8) | (c->X << 4) | (c->N << 3) | (c->Z << 2) | (c->V << 1) | c->C); }
static inline void setCCR(Ctx* c, u32 v) { c->X = (v >> 4) & 1; c->N = (v >> 3) & 1; c->Z = (v >> 2) & 1; c->V = (v >> 1) & 1; c->C = v & 1; }
static inline void setSR(Ctx* c, u32 v) { c->srh = (u8)((v >> 8) & 0xA7); setCCR(c, v); }

static inline void push32(Ctx* c, u32 v) { c->a[7] -= 4; wr32(c, c->a[7], v); }
static inline void push16(Ctx* c, u16 v) { c->a[7] -= 2; wr16(c, c->a[7], v); }
static inline u32 pop32(Ctx* c) { const u32 v = rd32(c, c->a[7]); c->a[7] += 4; return v; }
static inline u16 pop16(Ctx* c) { const u16 v = rd16(c, c->a[7]); c->a[7] += 2; return v; }

/* exception of the 68000 (6-byte frame): one stack, the supervisor one */
static inline void exception(Ctx* c, int vector, u32 returnPc) {
    const u16 sr = getSR(c);
    c->srh = (u8)((c->srh | 0x20) & 0x7F);
    push32(c, returnPc);
    push16(c, sr);
    c->pc = rd32(c, (u32)vector * 4);
    c->clock += 34;
}
static inline void interrupt(Ctx* c, int level) {
    const u16 sr = getSR(c);
    c->srh = (u8)(((c->srh | 0x20) & 0x78) | level);
    push32(c, c->pc);
    push16(c, sr);
    c->pc = rd32(c, (u32)(24 + level) * 4);
    c->stopped = 0;
    c->clock += 44;
}

/* shifts and rotates; type: 0 arithmetic, 1 logical, 2 rotate through X, 3 rotate. bits: 8, 16, 32. */
static inline u32 shift(Ctx* c, int type, int left, u32 v, u32 cnt, int bits) {
    const u32 mask = bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1), msb = 1u << (bits - 1);
    u32 i;
    v &= mask;
    c->V = 0;
    if (cnt == 0) { c->C = type == 2 ? c->X : 0; }
    for (i = 0; i < cnt; ++i) {
        if (left) {
            const u8 out = (v & msb) ? 1 : 0;
            const u32 in = type == 2 ? c->X : type == 3 ? out : 0;
            const u32 nv = ((v << 1) | in) & mask;
            if (type == 0 && ((nv ^ v) & msb)) c->V = 1;
            v = nv; c->C = out;
            if (type != 3) c->X = out;
        } else {
            const u8 out = v & 1;
            const u32 in = type == 0 ? (v & msb) : type == 2 ? (c->X ? msb : 0) : type == 3 ? (out ? msb : 0) : 0;
            v = (v >> 1) | in; c->C = out;
            if (type != 3) c->X = out;
        }
    }
    c->N = (v & msb) ? 1 : 0; c->Z = v == 0;
    return v;
}

static inline u8 abcd(Ctx* c, u8 s, u8 d) {
    u32 lo = (s & 15) + (d & 15) + c->X, r = (u32)s + d + c->X;
    const u32 bin = r;
    int carry;
    if (lo > 9) r += 6;
    carry = r > 0x99;
    if (carry) r += 0x60;
    c->C = c->X = (u8)carry; if (r & 0xFF) c->Z = 0;
    c->N = (r >> 7) & 1; c->V = ((~bin & r) >> 7) & 1;
    return (u8)r;
}
static inline u8 sbcd(Ctx* c, u8 s, u8 d) {
    const u32 bin = (u32)d - s - c->X;
    u32 r = bin;
    const int lo = (d & 15) < (u32)((s & 15) + c->X);
    int borrow;
    if (lo) r -= 6;
    borrow = (u32)d < (u32)s + c->X;
    if (borrow) r -= 0x60;
    c->C = c->X = (u8)borrow; if (r & 0xFF) c->Z = 0;
    c->N = (r >> 7) & 1; c->V = ((bin & ~r) >> 7) & 1;
    return (u8)r;
}

/* DIVU/DIVS: 0 = division by zero (the caller raises exception 5) */
static inline int divu(Ctx* c, u32* dn, u16 s) {
    u32 q, r;
    if (!s) return 0;
    q = *dn / s; r = *dn % s;
    if (q > 0xFFFF) { c->V = 1; c->N = 1; c->C = 0; return 1; }
    *dn = (r << 16) | q;
    c->N = (q >> 15) & 1; c->Z = q == 0; c->V = 0; c->C = 0;
    return 1;
}
static inline int divs(Ctx* c, u32* dn, u16 s) {
    s64 a, b, q, r;
    if (!s) return 0;
    a = (s32)*dn; b = (s16)s;
    q = a / b; r = a % b;
    if (q > 32767 || q < -32768) { c->V = 1; c->N = 1; c->C = 0; return 1; }
    *dn = ((u32)(u16)r << 16) | (u16)q;
    c->N = (q >> 15) & 1; c->Z = q == 0; c->V = 0; c->C = 0;
    return 1;
}

#ifdef __cplusplus
} // namespace rc
#endif
