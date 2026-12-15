#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace EGE {

class BinaryXMLFile {
public:
    // Signature probe only. Decode validates the complete file and throws std::runtime_error.
    static bool IsBinaryXML(std::span<const std::uint8_t> bytes);
    static std::string Decode(std::span<const std::uint8_t> bytes);

    // UTF-8 XML subset (see README): one leading text field per element, no DTD.
    // Writes the linked-attribute format, UTF-16LE pool, 32-bit indices.
    static std::vector<std::uint8_t> Encode(std::string_view xml);
};

} // namespace EGE
