/*****************************************************************************/
/*                                                                           */
/*                                 cpu65816.c                                */
/*                                                                           */
/*                 The W65C816S, an instruction set simulator                */
/*                                                                           */
/*                                                                           */
/*                                                                           */
/* (C) 2026, Krzysztof Heim                                                  */
/*                                                                           */
/* This software is provided 'as-is', without any expressed or implied       */
/* warranty.  In no event will the authors be held liable for any damages    */
/* arising from the use of this software.                                    */
/*                                                                           */
/* Permission is granted to anyone to use this software for any purpose,     */
/* including commercial applications, and to alter it and redistribute it    */
/* freely, subject to the following restrictions:                            */
/*                                                                           */
/* 1. The origin of this software must not be misrepresented; you must not   */
/*    claim that you wrote the original software. If you use this software   */
/*    in a product, an acknowledgment in the product documentation would be  */
/*    appreciated but is not required.                                       */
/* 2. Altered source versions must be plainly marked as such, and must not   */
/*    be misrepresented as being the original software.                      */
/* 3. This notice may not be removed or altered from any source              */
/*    distribution.                                                          */
/*                                                                           */
/*****************************************************************************/



/* All opcodes in emulation and native mode, 16 MB of memory, the cycles of the
** data sheet. Not simulated: the abort and NMI pins, the bus.
**
** The macros use statement expressions of gcc and clang.
*/



/* sim816 */
#include "cpu65816.h"



/*****************************************************************************/
/*                                   Data                                    */
/*****************************************************************************/



/* Base cycles: 8-bit A, X, Y, emulation mode, the direct page at a multiple of 256, branches not taken. The rest in the code. */
static const uint8_t base_cycles[256] = {
    /*        0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F */
    /* 0 */   7, 6, 7, 4, 5, 3, 5, 6, 3, 2, 2, 4, 6, 4, 6, 5,
    /* 1 */   2, 5, 5, 7, 5, 4, 6, 6, 2, 4, 2, 2, 6, 4, 7, 5,
    /* 2 */   6, 6, 8, 4, 3, 3, 5, 6, 4, 2, 2, 5, 4, 4, 6, 5,
    /* 3 */   2, 5, 5, 7, 4, 4, 6, 6, 2, 4, 2, 2, 4, 4, 7, 5,
    /* 4 */   6, 6, 2, 4, 0, 3, 5, 6, 3, 2, 2, 3, 3, 4, 6, 5,
    /* 5 */   2, 5, 5, 7, 0, 4, 6, 6, 2, 4, 3, 2, 4, 4, 7, 5,
    /* 6 */   6, 6, 6, 4, 3, 3, 5, 6, 4, 2, 2, 6, 5, 4, 6, 5,
    /* 7 */   2, 5, 5, 7, 4, 4, 6, 6, 2, 4, 4, 2, 6, 4, 7, 5,
    /* 8 */   2, 6, 4, 4, 3, 3, 3, 6, 2, 2, 2, 3, 4, 4, 4, 5,
    /* 9 */   2, 6, 5, 7, 4, 4, 4, 6, 2, 5, 2, 2, 4, 5, 5, 5,
    /* A */   2, 6, 2, 4, 3, 3, 3, 6, 2, 2, 2, 4, 4, 4, 4, 5,
    /* B */   2, 5, 5, 7, 4, 4, 4, 6, 2, 4, 2, 2, 4, 4, 4, 5,
    /* C */   2, 6, 3, 4, 3, 3, 5, 6, 2, 2, 2, 3, 4, 4, 6, 5,
    /* D */   2, 5, 5, 7, 6, 4, 6, 6, 2, 4, 3, 3, 6, 4, 7, 5,
    /* E */   2, 6, 3, 4, 3, 3, 5, 6, 2, 2, 2, 3, 4, 4, 6, 5,
    /* F */   2, 5, 5, 7, 5, 4, 6, 6, 2, 4, 4, 2, 8, 4, 7, 5,
};

/* The CPU between two calls. While an instruction is run it is in local variables */
static struct {
    uint16_t pc, a, x, y, sp, d;
    uint8_t pbr, dbr, e;
    uint8_t p;
    uint8_t wai, stp;
} s = { 0, 0, 0, 0, 0x1FD, 0, 0, 0, 1, 0x34, 0, 0 };

uint8_t Mem[1 << 24];
unsigned char IRQRequest = 0;



/*****************************************************************************/
/*                                   Code                                    */
/*****************************************************************************/



