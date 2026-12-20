// Tests for the 6502 assembler / disassembler (src/asm6502.cpp) and for the core hooks the Assembler window uses to patch the running game
// (nes::cpuPrgOffset, nes::cpuWriteCode).
// Includes the core directly (like tests/mappers.cpp) so a mapper register can be written to switch a bank.
// build: g++ -std=c++17 -O1 -fsanitize=address,undefined -Isrc tests/asm.cpp src/asm6502.cpp -o /tmp/asmtest && /tmp/asmtest
#include "../src/nes_core.cpp"
#include "../src/asm6502.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace std;
using namespace asm6502;

static int fails = 0, total = 0;
static void check(bool ok, const string& what) { total++; if (!ok) { fails++; printf("FAIL %s\n", what.c_str()); } }

static string hex(const vector<uint8_t>& b) { string s; char t[8]; for (size_t i = 0; i < b.size(); i++) { snprintf(t, sizeof t, i ? " %02X" : "%02X", b[i]); s += t; } return s; }
// assembles at addr and returns the bytes as "A9 10" (or "ERR:<code>@line" for the first error)
static string asmAt(const string& src, int addr = 0x8000) {
    Result r = assemble(src, addr);
    if (!r.ok()) return "ERR:" + to_string(r.errors[0].code) + "@" + to_string(r.errors[0].line);
    vector<uint8_t> all; for (auto& it : r.items) all.insert(all.end(), it.bytes.begin(), it.bytes.end());
    return hex(all);
}
static void eq(const string& src, const string& expect, int addr = 0x8000) { string got = asmAt(src, addr); check(got == expect, "\"" + src + "\" expected [" + expect + "] got [" + got + "]"); }
static string E(int code, int line = 1) { return "ERR:" + to_string(code) + "@" + to_string(line); }

static int g_mem[3];
static int peekMem(int a) { int i = a - 0x8000; return g_mem[i >= 0 && i < 3 ? i : 0]; }

