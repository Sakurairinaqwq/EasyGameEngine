#include "GeometryInternal.h"

#include <tinyxml2.h>

#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace EGE {
namespace geometry {
namespace {

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
constexpr std::size_t ReservedBytes = 0x104 - 8;
constexpr std::uint32_t MaxDword = 0xffffffffu;
using Version = std::array<std::uint16_t, 4>;
constexpr Version Current{1, 0, 0, 2};

// Android's AnsiToUtf16 and Utf8ToUtf16 both dispatch to the UTF-8 converter.
std::uint32_t nextUtf8(std::string_view& input) {
    const auto lead = static_cast<std::uint8_t>(input.front());
    input.remove_prefix(1);
    if (lead == 0) fail("embedded NUL in text");
    if (lead < 0x80) return lead;
    if (lead < 0xc2 || lead > 0xf4) fail("invalid UTF-8 lead byte");
    const unsigned count = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
    std::uint32_t cp = lead & (0x3fu >> count);
    for (unsigned i = 0; i < count; ++i) {
        if (input.empty() || (input.front() & 0xc0) != 0x80) fail("invalid UTF-8 continuation");
        cp = (cp << 6) | (input.front() & 0x3f);
        input.remove_prefix(1);
    }
    if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) fail("invalid UTF-8 code point");
    return cp;
}

std::string fromUtf16(Bytes bytes) {
    auto unit = [&]() {
        if (bytes.size() < 2) fail("incomplete UTF-16LE string");
        std::uint32_t value = bytes[0] | (bytes[1] << 8);
        bytes = bytes.subspan(2);
        return value;
    };
    std::string result;
    while (!bytes.empty()) {
        auto cp = unit();
        if (cp >= 0xd800 && cp <= 0xdbff) {
            auto low = unit();
            if (low < 0xdc00 || low > 0xdfff) fail("invalid UTF-16 surrogate pair");
            cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
        } else if (cp == 0 || (cp >= 0xdc00 && cp <= 0xdfff)) {
            fail("invalid UTF-16 code unit");
        }
        char encoded[4];
        int length = 0;
        tinyxml2::XMLUtil::ConvertUTF32ToUTF8(cp, encoded, &length);
        result.append(encoded, static_cast<std::size_t>(length));
    }
    return result;
}

struct Reader {
    Bytes bytes;
    std::size_t offset = 0;

    std::size_t left() const { return bytes.size() - offset; }
    Bytes take(std::size_t count) {
        if (count > left()) fail("truncated Geom at byte " + std::to_string(offset));
        auto field = bytes.subspan(offset, count);
        offset += count;
        return field;
    }
    void align() { take((4 - offset % 4) % 4); }
    std::uint32_t number(unsigned width = 4) {
        auto data = take(width);
        std::uint32_t value = 0;
        for (unsigned i = 0; i < width; ++i) value |= std::uint32_t(data[i]) << (8 * i);
        return value;
    }
    void field(std::uint8_t& value) { value = static_cast<std::uint8_t>(number(1)); }
    void field(std::uint32_t& value) { value = number(); }
    void field(float& value) {
        value = std::bit_cast<float>(number());
        if (!std::isfinite(value)) fail("non-finite vertex component");
    }
    std::string string() {
        const auto encoding = number(1);
        const auto raw = take(number()); // byte length, no terminator or per-string padding
        if (encoding == 2) return fromUtf16(raw);
        if (encoding > 2) fail("unknown Geom string encoding");
        std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
        checkUtf8(text);
        return text;
    }
};

struct Writer {
    std::vector<std::uint8_t> bytes;

