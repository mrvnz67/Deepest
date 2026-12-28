#pragma once
#include <array>
#include <cstddef>
#include <string>

namespace di::multibot {

inline std::string ObfDecode(const char* enc, std::size_t n) {
    volatile unsigned char seed = 0x5A;
    const unsigned char k = seed;
    std::string out(n, '\0');
    for (std::size_t i = 0; i < n; ++i)
        out[i] = static_cast<char>(enc[i] ^ static_cast<unsigned char>(k + i * 131));
    return out;
}

template <std::size_t N>
constexpr std::array<char, N> ObfEnc(const char (&s)[N]) {
    std::array<char, N> out{};
    for (std::size_t i = 0; i < N; ++i)
        out[i] = static_cast<char>(s[i] ^ static_cast<unsigned char>((0x5A + i * 131) & 0xFF));
    return out;
}

}  // namespace di::multibot

#define OBF(s)                                                                                 \
    ([]() {                                                                                    \
        static constexpr auto e_ = di::multibot::ObfEnc(s);                                    \
        return di::multibot::ObfDecode(e_.data(), sizeof(s) - 1);                              \
    }())
