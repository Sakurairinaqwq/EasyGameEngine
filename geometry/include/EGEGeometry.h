#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace EGE {

struct GeometryVertex {
    float x = 0, y = 0, z = 0, u = 0, v = 0;
    std::uint32_t color = 0xffffffffu; // 0xAARRGGBB
    float nx = 0, ny = 0, nz = 0;
    float u1 = 0, v1 = 0;
    std::array<std::uint8_t, 4> bones{};
    std::array<float, 4> weights{};
    float tx = 0, ty = 0, tz = 0;
};

struct GeometryMeshChunk {
    // Stream declaration. Skin is the pair of bone-index and weight bits.
    enum : std::uint32_t {
        Position = 0x01, Color = 0x02, Normal = 0x08, UV = 0x10,
        UV2 = 0x20, Skin = 0xc0, Tangent = 0x100
    };

    std::string name, texture; // UTF-8; texture is texname (slot 0)
    std::vector<GeometryVertex> vertices;
    std::vector<std::uint16_t> indices;
    std::vector<std::string> extraTextures; // texname1 ... texname17
    bool transparent = false;
    std::uint32_t vertexType = Position | Color | UV;
};

class GeometryFile {
public:
    // Geom or text XML; decode BXML before calling. Format errors throw std::runtime_error.
    static std::vector<GeometryMeshChunk> LoadFromStream(std::span<const std::uint8_t> bytes);

    // Geom 1.0.0.2 stores exactly one mesh. XML can contain several.
    static std::vector<std::uint8_t> SaveToStream(const GeometryMeshChunk& mesh);
    static std::string DumpToXMLString(std::span<const GeometryMeshChunk> meshes);
};

} // namespace EGE
