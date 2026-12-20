#pragma once
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

inline bool ParseFiniteFloatText(std::string_view text, float& out)
{
    std::string value(text);
    if (value.empty()) return false;

    char* end = nullptr;
    errno = 0;
    const float parsed = std::strtof(value.c_str(), &end);
    if (end != value.c_str() + value.size() || errno == ERANGE || !std::isfinite(parsed)) return false;
    out = parsed;
    return true;
}

inline bool ParseStrictIntText(std::string_view text, int& out)
{
    std::string value(text);
    if (value.empty()) return false;

    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(value.c_str(), &end, 10);
    if (end != value.c_str() + value.size() || errno == ERANGE || parsed < std::numeric_limits<int>::min() ||
        parsed > std::numeric_limits<int>::max())
        return false;
    out = static_cast<int>(parsed);
    return true;
}
