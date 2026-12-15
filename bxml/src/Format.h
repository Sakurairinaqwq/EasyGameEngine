#pragma once

#include <EGEBinaryXML.h>

#include <cstddef>
#include <stdexcept>

namespace EGE::bxml {

using Byte = std::uint8_t;
using Index = std::uint32_t;
constexpr Index none = 0xffffffffu;
constexpr Index stringType = 0x10000001;
constexpr std::size_t maxBytes = 64 * 1024 * 1024;
constexpr std::size_t maxUnits = 16 * 1024 * 1024;
constexpr std::size_t maxStrings = 524288;
constexpr std::size_t maxAttributes = 524288;
constexpr std::size_t maxElements = 262144;
constexpr std::size_t maxPerElement = 4096;
constexpr unsigned maxDepth = 128;

struct Error : std::runtime_error {
    explicit Error(const char* message) : std::runtime_error(std::string("Bxml: ") + message) {}
};

inline void require(bool ok, const char* message) {
    if (!ok) throw Error(message);
}

// XML 1.0 Char. NUL is only a separator in the wire string table.
inline void checkChar(Index c) {
    require(c == 9 || c == 10 || c == 13 || (c >= 32 && c <= 0xd7ff) ||
            (c >= 0xe000 && c <= 0xfffd) || (c >= 0x10000 && c <= 0x10ffff),
            "invalid XML character");
}

inline Index nextChar(std::string_view& input) {
    require(!input.empty(), "truncated UTF-8");
    const auto first = static_cast<Byte>(input.front());
    input.remove_prefix(1);
    if (first < 0x80) {
        checkChar(first);
        return first;
    }
    require(first >= 0xc2 && first <= 0xf4, "invalid UTF-8 lead byte");
    const int count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    Index value = first & (0x3fu >> count);
    for (int i = 0; i < count; ++i) {
        require(!input.empty(), "truncated UTF-8");
        const auto byte = static_cast<Byte>(input.front());
        require((byte & 0xc0) == 0x80, "invalid UTF-8 continuation");
        value = (value << 6) | (byte & 0x3f);
        input.remove_prefix(1);
    }
    require(value >= (count == 1 ? 0x80u : count == 2 ? 0x800u : 0x10000u), "overlong UTF-8");
    checkChar(value);
    return value;
}

inline void appendChar(std::string& out, Index c) {
    checkChar(c);
    if (c < 0x80) {
        out += static_cast<char>(c);
        return;
    }
    if (c >= 0x10000) {
        out += static_cast<char>(0xf0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 63));
    } else if (c >= 0x800) {
        out += static_cast<char>(0xe0 | (c >> 12));
    } else {
        out += static_cast<char>(0xc0 | (c >> 6));
    }
    if (c >= 0x800) out += static_cast<char>(0x80 | ((c >> 6) & 63));
    out += static_cast<char>(0x80 | (c & 63));
}

inline void checkName(std::string_view name) {
    require(!name.empty(), "empty XML name");
    bool first = true;
    while (!name.empty()) {
        const Index c = nextChar(name);
        const auto between = [c](Index a, Index b) { return a <= c && c <= b; };
        const bool start = c == ':' || c == '_' || between('A', 'Z') || between('a', 'z') ||
            between(0xc0, 0xd6) || between(0xd8, 0xf6) || between(0xf8, 0x2ff) ||
            between(0x370, 0x37d) || between(0x37f, 0x1fff) || between(0x200c, 0x200d) ||
            between(0x2070, 0x218f) || between(0x2c00, 0x2fef) || between(0x3001, 0xd7ff) ||
            between(0xf900, 0xfdcf) || between(0xfdf0, 0xfffd) || between(0x10000, 0xeffff);
        require(start || (!first && (c == '-' || c == '.' || between('0', '9') || c == 0xb7 ||
                 between(0x300, 0x36f) || between(0x203f, 0x2040))), "invalid XML name");
        first = false;
    }
}

struct Element {
    Index name, text;
    Index attribute = none, parent = none, previous = none, next = none, child = none;
};

} // namespace EGE::bxml
