#include "GeometryInternal.h"

#include <tinyxml2.h>

#include <charconv>
#include <cmath>
#include <initializer_list>

namespace EGE {
namespace geometry {
namespace {

using Element = tinyxml2::XMLElement;
using Printer = tinyxml2::XMLPrinter;

const char* required(const Element& node, const char* key) {
    const char* value = node.Attribute(key);
    if (!value) fail(std::string("missing XML attribute ") + key);
    return value;
}

std::string_view numberText(const Element& node, const char* key) {
    std::string_view text = required(node, key);
    const auto start = text.find_first_not_of(" \t\r\n");
    if (start == text.npos) fail(std::string("empty XML number: ") + key);
    text = text.substr(start, text.find_last_not_of(" \t\r\n") + 1 - start);
    if (text.front() == '+' && text.size() > 1 && text[1] != '-') text.remove_prefix(1);
    return text;
}

float real(const Element& node, const char* key) {
    auto text = numberText(node, key);
    float value{};
    const auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value))
        fail(std::string("invalid XML float: ") + key);
    return value;
}

template<class T>
T integer(const Element& node, const char* key) {
    auto text = numberText(node, key);
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) text.remove_prefix(2);
    T value{};
    const auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value, hex ? 16 : 10);
    if (result.ec != std::errc{} || result.ptr != end)
        fail(std::string("invalid XML integer: ") + key);
    return value;
}

bool boolean(std::string_view text) {
    if (text == "true" || text == "1" || text == "True" || text == "TRUE") return true;
    if (text == "false" || text == "0" || text == "False" || text == "FALSE") return false;
    fail("invalid XML boolean: is_transparent");
}

std::uint32_t vertexType(const Element& node) {
    std::uint32_t type = Mesh::Color;
    auto group = [&](std::uint32_t flag, std::initializer_list<const char*> keys) {
        std::size_t present = 0;
        for (auto key : keys) present += node.Attribute(key) != nullptr;
        if (present && present != keys.size()) fail(std::string("partial XML vertex group: ") + *keys.begin());
        if (present) type |= flag;
    };
    group(Mesh::Position, {"posx", "posy", "posz"});
    group(Mesh::Normal, {"nx", "ny", "nz"});
    group(Mesh::UV, {"u", "v"});
    group(Mesh::UV2, {"u1", "v1"});
    group(Mesh::Tangent, {"tx", "ty", "tz"});
    if (node.FirstChildElement("skin")) type |= Mesh::Skin;
    return type;
}

GeometryVertex readVertex(const Element& node, std::uint32_t type) {
    GeometryVertex v;
    if (type & Mesh::Position) {
        v.x = real(node, "posx"); v.y = real(node, "posy"); v.z = real(node, "posz");
    }
    if (node.Attribute("color")) {
        // Signed 32-bit BXML scalars can also appear as negative decimals after decoding.
        if (numberText(node, "color").front() == '-')
            v.color = static_cast<std::uint32_t>(integer<std::int32_t>(node, "color"));
        else
            v.color = integer<std::uint32_t>(node, "color");
    }
    if (type & Mesh::Normal) {
        v.nx = real(node, "nx"); v.ny = real(node, "ny"); v.nz = real(node, "nz");
        normalize(v);
    }
    if (type & Mesh::UV) { v.u = real(node, "u"); v.v = real(node, "v"); }
    if (type & Mesh::UV2) { v.u1 = real(node, "u1"); v.v1 = real(node, "v1"); }
    std::size_t slot = 0;
    for (auto skin = node.FirstChildElement("skin"); skin; skin = skin->NextSiblingElement("skin")) {
        if (slot >= v.bones.size()) fail("more than four skin entries on vertex");
        v.bones[slot] = integer<std::uint8_t>(*skin, "bone");
        v.weights[slot] = real(*skin, "weight");
        ++slot;
    }
    if (type & Mesh::Tangent) {
        v.tx = real(node, "tx"); v.ty = real(node, "ty"); v.tz = real(node, "tz");
    }
    return v;
}

Mesh readMesh(const Element& node) {
    if (std::string_view(node.Name()) != "mesh") fail("expected XML mesh element");
    Mesh mesh;
    mesh.name = required(node, "name");
    if (const char* texture = node.Attribute("texname")) mesh.texture = texture;
    for (std::size_t i = 1; i < TextureSlots; ++i) {
        const auto key = "texname" + std::to_string(i);
        const char* texture = node.Attribute(key.c_str());
        if (!texture) break;
        mesh.extraTextures.emplace_back(texture);
    }
    while (!mesh.extraTextures.empty() && mesh.extraTextures.back().empty()) mesh.extraTextures.pop_back();
    if (const char* flag = node.Attribute("is_transparent")) mesh.transparent = boolean(flag);

    const auto vertices = node.FirstChildElement("vertices");
    if (!vertices || !vertices->FirstChildElement() || vertices->NextSiblingElement("vertices"))
        fail("expected one nonempty XML vertices list");
    mesh.vertexType = vertexType(*vertices->FirstChildElement());
    for (auto v = vertices->FirstChildElement(); v; v = v->NextSiblingElement()) {
        const auto type = vertexType(*v);
        // A skinned mesh can have unweighted vertices after the first.
        if (type != mesh.vertexType && (type | Mesh::Skin) != mesh.vertexType)
            fail("inconsistent XML vertex declaration");
        if (type == Mesh::Color && !v->Attribute("color") && mesh.vertexType == Mesh::Color)
            fail("empty XML vertex");
        mesh.vertices.push_back(readVertex(*v, type));
    }
    if (const auto indices = node.FirstChildElement("indexes")) {
        if (!indices->FirstChildElement() || indices->NextSiblingElement("indexes"))
            fail("empty or duplicate XML indexes list");
        for (auto i = indices->FirstChildElement(); i; i = i->NextSiblingElement())
            mesh.indices.push_back(integer<std::uint16_t>(*i, "value"));
    }
    validate(mesh, false);
    return mesh;
}

