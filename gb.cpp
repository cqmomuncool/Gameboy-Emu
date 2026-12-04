// gb.cpp - A tiny Game Boy (DMG) emulator core in C++
//
// What it has:  full CPU (all opcodes + CB opcodes), memory map, timer,
//               interrupts, serial output (so test ROMs can print text)
// What it lacks: graphics, sound, buttons, cartridge banking (MBC)
//
// Build:  g++ -O2 -std=c++11 -o gb gb.cpp
// Run:    gb yourrom.gb [max_million_cycles]
//
// Good first ROMs: Blargg's cpu_instrs tests (free, made for emulator
// developers). They print results through the serial port, which this
// program shows in the console.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace std;

typedef uint8_t u8;
typedef uint16_t u16;
typedef int8_t s8;

enum { FZ = 0x80, FN = 0x40, FH = 0x20, FC = 0x10 };  // CPU flags

struct GB {
    vector<u8> rom;
    u8 mem[0x10000];
    u8 R[8];  // registers in opcode order: B C D E H L (unused) A
    u8 F;     // flags
    u16 sp, pc;
    bool ime, eiPending, halted, crashed;
    u8 IE, IF, SB, tima, tma, tac, ly;
    u16 divCounter;
    int timaCounter, lyCounter;

    GB() {
        memset(mem, 0, sizeof(mem));
        memset(R, 0, sizeof(R));
        // Register values right after the real Game Boy boot ROM finishes
        R[7] = 0x01; F = 0xB0;
        R[0] = 0x00; R[1] = 0x13;
        R[2] = 0x00; R[3] = 0xD8;
        R[4] = 0x01; R[5] = 0x4D;
        sp = 0xFFFE; pc = 0x0100;
        ime = eiPending = halted = crashed = false;
        IE = IF = SB = tima = tma = tac = ly = 0;
        divCounter = 0; timaCounter = 0; lyCounter = 0;
    }

    // ---------- memory ----------
    u8 rd(u16 a) {
        if (a < 0x8000) return a < rom.size() ? rom[a] : 0xFF;
        if (a >= 0xE000 && a < 0xFE00) a -= 0x2000;  // echo RAM
        switch (a) {
            case 0xFF00: return 0xFF;            // buttons (none pressed)
            case 0xFF01: return SB;
            case 0xFF04: return divCounter >> 8;
            case 0xFF05: return tima;
            case 0xFF06: return tma;
            case 0xFF07: return tac | 0xF8;
            case 0xFF0F: return IF | 0xE0;
            case 0xFF44: return ly;
            case 0xFFFF: return IE;
        }
        return mem[a];
    }

    void wr(u16 a, u8 v) {
        if (a < 0x8000) return;  // ROM (banking not implemented)
        if (a >= 0xE000 && a < 0xFE00) a -= 0x2000;
        switch (a) {
            case 0xFF01: SB = v; return;
            case 0xFF02:  // serial transfer: print the byte
                if (v == 0x81) { putchar(SB); fflush(stdout); }
                return;
            case 0xFF04: divCounter = 0; return;
            case 0xFF05: tima = v; return;
            case 0xFF06: tma = v; return;
            case 0xFF07: tac = v & 7; return;
            case 0xFF0F: IF = v & 0x1F; return;
            case 0xFF44: ly = 0; return;
            case 0xFF46: {  // OAM DMA (done instantly here)
                u16 src = v << 8;
                for (int i = 0; i < 160; i++) mem[0xFE00 + i] = rd(src + i);
                return;
            }
            case 0xFFFF: IE = v; return;
        }
        mem[a] = v;
    }

    u8 fetch8() { return rd(pc++); }
    u16 fetch16() { u8 lo = fetch8(); u8 hi = fetch8(); return lo | (hi << 8); }
    void push16(u16 v) { wr(--sp, v >> 8); wr(--sp, v & 0xFF); }
    u16 pop16() { u8 lo = rd(sp++); u8 hi = rd(sp++); return lo | (hi << 8); }

    // ---------- registers ----------
    u16 HL() { return (R[4] << 8) | R[5]; }
    u8 getR(int i) { return i == 6 ? rd(HL()) : R[i]; }
    void setR(int i, u8 v) { if (i == 6) wr(HL(), v); else R[i] = v; }

