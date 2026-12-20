// 6502 assembler / disassembler, see asm6502.h.
#include "asm6502.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace asm6502 {

// ---- opcode table -----------------------------------------------------------------------------------------------------------
// Names per opcode (16 per row). The unofficial opcodes use the names of the Mesen / nesdev tables.
static const char* const NAMES[256] = {
    "BRK","ORA","STP","SLO","NOP","ORA","ASL","SLO","PHP","ORA","ASL","ANC","NOP","ORA","ASL","SLO",
    "BPL","ORA","STP","SLO","NOP","ORA","ASL","SLO","CLC","ORA","NOP","SLO","NOP","ORA","ASL","SLO",
    "JSR","AND","STP","RLA","BIT","AND","ROL","RLA","PLP","AND","ROL","ANC","BIT","AND","ROL","RLA",
    "BMI","AND","STP","RLA","NOP","AND","ROL","RLA","SEC","AND","NOP","RLA","NOP","AND","ROL","RLA",
    "RTI","EOR","STP","SRE","NOP","EOR","LSR","SRE","PHA","EOR","LSR","ALR","JMP","EOR","LSR","SRE",
    "BVC","EOR","STP","SRE","NOP","EOR","LSR","SRE","CLI","EOR","NOP","SRE","NOP","EOR","LSR","SRE",
    "RTS","ADC","STP","RRA","NOP","ADC","ROR","RRA","PLA","ADC","ROR","ARR","JMP","ADC","ROR","RRA",
    "BVS","ADC","STP","RRA","NOP","ADC","ROR","RRA","SEI","ADC","NOP","RRA","NOP","ADC","ROR","RRA",
    "NOP","STA","NOP","SAX","STY","STA","STX","SAX","DEY","NOP","TXA","XAA","STY","STA","STX","SAX",
    "BCC","STA","STP","AHX","STY","STA","STX","SAX","TYA","STA","TXS","TAS","SHY","STA","SHX","AHX",
    "LDY","LDA","LDX","LAX","LDY","LDA","LDX","LAX","TAY","LDA","TAX","LAX","LDY","LDA","LDX","LAX",
    "BCS","LDA","STP","LAX","LDY","LDA","LDX","LAX","CLV","LDA","TSX","LAS","LDY","LDA","LDX","LAX",
    "CPY","CMP","NOP","DCP","CPY","CMP","DEC","DCP","INY","CMP","DEX","AXS","CPY","CMP","DEC","DCP",
    "BNE","CMP","STP","DCP","NOP","CMP","DEC","DCP","CLD","CMP","NOP","DCP","NOP","CMP","DEC","DCP",
    "CPX","SBC","NOP","ISC","CPX","SBC","INC","ISC","INX","SBC","NOP","SBC","CPX","SBC","INC","ISC",
    "BEQ","SBC","STP","ISC","NOP","SBC","INC","ISC","SED","SBC","NOP","ISC","NOP","SBC","INC","ISC"};

// Addressing modes. Five row patterns cover the whole table (see the pattern index per row below).
#define I Mode::Imp
#define C Mode::Acc
#define M Mode::Imm
#define Z Mode::Zp
#define ZX Mode::ZpX
#define ZY Mode::ZpY
#define A Mode::Abs
#define AX Mode::AbsX
#define AY Mode::AbsY
#define N Mode::Ind
#define IX Mode::IndX
#define IY Mode::IndY
#define R Mode::Rel
static const Mode ROWS[][16] = {
    /* 0: x0 rows with an implied / immediate opcode ($00,$40,$60) */ {I, IX, I, IX, Z, Z, Z, Z, I, M, C, M, A, A, A, A},
    /* 1: branch rows ($10,$30,...,$F0, except $90 and $B0 below) */ {R, IY, I, IY, ZX, ZX, ZX, ZX, I, AY, I, AY, AX, AX, AX, AX},
    /* 2: JSR row ($20) */                                          {A, IX, I, IX, Z, Z, Z, Z, I, M, C, M, A, A, A, A},
    /* 3: JMP (ind) row ($60) */                                    {I, IX, I, IX, Z, Z, Z, Z, I, M, C, M, N, A, A, A},
    /* 4: $80 */                                                    {M, IX, M, IX, Z, Z, Z, Z, I, M, I, M, A, A, A, A},
    /* 5: $90 */                                                    {R, IY, I, IY, ZX, ZX, ZY, ZY, I, AY, I, AY, AX, AX, AY, AY},
    /* 6: $A0, $C0, $E0 */                                          {M, IX, M, IX, Z, Z, Z, Z, I, M, I, M, A, A, A, A},
    /* 7: $B0 */                                                    {R, IY, I, IY, ZX, ZX, ZY, ZY, I, AY, I, AY, AX, AX, AY, AY},
};
#undef I
#undef C
#undef M
#undef Z
#undef ZX
#undef ZY
#undef A
#undef AX
#undef AY
#undef N
#undef IX
#undef IY
#undef R
static const int ROWPAT[16] = {0, 1, 2, 1, 0, 1, 3, 1, 4, 5, 6, 7, 6, 1, 6, 1};

