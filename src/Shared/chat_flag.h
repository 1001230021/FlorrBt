#pragma once
#include <cstdint>

enum class EChatFlag : std::uint8_t
{
    Global = 0,
    Local = 1,
    Server = 2,
    Whisper = 3,
    Squad = 4,
};