void CPU816Reset (void)
/* As the RESB pin, but the PC is not set: Emulation mode, D = 0, I = 1 */
{
    s.e = 1;
    s.p = (uint8_t)((s.p | 0x34) & ~0x08);
    s.d = 0;
    s.pbr = s.dbr = 0;
    s.x &= 0xFF;
    s.y &= 0xFF;
    s.sp = (uint16_t)(0x100 | ((s.sp - 3) & 0xFF));
    s.wai = s.stp = 0;
}



unsigned CPU816PC (void)
/* Return the program counter */
{
    return s.pc;
}



void CPU816GetRegs (CPU816Regs* R)
/* Get the registers */
{
    R->PC = s.pc;
    R->A  = s.a;
    R->X  = s.x;
    R->Y  = s.y;
    R->SP = s.sp;
    R->D  = s.d;
    R->P  = s.p;
    R->PB = s.pbr;
    R->DB = s.dbr;
    R->E  = s.e;
}



void CPU816SetRegs (const CPU816Regs* R)
/* Set the registers */
{
    s.pc  = R->PC;
    s.a   = R->A;
    s.x   = R->X;
    s.y   = R->Y;
    s.sp  = R->SP;
    s.d   = R->D;
    s.p   = R->P;
    s.pbr = R->PB;
    s.dbr = R->DB;
    s.e   = R->E;
}



/* ---- Memory. An address has 24 bits, a carry out of them is dropped */
#define AMASK 0xFFFFFFu

static unsigned Read16 (uint32_t lo, uint32_t hi)
{
    return Mem[lo] | Mem[hi] << 8;
}

static void Write16 (uint32_t lo, uint32_t hi, unsigned v)
{
    Mem[lo] = (uint8_t)v;
    Mem[hi] = (uint8_t)(v >> 8);
}

#define RD(ea)      (Mem[(ea) & AMASK])
#define WR(ea, v)   (Mem[(ea) & AMASK] = (uint8_t)(v))
#define RD16(ea)    ({ uint32_t p_ = (ea) & AMASK; Read16(p_, (p_ + 1) & AMASK); })
#define WR16(ea, v) do { uint32_t p_ = (ea) & AMASK; Write16(p_, (p_ + 1) & AMASK, v); } while (0)

/* The direct page and the stack: always in bank 0 */
#define RDD(ea)     (Mem[(uint16_t)(ea)])
#define WRD(ea, v)  (Mem[(uint16_t)(ea)] = (uint8_t)(v))
#define RDD16(ea)   ({ uint16_t p_ = (uint16_t)(ea); Read16(p_, (uint16_t)(p_ + 1)); })
#define WRD16(ea, v) do { uint16_t p_ = (uint16_t)(ea); Write16(p_, (uint16_t)(p_ + 1), v); } while (0)

/* The PC stays in its bank */
#define FETCH()     (code[pc++])
#define FETCH16()   ({ unsigned lo_ = FETCH(); lo_ | FETCH() << 8; })
#define FETCH24()   ({ unsigned lo_ = FETCH16(); lo_ | (unsigned)FETCH() << 16; })

