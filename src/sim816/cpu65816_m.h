/*****************************************************************************/
/*                                                                           */
/*                                cpu65816_m.h                               */
/*                                                                           */
/*          The opcodes that work with the width of the accumulator          */
/*    Included twice by cpu65816.c: M16 = 0 (8 bits) and M16 = 1 (16 bits)   */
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



#if M16
#define OP(n)       (0x100 | (n))
#define L(name)     name##16
#define A_          (a)
#define SET_A(v)    (a = (uint16_t)(v))
#define LD(ea)      RD16(ea)
#define LDD(ea)     RDD16(ea)
#define ST(ea, v)   do { WR16(ea, v); cyc++; } while (0)
#define STD(ea, v)  do { WRD16(ea, v); cyc++; } while (0)
#define IMM()       (cyc++, FETCH16())
#define NZ_(v)      do { fz = (uint16_t)(v); fn = (uint8_t)(fz >> 8); } while (0)
#define TOP         15
#define MASK        0xFFFFu
#define WIDE        1
#define ADC_        adc16
#define SBC_        sbc16
#else
#define OP(n)       (n)
#define L(name)     name##8
#define A_          ((uint8_t)a)
#define SET_A(v)    (a = (uint16_t)((a & 0xFF00) | (uint8_t)(v)))
#define LD(ea)      RD(ea)
#define LDD(ea)     RDD(ea)
#define ST(ea, v)   WR(ea, v)
#define STD(ea, v)  WRD(ea, v)
#define IMM()       FETCH()
#define NZ_(v)      (fn = (uint8_t)(v), fz = fn)
#define TOP         7
#define MASK        0xFFu
#define WIDE        0
#define ADC_        adc8
#define SBC_        sbc8
#endif

/* The places of an operand, base = the opcode of (d,X). The frequent ones have code of their own for every operation; the rest
** (COLUMN) share one: the address first, then the operation (mem, memd at the end).
*/
#if M16
#define EACH_READ(base, DO) \
        case OP(base + 0x08): DO(IMM()); break; \
        case OP(base + 0x04): DO(LDD(EA_D())); cyc++; break;
#else
#define EACH_READ(base, DO) \
        case OP(base + 0x08): DO(IMM()); break; \
        case OP(base + 0x04): DO(LDD(EA_D())); break; \
        case OP(base + 0x14): DO(LDD(EA_DX())); break; \
        case OP(base + 0x0C): DO(LD(EA_ABS())); break; \
        case OP(base + 0x1C): DO(LD(EA_ABX_P())); break; \
        case OP(base + 0x18): DO(LD(EA_ABY_P())); break; \
        case OP(base + 0x10): DO(LD(EA_IZY_P())); break;
#endif
#define COLUMN(n)   case OP(n): case OP(0x20 + n): case OP(0x40 + n): case OP(0x60 + n): case OP(0x80 + n): case OP(0xA0 + n): \
                    case OP(0xC0 + n): case OP(0xE0 + n)
#define STORES      (op >> 5 == 4)

#define DO_ORA(v)   do { unsigned r_ = A_ | (v); SET_A(r_); NZ_(r_); } while (0)
#define DO_AND(v)   do { unsigned r_ = A_ & (v); SET_A(r_); NZ_(r_); } while (0)
#define DO_EOR(v)   do { unsigned r_ = A_ ^ (v); SET_A(r_); NZ_(r_); } while (0)
#define DO_LDA(v)   do { unsigned r_ = (v); SET_A(r_); NZ_(r_); } while (0)
#define DO_CMP(v)   do { unsigned m_ = (v), a_ = A_; fc = a_ >= m_; a_ -= m_; NZ_(a_); } while (0)
#define DO_ADC(v)   do { unsigned m_ = (v), a_ = A_, r_; \
                         if (fd) r_ = ADC_(a_, m_, &fc, &fv); \
                         else { r_ = a_ + m_ + fc; fv = ((~(a_ ^ m_) & (a_ ^ r_)) >> TOP) & 1; fc = r_ > MASK; } \
                         SET_A(r_); NZ_(r_); } while (0)
#define DO_SBC(v)   do { unsigned m_ = (v), a_ = A_, r_; \
                         if (fd) r_ = SBC_(a_, m_, &fc, &fv); \
                         else { r_ = a_ - m_ - (fc ^ 1); fv = (((a_ ^ m_) & (a_ ^ r_)) >> TOP) & 1; fc = r_ <= MASK; } \
                         SET_A(r_); NZ_(r_); } while (0)