static OpInfo OPS[256];
static bool opsReady = false;
static void buildOps() {
    if (opsReady) return;
    for (int i = 0; i < 256; i++) { OPS[i].name = NAMES[i]; OPS[i].mode = ROWS[ROWPAT[i >> 4]][i & 15]; }
    opsReady = true;
}
const OpInfo& opInfo(int opcode) { buildOps(); return OPS[opcode & 255]; }

bool isOfficial(int op) {
    op &= 255; const char* n = NAMES[op];
    if (op == 0xEA) return true;
    if (op == 0xEB) return false;                      // second SBC #imm
    static const char* const bad[] = {"SLO", "RLA", "SRE", "RRA", "SAX", "AHX", "SHY", "SHX", "TAS", "LAX", "LAS", "DCP", "AXS", "ISC", "ALR", "ARR", "ANC", "XAA", "STP", "NOP"};
    for (const char* b : bad) if (!strcmp(n, b)) return false;
    return true;
}
int operandSize(Mode m) {
    switch (m) { case Mode::Imp: case Mode::Acc: return 0; case Mode::Imm: case Mode::Zp: case Mode::ZpX: case Mode::ZpY: case Mode::IndX: case Mode::IndY: case Mode::Rel: return 1; default: return 2; }
}

std::string disassemble(int pc, int (*peek)(int), int* size) {
    buildOps(); pc &= 0xffff;
    int op = peek(pc) & 255; const OpInfo& o = OPS[op]; int n = 1 + operandSize(o.mode);
    int b1 = n > 1 ? peek((pc + 1) & 0xffff) & 255 : 0, b2 = n > 2 ? peek((pc + 2) & 0xffff) & 255 : 0, w = b1 | b2 << 8;
    std::string nm = o.name; if (!isOfficial(op)) nm += '*';
    char b[64];
    switch (o.mode) {
        case Mode::Imp: snprintf(b, sizeof b, "%s", nm.c_str()); break;
        case Mode::Acc: snprintf(b, sizeof b, "%s A", nm.c_str()); break;
        case Mode::Imm: snprintf(b, sizeof b, "%s #$%02X", nm.c_str(), b1); break;
        case Mode::Zp: snprintf(b, sizeof b, "%s $%02X", nm.c_str(), b1); break;
        case Mode::ZpX: snprintf(b, sizeof b, "%s $%02X,X", nm.c_str(), b1); break;
        case Mode::ZpY: snprintf(b, sizeof b, "%s $%02X,Y", nm.c_str(), b1); break;
        case Mode::Abs: snprintf(b, sizeof b, "%s $%04X", nm.c_str(), w); break;
        case Mode::AbsX: snprintf(b, sizeof b, "%s $%04X,X", nm.c_str(), w); break;
        case Mode::AbsY: snprintf(b, sizeof b, "%s $%04X,Y", nm.c_str(), w); break;
        case Mode::Ind: snprintf(b, sizeof b, "%s ($%04X)", nm.c_str(), w); break;
        case Mode::IndX: snprintf(b, sizeof b, "%s ($%02X,X)", nm.c_str(), b1); break;
        case Mode::IndY: snprintf(b, sizeof b, "%s ($%02X),Y", nm.c_str(), b1); break;
        case Mode::Rel: snprintf(b, sizeof b, "%s $%04X", nm.c_str(), (pc + 2 + (int8_t)b1) & 0xffff); break;
    }
    if (size) *size = n;
    return b;
}