/* In emulation mode the stack is page 1; the 65816's own opcodes leave it for a moment (PUSHN, PULLN, then SP_BACK) */
#define PUSHN(v)    do { WRD(sp, v); sp--; } while (0)
#define PULLN()     (sp++, RDD(sp))
#define SP_BACK()   do { if (e) sp = (uint16_t)(0x100 | (sp & 0xFF)); } while (0)
#define PUSH(v)     do { WRD(sp, v); sp--; if (e) { sp = (uint16_t)(0x100 | (sp & 0xFF)); } } while (0)
#define PULL()      ({ sp++; SP_BACK(); RDD(sp); })
/* ---- Effective addresses
** dl: 1 when the direct page is not at a multiple of 256 (a cycle more). zm: 0xFF when addresses in it wrap at 256 (emulation
** mode, dl 0), else 0xFFFF.
*/
#define EA_D()      (cyc += dl, (uint16_t)(d + FETCH()))
#define EA_DX()     (cyc += dl, (uint16_t)(d + ((FETCH() + x) & zm)))
#define EA_DY()     (cyc += dl, (uint16_t)(d + ((FETCH() + y) & zm)))
#define PTR(ea)     ({ uint32_t q_ = (ea); RDD(q_) | RDD((q_ & ~zm) | ((q_ + 1) & zm)) << 8; })
#define PTR24(ea)   ({ uint16_t q_ = (uint16_t)(ea); unsigned v_ = RDD16(q_); q_ = (uint16_t)(q_ + 2); v_ | (unsigned)RDD(q_) << 16; })
#define CROSS(b, i) ({ uint32_t b_ = (b), t_ = b_ + (i); if (xw | (((b_ ^ t_) >> 8) & 1)) cyc++; t_; })
#define ALWAYS(b, i) ((b) + (i))
#define EA_ABS()    (db | FETCH16())
#define EA_ABX()    ALWAYS(EA_ABS(), x)
#define EA_ABY()    ALWAYS(EA_ABS(), y)
#define EA_ABX_P()  CROSS(EA_ABS(), x)
#define EA_ABY_P()  CROSS(EA_ABS(), y)
#define EA_IZX()    (db | PTR(EA_DX()))
#define EA_IZ()     (db | PTR(EA_D()))
#define EA_IZY()    ALWAYS(EA_IZ(), y)
#define EA_IZY_P()  CROSS(EA_IZ(), y)
#define EA_IL()     PTR24(EA_D())
#define EA_ILY()    (EA_IL() + y)
#define EA_LONG()   FETCH24()
#define EA_LONGX()  (EA_LONG() + x)
#define EA_SR()     ((uint16_t)(sp + FETCH()))
#define EA_SRY()    ((db | RDD16(EA_SR())) + y)

/* Index registers: their width is looked at when they change (xw: 1 = 16 bits); an 8-bit one has 0 in the high byte */
#define XMASK       (xw ? 0xFFFFu : 0xFFu)
#define NZX(v)      do { fz = (uint16_t)(v); fn = (uint8_t)(xw ? fz >> 8 : fz); } while (0)
#define IMMX()      (xw ? (cyc++, FETCH16()) : FETCH())
#define X16(ea)     (cyc++, Read16((ea) & AMASK, ((ea) + 1) & AMASK))
#define X16D(ea)    (cyc++, Read16(ea, (uint16_t)((ea) + 1)))
#define LDX_(r, ea) do { uint32_t g_ = (ea); r = (uint16_t)(xw ? X16(g_) : RD(g_)); NZX(r); } while (0)
#define LDXD(r, ea) do { uint32_t g_ = (ea); r = (uint16_t)(xw ? X16D(g_) : RDD(g_)); NZX(r); } while (0)
#define STX_(r, ea) do { uint32_t g_ = (ea); if (xw) { Write16(g_ & AMASK, (g_ + 1) & AMASK, r); cyc++; } else WR(g_, r); } while (0)
#define STXD(r, ea) do { uint32_t g_ = (ea); if (xw) { Write16(g_, (uint16_t)(g_ + 1), r); cyc++; } else WRD(g_, r); } while (0)
#define CPX_(r, v)  do { unsigned m_ = (v), r_ = r; fc = r_ >= m_; r_ -= m_; NZX(r_ & XMASK); } while (0)

#define BRANCH(cond) do { int8_t o_ = (int8_t)FETCH(); if (cond) { uint16_t t_ = (uint16_t)(pc + o_); \
                          cyc += 1 + (e & (((pc ^ t_) >> 8) != 0)); pc = t_; } } while (0)

#define GET_P()     ((uint8_t)((fn & 0x80) | fv << 6 | (m ? 0 : 0x20) | (xw ? 0 : 0x10) | fd << 3 | fi << 2 | (fz == 0) << 1 | fc))
#define SET_P(v)    do { uint8_t p_ = (uint8_t)(v); fn = p_; fv = (p_ >> 6) & 1; fd = (p_ >> 3) & 1; fi = (p_ >> 2) & 1; fz = !(p_ & 2); fc = p_ & 1; \
                         m = e || (p_ & 0x20) ? 0 : 0x100; xw = !(e || (p_ & 0x10)); if (!xw) { x &= 0xFF; y &= 0xFF; } } while (0)
#define SET_D(v)    do { d = (uint16_t)(v); dl = (d & 0xFF) != 0; zm = e && !dl ? 0xFF : 0xFFFF; } while (0)
#define SET_PB(v)   do { pb = (uint8_t)(v); code = Mem + ((pb << 16) & AMASK); } while (0)