int main() {
    // ---- every opcode round-trips through the disassembler ----
    for (int op = 0; op < 256; op++) {
        g_mem[0] = op; g_mem[1] = 0x34; g_mem[2] = 0x12;
        int sz = 0; string text = disassemble(0x8000, peekMem, &sz);
        check(sz == 1 + operandSize(opInfo(op).mode), "size of " + text);
        Result r = assemble(text, 0x8000);
        char tag[64]; snprintf(tag, sizeof tag, "opcode %02X \"%s\"", op, text.c_str());
        if (!r.ok()) { check(false, string(tag) + " does not assemble: " + r.errors[0].text); continue; }
        vector<uint8_t> b = r.segments.empty() ? vector<uint8_t>() : r.segments[0].bytes;
        if (b.empty()) { check(false, string(tag) + " produced nothing"); continue; }
        const OpInfo& a = opInfo(op); const OpInfo& c = opInfo(b[0]);
        bool sameInstr = !strcmp(a.name, c.name) && a.mode == c.mode;
        bool impNop = a.mode == Mode::Imp && !strcmp(a.name, "NOP");       // the unofficial 1 byte NOPs come back as $EA, like Mesen
        check(sameInstr || (impNop && b[0] == 0xEA), string(tag) + " came back as " + hex(b));
        if (sameInstr) {
            check((int)b.size() == sz, string(tag) + " length");
            if (b.size() > 1) check(b[1] == 0x34, string(tag) + " operand byte 1");
            if (b.size() > 2) check(b[2] == 0x12, string(tag) + " operand byte 2");
            // when no other opcode shares name + mode the opcode itself must come back
            int same = 0; for (int k = 0; k < 256; k++) if (!strcmp(opInfo(k).name, a.name) && opInfo(k).mode == a.mode) same++;
            if (same == 1) check(b[0] == op, string(tag) + " opcode differs: " + hex(b));
        }
    }

    // ---- syntax (cases follow what Mesen's assembler accepts) ----
    eq("LDA #$10", "A9 10"); eq("lda #$10", "A9 10"); eq("LDA #16", "A9 10"); eq("LDA #%00010000", "A9 10"); eq("LDA #-1", "A9 FF"); eq("LDA #255", "A9 FF"); eq("LDA #'A'", "A9 41");
    eq("LDA $10", "A5 10"); eq("LDA $0010", "AD 10 00"); eq("LDA $1234", "AD 34 12"); eq("LDA 16", "A5 10"); eq("LDA 4660", "AD 34 12");
    eq("LDA $10,X", "B5 10"); eq("LDA $1234,X", "BD 34 12"); eq("LDA $1234,Y", "B9 34 12"); eq("LDA ($10,X)", "A1 10"); eq("LDA ($10),Y", "B1 10");
    eq("lda ($10),y", "B1 10"); eq("LDA ( $10 ) , Y", "B1 10"); eq("LDA $10 , X", "B5 10");
    eq("STA $10,Y", "99 10 00");                      // STA has no zero page,Y form: widened to absolute,Y
    eq("LDX $10,Y", "B6 10"); eq("STX $10,Y", "96 10"); eq("STY $10,X", "94 10");
    eq("JMP $10", "4C 10 00");                         // no zero page JMP: widened (Mesen emits a short operand here)
    eq("JMP $C000", "4C 00 C0"); eq("JMP ($FFFC)", "6C FC FF"); eq("JSR $8123", "20 23 81");
    eq("ASL", "0A"); eq("ASL A", "0A"); eq("asl a", "0A"); eq("ROR $10", "66 10"); eq("LSR $1000,X", "5E 00 10");
    eq("NOP", "EA"); eq("NOP $10", "04 10"); eq("NOP #$10", "80 10"); eq("RTS", "60"); eq("BRK", "00"); eq("SEI", "78"); eq("CLD", "D8");
    eq("SLO $10", "07 10"); eq("SLO* $10", "07 10"); eq("LAX ($10),Y", "B3 10"); eq("DCP $1234,X", "DF 34 12"); eq("ISB $10", "E7 10"); eq("SBC #1", "E9 01"); eq("STP", "02");
    eq("  LDA   #$10   ; comment", "A9 10"); eq("; only a comment", ""); eq("", ""); eq("   ", "");
    eq("LDA #$10\r\nSTA $2000\r\n", "A9 10 8D 00 20"); eq("LDA #$10\rSTA $2000", "A9 10 8D 00 20");

    // ---- branches ----
    eq("BNE $8000", "D0 FE"); eq("BNE $8004", "D0 02"); eq("BEQ $7F82", "F0 80"); eq("BEQ $8081", "F0 7F");
    eq("BNE $10", "D0 10");                             // 1 byte operand = raw offset
    eq("BNE $8000", "D0 FE", 0x8000); eq("BNE $9000", "D0 FE", 0x9000);
    eq("loop: DEX\nBNE loop", "CA D0 FD"); eq("BNE skip\nNOP\nskip: RTS", "D0 01 EA 60");
    eq("BEQ $8100", E(OutOfRangeJump)); eq("BEQ $7F81", E(OutOfRangeJump));
    eq("BNE $8000,X", E(InvalidInstruction));

    // ---- labels ----
    eq("start: LDA #1\nJMP start", "A9 01 4C 00 80");
    eq("JMP later\nNOP\nlater: RTS", "4C 04 80 EA 60");
    eq("LDA data\ndata: .byte $12", "AD 03 80 12");
    eq("LDA data,X\ndata: .byte 1", "BD 03 80 01");
    eq("LDA table+1\ntable: .byte 1,2", "AD 04 80 01 02");
    eq("LDA table-1\ntable: .byte 1,2", "AD 02 80 01 02");
    eq("LDA #<addr\nLDX #>addr\naddr: NOP", "A9 04 A2 80 EA");
    eq("a1: b1: NOP\nJMP b1", "EA 4C 00 80");
    eq("ok:\nNOP", "EA");
    eq("LDA nothere", E(UnknownLabel)); eq("x: NOP\nx: NOP", E(LabelRedefinition, 2)); eq("@loc: NOP\nJMP @loc", "EA 4C 00 80"); eq("_u1: JMP _u1", "4C 00 80");
    eq("LDA data\ndata: .db $01", "AD 03 80 01");
    // labels are case sensitive
    eq("Foo: NOP\nJMP foo", E(UnknownLabel, 2));
    Result lr = assemble("one: NOP\ntwo: NOP\nthree: .byte 1", 0xC000);
    check(lr.labels["one"] == 0xC000 && lr.labels["two"] == 0xC001 && lr.labels["three"] == 0xC002, "label addresses");

    // ---- directives ----
    eq(".byte $01,$02,$03", "01 02 03"); eq(".byte $01, $02 ,$03", "01 02 03"); eq(".db 1,2,255", "01 02 FF"); eq(".byte \"Hi\",0", "48 69 00"); eq(".byte 'A',-1", "41 FF");
    eq(".word $1234,$ABCD", "34 12 CD AB"); eq(".dw lab\nlab: NOP", "02 80 EA");
    eq(".byte $100", E(OperandOutOfRange)); eq(".byte", E(MissingOperand)); eq(".byte $zz", E(InvalidHex)); eq(".byte 1,", E(MissingOperand)); eq(".word 70000", E(OperandOutOfRange));
    eq(".org $9000\nLDA #1", "A9 01"); eq(".foo 1", E(UnknownDirective)); eq(".org", E(MissingOperand)); eq(".org $10000", E(OperandOutOfRange));
    {
        Result r = assemble(".org $9000\nstart: LDA #1\nJMP start\n.org $A000\n.byte 9", 0x8000);
        check(r.ok() && r.segments.size() == 2 && r.segments[0].addr == 0x9000 && hex(r.segments[0].bytes) == "A9 01 4C 00 90" && r.segments[1].addr == 0xA000 && hex(r.segments[1].bytes) == "09", ".org makes separate segments");
        Result c = assemble("NOP\n.org $8001\nNOP", 0x8000);
        check(c.ok() && c.segments.size() == 1 && c.segments[0].bytes.size() == 2, "contiguous .org stays one segment");
    }

    // ---- errors (the categories of Mesen's assembler) ----
    eq("FOO $10", E(InvalidInstruction)); eq("LDAX $10", E(InvalidInstruction)); eq("LD $10", E(InvalidInstruction)); eq("LDA", E(MissingOperand));
    eq("LDA #", E(MissingOperand)); eq("LDA $", E(MissingOperand)); eq("LDA #$GG", E(InvalidHex)); eq("LDA $12345", E(OperandOutOfRange)); eq("LDA #%102", E(InvalidBinaryValue));
    eq("LDA #256", E(OperandOutOfRange)); eq("LDA #$100", E(OperandOutOfRange)); eq("LDA #-129", E(OperandOutOfRange)); eq("LDA 65536", E(OperandOutOfRange)); eq("LDA -40000", E(OperandOutOfRange));
    eq("LDA $12 34", E(InvalidSpaces)); eq("LDA $10,X foo", E(TrailingText)); eq("LDA ($10),Y foo", E(TrailingText)); eq("LDA ($10,X) foo", E(TrailingText));
    eq("LDA $10,Z", E(ParsingError)); eq("LDA ($10", E(ParsingError)); eq("LDA (", E(ParsingError)); eq("LDA ($10,Y)", E(ParsingError)); eq("LDA ($10),X", E(ParsingError));
    eq("LDA ($1234),Y", E(OperandOutOfRange)); eq("JMP ($10),Y", E(InvalidInstruction)); eq("STA #$10", E(InvalidInstruction)); eq("RTS $10", E(InvalidInstruction));
    eq("STY $1234,X", E(OperandOutOfRange)); eq("<", E(ParsingError)); eq("LDA <x", E(ParsingError)); eq("123", E(ParsingError)); eq("LDA 12ab", E(ParsingError));
    eq("LDA #$10\nBAD\nLDA #$20", E(InvalidInstruction, 2));
    eq(".org $FFFF\nLDA #1", E(AddressOverflow, 2), 0x8000);
    {
        Result r = assemble("BAD1\nNOP\nBAD2", 0x8000);
        check(r.errors.size() == 2 && r.errors[0].line == 1 && r.errors[1].line == 3, "all errors are reported, with line numbers");
        check(r.items.size() == 3 && r.items[1].bytes.size() == 1, "good lines still produce bytes");
    }
    // a label can be called A, x, ... but an accumulator operand wins unless that label exists
    eq("ASL A", "0A");

    // ---- listing metadata ----
    {
        Result r = assemble("; hi\nlab:\n LDA #1\n\n.byte 1,2", 0x8000);
        check(r.items.size() == 5 && !r.items[0].shown && r.items[1].shown && r.items[1].addr == 0x8000 && r.items[2].addr == 0x8000 && r.items[4].addr == 0x8002 && r.total == 4, "listing items");
    }

    // ---- core hooks: where does a CPU address read from, and can it be patched? ----
    nes::init();
    {
        // NROM-256 with a recognizable PRG: prg[i] = i & 0xff ^ (i >> 8)
        vector<uint8_t> rom(16, 0); rom[0] = 'N'; rom[1] = 'E'; rom[2] = 'S'; rom[3] = 26; rom[4] = 2; rom[5] = 1;
        vector<uint8_t> p(32768); for (size_t i = 0; i < p.size(); i++) p[i] = (uint8_t)((i & 0xff) ^ (i >> 8) ^ 0x5a);
        rom.insert(rom.end(), p.begin(), p.end()); rom.insert(rom.end(), 8192, 0);
        string err; bool ok = nes::loadRom(rom.data(), rom.size(), err); check(ok, "load NROM: " + err);
        if (ok) {
            check(nes::cpuPrgOffset(0x8000) == 0 && nes::cpuPrgOffset(0x8123) == 0x123 && nes::cpuPrgOffset(0xFFFC) == 0x7FFC, "NROM-256 PRG offsets");
            check(nes::cpuPrgOffset(0x0200) == -1 && nes::cpuPrgOffset(0x2000) == -1 && nes::cpuPrgOffset(0x4020) == -1, "RAM and registers are not PRG");
            int before = nes::cpuPeek(0x8010);
            check(nes::cpuWriteCode(0x8010, before ^ 0xff) == 2 && nes::cpuPeek(0x8010) == (before ^ 0xff) && nes::prg[0x10] == (before ^ 0xff), "PRG write lands in the ROM image and is visible to the CPU");
            check(nes::cpuWriteCode(0x0300, 0xAB) == 1 && nes::ram[0x300] == 0xAB && nes::cpuPeek(0x0300) == 0xAB, "RAM write");
            check(nes::cpuWriteCode(0x0B00, 0xCD) == 1 && nes::ram[0x300] == 0xCD, "RAM mirror");
            check(nes::cpuWriteCode(0x2000, 1) == 0 && nes::cpuWriteCode(0x4016, 1) == 0, "registers are refused");
            check(nes::cpuWriteCode(0x6000, 0x77) == 1 && nes::sram[0] == 0x77 && nes::cpuPeek(0x6000) == 0x77, "work RAM at $6000 (every iNES load has 8 KB of it)");
            // the whole assembler path: write real code and execute it
            Result r = assemble("LDA #$42\nSTA $0200\nJMP *", 0x8100);   // "JMP *" is not supported -> error
            check(!r.ok(), "'*' is not a label");
            Result r2 = assemble("LDA #$42\nSTA $0200\nhang: JMP hang", 0x8100);
            check(r2.ok(), "program assembles");
            for (auto& sg : r2.segments) for (size_t i = 0; i < sg.bytes.size(); i++) check(nes::cpuWriteCode(sg.addr + (int)i, sg.bytes[i]) == 2, "write program byte");
            string d; int sz; int pc = 0x8100; for (int i = 0; i < 3; i++) { d += disassemble(pc, nes::cpuPeek, &sz) + ";"; pc += sz; }
            check(d == "LDA #$42;STA $0200;JMP $8105;", "the patched ROM disassembles as written: " + d);
        }
    }
    {
        // banked board: UxROM (mapper 2), 8 banks; each bank filled with its number
        vector<uint8_t> rom(16, 0); rom[0] = 'N'; rom[1] = 'E'; rom[2] = 'S'; rom[3] = 26; rom[4] = 8; rom[5] = 0; rom[6] = 0x20;
        for (int b = 0; b < 8; b++) rom.insert(rom.end(), 16384, (uint8_t)b);
        string err; bool ok = nes::loadRom(rom.data(), rom.size(), err); check(ok, "load UxROM: " + err);
        if (ok) {
            check(nes::cpuPrgOffset(0x8000) == 0 && nes::cpuPrgOffset(0xC000) == 7 * 16384, "UxROM: bank 0 and the fixed last bank");
            nes::wr1(0x8000, 3);   // switch bank 3 into $8000
            check(nes::cpuPrgOffset(0x8005) == 3 * 16384 + 5, "UxROM: switchable bank follows the register");
            check(nes::cpuWriteCode(0x8005, 0xEE) == 2 && nes::prg[3 * 16384 + 5] == 0xEE && nes::prg[5] == 0, "UxROM: the patch goes to the bank that is mapped now");
        }
    }
    printf("%d checks, %d failed\n", total, fails);
    return fails ? 1 : 0;
}