const char* errorText(int code) {
    switch (code) {
        case ParsingError: return "Invalid syntax";
        case OutOfRangeJump: return "Relative jump is out of range";
        case LabelRedefinition: return "Label is already defined";
        case MissingOperand: return "Operand is missing";
        case OperandOutOfRange: return "Operand is out of range";
        case InvalidHex: return "Invalid hexadecimal value";
        case InvalidSpaces: return "Operand cannot contain spaces";
        case TrailingText: return "Unexpected text after the instruction";
        case UnknownLabel: return "Unknown label";
        case InvalidInstruction: return "Invalid instruction";
        case InvalidBinaryValue: return "Invalid binary value";
        case AddressOverflow: return "Code runs past $FFFF";
        case UnknownDirective: return "Unknown directive";
    }
    return "Error";
}

// ---- assembler ------------------------------------------------------------------------------------------------------------------
namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}
std::string upper(std::string s) { for (char& c : s) c = (char)toupper((unsigned char)c); return s; }
bool isIdStart(char c) { return c == '@' || c == '_' || isalpha((unsigned char)c); }
bool isIdChar(char c) { return isIdStart(c) || isdigit((unsigned char)c); }
bool isHexDigit(char c) { return isxdigit((unsigned char)c) != 0; }

// Removes a ';' comment, ignoring semicolons inside "text" and 'c'.
std::string stripComment(const std::string& s) {
    bool q = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (q) { if (c == '"') q = false; continue; }
        if (c == '"') { q = true; continue; }
        if (c == '\'' && i + 2 < s.size() && s[i + 2] == '\'') { i += 2; continue; }
        if (c == ';') return s.substr(0, i);
    }
    return s;
}

int findOp(const std::string& name, Mode m) {
    buildOps();
    for (int i = 0; i < 256; i++) if (OPS[i].mode == m && name == OPS[i].name) return i;
    return -1;
}
bool knownName(const std::string& name) { for (int i = 0; i < 256; i++) if (name == NAMES[i]) return true; return false; }
bool hasMode(const std::string& name, Mode m) { return findOp(name, m) >= 0; }

std::string canonicalName(const std::string& n) {
    static const char* const alias[][2] = {{"ASO", "SLO"}, {"LSE", "SRE"}, {"ISB", "ISC"}, {"INS", "ISC"}, {"AXA", "AHX"}, {"SHA", "AHX"}, {"SYA", "SHY"}, {"SAY", "SHY"},
        {"SXA", "SHX"}, {"XAS", "TAS"}, {"SHS", "TAS"}, {"SBX", "AXS"}, {"AAC", "ANC"}, {"ASR", "ALR"}, {"ATX", "LAX"}, {"LXA", "LAX"}, {"OAL", "LAX"},
        {"DCM", "DCP"}, {"KIL", "STP"}, {"HLT", "STP"}, {"JAM", "STP"}, {"ANE", "XAA"}};
    for (auto& a : alias) if (n == a[0]) return a[1];
    return n;
}

struct Val { int value = 0; int size = 0; bool symbol = false; };

class Asm {
public:
    bool finalPass = false;
    int pc = 0;
    std::map<std::string, int> labels;            // labels of the previous pass (all of them) - used to resolve operands
    std::map<std::string, int> defined;           // labels defined so far in this pass
    Result res;

    void run(const std::vector<std::string>& lines, int start) {
        pc = start; defined.clear(); res.items.clear(); res.errors.clear();
        for (size_t i = 0; i < lines.size(); i++) {
            Item it; it.line = (int)i + 1;
            line((int)i + 1, lines[i], it);
            res.items.push_back(std::move(it));
        }
    }

private:
    void fail(int ln, int code) { if (finalPass) res.errors.push_back({ln, code, errorText(code)}); }

    void line(int ln, std::string s, Item& it) {
        s = trim(stripComment(s));
        it.addr = pc;
        // labels: "name:" (possibly several, possibly followed by code)
        for (;;) {
            size_t i = 0; if (i < s.size() && isIdStart(s[0])) { while (i < s.size() && isIdChar(s[i])) i++; }
            if (i == 0 || i >= s.size() || s[i] != ':') break;
            std::string name = s.substr(0, i);
            if (defined.count(name)) { fail(ln, LabelRedefinition); return; }
            defined[name] = pc; res.labels[name] = pc; it.shown = true; it.addr = pc;
            s = trim(s.substr(i + 1));
        }
        if (s.empty()) return;
        if (s[0] == '.') { directive(ln, s, it); return; }
        std::vector<uint8_t> out; int code = instruction(s, out);
        if (code) { fail(ln, code); return; }
        emit(ln, out, it);
    }