    void align() { while (bytes.size() % 4) bytes.push_back(0); }
    void number(std::uint32_t value, unsigned width = 4) {
        for (unsigned i = 0; i < width; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
    void field(std::uint8_t value) { bytes.push_back(value); }
    void field(std::uint32_t value) { number(value); }
    void field(float value) {
        if (!std::isfinite(value)) fail("non-finite vertex component");
        number(std::bit_cast<std::uint32_t>(value));
    }
    void string(std::string_view text) {
        number(2, 1);
        const auto lengthAt = bytes.size();
        number(0);
        while (!text.empty()) {
            auto cp = nextUtf8(text);
            if (cp >= 0x10000) {
                cp -= 0x10000;
                number(0xd800 + (cp >> 10), 2);
                cp = 0xdc00 + (cp & 0x3ff);
            }
            number(cp, 2);
        }
        const auto length = bytes.size() - lengthAt - 4;
        if (length > MaxDword) fail("Geom string too long");
        for (unsigned i = 0; i < 4; ++i) bytes[lengthAt + i] = static_cast<std::uint8_t>(length >> (8 * i));
    }
};

// GeometryMeshChunk::GetVertexTypeByDecl (Thumb 0xa51b8c) has two legacy paths.
std::uint32_t declaration(Reader& in, Version version) {
    if (version >= Current) return in.number();
    std::uint32_t type = Mesh::Color | Mesh::Skin;
    for (auto flag : {Mesh::Position, Mesh::Normal, Mesh::UV, Mesh::UV2}) {
        if (in.number()) type |= flag;
    }
    if (version == Version{1, 0, 0, 1} && in.number()) type |= Mesh::Tangent;
    return type;
}

std::size_t wireStride(std::uint32_t type) {
    // Bit 0x04 and unpaired skin flags affect the ARM memory stride, but
    // neither LoadVerticesInfo nor WriteVerticesInfo transfers those bytes.
    constexpr std::uint32_t known = Mesh::Position | Mesh::Color | 0x04 | Mesh::Normal |
        Mesh::UV | Mesh::UV2 | Mesh::Skin | Mesh::Tangent;
    const std::size_t size = ((type & Mesh::Position) ? 12 : 0) + ((type & Mesh::Color) ? 4 : 0) +
        ((type & Mesh::Normal) ? 12 : 0) + ((type & Mesh::UV) ? 8 : 0) +
        ((type & Mesh::UV2) ? 8 : 0) + ((type & Mesh::Skin) == Mesh::Skin ? 20 : 0) +
        ((type & Mesh::Tangent) ? 12 : 0);
    if (!size || (type & ~known)) fail("unsupported Geom vertex declaration " + std::to_string(type));
    return size;
}

// Share the exact wire order, not the C++ struct layout, between reader and writer.
template<class Stream, class Vertex>
void transfer(Stream& io, std::uint32_t type, Vertex& v) {
    if (type & Mesh::Position) { io.field(v.x); io.field(v.y); io.field(v.z); }
    if (type & Mesh::Color) io.field(v.color);
    if (type & Mesh::Normal) { io.field(v.nx); io.field(v.ny); io.field(v.nz); }
    if (type & Mesh::UV) { io.field(v.u); io.field(v.v); }
    if (type & Mesh::UV2) { io.field(v.u1); io.field(v.v1); }
    if ((type & Mesh::Skin) == Mesh::Skin) {
        for (auto& id : v.bones) io.field(id);
        for (auto& weight : v.weights) io.field(weight);
    }
    if (type & Mesh::Tangent) { io.field(v.tx); io.field(v.ty); io.field(v.tz); }
}

Mesh loadBinary(Bytes bytes) {
    Reader in{bytes, 4}; // magic already checked
    Version version{};
    for (auto& part : version) part = static_cast<std::uint16_t>(in.number(2));
    in.take(ReservedBytes);
    Mesh mesh;
    mesh.name = in.string();
    in.align();
    const auto slots = in.number();
    if (slots > TextureSlots) fail("more than 18 Geom textures");
    if (slots) mesh.texture = in.string();
    for (std::uint32_t i = 1; i < slots; ++i) mesh.extraTextures.push_back(in.string());
    while (!mesh.extraTextures.empty() && mesh.extraTextures.back().empty()) mesh.extraTextures.pop_back();
    in.align();
    mesh.transparent = in.number() != 0;
    const auto count = in.number();
    mesh.vertexType = declaration(in, version);
    const auto size = wireStride(mesh.vertexType);
    if (!count || count > in.left() / size || count > mesh.vertices.max_size()) fail("invalid vertex count");
    Reader vertices{in.take(count * size)};
    in.align();
    const auto indices = in.number();
    if (!indices || indices > in.left() / 2 || indices > mesh.indices.max_size()) fail("invalid index count");
    Reader elements{in.take(std::size_t(indices) * 2)};
    // A final seek can clamp at EOF on streams without physical tail padding.
    if (in.left()) in.align();
    if (in.left()) fail("trailing data after Geom mesh");

    mesh.vertices.resize(count);
    for (auto& v : mesh.vertices) {
        transfer(vertices, mesh.vertexType, v);
        if (mesh.vertexType & Mesh::Normal) normalize(v);
    }
    mesh.indices.resize(indices);
    for (auto& index : mesh.indices) index = static_cast<std::uint16_t>(elements.number(2));
    validate(mesh, true);
    return mesh;
}

} // namespace

void normalize(GeometryVertex& v) {
    const double length = std::hypot(double(v.nx), double(v.ny), double(v.nz));
    if (length == 0) {
        v.nx = 1; // sample's fallback for a zero normal
    } else {
        v.nx = static_cast<float>(v.nx / length);
        v.ny = static_cast<float>(v.ny / length);
        v.nz = static_cast<float>(v.nz / length);
    }
}

void checkUtf8(std::string_view text) {
    while (!text.empty()) nextUtf8(text);
}

void validate(const Mesh& mesh, bool binary) {
    wireStride(mesh.vertexType);
    if (mesh.extraTextures.size() >= TextureSlots) fail("too many textures");
    if (mesh.vertices.empty() || mesh.vertices.size() > MaxDword) fail("invalid vertex count");
    if ((binary && mesh.indices.empty()) || mesh.indices.size() > MaxDword) fail("invalid index count");
    for (auto index : mesh.indices) {
        if (index >= mesh.vertices.size()) fail("index outside vertex array");
    }
}

} // namespace geometry

std::vector<GeometryMeshChunk> GeometryFile::LoadFromStream(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) geometry::fail("empty input");
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (text.starts_with("Geom")) {
        std::vector<GeometryMeshChunk> meshes;
        meshes.push_back(geometry::loadBinary(bytes));
        return meshes;
    }
    if (text.starts_with("\xff\xfe")) return geometry::loadXML(geometry::fromUtf16(bytes.subspan(2)));
    return geometry::loadXML(text);
}

std::vector<std::uint8_t> GeometryFile::SaveToStream(const GeometryMeshChunk& mesh) {
    geometry::validate(mesh, true);
    geometry::Writer out;
    out.bytes = {'G', 'e', 'o', 'm'};
    for (auto part : geometry::Current) out.number(part, 2);
    out.bytes.insert(out.bytes.end(), geometry::ReservedBytes, 0xdd);
    out.string(mesh.name);
    out.align();
    out.number(geometry::TextureSlots);
    out.string(mesh.texture);
    for (const auto& texture : mesh.extraTextures) out.string(texture);
    for (auto i = 1 + mesh.extraTextures.size(); i < geometry::TextureSlots; ++i) out.string({});
    out.align();
    out.number(mesh.transparent ? 1 : 0);
    out.number(static_cast<std::uint32_t>(mesh.vertices.size()));
    out.number(mesh.vertexType);
    for (const auto& v : mesh.vertices) geometry::transfer(out, mesh.vertexType, v);
    out.align();
    out.number(static_cast<std::uint32_t>(mesh.indices.size()));
    for (auto index : mesh.indices) out.number(index, 2);
    out.align();
    return std::move(out.bytes);
}

} // namespace EGE
