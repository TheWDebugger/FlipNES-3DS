// 6502 assembler and disassembler used by the Assembler tool window (Tools > Assembler).
//
// The syntax and the behaviour follow the assembler of the Mesen debugger ("Edit Selected Code"):
//   * mnemonics in any case, official and unofficial opcodes (SLO, LAX, DCP, ...; an optional trailing '*' as printed by the disassembler is accepted)
//   * operands: #$12  #12  #%00001111  $12  $1234  $12,X  $12,Y  $1234,X  $1234,Y  ($12,X)  ($12),Y  ($1234)  A (or nothing) for the accumulator
//   * numbers: $hex, %binary, decimal (negative allowed). A hex operand of 1-2 digits is zero page / a byte, 3-4 digits is absolute;
//     a decimal operand from -128 to 255 is a byte, larger ones are absolute
//   * "name:" defines a label (alone on a line or in front of an instruction); a label operand is always a 16 bit address
//   * branches take a label or a full address ($8010) and are turned into relative offsets; a 1 byte operand is used as the raw offset
//   * ".byte $12,$34" (also ".db")
//   * ';' starts a comment
// Additions that Mesen does not have: ".word/.dw", ".org $addr", "label+N" / "label-N", "#<label" / "#>label" (low / high byte), 'c' and "text" in .byte,
// and the aliases of the unofficial mnemonics (ISB for ISC, ASO for SLO, ...).
// Pure C++17, no Windows or emulator dependencies, so it is unit tested on Linux (tests/asm.cpp).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace asm6502 {

enum class Mode : uint8_t { Imp, Acc, Imm, Zp, ZpX, ZpY, Abs, AbsX, AbsY, Ind, IndX, IndY, Rel };
struct OpInfo { const char* name; Mode mode; };

const OpInfo& opInfo(int opcode);          // mnemonic + addressing mode of all 256 opcodes
bool isOfficial(int opcode);               // false for the unofficial opcodes (including the duplicate NOPs and SBC $EB)
int operandSize(Mode m);                   // 0, 1 or 2 bytes after the opcode

// One instruction as text, e.g. "LDA ($10),Y" or "BNE $8010" (branch targets are absolute). Unofficial opcodes get a '*' after the mnemonic.
// peek(address) supplies the bytes. *size receives the length of the instruction in bytes.
std::string disassemble(int pc, int (*peek)(int), int* size = nullptr);

enum ErrorCode {
    ParsingError = 1, OutOfRangeJump, LabelRedefinition, MissingOperand, OperandOutOfRange, InvalidHex, InvalidSpaces,
    TrailingText, UnknownLabel, InvalidInstruction, InvalidBinaryValue, AddressOverflow, UnknownDirective
};
const char* errorText(int code);

struct Error { int line = 0; int code = 0; std::string text; };      // line is 1-based
struct Item { int line = 0; int addr = 0; bool shown = false; std::vector<uint8_t> bytes; };   // one per source line; shown = the line has an address worth printing
struct Segment { int addr = 0; std::vector<uint8_t> bytes; };        // a run of consecutive bytes (a new segment starts at every .org that is not contiguous)

struct Result {
    std::vector<Item> items;               // exactly one entry per source line
    std::vector<Segment> segments;
    std::vector<Error> errors;
    std::map<std::string, int> labels;
    int total = 0;                         // number of bytes produced
    bool ok() const { return errors.empty(); }
};

// Assembles source text (any line ending) that starts at CPU address startAddr.
Result assemble(const std::string& source, int startAddr);

}  // namespace asm6502