void attribute(Printer& out, const char* key, const std::string& value) {
    checkUtf8(value);
    for (unsigned char ch : value) {
        if (ch < 0x20) fail("control character in XML name or texture");
    }
    out.PushAttribute(key, value.c_str());
}

void attribute(Printer& out, const char* key, float value) {
    if (!std::isfinite(value)) fail("non-finite vertex component");
    char buffer[48];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer) - 1, value);
    if (result.ec != std::errc{}) fail("cannot format XML float");
    *result.ptr = '\0';
    out.PushAttribute(key, buffer);
}

void writeVertex(Printer& out, const GeometryVertex& v, std::uint32_t type) {
    out.OpenElement("vertex");
    if (type & Mesh::Position) {
        attribute(out, "posx", v.x); attribute(out, "posy", v.y); attribute(out, "posz", v.z);
    }
    if (type & Mesh::Color) out.PushAttribute("color", v.color);
    if (type & Mesh::Normal) {
        attribute(out, "nx", v.nx); attribute(out, "ny", v.ny); attribute(out, "nz", v.nz);
    }
    if (type & Mesh::UV) { attribute(out, "u", v.u); attribute(out, "v", v.v); }
    if (type & Mesh::UV2) { attribute(out, "u1", v.u1); attribute(out, "v1", v.v1); }
    if (type & Mesh::Tangent) {
        attribute(out, "tx", v.tx); attribute(out, "ty", v.ty); attribute(out, "tz", v.tz);
    }
    if ((type & Mesh::Skin) == Mesh::Skin) {
        for (std::size_t i = 0; i < v.bones.size(); ++i) {
            out.OpenElement("skin");
            out.PushAttribute("bone", static_cast<unsigned>(v.bones[i]));
            attribute(out, "weight", v.weights[i]);
            out.CloseElement();
        }
    }
    out.CloseElement();
}

void writeMesh(Printer& out, const Mesh& mesh) {
    validate(mesh, false);
    out.OpenElement("mesh");
    attribute(out, "name", mesh.name);
    attribute(out, "texname", mesh.texture);
    for (std::size_t i = 0; i < mesh.extraTextures.size(); ++i) {
        const auto key = "texname" + std::to_string(i + 1);
        attribute(out, key.c_str(), mesh.extraTextures[i]);
    }
    out.PushAttribute("is_transparent", mesh.transparent ? 1 : 0);
    out.OpenElement("vertices");
    for (const auto& v : mesh.vertices) writeVertex(out, v, mesh.vertexType);
    out.CloseElement();
    if (!mesh.indices.empty()) {
        out.OpenElement("indexes");
        for (auto index : mesh.indices) {
            out.OpenElement("index");
            out.PushAttribute("value", static_cast<unsigned>(index));
            out.CloseElement();
        }
        out.CloseElement();
    }
    out.CloseElement();
}

} // namespace

std::vector<Mesh> loadXML(std::string_view text) {
    checkUtf8(text);
    tinyxml2::XMLDocument doc;
    if (text.empty() || doc.Parse(text.data(), text.size()) != tinyxml2::XML_SUCCESS) fail("invalid XML");
    auto root = doc.RootElement();
    if (!root || root->NextSiblingElement()) fail("expected one XML root element");
    std::vector<Mesh> meshes;
    // The sample iterates root's children. Accept a single bare mesh as a convenience too.
    auto node = std::string_view(root->Name()) == "mesh" ? root : root->FirstChildElement();
    for (; node; node = node->NextSiblingElement()) meshes.push_back(readMesh(*node));
    if (meshes.empty()) fail("no XML meshes");
    return meshes;
}

} // namespace geometry

std::string GeometryFile::DumpToXMLString(std::span<const GeometryMeshChunk> meshes) {
    if (meshes.empty()) geometry::fail("no meshes to write");
    tinyxml2::XMLPrinter out;
    out.OpenElement("root");
    for (const auto& mesh : meshes) geometry::writeMesh(out, mesh);
    out.CloseElement();
    return out.CStr();
}

} // namespace EGE
