#pragma once
#include <charconv>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

namespace alien::editorNumber {

// UI text only. Apple libc++ lacks floating-point from_chars on our deployment target.
template <typename T>
bool parse(std::string_view text, T& value) {
    if (text.empty()) return false;
#if defined(__APPLE__) || defined(ALIEN_TEST_CLASSIC_NUMBERS)
    if constexpr (std::is_floating_point_v<T>) {
        if (text.front() == '+') return false;
        std::istringstream input{std::string(text)};
        input.imbue(std::locale::classic());
        input >> std::noskipws >> value;
        if (input.fail() || !input.eof() || !std::isfinite(value)) return false;
        // Streams can silently round an out-of-range nonzero mantissa to zero.
        return value != 0 || text.substr(0, text.find_first_of("eE")).find_first_of("123456789") == text.npos;
    } else
#endif
    {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value);
    }
}

inline std::string formatPoint(float value) {
#if defined(__APPLE__) || defined(ALIEN_TEST_CLASSIC_NUMBERS)
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output.precision(std::numeric_limits<float>::max_digits10);
    output << value;
    return output.str();
#else
    char buffer[32];
    const auto encoded = std::to_chars(buffer, buffer + sizeof buffer, value);
    return {buffer, encoded.ptr};
#endif
}
} // namespace alien::editorNumber