    u16 getRR(int p) {
        switch (p) {
            case 0: return (R[0] << 8) | R[1];
            case 1: return (R[2] << 8) | R[3];
            case 2: return HL();
            default: return sp;
        }
    }
    void setRR(int p, u16 v) {
        switch (p) {
            case 0: R[0] = v >> 8; R[1] = v & 0xFF; break;
            case 1: R[2] = v >> 8; R[3] = v & 0xFF; break;
            case 2: R[4] = v >> 8; R[5] = v & 0xFF; break;
            default: sp = v;
        }
    }
    u16 getRR2(int p) { return p == 3 ? ((R[7] << 8) | F) : getRR(p); }  // PUSH/POP use AF
    void setRR2(int p, u16 v) {
        if (p == 3) { R[7] = v >> 8; F = v & 0xF0; }
        else setRR(p, v);
    }

    bool cond(int y) {
        switch (y & 3) {
            case 0: return !(F & FZ);
            case 1: return (F & FZ) != 0;
            case 2: return !(F & FC);
            default: return (F & FC) != 0;
        }
    }

    // ---------- arithmetic ----------
    void alu(int op, u8 v) {
        int a = R[7], r;
        switch (op) {
            case 0:  // ADD
                r = a + v;
                F = ((r & 0xFF) == 0 ? FZ : 0) | (((a & 0xF) + (v & 0xF)) > 0xF ? FH : 0) | (r > 0xFF ? FC : 0);
                R[7] = r; break;
            case 1: {  // ADC
                int c = (F & FC) ? 1 : 0;
                r = a + v + c;
                F = ((r & 0xFF) == 0 ? FZ : 0) | (((a & 0xF) + (v & 0xF) + c) > 0xF ? FH : 0) | (r > 0xFF ? FC : 0);
                R[7] = r; break;
            }
            case 2: case 7:  // SUB, CP
                r = a - v;
                F = FN | ((r & 0xFF) == 0 ? FZ : 0) | ((a & 0xF) < (v & 0xF) ? FH : 0) | (a < v ? FC : 0);
                if (op == 2) R[7] = r;
                break;
            case 3: {  // SBC
                int c = (F & FC) ? 1 : 0;
                r = a - v - c;
                F = FN | ((r & 0xFF) == 0 ? FZ : 0) | ((a & 0xF) < ((v & 0xF) + c) ? FH : 0) | (a < v + c ? FC : 0);
                R[7] = r; break;
            }
            case 4: R[7] = a & v; F = (R[7] == 0 ? FZ : 0) | FH; break;  // AND
            case 5: R[7] = a ^ v; F = (R[7] == 0 ? FZ : 0); break;       // XOR
            case 6: R[7] = a | v; F = (R[7] == 0 ? FZ : 0); break;       // OR
        }
    }

    // ---------- CB-prefixed instructions ----------
    int execCB() {
        u8 op = fetch8();
        int x = op >> 6, y = (op >> 3) & 7, z = op & 7;
        u8 v = getR(z);
        if (x == 0) {  // rotates and shifts
            u8 c = 0, r = 0;
            switch (y) {
                case 0: c = v >> 7; r = (v << 1) | c; break;                          // RLC
                case 1: c = v & 1;  r = (v >> 1) | (c << 7); break;                   // RRC
                case 2: c = v >> 7; r = (v << 1) | ((F & FC) ? 1 : 0); break;         // RL
                case 3: c = v & 1;  r = (v >> 1) | ((F & FC) ? 0x80 : 0); break;      // RR
                case 4: c = v >> 7; r = v << 1; break;                                // SLA
                case 5: c = v & 1;  r = (v >> 1) | (v & 0x80); break;                 // SRA
                case 6: c = 0;      r = (v << 4) | (v >> 4); break;                   // SWAP
                case 7: c = v & 1;  r = v >> 1; break;                                // SRL
            }
            F = (r == 0 ? FZ : 0) | (c ? FC : 0);
            setR(z, r);
            return z == 6 ? 16 : 8;
        }
        if (x == 1) {  // BIT
            F = (F & FC) | FH | ((v & (1 << y)) ? 0 : FZ);
            return z == 6 ? 12 : 8;
        }
        if (x == 2) setR(z, v & ~(1 << y));  // RES
        else setR(z, v | (1 << y));          // SET
        return z == 6 ? 16 : 8;
    }