    void emit(int ln, const std::vector<uint8_t>& out, Item& it) {
        if (pc + (int)out.size() > 0x10000) { fail(ln, AddressOverflow); return; }
        it.addr = pc; it.shown = true; it.bytes = out; pc += (int)out.size();
    }

    // ---- values ----
    int number(const std::string& t, Val& v) {
        if (t.empty()) return MissingOperand;
        char c = t[0];
        if (c == '$') {
            std::string d = t.substr(1); if (d.empty()) return MissingOperand;
            for (char x : d) if (!isHexDigit(x)) return InvalidHex;
            if (d.size() > 4) return OperandOutOfRange;
            v.value = (int)strtol(d.c_str(), nullptr, 16); v.size = d.size() <= 2 ? 1 : 2; return 0;
        }
        if (c == '%') {
            std::string d = t.substr(1); if (d.empty()) return MissingOperand;
            for (char x : d) if (x != '0' && x != '1') return InvalidBinaryValue;
            if (d.size() > 16) return OperandOutOfRange;
            v.value = (int)strtol(d.c_str(), nullptr, 2); v.size = d.size() <= 8 ? 1 : 2; return 0;
        }
        if (isdigit((unsigned char)c) || (c == '-' && t.size() > 1)) {
            for (size_t i = (c == '-' ? 1 : 0); i < t.size(); i++) if (!isdigit((unsigned char)t[i])) return ParsingError;
            if (t.size() > 7) return OperandOutOfRange;
            long x = strtol(t.c_str(), nullptr, 10);
            if (x < -32768 || x > 65535) return OperandOutOfRange;
            v.value = (int)x; v.size = (x >= -128 && x <= 255) ? 1 : 2; return 0;
        }
        return ParsingError;
    }

    int term(const std::string& t, Val& v) {
        if (t.empty()) return MissingOperand;
        if (isIdStart(t[0])) {
            for (char c : t) if (!isIdChar(c)) return ParsingError;
            auto f = labels.find(t);
            if (f != labels.end()) { v.value = f->second; v.size = 2; v.symbol = true; return 0; }
            if (!finalPass) { v.value = 0; v.size = 2; v.symbol = true; return 0; }   // may be defined further down
            return UnknownLabel;
        }
        return number(t, v);
    }

    // value expression: [<|>]term[+|-number]. halves = allow the < and > prefixes
    int eval(const std::string& in, Val& v, bool halves) {
        std::string s = in;
        if (s.empty()) return MissingOperand;
        if (s[0] == '\'') {                                    // 'c'
            if (s.size() == 3 && s[2] == '\'') { v.value = (unsigned char)s[1]; v.size = 1; return 0; }
            return ParsingError;
        }
        for (char c : s) if (c == ' ' || c == '\t') return InvalidSpaces;
        char half = 0;
        if (s[0] == '<' || s[0] == '>') { if (!halves) return ParsingError; half = s[0]; s = s.substr(1); if (s.empty()) return MissingOperand; }
        size_t k = s.find_first_of("+-", 1);
        std::string base = k == std::string::npos ? s : s.substr(0, k);
        int e = term(base, v); if (e) return e;
        if (k != std::string::npos) {
            Val o; e = number(s.substr(k + 1), o); if (e) return e;
            if (o.value < 0) return ParsingError;
            long x = (long)v.value + (s[k] == '+' ? o.value : -o.value);
            if (x < -32768 || x > 65535) return OperandOutOfRange;
            v.value = (int)x; if (!v.symbol) v.size = (x >= -128 && x <= 255) ? 1 : 2;
        }
        if (half) { v.value = half == '<' ? (v.value & 255) : ((v.value >> 8) & 255); v.size = 1; v.symbol = false; }
        return 0;
    }

