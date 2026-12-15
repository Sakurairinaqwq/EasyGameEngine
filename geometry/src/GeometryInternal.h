#pragma once

#include <EGEGeometry.h>

#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace EGE::geometry {

using Mesh = GeometryMeshChunk;
using Bytes = std::span<const std::uint8_t>;
constexpr std::size_t TextureSlots = 18;

[[noreturn]] inline void fail(const std::string& reason) {
    throw std::runtime_error("EGE geometry: " + reason);
}

void normalize(GeometryVertex& vertex);
void validate(const Mesh& mesh, bool binary);
void checkUtf8(std::string_view text);
std::vector<Mesh> loadXML(std::string_view text);

} // namespace EGE::geometry