#define DO_BIT(v)   do { unsigned m_ = (v); fn = (uint8_t)(m_ >> (TOP - 7)); fv = (m_ >> (TOP - 1)) & 1; fz = A_ & m_; } while (0)

        EACH_READ(0x01, DO_ORA)
        EACH_READ(0x21, DO_AND)
        EACH_READ(0x41, DO_EOR)
        EACH_READ(0x61, DO_ADC)
        EACH_READ(0xA1, DO_LDA)
        EACH_READ(0xC1, DO_CMP)
        EACH_READ(0xE1, DO_SBC)

        case OP(0x85): STD(EA_D(), a); break;
#if !M16
        case OP(0x95): STD(EA_DX(), a); break;
        case OP(0x8D): ST(EA_ABS(), a); break;
        case OP(0x9D): ST(EA_ABX(), a); break;
        case OP(0x99): ST(EA_ABY(), a); break;
        case OP(0x91): ST(EA_IZY(), a); break;
#else
        COLUMN(0x15): ea = EA_DX(); goto L(memd);
        COLUMN(0x0D): ea = EA_ABS(); goto L(mem);
        COLUMN(0x1D): ea = EA_ABS(); ea = STORES ? ALWAYS(ea, x) : CROSS(ea, x); goto L(mem);
        COLUMN(0x19): ea = EA_ABS(); ea = STORES ? ALWAYS(ea, y) : CROSS(ea, y); goto L(mem);
        COLUMN(0x11): ea = EA_IZ(); ea = STORES ? ALWAYS(ea, y) : CROSS(ea, y); goto L(mem);
#endif
        COLUMN(0x01): ea = EA_IZX(); goto L(mem);
        COLUMN(0x12): ea = EA_IZ(); goto L(mem);
        COLUMN(0x07): ea = EA_IL(); goto L(mem);
        COLUMN(0x17): ea = EA_ILY(); goto L(mem);
        COLUMN(0x0F): ea = EA_LONG(); goto L(mem);
        COLUMN(0x1F): ea = EA_LONGX(); goto L(mem);
        COLUMN(0x13): ea = EA_SRY(); goto L(mem);
        COLUMN(0x03): ea = EA_SR();
#if M16
L(memd):
#endif
            if (STORES) { STD(ea, a); break; }
            ea = LDD(ea);
            goto L(operate);
L(mem):
            if (STORES) { ST(ea, a); break; }
            ea = LD(ea);
L(operate):
            cyc += WIDE;
            switch (op >> 5) {
            case 0: DO_ORA(ea); break;
            case 1: DO_AND(ea); break;
            case 2: DO_EOR(ea); break;
            case 3: DO_ADC(ea); break;
            case 5: DO_LDA(ea); break;
            case 6: DO_CMP(ea); break;
            default: DO_SBC(ea); break;
            }
            break;

        case OP(0x64): STD(EA_D(), 0); break;
        case OP(0x74): STD(EA_DX(), 0); break;
        case OP(0x9C): ST(EA_ABS(), 0); break;
        case OP(0x9E): ST(EA_ABX(), 0); break;

        case OP(0x24): DO_BIT(LDD(EA_D())); cyc += WIDE; break;
        case OP(0x34): DO_BIT(LDD(EA_DX())); cyc += WIDE; break;
        case OP(0x2C): DO_BIT(LD(EA_ABS())); cyc += WIDE; break;
        case OP(0x3C): DO_BIT(LD(EA_ABX_P())); cyc += WIDE; break;
        case OP(0x89): fz = A_ & IMM(); break;      /* BIT #: only Z changes */

        case OP(0x8A): SET_A(x); NZ_(x); break;     /* TXA */
        case OP(0x98): SET_A(y); NZ_(y); break;     /* TYA */
        case OP(0x48):                              /* PHA */
            if (WIDE) { PUSH(a >> 8); cyc++; }
            PUSH(a);
            break;
        case OP(0x68): {                            /* PLA */
            unsigned r = PULL();
            if (WIDE) { r |= PULL() << 8; cyc++; }
            SET_A(r); NZ_(r);
            break;
        }

        /* ---- shifts, INC, DEC, TSB, TRB: on A, and on memory (read, change, write: 2 cycles more when 16 bits) */
