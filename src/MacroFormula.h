#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>

// PARITY-34 (format 155): the formula remapper on a rack macro. After the knob, the LFO, the follower, the note envelope and the
// Shaper have moved the macro, an expression bends the result: "x*x" (a slow start), "1-x" (reversed), "abs(sin(t*pi))"
// (a value that also follows the beat). The text is compiled once, when it is set or the project is read, into a short
// list of steps; the audio thread only walks that list (no allocation, no parsing, no recursion).
//
// Names: x (the macro's value, 0 to 1), t (beats since the audio started), s (seconds), pi, e.
// Operators: + - * / ^ and brackets, unary minus.
// Functions: sin cos abs sqrt floor fract exp log (one argument); min max pow (two); clamp (three).
// The result is kept in 0 to 1; a result that is not a number (1/0, sqrt of a negative) leaves the value as it was.
namespace alien {
inline constexpr int maxFormulaChars = 120;
inline constexpr int maxFormulaSteps = 48;
inline constexpr int maxFormulaStack = 16;

struct MacroFormula {
    bool on{};
    std::string text{"x"};

    enum class Op : std::uint8_t { number, x, t, s, add, sub, mul, div, pow, neg, sin, cos, abs, sqrt, floor, fract, exp, log, min, max, clamp };
    struct Step { Op op{Op::number}; float value{}; bool operator==(const Step&) const = default; };
    struct Program { std::array<Step, maxFormulaSteps> steps{}; int count{}; bool ok{}; bool operator==(const Program&) const = default; };

    bool operator==(const MacroFormula& other) const { return on == other.on && text == other.text; }
    bool isDefault() const { return !on && text == "x"; }

    // Compile `source`. `ok` is false (and `error` says why) when it is not a valid, short expression.
    static Program compile(const std::string& source, std::string* error = nullptr) {
        Compiler c{source};
        auto program = c.run();
        if (!program.ok && error != nullptr) *error = c.message;
        return program;
    }
    bool valid() const {
        if (text.empty() || static_cast<int>(text.size()) > maxFormulaChars) return false;
        return compile(text).ok;
    }

    // The macro's value after the formula. `program` is compile(text), made off the audio thread. Audio thread safe.
    static float run(const Program& program, float value, double beats, double seconds) noexcept {
        if (!program.ok) return value;
        float stack[maxFormulaStack];
        int top = 0;
        for (int i = 0; i < program.count; ++i) {
            const auto& step = program.steps[static_cast<std::size_t>(i)];
            switch (step.op) {
            case Op::number: stack[top++] = step.value; break;
            case Op::x: stack[top++] = value; break;
            case Op::t: stack[top++] = static_cast<float>(beats); break;
            case Op::s: stack[top++] = static_cast<float>(seconds); break;
            case Op::add: --top; stack[top - 1] += stack[top]; break;
            case Op::sub: --top; stack[top - 1] -= stack[top]; break;
            case Op::mul: --top; stack[top - 1] *= stack[top]; break;
            case Op::div: --top; stack[top - 1] /= stack[top]; break;
            case Op::pow: --top; stack[top - 1] = std::pow(stack[top - 1], stack[top]); break;
            case Op::neg: stack[top - 1] = -stack[top - 1]; break;
            case Op::sin: stack[top - 1] = std::sin(stack[top - 1]); break;
            case Op::cos: stack[top - 1] = std::cos(stack[top - 1]); break;
            case Op::abs: stack[top - 1] = std::fabs(stack[top - 1]); break;
            case Op::sqrt: stack[top - 1] = std::sqrt(stack[top - 1]); break;
            case Op::floor: stack[top - 1] = std::floor(stack[top - 1]); break;
            case Op::fract: stack[top - 1] -= std::floor(stack[top - 1]); break;
            case Op::exp: stack[top - 1] = std::exp(stack[top - 1]); break;
            case Op::log: stack[top - 1] = std::log(stack[top - 1]); break;
            case Op::min: --top; stack[top - 1] = std::min(stack[top - 1], stack[top]); break;
            case Op::max: --top; stack[top - 1] = std::max(stack[top - 1], stack[top]); break;
            case Op::clamp: top -= 2; stack[top - 1] = std::clamp(stack[top - 1], stack[top], std::max(stack[top], stack[top + 1])); break;
            }
        }
        const float result = stack[0];
        return std::isfinite(result) ? std::clamp(result, 0.0f, 1.0f) : value;
    }

private:
    // A recursive-descent parser that emits postfix steps and tracks the stack's depth, so a program that compiles never
    // underflows or overflows when it runs.
    struct Compiler {
        const std::string& in;
        std::size_t pos{};
        Program program;
        int depth{}, deepest{};
        std::string message;
        bool failed{};
        explicit Compiler(const std::string& source) : in(source) {}