    // ---- directives ----
    static std::vector<std::string> splitList(const std::string& s) {
        std::vector<std::string> r; std::string cur; bool q = false;
        for (size_t i = 0; i < s.size(); i++) {
            char c = s[i];
            if (c == '"') q = !q;
            else if (!q && c == '\'' && i + 2 < s.size() && s[i + 2] == '\'') { cur += s.substr(i, 3); i += 2; continue; }
            if (c == ',' && !q) { r.push_back(trim(cur)); cur.clear(); } else cur += c;
        }
        r.push_back(trim(cur)); return r;
    }

    void directive(int ln, const std::string& s, Item& it) {
        size_t i = 1; while (i < s.size() && isalpha((unsigned char)s[i])) i++;
        std::string d = upper(s.substr(1, i - 1)), rest = trim(s.substr(i));
        if (d == "ORG") {
            if (rest.empty()) { fail(ln, MissingOperand); return; }
            Val v; int e = eval(rest, v, false); if (!e && (v.value < 0 || v.value > 0xffff)) e = OperandOutOfRange;
            if (e) { fail(ln, e); return; }
            pc = v.value; it.addr = pc; it.shown = true; return;
        }
        if (d == "BYTE" || d == "DB" || d == "WORD" || d == "DW") {
            bool word = d == "WORD" || d == "DW";
            if (rest.empty()) { fail(ln, MissingOperand); return; }
            std::vector<uint8_t> out;
            for (const std::string& t : splitList(rest)) {
                if (t.empty()) { fail(ln, MissingOperand); return; }
                if (!word && t[0] == '"') {
                    if (t.size() < 2 || t.back() != '"') { fail(ln, ParsingError); return; }
                    for (size_t k = 1; k + 1 < t.size(); k++) { if ((unsigned char)t[k] >= 0x80 || t[k] == '"') { fail(ln, ParsingError); return; } out.push_back((uint8_t)t[k]); }
                    continue;
                }
                Val v; int e = eval(t, v, !word); if (e) { fail(ln, e); return; }
                if (word) { if (v.value < -32768 || v.value > 65535) { fail(ln, OperandOutOfRange); return; } out.push_back(v.value & 255); out.push_back((v.value >> 8) & 255); }
                else { if (v.value < -128 || v.value > 255) { fail(ln, OperandOutOfRange); return; } out.push_back(v.value & 255); }
            }
            emit(ln, out, it); return;
        }
        fail(ln, UnknownDirective);
    }

    // ---- instructions ----
    // Reads ",X" / ",Y" style register text: r must be exactly one register letter (any case), optionally followed by spaces and trailing junk.
    static int regSuffix(const std::string& r0, char& reg) {
        std::string r = trim(r0); size_t i = 0; while (i < r.size() && isalnum((unsigned char)r[i])) i++;
        std::string tok = upper(r.substr(0, i));
        if (tok != "X" && tok != "Y") return ParsingError;
        reg = tok[0];
        return trim(r.substr(i)).empty() ? 0 : TrailingText;
    }