/* Decimal mode: digit by digit. SBC adds the complement. */
static unsigned Decimal (unsigned a, unsigned v, uint32_t *fc, uint32_t *fv, int bits, int sub) {
    unsigned c = *fc, r = 0;
    unsigned top = 1u << (bits - 1);
    if (sub) v ^= (top << 1) - 1;
    for (int i = 0; i < bits; i += 4) {
        unsigned t = (a >> i & 15) + (v >> i & 15) + c;
        if (i == bits - 4) *fv = (~(a ^ v) & (a ^ (t << i)) & top) != 0;     /* V: before the last digit's correction */
        if (sub) { c = t > 15; if (!c) t -= 6; }
        else { if (t > 9) t += 6; c = t > 15; }
        r |= (t & 15) << i;
    }
    *fc = c;
    return r;
}
#define adc8(a, v, c, o)  Decimal (a, v, c, o, 8, 0)
#define sbc8(a, v, c, o)  Decimal (a, v, c, o, 8, 1)
#define adc16(a, v, c, o) Decimal (a, v, c, o, 16, 0)
#define sbc16(a, v, c, o) Decimal (a, v, c, o, 16, 1)

unsigned CPU816Step (void)
/* Run one instruction, or enter an interrupt. Return the cycles, or 0 if the
** CPU was stopped by STP, or waits for an interrupt after WAI.
*/
{
    uint16_t pc = s.pc, a = s.a, x = s.x, y = s.y, sp = s.sp, d;
    uint32_t pb, db = (uint32_t)s.dbr << 16;    /* the banks: PBR, DBR << 16 */
    uint32_t fn, fz, fc, fv, fd, fi;            /* N: bit 7 of fn; Z: fz == 0; the others 0 or 1 */
    uint32_t e = s.e, m, xw, dl, zm;            /* m: 0x100 = A of 16 bits */
    const uint8_t* code;
    unsigned cyc = 0;

    if (s.stp || (s.wai && !IRQRequest)) {
        return 0;
    }
    s.wai = 0;

    SP_BACK();
    SET_P(s.p);
    SET_D(s.d);
    SET_PB(s.pbr);

    if (IRQRequest && !fi) {
        IRQRequest = 0;
        if (!e) { PUSH(pb); cyc++; }
        PUSH(pc >> 8);
        PUSH(pc);
        PUSH(e ? GET_P() & ~0x10 : GET_P());        /* B = 0 */
        fi = 1;
        fd = 0;
        SET_PB(0);
        pc = (uint16_t)RDD16(e ? 0xFFFE : 0xFFEE);
        cyc += 7;
    } else {
        uint32_t op = FETCH(), ea;
        cyc += base_cycles[op];

        switch (op | m) {
#define M16 0
#include "cpu65816_m.h"
#define M16 1
#include "cpu65816_m.h"
#define OP(n)       case n: case 0x100 | (n)
        /* ---- X and Y */
        OP(0xA2): x = (uint16_t)IMMX(); NZX(x); break;
        OP(0xA6): LDXD(x, EA_D()); break;
        OP(0xB6): LDXD(x, EA_DY()); break;
        OP(0xAE): LDX_(x, EA_ABS()); break;
        OP(0xBE): LDX_(x, EA_ABY_P()); break;
        OP(0xA0): y = (uint16_t)IMMX(); NZX(y); break;
        OP(0xA4): LDXD(y, EA_D()); break;
        OP(0xB4): LDXD(y, EA_DX()); break;
        OP(0xAC): LDX_(y, EA_ABS()); break;
        OP(0xBC): LDX_(y, EA_ABX_P()); break;
        OP(0x86): STXD(x, EA_D()); break;
        OP(0x96): STXD(x, EA_DY()); break;
        OP(0x8E): STX_(x, EA_ABS()); break;
        OP(0x84): STXD(y, EA_D()); break;
        OP(0x94): STXD(y, EA_DX()); break;
        OP(0x8C): STX_(y, EA_ABS()); break;
        OP(0xE0): CPX_(x, IMMX()); break;
        OP(0xE4): { uint32_t g = EA_D(); CPX_(x, xw ? X16D(g) : RDD(g)); break; }
        OP(0xEC): { uint32_t g = EA_ABS(); CPX_(x, xw ? X16(g) : RD(g)); break; }
        OP(0xC0): CPX_(y, IMMX()); break;
        OP(0xC4): { uint32_t g = EA_D(); CPX_(y, xw ? X16D(g) : RDD(g)); break; }
        OP(0xCC): { uint32_t g = EA_ABS(); CPX_(y, xw ? X16(g) : RD(g)); break; }
        OP(0xE8): x = (uint16_t)((x + 1) & XMASK); NZX(x); break;
        OP(0xCA): x = (uint16_t)((x - 1) & XMASK); NZX(x); break;
        OP(0xC8): y = (uint16_t)((y + 1) & XMASK); NZX(y); break;
        OP(0x88): y = (uint16_t)((y - 1) & XMASK); NZX(y); break;
        OP(0xAA): x = (uint16_t)(a & XMASK); NZX(x); break;      /* TAX */
        OP(0xA8): y = (uint16_t)(a & XMASK); NZX(y); break;      /* TAY */
        OP(0x9B): y = x; NZX(y); break;                          /* TXY */
        OP(0xBB): x = y; NZX(x); break;                          /* TYX */
        OP(0xBA): x = (uint16_t)(sp & XMASK); NZX(x); break;     /* TSX */
        OP(0x9A): sp = x; SP_BACK(); break;                      /* TXS */
        OP(0xDA): if (xw) { PUSH(x >> 8); cyc++; } PUSH(x); break;
        OP(0x5A): if (xw) { PUSH(y >> 8); cyc++; } PUSH(y); break;
        OP(0xFA): x = (uint16_t)PULL(); if (xw) { x = (uint16_t)(x | PULL() << 8); cyc++; } NZX(x); break;
        OP(0x7A): y = (uint16_t)PULL(); if (xw) { y = (uint16_t)(y | PULL() << 8); cyc++; } NZX(y); break;

        /* ---- 16 bits always: the direct page register, the stack pointer, B */
#define NZ16(v)     do { fz = (uint16_t)(v); fn = fz >> 8; } while (0)
        OP(0x1B): sp = a; SP_BACK(); break;                      /* TCS */
        OP(0x3B): a = sp; NZ16(a); break;                        /* TSC */
        OP(0x5B): SET_D(a); NZ16(a); break;                      /* TCD */
        OP(0x7B): a = d; NZ16(a); break;                         /* TDC */
        OP(0xEB): a = (uint16_t)(a >> 8 | a << 8); fz = fn = a & 0xFF; break;     /* XBA */
        OP(0x0B): PUSHN(d >> 8); PUSHN(d); SP_BACK(); break;     /* PHD */
        OP(0x2B): { unsigned v = PULLN(); v |= PULLN() << 8; SP_BACK(); SET_D(v); NZ16(v); break; }        /* PLD */
        OP(0x8B): PUSH(db >> 16); break;                         /* PHB */
        OP(0xAB): { unsigned v = PULLN(); SP_BACK(); db = v << 16; fz = fn = v; break; }                   /* PLB */
        OP(0x4B): PUSH(pb); break;                               /* PHK */
        OP(0xF4): { unsigned v = FETCH16(); PUSHN(v >> 8); PUSHN(v); SP_BACK(); break; }                   /* PEA */
        OP(0xD4): { unsigned v = RDD16(EA_D()); PUSHN(v >> 8); PUSHN(v); SP_BACK(); break; }               /* PEI */
        OP(0x62): { unsigned v = FETCH16(); v += pc; PUSHN(v >> 8); PUSHN(v); SP_BACK(); break; }          /* PER */

        /* ---- a block from bank to bank, a byte a turn */
        OP(0x54):                                                /* MVN */
        OP(0x44): {                                              /* MVP */
            uint32_t to = (uint32_t)FETCH() << 16, from = (uint32_t)FETCH() << 16;
            int step = op == 0x54 ? 1 : -1;
            db = to;
            WR(to | y, RD(from | x));
            x = (uint16_t)((x + step) & XMASK);
            y = (uint16_t)((y + step) & XMASK);
            cyc += 7;
            if (a-- != 0) pc = (uint16_t)(pc - 3);               /* more to do: the same instruction again */
            break;
        }

        /* ---- flags and modes */
        OP(0x08): PUSH(GET_P()); break;                          /* PHP (emulation mode: B = 1) */
        OP(0x28): { unsigned v = PULL(); SET_P(v); break; }                              /* PLP */
        OP(0xC2): { unsigned v = GET_P() & ~FETCH(); SET_P(v); break; }                  /* REP */
        OP(0xE2): { unsigned v = GET_P() | FETCH(); SET_P(v); break; }                                     /* SEP */
        OP(0xFB): {                                              /* XCE */
            uint32_t was = e;
            e = fc;
            fc = was;
            if (e) {
                unsigned v = GET_P();
                SET_P(v);
                SP_BACK();
            }
            SET_D(d);
            break;
        }
        OP(0x18): fc = 0; break;
        OP(0x38): fc = 1; break;
        OP(0x58): fi = 0; break;
        OP(0x78): fi = 1; break;
        OP(0xB8): fv = 0; break;
        OP(0xD8): fd = 0; break;
        OP(0xF8): fd = 1; break;

        /* ---- branches and jumps */
        OP(0x10): BRANCH(!(fn & 0x80)); break;
        OP(0x30): BRANCH(fn & 0x80); break;
        OP(0x50): BRANCH(!fv); break;
        OP(0x70): BRANCH(fv); break;
        OP(0x90): BRANCH(!fc); break;
        OP(0xB0): BRANCH(fc); break;
        OP(0xD0): BRANCH(fz); break;
        OP(0xF0): BRANCH(!fz); break;
        OP(0x80): BRANCH(1); break;
        OP(0x82): { unsigned v = FETCH16(); pc = (uint16_t)(pc + v); break; }                              /* BRL */
        OP(0x4C): pc = (uint16_t)FETCH16(); break;
        OP(0x5C): { uint32_t t = FETCH24(); pc = (uint16_t)t; SET_PB(t >> 16); break; }                    /* JML */
        OP(0x6C): { uint32_t t = FETCH16(); pc = (uint16_t)RDD16(t); break; }
        OP(0xDC): { uint32_t t = FETCH16(); t = PTR24(t); pc = (uint16_t)t; SET_PB(t >> 16); break; }      /* JML [a] */
        OP(0x7C): {
            uint32_t t = (uint16_t)(FETCH16() + x), b = pb << 16, u = (uint16_t)(t + 1);
            pc = (uint16_t)(RD(b | t) | RD(b | u) << 8);
            break;
        }
        OP(0x20): { unsigned t = FETCH16(), r = (uint16_t)(pc - 1); PUSH(r >> 8); PUSH(r); pc = (uint16_t)t; break; }
        OP(0xFC): {                                              /* JSR (a,X) */
            unsigned lo = FETCH();
            PUSHN(pc >> 8);
            PUSHN(pc);
            uint32_t t = (uint16_t)((lo | FETCH() << 8) + x), b = pb << 16, u = (uint16_t)(t + 1);
            pc = (uint16_t)(RD(b | t) | RD(b | u) << 8);
            SP_BACK();
            break;
        }
        OP(0x22): {                                              /* JSL */
            unsigned t = FETCH16();
            PUSHN(pb);
            uint32_t b = FETCH();
            unsigned r = (uint16_t)(pc - 1);
            PUSHN(r >> 8);
            PUSHN(r);
            SP_BACK();
            pc = (uint16_t)t;
            SET_PB(b);
            break;
        }
        OP(0x60): { unsigned v = PULL(); v |= PULL() << 8; pc = (uint16_t)(v + 1); break; }
        OP(0x6B): {                                              /* RTL */
            unsigned v = PULLN();
            v |= PULLN() << 8;
            uint32_t b = PULLN();
            SP_BACK();
            pc = (uint16_t)(v + 1);
            SET_PB(b);
            break;
        }
        OP(0x40): {                                              /* RTI */
            unsigned v = PULL();
            SET_P(v);
            v = PULL();
            pc = (uint16_t)(v | PULL() << 8);
            if (!e) { v = PULL(); SET_PB(v); cyc++; }

            break;
        }
        OP(0x00):                                                /* BRK */
        OP(0x02):                                                /* COP */
            pc++;
            if (!e) { PUSH(pb); cyc++; }
            PUSH(pc >> 8);
            PUSH(pc);
            PUSH(GET_P());
            fi = 1;
            fd = 0;
            SET_PB(0);
            pc = (uint16_t)RDD16(e ? (op ? 0xFFF4 : 0xFFFE) : (op ? 0xFFE4 : 0xFFE6));
            break;

        /* ---- special */
        OP(0xCB): s.wai = 1; break;           /* WAI */
        OP(0xDB):                                                /* STP */
            s.stp = 1;
            break;
        OP(0xEA): break;                                         /* NOP */
        OP(0x42): pc++; break;                                   /* WDM: a NOP of 2 bytes */
        }
    }

    s.pc = pc;
    s.a = a; s.x = x; s.y = y; s.sp = sp; s.d = d;
    s.pbr = (uint8_t)pb; s.dbr = (uint8_t)(db >> 16);
    s.e = (uint8_t)e;
    s.p = GET_P();
    return cyc;
}
