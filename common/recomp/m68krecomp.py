#!/usr/bin/env python3
"""Static recompiler: MC68000 machine code -> C (one function per block), for the amigacore static CPU.

  m68krecomp.py --image prog.bin --base 0x200000 --out gen [--code-end 0x22B65E] [--seeds file]...
                [--relocs file] [--entry 0x200000]... [--max-block 12] [--files 8] [--name skid]

image    the program as it sits in memory (relocated and patched), loaded at --base
seeds    text files with hexadecimal addresses of code (one per line): executed addresses from the reference
         interpreter (gmrun --cover), tables found by hand
relocs   text file with the hexadecimal offsets of the 32-bit relocations: their targets inside the code area are
         tried as code
Output: <out>/<name>_N.c and <out>/<name>_table.c (exports rc_get_program), <out>/<name>_map.txt (blocks).
The output is plain C99 (amiga/recomp_rt.h): a port compiles it into a module on the player's computer.

Every block is a C function working on Ctx (amiga/recomp_rt.h). A block starts at a "leader" (entry, branch
target, return address, seed) and ends at a control transfer, at the next leader or after --max-block
instructions. Conditional branches leave the block when taken. Condition codes that no later instruction of the
block reads are not computed.
"""
import argparse, os, re, struct, sys

X, N, Z, V, C = 16, 8, 4, 2, 1
ALL = 31
CC_USE = [0, 0, C | Z, C | Z, C, C, Z, Z, V, V, N, N, N | V, N | V, N | V | Z, N | V | Z]
CC_EXPR = ['1', '0', '(!c.C && !c.Z)', '(c.C || c.Z)', '!c.C', 'c.C', '!c.Z', 'c.Z', '!c.V', 'c.V', '!c.N', 'c.N',
           '(c.N == c.V)', '(c.N != c.V)', '(!c.Z && c.N == c.V)', '(c.Z || c.N != c.V)']
CC_NAME = ['t', 'f', 'hi', 'ls', 'cc', 'cs', 'ne', 'eq', 'vc', 'vs', 'pl', 'mi', 'ge', 'lt', 'gt', 'le']
SZ_BYTES = [1, 2, 4]
SZ_T = ['u8', 'u16', 'u32']
SZ_S = ['s8', 's16', 's32']
SZ_MSB = ['0x80u', '0x8000u', '0x80000000u']
SZ_MASK = ['0xFFu', '0xFFFFu', '0xFFFFFFFFu']
SZ_CH = 'bwl'


class Bad(Exception):
    pass


class Ins:
    __slots__ = ('addr', 'size', 'text', 'code', 'sets', 'uses', 'kind', 'target', 'cyc', 'dyn', 'pcidx')

    def __init__(s, addr):
        s.addr = addr; s.size = 2; s.text = ''; s.code = []      # code: list of (flagmask or None, text)
        s.sets = 0; s.uses = 0
        s.kind = 'seq'            # seq, cond (may leave: target), jump (static target), call (static target),
        s.target = None           # dyn (computed pc, code sets c.pc), ret, stop, trap (code sets c.pc), bad
        s.cyc = 4; s.dyn = False; s.pcidx = None  # pcidx: base address of a d8(pc,xn) operand