    int instruction(const std::string& s, std::vector<uint8_t>& out) {
        size_t i = 0; while (i < s.size() && isalpha((unsigned char)s[i])) i++;
        if (i == 0) return ParsingError;
        if (i != 3 || (i < s.size() && (s[i] == '_' || s[i] == '@'))) return InvalidInstruction;
        std::string name = canonicalName(upper(s.substr(0, 3)));
        if (!knownName(name)) return InvalidInstruction;
        if (i < s.size() && s[i] == '*') i++;
        std::string o = trim(s.substr(i));
        auto put = [&](int op, int b1, int b2) { out.push_back((uint8_t)op); if (b1 >= 0) out.push_back((uint8_t)b1); if (b2 >= 0) out.push_back((uint8_t)b2); };

        if (o.empty()) {
            int op = name == "NOP" ? 0xEA : findOp(name, Mode::Imp);
            if (op < 0) op = findOp(name, Mode::Acc);
            if (op < 0) return MissingOperand;
            put(op, -1, -1); return 0;
        }
        if (upper(o) == "A" && !labels.count(o)) {
            int op = findOp(name, Mode::Acc); if (op < 0) return InvalidInstruction;
            put(op, -1, -1); return 0;
        }
        if (o[0] == '#') {
            Val v; int e = eval(trim(o.substr(1)), v, true); if (e) return e;
            if (v.value < -128 || v.value > 255) return OperandOutOfRange;
            int op = findOp(name, Mode::Imm); if (op < 0) return InvalidInstruction;
            put(op, v.value & 255, -1); return 0;
        }
        if (o[0] == '(') {
            size_t close = o.find(')'); if (close == std::string::npos) return ParsingError;
            std::string inner = o.substr(1, close - 1), after = trim(o.substr(close + 1));
            size_t comma = inner.find(',');
            Mode m; std::string expr; char reg = 0;
            if (comma != std::string::npos) {
                int e = regSuffix(inner.substr(comma + 1), reg); if (e) return e;
                if (reg != 'X') return ParsingError;
                if (!after.empty()) return TrailingText;
                m = Mode::IndX; expr = trim(inner.substr(0, comma));
            } else if (after.empty()) { m = Mode::Ind; expr = trim(inner); }
            else if (after[0] == ',') {
                int e = regSuffix(after.substr(1), reg); if (e) return e;
                if (reg != 'Y') return ParsingError;
                m = Mode::IndY; expr = trim(inner);
            } else return TrailingText;
            Val v; int e = eval(expr, v, false); if (e) return e;
            if (m == Mode::Ind) { if (v.value < 0 || v.value > 0xffff) return OperandOutOfRange; }
            else if (v.value < 0 || v.value > 255) return OperandOutOfRange;
            int op = findOp(name, m); if (op < 0) return InvalidInstruction;
            if (m == Mode::Ind) put(op, v.value & 255, v.value >> 8); else put(op, v.value, -1);
            return 0;
        }
        // plain: expr  /  expr,X  /  expr,Y
        size_t comma = o.find(','); char reg = 0;
        std::string expr = trim(comma == std::string::npos ? o : o.substr(0, comma));
        if (comma != std::string::npos) { int e = regSuffix(o.substr(comma + 1), reg); if (e) return e; }
        Val v; int e = eval(expr, v, false); if (e) return e;

        if (hasMode(name, Mode::Rel)) {
            if (reg) return InvalidInstruction;
            int off;
            if (v.size == 1) off = v.value & 255;                      // a one byte operand is the raw offset
            else {
                int gap = v.value - (pc + 2);
                if (finalPass && (gap < -128 || gap > 127)) return OutOfRangeJump;
                off = finalPass ? (gap & 255) : 0;
            }
            put(findOp(name, Mode::Rel), off, -1); return 0;
        }
        Mode zp = reg == 'X' ? Mode::ZpX : reg == 'Y' ? Mode::ZpY : Mode::Zp, ab = reg == 'X' ? Mode::AbsX : reg == 'Y' ? Mode::AbsY : Mode::Abs;
        if (v.size == 1 && hasMode(name, zp)) { put(findOp(name, zp), v.value & 255, -1); return 0; }
        if (hasMode(name, ab)) { int w = v.value & 0xffff; put(findOp(name, ab), w & 255, w >> 8); return 0; }   // a byte operand without a zero page form is widened
        if (hasMode(name, zp)) return OperandOutOfRange;
        return InvalidInstruction;
    }
};

}  // namespace

Result assemble(const std::string& source, int startAddr) {
    std::vector<std::string> lines; std::string cur;
    for (size_t i = 0; i < source.size(); i++) {
        char c = source[i];
        if (c == '\r') { if (i + 1 < source.size() && source[i + 1] == '\n') i++; lines.push_back(cur); cur.clear(); }
        else if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty() || lines.empty()) lines.push_back(cur);
    startAddr &= 0xffff;

    buildOps();
    Asm a;
    a.finalPass = false; a.run(lines, startAddr);                    // pass 1: find the labels (a forward reference counts as a 16 bit address)
    a.labels = a.res.labels; a.res.labels.clear();
    a.finalPass = true; a.run(lines, startAddr);                     // pass 2: assemble for real
    Result r = std::move(a.res);
    for (const Item& it : r.items) {
        if (it.bytes.empty()) continue;
        if (r.segments.empty() || r.segments.back().addr + (int)r.segments.back().bytes.size() != it.addr) { Segment sg; sg.addr = it.addr; r.segments.push_back(sg); }
        r.segments.back().bytes.insert(r.segments.back().bytes.end(), it.bytes.begin(), it.bytes.end());
        r.total += (int)it.bytes.size();
    }
    return r;
}

}  // namespace asm6502