#define F_ASL(v)    (fc = (v) >> TOP, (v) << 1)
#define F_LSR(v)    (fc = (v) & 1, (v) >> 1)
#define F_ROL(v)    ({ unsigned c_ = fc; fc = (v) >> TOP; (v) << 1 | c_; })
#define F_ROR(v)    ({ unsigned c_ = fc; fc = (v) & 1; (v) >> 1 | c_ << TOP; })
#define F_INC(v)    ((v) + 1)
#define F_DEC(v)    ((v) - 1)
#define RMW_A(f)    do { unsigned v_ = A_; v_ = f(v_); SET_A(v_); NZ_(v_); } while (0)
#if !M16
#define RMW_D(n, f) case OP(n): { uint32_t e_ = EA_D(), v_ = LDD(e_); v_ = f(v_); STD(e_, v_); NZ_(v_); break; }
        RMW_D(0x06, F_ASL)
        RMW_D(0x26, F_ROL)
        RMW_D(0x46, F_LSR)
        RMW_D(0x66, F_ROR)
        RMW_D(0xC6, F_DEC)
        RMW_D(0xE6, F_INC)
#undef RMW_D
#else
        case OP(0x06): case OP(0x26): case OP(0x46): case OP(0x66): case OP(0xC6): case OP(0xE6): ea = EA_D(); goto L(changed);
#endif
        case OP(0x16): case OP(0x36): case OP(0x56): case OP(0x76): case OP(0xD6): case OP(0xF6): ea = EA_DX(); goto L(changed);
        case OP(0x1E): case OP(0x3E): case OP(0x5E): case OP(0x7E): case OP(0xDE): case OP(0xFE): ea = EA_ABX(); goto L(change);
        case OP(0x0E): case OP(0x2E): case OP(0x4E): case OP(0x6E): case OP(0xCE): case OP(0xEE): ea = EA_ABS();
        {
            unsigned v;
L(change):
            v = LD(ea);
            goto L(shift);
L(changed):
            v = LDD(ea);
L(shift):
            switch (op >> 5) {
            case 0: v = F_ASL(v); break;
            case 1: v = F_ROL(v); break;
            case 2: v = F_LSR(v); break;
            case 3: v = F_ROR(v); break;
            case 6: v = F_DEC(v); break;
            default: v = F_INC(v); break;
            }
            NZ_(v);
            cyc += WIDE;
            if (op & 8) ST(ea, v);
            else STD(ea, v);
            break;
        }
        case OP(0x0A): RMW_A(F_ASL); break;
        case OP(0x2A): RMW_A(F_ROL); break;
        case OP(0x4A): RMW_A(F_LSR); break;
        case OP(0x6A): RMW_A(F_ROR); break;
        case OP(0x1A): RMW_A(F_INC); break;
        case OP(0x3A): RMW_A(F_DEC); break;
        case OP(0x04): { unsigned e_ = EA_D(), v_ = LDD(e_); fz = A_ & v_; STD(e_, v_ | a); cyc += WIDE; break; }     /* TSB */
        case OP(0x0C): { unsigned e_ = EA_ABS(), v_ = LD(e_); fz = A_ & v_; ST(e_, v_ | a); cyc += WIDE; break; }
        case OP(0x14): { unsigned e_ = EA_D(), v_ = LDD(e_); fz = A_ & v_; STD(e_, v_ & ~a); cyc += WIDE; break; }    /* TRB */
        case OP(0x1C): { unsigned e_ = EA_ABS(), v_ = LD(e_); fz = A_ & v_; ST(e_, v_ & ~a); cyc += WIDE; break; }

#undef OP
#undef A_
#undef SET_A
#undef LD
#undef LDD
#undef ST
#undef STD
#undef IMM
#undef NZ_
#undef TOP
#undef MASK
#undef WIDE
#undef ADC_
#undef SBC_
#undef EACH_READ
#undef DO_ORA
#undef DO_AND
#undef DO_EOR
#undef DO_LDA
#undef DO_CMP
#undef DO_ADC
#undef DO_SBC
#undef DO_BIT
#undef F_ASL
#undef F_LSR
#undef F_ROL
#undef F_ROR
#undef F_INC
#undef F_DEC
#undef RMW_A
#undef COLUMN
#undef STORES
#undef L
#undef M16