    // ---------- run one instruction, returns clock cycles used ----------
    int exec() {
        u8 op = fetch8();
        int x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;

        if (x == 0) {
            switch (z) {
                case 0:
                    switch (y) {
                        case 0: return 4;                                   // NOP
                        case 1: { u16 a = fetch16(); wr(a, sp & 0xFF); wr(a + 1, sp >> 8); return 20; }
                        case 2: fetch8(); return 4;                         // STOP
                        case 3: { s8 e = fetch8(); pc += e; return 12; }    // JR e
                        default: { s8 e = fetch8(); if (cond(y - 4)) { pc += e; return 12; } return 8; }
                    }
                case 1:
                    if (q == 0) { setRR(p, fetch16()); return 12; }         // LD rr,nn
                    else {                                                  // ADD HL,rr
                        u16 hl = HL(), v = getRR(p);
                        int r = hl + v;
                        F = (F & FZ) | (((hl & 0xFFF) + (v & 0xFFF)) > 0xFFF ? FH : 0) | (r > 0xFFFF ? FC : 0);
                        setRR(2, r);
                        return 8;
                    }
                case 2: {
                    u16 addr = p == 0 ? getRR(0) : p == 1 ? getRR(1) : HL();
                    if (q == 0) wr(addr, R[7]); else R[7] = rd(addr);
                    if (p == 2) setRR(2, HL() + 1);
                    if (p == 3) setRR(2, HL() - 1);
                    return 8;
                }
                case 3: setRR(p, getRR(p) + (q == 0 ? 1 : -1)); return 8;   // INC/DEC rr
                case 4: {                                                   // INC r
                    u8 v = getR(y) + 1;
                    F = (F & FC) | (v == 0 ? FZ : 0) | ((v & 0xF) == 0 ? FH : 0);
                    setR(y, v);
                    return y == 6 ? 12 : 4;
                }
                case 5: {                                                   // DEC r
                    u8 v = getR(y) - 1;
                    F = (F & FC) | FN | (v == 0 ? FZ : 0) | ((v & 0xF) == 0xF ? FH : 0);
                    setR(y, v);
                    return y == 6 ? 12 : 4;
                }
                case 6: setR(y, fetch8()); return y == 6 ? 12 : 8;          // LD r,n
                case 7: {
                    u8 a = R[7], c;
                    switch (y) {
                        case 0: c = a >> 7; R[7] = (a << 1) | c; F = c ? FC : 0; break;                    // RLCA
                        case 1: c = a & 1;  R[7] = (a >> 1) | (c << 7); F = c ? FC : 0; break;             // RRCA
                        case 2: c = a >> 7; R[7] = (a << 1) | ((F & FC) ? 1 : 0); F = c ? FC : 0; break;   // RLA
                        case 3: c = a & 1;  R[7] = (a >> 1) | ((F & FC) ? 0x80 : 0); F = c ? FC : 0; break;// RRA
                        case 4: {                                                                          // DAA
                            int v = a;
                            if (!(F & FN)) {
                                if ((F & FC) || v > 0x99) { v += 0x60; F |= FC; }
                                if ((F & FH) || (v & 0xF) > 9) v += 6;
                            } else {
                                if (F & FC) v -= 0x60;
                                if (F & FH) v -= 6;
                            }
                            R[7] = v;
                            F = (F & (FN | FC)) | (R[7] == 0 ? FZ : 0);
                            break;
                        }
                        case 5: R[7] = ~a; F |= FN | FH; break;                    // CPL
                        case 6: F = (F & FZ) | FC; break;                          // SCF
                        case 7: F = (F & FZ) | ((F & FC) ? 0 : FC); break;         // CCF
                    }
                    return 4;
                }
            }
        }

        if (x == 1) {  // LD r,r  (and HALT)
            if (op == 0x76) { halted = true; return 4; }
            setR(y, getR(z));
            return (y == 6 || z == 6) ? 8 : 4;
        }

        if (x == 2) {  // ALU A,r
            alu(y, getR(z));
            return z == 6 ? 8 : 4;
        }

        // x == 3
        switch (z) {
            case 0:
                if (y < 4) { if (cond(y)) { pc = pop16(); return 20; } return 8; }  // RET cc
                if (y == 4) { wr(0xFF00 + fetch8(), R[7]); return 12; }             // LDH (n),A
                if (y == 6) { R[7] = rd(0xFF00 + fetch8()); return 12; }            // LDH A,(n)
                {   // y == 5: ADD SP,e   y == 7: LD HL,SP+e
                    u8 u = fetch8(); s8 e = u; u16 s = sp;
                    F = (((s & 0xF) + (u & 0xF)) > 0xF ? FH : 0) | (((s & 0xFF) + u) > 0xFF ? FC : 0);
                    if (y == 5) { sp = s + e; return 16; }
                    setRR(2, s + e); return 12;
                }
            case 1:
                if (q == 0) { setRR2(p, pop16()); return 12; }                      // POP
                switch (y) {
                    case 1: pc = pop16(); return 16;                                // RET
                    case 3: pc = pop16(); ime = true; return 16;                    // RETI
                    case 5: pc = HL(); return 4;                                    // JP HL
                    default: sp = HL(); return 8;                                   // LD SP,HL
                }
            case 2:
                if (y < 4) { u16 a = fetch16(); if (cond(y)) { pc = a; return 16; } return 12; }
                if (y == 4) { wr(0xFF00 + R[1], R[7]); return 8; }
                if (y == 5) { wr(fetch16(), R[7]); return 16; }
                if (y == 6) { R[7] = rd(0xFF00 + R[1]); return 8; }
                R[7] = rd(fetch16()); return 16;
            case 3:
                if (y == 0) { pc = fetch16(); return 16; }                          // JP nn
                if (y == 1) return execCB();                                        // CB prefix
                if (y == 6) { ime = false; eiPending = false; return 4; }          // DI
                if (y == 7) { eiPending = true; return 4; }                         // EI
                break;                                                              // invalid
            case 4:
                if (y < 4) { u16 a = fetch16(); if (cond(y)) { push16(pc); pc = a; return 24; } return 12; }
                break;                                                              // invalid
            case 5:
                if (q == 0) { push16(getRR2(p)); return 16; }                       // PUSH
                if (y == 1) { u16 a = fetch16(); push16(pc); pc = a; return 24; }   // CALL nn
                break;                                                              // invalid
            case 6: alu(y, fetch8()); return 8;
            case 7: push16(pc); pc = y * 8; return 16;                              // RST
        }

        printf("\n[Invalid opcode 0x%02X at 0x%04X]\n", op, (u16)(pc - 1));
        crashed = true;
        return 4;
    }