        bool fail(const char* why) { if (!failed) { failed = true; message = why; } return false; }
        void skip() { while (pos < in.size() && std::isspace(static_cast<unsigned char>(in[pos]))) ++pos; }
        bool accept(char c) { skip(); if (pos < in.size() && in[pos] == c) { ++pos; return true; } return false; }
        bool emit(Op op, float value = 0.0f) {
            if (program.count >= maxFormulaSteps) return fail("The formula is too long.");
            program.steps[static_cast<std::size_t>(program.count++)] = {op, value};
            switch (op) {
            case Op::number: case Op::x: case Op::t: case Op::s: ++depth; break;
            case Op::add: case Op::sub: case Op::mul: case Op::div: case Op::pow: case Op::min: case Op::max: --depth; break;
            case Op::clamp: depth -= 2; break;
            default: break;
            }
            deepest = std::max(deepest, depth);
            return deepest <= maxFormulaStack || fail("The formula is nested too deeply.");
        }

        Program run() {
            skip();
            if (in.empty() || static_cast<int>(in.size()) > maxFormulaChars) { fail("A formula is 1 to 120 characters."); return {}; }
            if (expression()) {
                skip();
                if (pos != in.size()) fail("Unexpected text in the formula.");
            }
            if (failed || depth != 1) { if (!failed) message = "The formula does not make one value."; return {}; }
            program.ok = true;
            return program;
        }
        bool expression() {
            if (!term()) return false;
            for (;;) {
                if (accept('+')) { if (!term() || !emit(Op::add)) return false; }
                else if (accept('-')) { if (!term() || !emit(Op::sub)) return false; }
                else return true;
            }
        }
        bool term() {
            if (!unary()) return false;
            for (;;) {
                if (accept('*')) { if (!unary() || !emit(Op::mul)) return false; }
                else if (accept('/')) { if (!unary() || !emit(Op::div)) return false; }
                else return true;
            }
        }
        bool unary() {
            if (accept('-')) return unary() && emit(Op::neg);
            if (accept('+')) return unary();
            return power();
        }
        bool power() {   // right-associative: 2^3^2 is 2^(3^2)
            if (!primary()) return false;
            if (accept('^')) return unary() && emit(Op::pow);
            return true;
        }
        bool primary() {
            skip();
            if (pos >= in.size()) return fail("The formula ends too soon.");
            const char c = in[pos];
            if (c == '(') { ++pos; if (!expression()) return false; return accept(')') || fail("A bracket is not closed."); }
            if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
                std::size_t used = 0;
                float v = 0;
                try { v = std::stof(in.substr(pos), &used); } catch (...) { return fail("A number is not valid."); }
                pos += used;
                return std::isfinite(v) ? emit(Op::number, v) : fail("A number is too large.");
            }
            if (std::isalpha(static_cast<unsigned char>(c))) {
                std::string name;
                while (pos < in.size() && std::isalpha(static_cast<unsigned char>(in[pos]))) name += static_cast<char>(std::tolower(static_cast<unsigned char>(in[pos++])));
                skip();
                if (pos < in.size() && in[pos] == '(') return call(name);
                if (name == "x") return emit(Op::x);
                if (name == "t") return emit(Op::t);
                if (name == "s") return emit(Op::s);
                if (name == "pi") return emit(Op::number, 3.14159265f);
                if (name == "e") return emit(Op::number, 2.71828183f);
                return fail("A name in the formula is not known; use x, t, s, pi or e.");
            }
            return fail("Unexpected text in the formula.");
        }
        bool call(const std::string& name) {
            struct Fn { const char* name; int args; Op op; };
            static constexpr Fn fns[] = {{"sin", 1, Op::sin}, {"cos", 1, Op::cos}, {"abs", 1, Op::abs}, {"sqrt", 1, Op::sqrt}, {"floor", 1, Op::floor},
                                         {"fract", 1, Op::fract}, {"exp", 1, Op::exp}, {"log", 1, Op::log}, {"min", 2, Op::min}, {"max", 2, Op::max},
                                         {"pow", 2, Op::pow}, {"clamp", 3, Op::clamp}};
            const Fn* fn = nullptr;
            for (const auto& f : fns) if (name == f.name) fn = &f;
            if (fn == nullptr) return fail("A function in the formula is not known.");
            ++pos;   // the bracket
            for (int i = 0; i < fn->args; ++i) {
                if (i > 0 && !accept(',')) return fail("A function has too few arguments.");
                if (!expression()) return false;
            }
            if (!accept(')')) return fail("A function has too many arguments, or a bracket is not closed.");
            return emit(fn->op);
        }
    };
};

// The formulas the Plugins page offers (PARITY-34).
struct FormulaPreset { const char* name; const char* text; };
inline constexpr int formulaPresetCount = 7;
inline constexpr std::array<FormulaPreset, formulaPresetCount> formulaPresets{{
    {"Slow start", "x*x"}, {"Fast start", "sqrt(x)"}, {"Reverse", "1-x"}, {"Fold", "abs(x*2-1)"},
    {"Four steps", "floor(x*3.999)/3"}, {"Pulse with the beat", "x*max(0,1-fract(t)*2)"}, {"Breathing", "x*(0.6+0.4*sin(t*pi/2))"}}};
} // namespace alien