class Decoder:
    def __init__(s, image, base):
        s.m = image; s.base = base; s.end = base + len(image)

    def w(s, a):
        if a < s.base or a + 2 > s.end: raise Bad('outside')
        return struct.unpack_from('>H', s.m, a - s.base)[0]

    def sw(s, a):
        v = s.w(a); return v - 0x10000 if v & 0x8000 else v

    def l(s, a):
        return (s.w(a) << 16) | s.w(a + 2)

    # ------------------------------------------------------------------ effective addresses
    def ea(s, i, mode, reg, size, tag):
        """Prepares an operand. Returns a tuple: ('d', n) ('a', n) ('m', var) ('i', value) and its text."""
        if mode == 0: return ('d', reg), 'd%d' % reg
        if mode == 1: return ('a', reg), 'a%d' % reg
        v = 'ea%s' % tag
        if mode == 2:
            i.code.append((None, 'u32 %s = c.a[%d];' % (v, reg))); return ('m', v), '(a%d)' % reg
        inc = SZ_BYTES[size] if not (reg == 7 and size == 0) else 2
        if mode == 3:
            i.code.append((None, 'u32 %s = c.a[%d]; c.a[%d] += %d;' % (v, reg, reg, inc))); return ('m', v), '(a%d)+' % reg
        if mode == 4:
            i.code.append((None, 'c.a[%d] -= %d; u32 %s = c.a[%d];' % (reg, inc, v, reg))); return ('m', v), '-(a%d)' % reg
        if mode == 5:
            d = s.sw(s.p); s.p += 2
            i.code.append((None, 'u32 %s = c.a[%d] + %d;' % (v, reg, d))); return ('m', v), '%d(a%d)' % (d, reg)
        if mode == 6:
            e = s.w(s.p); s.p += 2
            if e & 0x700: raise Bad('68020 extension word')
            d = e & 0xFF; d = d - 256 if d & 0x80 else d
            xr = 'c.%s[%d]' % ('a' if e & 0x8000 else 'd', (e >> 12) & 7)
            xs = xr if e & 0x800 else '(u32)(s32)(s16)%s' % xr
            i.code.append((None, 'u32 %s = c.a[%d] + %d + %s;' % (v, reg, d, xs)))
            return ('m', v), '%d(a%d,%s%d.%s)' % (d, reg, 'a' if e & 0x8000 else 'd', (e >> 12) & 7, 'l' if e & 0x800 else 'w')
        if mode == 7:
            if reg == 0:
                a = s.sw(s.p) & 0xFFFFFFFF; s.p += 2
                i.code.append((None, 'u32 %s = 0x%Xu;' % (v, a))); return ('m', v), '($%X).w' % a
            if reg == 1:
                a = s.l(s.p); s.p += 4
                i.code.append((None, 'u32 %s = 0x%Xu;' % (v, a))); return ('m', v), '($%X).l' % a
            if reg == 2:
                a = (s.p + s.sw(s.p)) & 0xFFFFFFFF; s.p += 2
                i.code.append((None, 'u32 %s = 0x%Xu;' % (v, a))); return ('m', v), '$%X(pc)' % a
            if reg == 3:
                pcb = s.p; e = s.w(s.p); s.p += 2
                if e & 0x700: raise Bad('68020 extension word')
                d = e & 0xFF; d = d - 256 if d & 0x80 else d
                i.pcidx = (pcb + d) & 0xFFFFFFFF
                xr = 'c.%s[%d]' % ('a' if e & 0x8000 else 'd', (e >> 12) & 7)
                xs = xr if e & 0x800 else '(u32)(s32)(s16)%s' % xr
                i.code.append((None, 'u32 %s = 0x%Xu + %s;' % (v, (pcb + d) & 0xFFFFFFFF, xs)))
                return ('m', v), '$%X(pc,%s%d.%s)' % (pcb + d, 'a' if e & 0x8000 else 'd', (e >> 12) & 7, 'l' if e & 0x800 else 'w')
            if reg == 4:
                if size == 0: val = s.w(s.p) & 0xFF; s.p += 2
                elif size == 1: val = s.w(s.p); s.p += 2
                else: val = s.l(s.p); s.p += 4
                return ('i', val), '#$%X' % val
        raise Bad('ea')

    def rd(s, i, op, size):
        k, x = op
        if k == 'd': return '(%s)c.d[%d]' % (SZ_T[size], x)
        if k == 'a': return '(%s)c.a[%d]' % (SZ_T[size], x)
        if k == 'i': return '(%s)0x%Xu' % (SZ_T[size], x)
        i.cyc += 4 if size < 2 else 8
        return 'rd%d(c, %s)' % (SZ_BYTES[size] * 8, x)

    def wr(s, i, op, size, val):
        k, x = op
        if k == 'd':
            if size == 2: return 'c.d[%d] = %s;' % (x, val)
            return 'c.d[%d] = (c.d[%d] & ~%s) | (%s)(%s);' % (x, x, SZ_MASK[size], SZ_T[size], val)
        if k == 'a': return 'c.a[%d] = %s;' % (x, val)
        if k == 'i': raise Bad('write to immediate')
        i.cyc += 4 if size < 2 else 8
        return 'wr%d(c, %s, %s);' % (SZ_BYTES[size] * 8, x, val)

    @staticmethod
    def alterable(mode, reg, data=True, memory=False):
        if mode == 1: return not data
        if mode == 0: return not memory
        if mode == 7 and reg > 1: return False
        return True

    @staticmethod
    def control(mode, reg):
        return mode in (2, 5, 6) or (mode == 7 and reg < 4)

    def nz(s, i, size, r='r'):
        i.code.append((N, 'c.N = (%s & %s) != 0;' % (r, SZ_MSB[size])))
        i.code.append((Z, 'c.Z = (%s)%s == 0;' % (SZ_T[size], r)))

    def logic_flags(s, i, size, r='r'):
        s.nz(i, size, r)
        i.code.append((V, 'c.V = 0;')); i.code.append((C, 'c.C = 0;'))
        i.sets |= N | Z | V | C

    def add_flags(s, i, size, x=True):
        s.nz(i, size)
        i.code.append((V, 'c.V = (((s ^ r) & (d ^ r)) & %s) != 0;' % SZ_MSB[size]))
        i.code.append((C | (X if x else 0), 'c.C = (((s & d) | (~r & (s | d))) & %s) != 0;' % SZ_MSB[size]))
        if x: i.code.append((X, 'c.X = c.C;'))
        i.sets |= N | Z | V | C | (X if x else 0)

    def sub_flags(s, i, size, x=True):
        s.nz(i, size)
        i.code.append((V, 'c.V = (((s ^ d) & (r ^ d)) & %s) != 0;' % SZ_MSB[size]))
        i.code.append((C | (X if x else 0), 'c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;' % SZ_MSB[size]))
        if x: i.code.append((X, 'c.X = c.C;'))
        i.sets |= N | Z | V | C | (X if x else 0)

    def exit_pc(s, i, expr):
        i.code.append((None, 'c.pc = %s;' % expr))

    # ------------------------------------------------------------------ one instruction
    def one(s, pc):
        i = Ins(pc)
        if pc & 1: raise Bad('odd address')
        op = s.w(pc); s.p = pc + 2
        hi = op >> 12
        mode, reg = (op >> 3) & 7, op & 7
        A = i.code.append
        T = None

        if hi == 0:
            if op & 0x100:
                if mode == 1:                                       # MOVEP
                    d = s.sw(s.p); s.p += 2
                    dn = (op >> 9) & 7; long = (op >> 6) & 1; tomem = (op >> 7) & 1
                    n = 4 if long else 2
                    A((None, 'u32 ea = c.a[%d] + %d;' % (reg, d)))
                    if tomem:
                        for k in range(n): A((None, 'wr8(c, ea + %d, (u8)(c.d[%d] >> %d));' % (k * 2, dn, (n - 1 - k) * 8)))
                    else:
                        e = ' | '.join('((u32)rd8(c, ea + %d) << %d)' % (k * 2, (n - 1 - k) * 8) for k in range(n))
                        A((None, 'c.d[%d] = %s;' % (dn, e) if long else 'c.d[%d] = (c.d[%d] & 0xFFFF0000u) | (%s);' % (dn, dn, e)))
                    i.cyc += 4 * n
                    T = 'movep'
                else:                                               # bit operation, dynamic
                    T = s.bitop(i, (op >> 6) & 3, mode, reg, 'c.d[%d]' % ((op >> 9) & 7), 'd%d' % ((op >> 9) & 7))
            else:
                sub = (op >> 9) & 7; size = (op >> 6) & 3
                if sub == 4:                                        # bit operation, static
                    bit = s.w(s.p) & 0xFF; s.p += 2
                    T = s.bitop(i, (op >> 6) & 3, mode, reg, '%du' % bit, '#%d' % bit)
                elif sub == 7 or size == 3:
                    raise Bad('illegal group 0')
                elif mode == 7 and reg == 4:                         # to CCR / SR
                    if sub not in (0, 1, 5): raise Bad('immediate to sr')
                    val = s.w(s.p); s.p += 2
                    o = {0: '|', 1: '&', 5: '^'}[sub]
                    if size == 0:
                        A((None, 'setCCR(c, (getSR(c) %s 0x%Xu) & 0x1F);' % (o, val & 0xFF)))
                    elif size == 1:
                        A((None, 'setSR(c, getSR(c) %s 0x%Xu);' % (o, val)))
                        i.kind = 'sr'
                    else: raise Bad('immediate to sr')
                    i.sets = ALL; i.uses = ALL; i.cyc = 20
                    T = '%s #$%X,%s' % ({0: 'ori', 1: 'andi', 5: 'eori'}[sub], val, 'ccr' if size == 0 else 'sr')
                else:
                    if size == 0: imm = s.w(s.p) & 0xFF; s.p += 2
                    elif size == 1: imm = s.w(s.p); s.p += 2
                    else: imm = s.l(s.p); s.p += 4
                    name = ['ori', 'andi', 'subi', 'addi', '', 'eori', 'cmpi'][sub]
                    if not s.alterable(mode, reg): raise Bad('ea')
                    dst, dt = s.ea(i, mode, reg, size, '')
                    t = SZ_T[size]
                    A((None, '%s s = 0x%Xu, d = %s;' % (t, imm, s.rd(i, dst, size))))
                    if sub in (0, 1, 5):
                        A((None, '%s r = d %s s;' % (t, {0: '|', 1: '&', 5: '^'}[sub])))
                        A((None, s.wr(i, dst, size, 'r'))); s.logic_flags(i, size)
                    elif sub == 3:
                        A((None, '%s r = d + s;' % t)); A((None, s.wr(i, dst, size, 'r'))); s.add_flags(i, size)
                    else:
                        A((None, '%s r = d - s;' % t))
                        if sub == 2: A((None, s.wr(i, dst, size, 'r')))
                        s.sub_flags(i, size, x=(sub == 2))
                    T = '%s.%s #$%X,%s' % (name, SZ_CH[size], imm, dt)

        elif hi in (1, 2, 3):                                        # MOVE / MOVEA
            size = {1: 0, 3: 1, 2: 2}[hi]
            dreg, dmode = (op >> 9) & 7, (op >> 6) & 7
            if mode == 1 and size == 0: raise Bad('move.b an')
            src, st = s.ea(i, mode, reg, size, 's')
            A((None, '%s r = %s;' % (SZ_T[size], s.rd(i, src, size))))
            if dmode == 1:
                if size == 0: raise Bad('movea.b')
                A((None, 'c.a[%d] = %s;' % (dreg, 'r' if size == 2 else '(u32)(s32)(s16)r')))
                T = 'movea.%s %s,a%d' % (SZ_CH[size], st, dreg)
            else:
                if not s.alterable(dmode, dreg): raise Bad('move dst')
                dst, dt = s.ea(i, dmode, dreg, size, 'd')
                A((None, s.wr(i, dst, size, 'r'))); s.logic_flags(i, size)
                T = 'move.%s %s,%s' % (SZ_CH[size], st, dt)

        elif hi == 4:
            T = s.group4(i, op, mode, reg)

        elif hi == 5:
            size = (op >> 6) & 3
            cond = (op >> 8) & 15
            if size == 3:
                if mode == 1:                                       # DBcc
                    t = (s.p + s.sw(s.p)) & 0xFFFFFFFF; s.p += 2
                    i.kind = 'cond'; i.target = t; i.uses = ALL; i.cyc = 10
                    cc = CC_EXPR[cond]
                    A((None, 'int taken = 0;'))
                    A((None, 'if (!%s) { u16 t = (u16)(c.d[%d] - 1); c.d[%d] = (c.d[%d] & 0xFFFF0000u) | t; taken = t != 0xFFFF; }' % (cc, reg, reg, reg)))
                    T = 'db%s d%d,$%X' % (CC_NAME[cond] if cond != 1 else 'ra', reg, t)
                else:                                               # Scc
                    if not s.alterable(mode, reg): raise Bad('scc')
                    dst, dt = s.ea(i, mode, reg, 0, '')
                    A((None, s.wr(i, dst, 0, '(%s ? 0xFF : 0x00)' % CC_EXPR[cond])))
                    i.uses = CC_USE[cond]
                    T = 's%s %s' % (CC_NAME[cond], dt)
            else:                                                   # ADDQ / SUBQ
                q = (op >> 9) & 7 or 8
                sub = (op >> 8) & 1
                if mode == 1:
                    if size == 0: raise Bad('addq.b an')
                    A((None, 'c.a[%d] %s= %d;' % (reg, '-' if sub else '+', q))); i.cyc = 8
                    T = '%s.%s #%d,a%d' % ('subq' if sub else 'addq', SZ_CH[size], q, reg)
                else:
                    if not s.alterable(mode, reg): raise Bad('addq')
                    dst, dt = s.ea(i, mode, reg, size, '')
                    t = SZ_T[size]
                    A((None, '%s s = %d, d = %s;' % (t, q, s.rd(i, dst, size))))
                    A((None, '%s r = d %s s;' % (t, '-' if sub else '+')))
                    A((None, s.wr(i, dst, size, 'r')))
                    (s.sub_flags if sub else s.add_flags)(i, size)
                    T = '%s.%s #%d,%s' % ('subq' if sub else 'addq', SZ_CH[size], q, dt)

        elif hi == 6:                                                # Bcc / BRA / BSR
            cond = (op >> 8) & 15
            d = op & 0xFF
            if d == 0: t = (s.p + s.sw(s.p)) & 0xFFFFFFFF; s.p += 2
            elif d == 0xFF: raise Bad('bcc.l')
            else: t = (pc + 2 + (d - 256 if d & 0x80 else d)) & 0xFFFFFFFF
            if t & 1: raise Bad('odd branch')
            i.target = t; i.cyc = 10
            if cond == 0: i.kind = 'jump'; T = 'bra $%X' % t
            elif cond == 1:
                i.kind = 'call'; T = 'bsr $%X' % t; i.cyc = 18
                A((None, 'push32(c, 0x%Xu);' % s.p))
            else:
                i.kind = 'cond'; i.uses = ALL
                A((None, 'int taken = %s;' % CC_EXPR[cond]))
                T = 'b%s $%X' % (CC_NAME[cond], t)

        elif hi == 7:
            if op & 0x100: raise Bad('moveq')
            v = op & 0xFF; v = v - 256 if v & 0x80 else v
            A((None, 'c.d[%d] = 0x%Xu;' % ((op >> 9) & 7, v & 0xFFFFFFFF)))
            A((N, 'c.N = %d;' % (1 if v < 0 else 0))); A((Z, 'c.Z = %d;' % (1 if v == 0 else 0)))
            A((V, 'c.V = 0;')); A((C, 'c.C = 0;')); i.sets = N | Z | V | C
            T = 'moveq #%d,d%d' % (v, (op >> 9) & 7)

        elif hi in (8, 9, 0xB, 0xC, 0xD):
            T = s.arith(i, op, hi, mode, reg)

        elif hi == 0xE:
            size = (op >> 6) & 3
            left = (op >> 8) & 1
            names = ['as', 'ls', 'rox', 'ro']
            if size == 3:                                           # memory, one bit
                ty = (op >> 9) & 3
                if (op >> 11) & 1: raise Bad('bitfield')
                if not s.alterable(mode, reg, memory=True): raise Bad('shift ea')
                dst, dt = s.ea(i, mode, reg, 1, '')
                A((None, 'u16 r = (u16)shift(c, %d, %s, %s, 1, 16);' % (ty, '1' if left else '0', s.rd(i, dst, 1))))
                A((None, s.wr(i, dst, 1, 'r')))
                T = '%s%s.w %s' % (names[ty], 'l' if left else 'r', dt)
            else:
                ty = (op >> 3) & 3
                cr = (op >> 9) & 7
                bits = SZ_BYTES[size] * 8
                if (op >> 5) & 1:
                    cnt = '(c.d[%d] & 63)' % cr; ct = 'd%d' % cr
                    A((None, 'c.clock += 2 * %s;' % cnt)); i.dyn = True
                else:
                    cnt = '%du' % (cr or 8); ct = '#%d' % (cr or 8); i.cyc += 2 * (cr or 8)
                A((None, '%s r = (%s)shift(c, %d, %s, %s, %s, %d);' % (SZ_T[size], SZ_T[size], ty, '1' if left else '0', s.rd(i, ('d', reg), size), cnt, bits)))
                A((None, s.wr(i, ('d', reg), size, 'r')))
                i.cyc += 2 if size < 2 else 4
                T = '%s%s.%s %s,d%d' % (names[ty], 'l' if left else 'r', SZ_CH[size], ct, reg)
            # the helper always writes N, Z, V, C; X only when the count is not zero: X counts as read too
            i.sets = N | Z | V | C | (X if ty != 3 else 0)
            i.uses = X if ty != 3 else 0
        else:
            raise Bad('line A/F')

        if T is None: raise Bad('not decoded')
        i.size = s.p - pc
        i.text = T
        i.cyc += 4 * (i.size // 2 - 1)
        return i

    def bitop(s, i, ty, mode, reg, bitexpr, bittext):
        name = ['btst', 'bchg', 'bclr', 'bset'][ty]
        A = i.code.append
        if mode == 1: raise Bad('bit op on an')
        if mode == 0:
            A((None, 'u32 m = 1u << (%s & 31);' % bitexpr))
            A((Z, 'c.Z = (c.d[%d] & m) == 0;' % reg))
            if ty: A((None, 'c.d[%d] %s;' % (reg, ['', '^= m', '&= ~m', '|= m'][ty])))
            dt = 'd%d' % reg; i.cyc += 2
        else:
            if ty and not s.alterable(mode, reg): raise Bad('bit op ea')
            if not ty and mode == 7 and reg == 4 and bittext.startswith('#'): raise Bad('btst #,#')
            dst, dt = s.ea(i, mode, reg, 0, '')
            A((None, 'u8 m = (u8)(1u << (%s & 7)), d = %s;' % (bitexpr, s.rd(i, dst, 0))))
            A((Z, 'c.Z = (d & m) == 0;'))
            if ty: A((None, s.wr(i, dst, 0, ['', 'd ^ m', 'd & ~m', 'd | m'][ty])))
        i.sets = Z
        return '%s %s,%s' % (name, bittext, dt)

    def group4(s, i, op, mode, reg):
        A = i.code.append
        pc = i.addr
        if op == 0x4E70: return 'reset'
        if op == 0x4E71: return 'nop'
        if op == 0x4E72:
            v = s.w(s.p); s.p += 2
            A((None, 'setSR(c, 0x%Xu); c.stopped = 1;' % v)); s.exit_pc(i, '0x%Xu' % s.p)
            i.kind = 'dyn'; i.sets = ALL
            return 'stop #$%X' % v
        if op == 0x4E73:
            A((None, '{ u16 sr = pop16(c); c.pc = pop32(c); setSR(c, sr); }')); i.kind = 'ret'; i.sets = ALL; i.cyc = 20
            return 'rte'
        if op == 0x4E75:
            A((None, 'c.pc = pop32(c);')); i.kind = 'ret'; i.cyc = 16
            return 'rts'
        if op == 0x4E76:
            A((None, 'if (c.V) { exception(c, 7, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }' % s.p)); i.uses = ALL
            return 'trapv'
        if op == 0x4E77:
            A((None, '{ u16 cc = pop16(c); c.pc = pop32(c); setCCR(c, cc); }')); i.kind = 'ret'; i.sets = ALL; i.cyc = 20
            return 'rtr'
        if (op & 0xFFF0) == 0x4E40:
            A((None, 'exception(c, %d, 0x%Xu);' % (32 + (op & 15), s.p))); i.kind = 'dyn'; i.uses = ALL
            return 'trap #%d' % (op & 15)
        if (op & 0xFFF8) == 0x4E50:
            d = s.sw(s.p); s.p += 2
            A((None, 'push32(c, c.a[%d]); c.a[%d] = c.a[7]; c.a[7] += %d;' % (reg, reg, d))); i.cyc = 12
            return 'link a%d,#%d' % (reg, d)
        if (op & 0xFFF8) == 0x4E58:
            A((None, 'c.a[7] = c.a[%d]; c.a[%d] = pop32(c);' % (reg, reg))); i.cyc = 12
            return 'unlk a%d' % reg
        if (op & 0xFFF0) == 0x4E60:
            # one stack: the user stack pointer is kept apart and never used
            if op & 8: A((None, 'c.a[%d] = c.a[7];' % reg)); return 'move usp,a%d' % reg
            return 'move a%d,usp' % reg
        if (op & 0xFFC0) in (0x4E80, 0x4EC0):                         # JSR / JMP
            call = (op & 0xFFC0) == 0x4E80
            if not s.control(mode, reg): raise Bad('jmp ea')
            static = None
            if mode == 7 and reg == 0: static = s.sw(s.p) & 0xFFFFFFFF; s.p += 2; dt = '($%X).w' % static
            elif mode == 7 and reg == 1: static = s.l(s.p); s.p += 4; dt = '$%X' % static
            elif mode == 7 and reg == 2: static = (s.p + s.sw(s.p)) & 0xFFFFFFFF; s.p += 2; dt = '$%X(pc)' % static
            else: dst, dt = s.ea(i, mode, reg, 2, '')
            if call: A((None, 'push32(c, 0x%Xu);' % s.p))
            i.cyc = 16 if call else 8
            if static is not None:
                i.kind = 'call' if call else 'jump'; i.target = static
            else:
                s.exit_pc(i, dst[1]); i.kind = 'dyncall' if call else 'dyn'
            return '%s %s' % ('jsr' if call else 'jmp', dt)
        if op == 0x4AFC:
            raise Bad('illegal')
        if (op & 0xFFC0) == 0x4AC0:                                  # TAS
            if not s.alterable(mode, reg): raise Bad('tas')
            dst, dt = s.ea(i, mode, reg, 0, '')
            A((None, 'u8 r = %s;' % s.rd(i, dst, 0))); A((None, s.wr(i, dst, 0, 'r | 0x80'))); s.logic_flags(i, 0)
            return 'tas %s' % dt
        if (op & 0xFF00) == 0x4A00:                                  # TST
            size = (op >> 6) & 3
            if mode == 1 or (mode == 7 and reg > 1): raise Bad('tst ea')
            src, st = s.ea(i, mode, reg, size, '')
            A((None, '%s r = %s;' % (SZ_T[size], s.rd(i, src, size)))); s.logic_flags(i, size)
            return 'tst.%s %s' % (SZ_CH[size], st)
        if (op & 0xFFC0) == 0x40C0:                                  # MOVE SR,ea
            if not s.alterable(mode, reg): raise Bad('move sr')
            dst, dt = s.ea(i, mode, reg, 1, '')
            A((None, s.wr(i, dst, 1, 'getSR(c)'))); i.uses = ALL
            return 'move sr,%s' % dt
        if (op & 0xFFC0) in (0x44C0, 0x46C0):                         # MOVE ea,CCR / SR
            if mode == 1: raise Bad('move to sr')
            src, st = s.ea(i, mode, reg, 1, '')
            if (op & 0xFFC0) == 0x44C0:
                A((None, 'setCCR(c, %s);' % s.rd(i, src, 1))); i.sets = ALL; i.cyc = 12
                return 'move %s,ccr' % st
            A((None, 'setSR(c, %s);' % s.rd(i, src, 1))); i.sets = ALL; i.kind = 'sr'; i.cyc = 12
            return 'move %s,sr' % st
        if (op & 0xFF00) in (0x4000, 0x4200, 0x4400, 0x4600) and ((op >> 6) & 3) != 3:
            size = (op >> 6) & 3
            if not s.alterable(mode, reg): raise Bad('ea')
            dst, dt = s.ea(i, mode, reg, size, '')
            t = SZ_T[size]
            k = (op >> 9) & 3
            if k == 1:                                              # CLR
                A((None, s.wr(i, dst, size, '0')))
                A((N, 'c.N = 0;')); A((Z, 'c.Z = 1;')); A((V, 'c.V = 0;')); A((C, 'c.C = 0;')); i.sets = N | Z | V | C
                return 'clr.%s %s' % (SZ_CH[size], dt)
            A((None, '%s d = %s;' % (t, s.rd(i, dst, size))))
            if k == 3:                                              # NOT
                A((None, '%s r = ~d;' % t)); A((None, s.wr(i, dst, size, 'r'))); s.logic_flags(i, size)
                return 'not.%s %s' % (SZ_CH[size], dt)
            if k == 2:                                              # NEG
                A((None, '%s s = d; d = 0; %s r = d - s;' % (t, t))); A((None, s.wr(i, dst, size, 'r'))); s.sub_flags(i, size)
                return 'neg.%s %s' % (SZ_CH[size], dt)
            # NEGX
            A((None, '%s s = d; d = 0; %s r = d - s - c.X;' % (t, t))); A((None, s.wr(i, dst, size, 'r')))
            A((N, 'c.N = (r & %s) != 0;' % SZ_MSB[size])); A((Z, 'if (r) c.Z = 0;'))
            A((V, 'c.V = (((s ^ d) & (r ^ d)) & %s) != 0;' % SZ_MSB[size]))
            A((C | X, 'c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;' % SZ_MSB[size])); A((X, 'c.X = c.C;'))
            i.sets = N | V | C | X; i.uses = X | Z
            return 'negx.%s %s' % (SZ_CH[size], dt)
        if (op & 0xFFC0) == 0x4800:                                  # NBCD
            if not s.alterable(mode, reg): raise Bad('nbcd')
            dst, dt = s.ea(i, mode, reg, 0, '')
            A((None, 'u8 r = sbcd(c, %s, 0);' % s.rd(i, dst, 0))); A((None, s.wr(i, dst, 0, 'r')))
            i.sets = N | V | C | X; i.uses = X | Z
            return 'nbcd %s' % dt
        if (op & 0xFFF8) == 0x4840:                                  # SWAP
            A((None, 'u32 r = (c.d[%d] >> 16) | (c.d[%d] << 16); c.d[%d] = r;' % (reg, reg, reg))); s.logic_flags(i, 2)
            return 'swap d%d' % reg
        if (op & 0xFFC0) == 0x4840:                                  # PEA
            if not s.control(mode, reg): raise Bad('pea')
            dst, dt = s.ea(i, mode, reg, 2, '')
            A((None, 'push32(c, %s);' % dst[1])); i.cyc = 12
            return 'pea %s' % dt
        if (op & 0xFFB8) == 0x4880:                                  # EXT
            if op & 0x40:
                A((None, 'u32 r = (u32)(s32)(s16)c.d[%d]; c.d[%d] = r;' % (reg, reg))); s.logic_flags(i, 2)
                return 'ext.l d%d' % reg
            A((None, 'u16 r = (u16)(s16)(s8)c.d[%d]; c.d[%d] = (c.d[%d] & 0xFFFF0000u) | r;' % (reg, reg, reg))); s.logic_flags(i, 1)
            return 'ext.w d%d' % reg
        if (op & 0xFB80) == 0x4880:                                  # MOVEM
            tomem = not (op & 0x400)
            size = 2 if op & 0x40 else 1
            mask = s.w(s.p); s.p += 2
            n = SZ_BYTES[size]
            def name(k): return ('d%d' % k) if k < 8 else ('a%d' % (k - 8))
            def regx(k): return ('c.d[%d]' % k) if k < 8 else ('c.a[%d]' % (k - 8))
            if tomem:
                if mode == 4:
                    regs = [15 - b for b in range(16) if mask & (1 << b)]          # a7 first ... d0 last
                    A((None, 'u32 ea = c.a[%d];' % reg))
                    for k in regs:
                        A((None, 'ea -= %d; wr%d(c, ea, (%s)%s);' % (n, n * 8, SZ_T[size], regx(k))))
                    A((None, 'c.a[%d] = ea;' % reg)); dt = '-(a%d)' % reg
                else:
                    if not s.control(mode, reg) or (mode == 7 and reg > 1): raise Bad('movem ea')
                    dst, dt = s.ea(i, mode, reg, size, '')
                    regs = [b for b in range(16) if mask & (1 << b)]
                    for j, k in enumerate(regs):
                        A((None, 'wr%d(c, %s + %d, (%s)%s);' % (n * 8, dst[1], j * n, SZ_T[size], regx(k))))
                i.cyc = 8 + len(regs) * (4 if size == 1 else 8)
                return 'movem.%s %s,%s' % (SZ_CH[size], '/'.join(name(k) for k in sorted(regs)), dt)
            regs = [b for b in range(16) if mask & (1 << b)]
            if mode == 3:
                A((None, 'u32 ea = c.a[%d];' % reg)); base = 'ea'; dt = '(a%d)+' % reg
            else:
                if not s.control(mode, reg): raise Bad('movem ea')
                dst, dt = s.ea(i, mode, reg, size, ''); base = dst[1]
            for j, k in enumerate(regs):
                v = 'rd32(c, %s + %d)' % (base, j * n) if size == 2 else '(u32)(s32)(s16)rd16(c, %s + %d)' % (base, j * n)
                A((None, '%s = %s;' % (regx(k), v)))
            if mode == 3: A((None, 'c.a[%d] = ea + %d;' % (reg, len(regs) * n)))
            i.cyc = 12 + len(regs) * (4 if size == 1 else 8)
            return 'movem.%s %s,%s' % (SZ_CH[size], dt, '/'.join(name(k) for k in regs))
        if (op & 0xF1C0) == 0x41C0:                                  # LEA
            if not s.control(mode, reg): raise Bad('lea')
            dst, dt = s.ea(i, mode, reg, 2, '')
            A((None, 'c.a[%d] = %s;' % ((op >> 9) & 7, dst[1])))
            return 'lea %s,a%d' % (dt, (op >> 9) & 7)
        if (op & 0xF1C0) == 0x4180:                                  # CHK
            if mode == 1: raise Bad('chk')
            src, st = s.ea(i, mode, reg, 1, '')
            dn = (op >> 9) & 7
            A((None, 's16 lim = (s16)%s, v = (s16)c.d[%d];' % (s.rd(i, src, 1), dn)))
            A((None, 'if (v < 0 || v > lim) { c.N = v < 0; exception(c, 6, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }' % s.p))
            i.uses = ALL; i.cyc = 10
            return 'chk %s,d%d' % (st, dn)
        raise Bad('group 4')

    def arith(s, i, op, hi, mode, reg):
        A = i.code.append
        dn = (op >> 9) & 7
        opm = (op >> 6) & 7
        base = {8: 'or', 9: 'sub', 0xB: 'cmp', 0xC: 'and', 0xD: 'add'}[hi]
        if hi in (8, 0xC) and opm in (3, 7):                         # DIVU DIVS MULU MULS
            if mode == 1: raise Bad('mul/div ea')
            src, st = s.ea(i, mode, reg, 1, '')
            signed = opm == 7
            if hi == 0xC:
                if signed: A((None, 'u32 r = (u32)((s32)(s16)%s * (s32)(s16)c.d[%d]); c.d[%d] = r;' % (s.rd(i, src, 1), dn, dn)))
                else: A((None, 'u32 r = (u32)%s * (u32)(u16)c.d[%d]; c.d[%d] = r;' % (s.rd(i, src, 1), dn, dn)))
                s.logic_flags(i, 2); i.cyc += 50
                return '%s.w %s,d%d' % ('muls' if signed else 'mulu', st, dn)
            A((None, 'if (!%s(c, &c.d[%d], %s)) { exception(c, 5, 0x%Xu); c.icount = ICOUNT; c.clock += CYCLES; return; }' % ('divs' if signed else 'divu', dn, s.rd(i, src, 1), s.p)))
            i.sets = N | Z | V | C; i.cyc += 130; i.uses = ALL
            return '%s.w %s,d%d' % ('divs' if signed else 'divu', st, dn)
        if hi in (9, 0xB, 0xD) and opm in (3, 7):                    # ADDA SUBA CMPA
            size = 1 if opm == 3 else 2
            src, st = s.ea(i, mode, reg, size, '')
            v = s.rd(i, src, size)
            if size == 1: v = '(u32)(s32)(s16)%s' % v
            if hi == 0xB:
                A((None, 'u32 s = %s, d = c.a[%d], r = d - s;' % (v, dn))); s.sub_flags(i, 2, x=False); i.cyc += 2
                return 'cmpa.%s %s,a%d' % (SZ_CH[size], st, dn)
            A((None, 'c.a[%d] %s= %s;' % (dn, '+' if hi == 0xD else '-', v))); i.cyc += 4
            return '%sa.%s %s,a%d' % (base, SZ_CH[size], st, dn)
        size = opm & 3
        t = SZ_T[size]
        if opm < 3:                                                  # <ea>,Dn
            if mode == 1 and (size == 0 or hi in (8, 0xC)): raise Bad('an source')
            src, st = s.ea(i, mode, reg, size, '')
            A((None, '%s s = %s, d = (%s)c.d[%d];' % (t, s.rd(i, src, size), t, dn)))
            if hi == 0xB:
                A((None, '%s r = d - s;' % t)); s.sub_flags(i, size, x=False)
            else:
                o = {8: '|', 9: '-', 0xC: '&', 0xD: '+'}[hi]
                A((None, '%s r = d %s s;' % (t, o))); A((None, s.wr(i, ('d', dn), size, 'r')))
                if hi == 9: s.sub_flags(i, size)
                elif hi == 0xD: s.add_flags(i, size)
                else: s.logic_flags(i, size)
            if size == 2: i.cyc += 4
            return '%s.%s %s,d%d' % (base, SZ_CH[size], st, dn)
        # Dn,<ea> and the special forms
        if hi == 0xB:
            if mode == 1:                                           # CMPM
                inc = SZ_BYTES[size]
                iy = 2 if (reg == 7 and size == 0) else inc
                ix = 2 if (dn == 7 and size == 0) else inc
                A((None, '%s s = rd%d(c, c.a[%d]); c.a[%d] += %d;' % (t, inc * 8, reg, reg, iy)))
                A((None, '%s d = rd%d(c, c.a[%d]); c.a[%d] += %d;' % (t, inc * 8, dn, dn, ix)))
                A((None, '%s r = d - s;' % t)); s.sub_flags(i, size, x=False); i.cyc += 8 if size < 2 else 16
                return 'cmpm.%s (a%d)+,(a%d)+' % (SZ_CH[size], reg, dn)
            if not s.alterable(mode, reg): raise Bad('eor ea')
            dst, dt = s.ea(i, mode, reg, size, '')
            A((None, '%s r = %s ^ (%s)c.d[%d];' % (t, s.rd(i, dst, size), t, dn))); A((None, s.wr(i, dst, size, 'r'))); s.logic_flags(i, size)
            return 'eor.%s d%d,%s' % (SZ_CH[size], dn, dt)
        if mode in (0, 1):
            if hi in (9, 0xD):                                       # ADDX / SUBX
                sub = hi == 9
                if mode == 0:
                    A((None, '%s s = (%s)c.d[%d], d = (%s)c.d[%d];' % (t, t, reg, t, dn)))
                else:
                    inc = SZ_BYTES[size]
                    iy = 2 if (reg == 7 and size == 0) else inc
                    ix = 2 if (dn == 7 and size == 0) else inc
                    A((None, 'c.a[%d] -= %d; %s s = rd%d(c, c.a[%d]);' % (reg, iy, t, inc * 8, reg)))
                    A((None, 'c.a[%d] -= %d; %s d = rd%d(c, c.a[%d]);' % (dn, ix, t, inc * 8, dn)))
                    i.cyc += 12 if size < 2 else 24
                A((None, '%s r = d %s s %s c.X;' % (t, '-' if sub else '+', '-' if sub else '+')))
                if mode == 0: A((None, s.wr(i, ('d', dn), size, 'r')))
                else: A((None, 'wr%d(c, c.a[%d], r);' % (SZ_BYTES[size] * 8, dn)))
                A((N, 'c.N = (r & %s) != 0;' % SZ_MSB[size])); A((Z, 'if (r) c.Z = 0;'))
                if sub:
                    A((V, 'c.V = (((s ^ d) & (r ^ d)) & %s) != 0;' % SZ_MSB[size]))
                    A((C | X, 'c.C = (((s & ~d) | (r & ~d) | (s & r)) & %s) != 0;' % SZ_MSB[size]))
                else:
                    A((V, 'c.V = (((s ^ r) & (d ^ r)) & %s) != 0;' % SZ_MSB[size]))
                    A((C | X, 'c.C = (((s & d) | (~r & (s | d))) & %s) != 0;' % SZ_MSB[size]))
                A((X, 'c.X = c.C;'))
                i.sets = N | V | C | X; i.uses = X | Z
                return '%sx.%s %s' % (base, SZ_CH[size], ('d%d,d%d' % (reg, dn)) if mode == 0 else ('-(a%d),-(a%d)' % (reg, dn)))
            if opm == 4:                                             # ABCD / SBCD
                fn = 'abcd' if hi == 0xC else 'sbcd'
                if mode == 0:
                    A((None, 'u8 r = %s(c, (u8)c.d[%d], (u8)c.d[%d]);' % (fn, reg, dn))); A((None, s.wr(i, ('d', dn), 0, 'r')))
                else:
                    iy = 2 if reg == 7 else 1; ix = 2 if dn == 7 else 1
                    A((None, 'c.a[%d] -= %d; u8 s = rd8(c, c.a[%d]); c.a[%d] -= %d; u8 d = rd8(c, c.a[%d]);' % (reg, iy, reg, dn, ix, dn)))
                    A((None, 'wr8(c, c.a[%d], %s(c, s, d));' % (dn, fn)))
                i.sets = N | V | C | X; i.uses = X | Z
                return '%s %s' % (fn, ('d%d,d%d' % (reg, dn)) if mode == 0 else ('-(a%d),-(a%d)' % (reg, dn)))
            if hi == 0xC:                                            # EXG
                if opm == 5 and mode == 0: a, b = 'c.d[%d]' % dn, 'c.d[%d]' % reg
                elif opm == 5 and mode == 1: a, b = 'c.a[%d]' % dn, 'c.a[%d]' % reg
                elif opm == 6 and mode == 1: a, b = 'c.d[%d]' % dn, 'c.a[%d]' % reg
                else: raise Bad('exg')
                A((None, '{ u32 t = %s; %s = %s; %s = t; }' % (a, a, b, b))); i.cyc = 6
                return 'exg %s,%s' % (a[2] + a[4], b[2] + b[4])
            raise Bad('ea')
        if not s.alterable(mode, reg, memory=True): raise Bad('ea')
        dst, dt = s.ea(i, mode, reg, size, '')
        A((None, '%s s = (%s)c.d[%d], d = %s;' % (t, t, dn, s.rd(i, dst, size))))
        o = {8: '|', 9: '-', 0xC: '&', 0xD: '+'}[hi]
        A((None, '%s r = d %s s;' % (t, o))); A((None, s.wr(i, dst, size, 'r')))
        if hi == 9: s.sub_flags(i, size)
        elif hi == 0xD: s.add_flags(i, size)
        else: s.logic_flags(i, size)
        return '%s.%s d%d,%s' % (base, SZ_CH[size], dn, dt)


def discover(D, entries, code_lo, code_hi, extra_leaders=()):
    """Follows the code from the entries. Returns (insns: addr -> Ins, leaders: set)."""
    insns = {}
    leaders = set(e for e in entries) | set(extra_leaders)
    work = list(leaders)
    seen = set()
    while work:
        pc = work.pop()
        while True:
            if pc in seen or pc < code_lo or pc >= code_hi: break
            seen.add(pc)
            try: i = D.one(pc)
            except Bad: break
            insns[pc] = i
            nxt = pc + i.size
            k = i.kind
            if k in ('cond',):
                if code_lo <= i.target < code_hi and i.target not in leaders: leaders.add(i.target); work.append(i.target)
                elif code_lo <= i.target < code_hi: work.append(i.target)
            elif k in ('jump', 'call'):
                if code_lo <= i.target < code_hi:
                    leaders.add(i.target); work.append(i.target)
                if k == 'call': leaders.add(nxt)
                else: break
            elif k == 'dyncall': leaders.add(nxt)
            elif k in ('dyn', 'ret'):
                if i.text.startswith(('trap', 'stop')): leaders.add(nxt); work.append(nxt)
                break
            elif k == 'sr': leaders.add(nxt)
            pc = nxt
    return insns, leaders


def sweep(D, insns, leaders, code_lo, code_hi):
    """Code that nothing reaches statically (tables of jumps, routines called through pointers): every gap of the
    code area that decodes is followed as well, its start is a leader. Data decoded by mistake only costs space."""
    a = code_lo; added = 0
    while a < code_hi:
        if a in insns: a += insns[a].size; continue
        try:
            if D.w(a) == 0: a += 2; continue
            D.one(a)
        except Bad:
            a += 2; continue
        ins2, lead2 = discover(D, [a], code_lo, code_hi)
        for k, v in ins2.items():
            if k not in insns: insns[k] = v
        leaders |= lead2; added += 1
        a += insns[a].size if a in insns else 2
    return added


def jump_tables(D, insns, leaders, code_lo, code_hi):
    """Computed jumps "move.w table(pc,dn.w),dm / jmp base(pc,dm.w)": the table holds 16-bit offsets from base.
    Their targets become leaders. Returns the number of new targets."""
    order = sorted(insns)
    new = []
    for n, a in enumerate(order):
        i = insns[a]
        if not (i.text.startswith('jmp') and i.pcidx is not None) or n == 0: continue
        p = insns[order[n - 1]]
        if not (p.text.startswith('move.w') and p.pcidx is not None and p.addr + p.size == a): continue
        t = p.pcidx; base = i.pcidx
        end = base if t < base else t + 512
        while t < end and t + 2 <= code_hi:
            off = D.sw(t); tgt = base + off
            if tgt & 1 or not (code_lo <= tgt < code_hi): break
            if tgt not in leaders: new.append(tgt)
            leaders.add(tgt); t += 2
    for tgt in new:
        ins2, lead2 = discover(D, [tgt], code_lo, code_hi)
        for k, v in ins2.items():
            if k not in insns: insns[k] = v
        leaders |= lead2
    return len(new)


def build_blocks(D, insns, leaders, max_block):
    """Blocks: list of (leader, [Ins...], end) where end = ('fall', addr) or None (the last instruction transfers)."""
    blocks = []
    extra = set()
    todo = sorted(l for l in leaders if l in insns)
    done = set()
    while todo:
        new = []
        for l in todo:
            if l in done: continue
            done.add(l)
            pc = l; body = []
            while True:
                i = insns.get(pc)
                if i is None: blocks.append((l, body, ('bad', pc))); break
                body.append(i)
                nxt = pc + i.size
                if i.kind in ('jump', 'call', 'dyn', 'dyncall', 'ret'): blocks.append((l, body, None)); break
                if i.kind == 'sr' or nxt in leaders or nxt in extra or len(body) >= max_block:
                    if nxt not in leaders and nxt not in extra: extra.add(nxt); new.append(nxt)
                    blocks.append((l, body, ('fall', nxt))); break
                pc = nxt
        todo = new
    blocks.sort(key=lambda b: b[0])
    return blocks, extra


C_ARROW = re.compile(r'(?<![A-Za-z0-9_])c\.')     # the context is a pointer: c.x -> c->x


def emit_block(b):
    leader, body, end = b
    need = ALL                                   # at the end of the block every flag may be read
    needs = [0] * len(body)                      # flags read after each instruction
    for k in range(len(body) - 1, -1, -1):
        i = body[k]
        needs[k] = need
        need = ALL if i.kind == 'cond' else (need & ~i.sets) | i.uses
    out = ['static void B_%06X(Ctx* c) {' % leader]
    cyc = 0
    for k, i in enumerate(body):
        cyc += i.cyc
        out.append('    // %06X  %s' % (i.addr, i.text))
        lines = [t for (fm, t) in i.code if fm is None or (fm & needs[k])]
        txt = ' '.join(lines).replace('ICOUNT', str(k + 1)).replace('CYCLES', str(cyc))
        if i.kind == 'cond':
            out.append('    { %s if (taken) { c.pc = 0x%Xu; c.icount = %d; c.clock += %d; return; } }' % (txt, i.target, k + 1, cyc + 2))
        elif i.kind in ('jump', 'call'):
            out.append('    { %s c.pc = 0x%Xu; }' % (txt, i.target))
        elif txt:
            out.append('    { %s }' % txt)
    if end is not None:
        if end[0] == 'fall': out.append('    c.pc = 0x%Xu;' % end[1])
        else: out.append('    c.pc = 0x%Xu; c.fault(c, "instruction not recompiled", 0x%Xu);' % (end[1], end[1]))
    out.append('    c.icount = %d; c.clock += %d;' % (len(body), cyc))
    out.append('}')
    return C_ARROW.sub('c->', '\n'.join(out))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--image', required=True); ap.add_argument('--base', required=True)
    ap.add_argument('--out', required=True); ap.add_argument('--code-end')
    ap.add_argument('--seeds', action='append', default=[]); ap.add_argument('--relocs')
    ap.add_argument('--entry', action='append', default=[])
    ap.add_argument('--max-block', type=int, default=12); ap.add_argument('--files', type=int, default=8)
    ap.add_argument('--name', default='prog')
    ap.add_argument('--all-entries', action='store_true', help='every instruction can be entered (no seeds needed)')
    a = ap.parse_args()
    image = open(a.image, 'rb').read()
    base = int(a.base, 0)
    code_hi = int(a.code_end, 0) if a.code_end else base + len(image)
    D = Decoder(image, base)
    entries = [int(e, 0) for e in a.entry] or [base]
    seeds = set()
    for f in a.seeds:
        for line in open(f):
            line = line.split('#')[0].strip()
            if line: seeds.add(int(line, 16))
    nrel = 0
    if a.relocs:
        for line in open(a.relocs):
            line = line.strip()
            if not line: continue
            off = int(line, 16)
            t = struct.unpack_from('>I', image, off)[0]
            if base <= t < code_hi and not (t & 1): seeds.add(t); nrel += 1
    seeds = set(x for x in seeds if base <= x < code_hi and not (x & 1))
    insns, leaders = discover(D, entries, base, code_hi, seeds)
    nstatic = len(insns)
    njt = jump_tables(D, insns, leaders, base, code_hi)
    nsweep = sweep(D, insns, leaders, base, code_hi)
    njt += jump_tables(D, insns, leaders, base, code_hi)
    if a.all_entries: leaders |= set(insns)
    blocks, extra = build_blocks(D, insns, leaders, a.max_block)
    os.makedirs(a.out, exist_ok=True)
    nfiles = max(1, a.files)
    per = (len(blocks) + nfiles - 1) // nfiles
    head = ('/* Generated by the Skidmarks recompiler from the player\'s own copy of the program. Do not edit, do not distribute. */\n'
            '#include "amiga/recomp_rt.h"\n')
    for n in range(nfiles):
        part = blocks[n * per:(n + 1) * per]
        with open(os.path.join(a.out, '%s_%d.c' % (a.name, n)), 'w', newline='\n') as o:
            o.write(head)
            for b in part: o.write(emit_block(b) + '\n')
            o.write('const BlockEntry k_%s_blocks_%d[] = {\n' % (a.name, n))
            for b in part: o.write('    {0x%Xu, B_%06X},\n' % (b[0], b[0]))
            o.write('    {0, 0}};\n')
    with open(os.path.join(a.out, '%s_table.c' % a.name), 'w', newline='\n') as o:
        o.write(head)
        for n in range(nfiles): o.write('extern const BlockEntry k_%s_blocks_%d[];\n' % (a.name, n))
        o.write('static const BlockEntry* const k_parts[] = {%s};\n' % ', '.join('k_%s_blocks_%d' % (a.name, n) for n in range(nfiles)))
        o.write('static const Program k_program = {RC_ABI, k_parts, %d, 0x%Xu, 0x%Xu};\n' % (nfiles, base, code_hi))
        o.write('#if defined(_WIN32) && defined(_MSC_VER)\n__declspec(dllexport)\n#elif defined(_WIN32)\n__attribute__((dllexport))\n#endif\nconst Program* rc_get_program(void) { return &k_program; }\n')
    with open(os.path.join(a.out, '%s_map.txt' % a.name), 'w', newline='\n') as o:
        for b in blocks:
            o.write('%06X %d %s\n' % (b[0], len(b[1]), 'BAD' if b[2] and b[2][0] == 'bad' else ''))
    ncode = sum(i.size for i in insns.values())
    nbad = sum(1 for b in blocks if b[2] and b[2][0] == 'bad')
    print('instructions %d (%d before the sweep, %d gaps followed, %d jump table targets), %d bytes, %.1f%% of the code area, leaders %d (+%d splits), blocks %d (%d end at undecodable code), seeds %d (%d from relocations)'
          % (len(insns), nstatic, nsweep, njt, ncode, 100.0 * ncode / (code_hi - base), len(leaders), len(extra), len(blocks), nbad, len(seeds), nrel))


if __name__ == '__main__':
    main()