    // ---------- timers (DIV/TIMA) and a fake scanline counter ----------
    void tick(int c) {
        divCounter += c;
        if (tac & 4) {
            static const int period[4] = {1024, 16, 64, 256};
            int per = period[tac & 3];
            timaCounter += c;
            while (timaCounter >= per) {
                timaCounter -= per;
                if (++tima == 0) { tima = tma; IF |= 4; }  // timer interrupt
            }
        }
        lyCounter += c;
        if (lyCounter >= 456) {
            lyCounter -= 456;
            ly = (ly + 1) % 154;
            if (ly == 144) IF |= 1;  // VBlank interrupt
        }
    }

    int step() {
        bool enableIME = eiPending;  // EI takes effect after the next instruction
        eiPending = false;
        u8 pend = IE & IF & 0x1F;
        if (pend) halted = false;
        int cyc;
        if (ime && pend) {  // jump to an interrupt handler
            ime = false;
            cyc = 20;
            for (int i = 0; i < 5; i++) {
                if (pend & (1 << i)) {
                    IF &= ~(1 << i);
                    push16(pc);
                    pc = 0x40 + i * 8;
                    break;
                }
            }
        } else if (halted) {
            cyc = 4;
        } else {
            cyc = exec();
        }
        if (enableIME) ime = true;
        tick(cyc);
        return cyc;
    }
};

static GB gb;

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("Usage: gb <rom.gb> [max_million_cycles]\n");
        return 1;
    }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { printf("Could not open %s\n", argv[1]); return 1; }
    u8 buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) gb.rom.insert(gb.rom.end(), buf, buf + n);
    fclose(f);

    long long total = 0;
    long long limit = argc > 2 ? atoll(argv[2]) * 1000000LL : 0;

    while (!gb.crashed) {
        u16 oldpc = gb.pc;
        u8 op = gb.rd(gb.pc), op2 = gb.rd(gb.pc + 1);
        total += gb.step();
        if (op == 0x18 && op2 == 0xFE && gb.pc == oldpc) {  // JR -2 = endless loop
            printf("\n[ROM stopped in an endless loop at 0x%04X]\n", oldpc);
            break;
        }
        if (limit && total > limit) { printf("\n[Cycle limit reached]\n"); break; }
    }
    return 0;
}
