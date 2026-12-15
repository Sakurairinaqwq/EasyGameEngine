#include <EGEGeometry.h>

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using File = EGE::GeometryFile;
using Mesh = EGE::GeometryMeshChunk;
using Bytes = std::vector<std::uint8_t>;

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("check failed: " #expr); } while (false)

template<class F>
void rejects(F f) {
    try { f(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("expected std::runtime_error");
}

std::vector<Mesh> xml(std::string_view text) {
    return File::LoadFromStream({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

// Independent fixture: 480-byte output of ARM SaveToStream with a synthetic mesh
// and a zero-initialized memory stream. See README for the hash and emulation scope.
Bytes armFixture() {
    Bytes data{'G','e','o','m', 1,0,0,0, 0,0,2,0};
    data.resize(264, 0xdd);
    data.insert(data.end(), {
        2,4,0,0,0,'M',0,0x51,0x7f,0,0,0, 18,0,0,0,
        2,2,0,0,0,'a',0, 2,6,0,0,0,'U',0,'V',0,'2',0
    });
    for (unsigned i = 0; i < 16; ++i) data.insert(data.end(), {2,0,0,0,0});
    data.insert(data.end(), {
        0,0, 1,0,0,0, 1,0,0,0, 0xfb,1,0,0,
        0,0,0x80,0x3f, 0,0,0,0xc0, 0,0,0x60,0x40, 0x10,0x20,0x40,0x80,
        0,0,0,0, 0,0,0,0, 0,0,0x80,0x3f, 0,0,0x80,0x3e,
        0,0,0x40,0x3f, 0,0,0x80,0xbf, 0,0,0,0x40, 1,2,3,4,
        0,0,0x80,0x3e, 0,0,0,0x3f, 0,0,0,0x3e, 0,0,0,0x3e,
        0,0,0x80,0x3f, 0,0,0,0, 0,0,0,0, 3,0,0,0, 0,0,0,0,0,0,0,0
    });
    CHECK(data.size() == 480);
    return data;
}

void binary() {
    const auto data = armFixture();
    const auto meshes = File::LoadFromStream(data);
    CHECK(meshes.size() == 1);
    const auto& m = meshes.front();
    CHECK(m.name == "M\xe7\xbd\x91" && m.texture == "a" && m.transparent);
    CHECK(m.extraTextures.size() == 1 && m.extraTextures[0] == "UV2");
    CHECK(m.vertexType == 0x1fb && m.vertices.size() == 1 && m.indices.size() == 3);
    const auto& v = m.vertices[0];
    CHECK(v.x == 1 && v.y == -2 && v.z == 3.5f && v.color == 0x80402010);
    CHECK(v.nz == 1 && v.u == .25f && v.v == .75f && v.u1 == -1 && v.v1 == 2);
    CHECK(v.bones[0] == 1 && v.bones[3] == 4 && v.weights[1] == .5f && v.weights[3] == .125f);
    CHECK(v.tx == 1 && v.ty == 0 && v.tz == 0);
    CHECK(File::SaveToStream(m) == data);
    CHECK(File::SaveToStream(xml(File::DumpToXMLString(meshes)).at(0)) == data);
    CHECK(File::LoadFromStream(std::span(data).first(478)).at(0).indices.size() == 3);

    auto extraFlag = data;
    extraFlag[388] = 0xff; // 0x1ff has a larger memory stride, same wire stride
    CHECK(File::SaveToStream(File::LoadFromStream(extraFlag).at(0)) == extraFlag);
    auto partial = data;
    partial[388] = 0x7b; // 0x17b: no weight bit, no skin bytes at all
    partial.erase(partial.begin() + 436, partial.begin() + 456);
    const auto noSkin = File::LoadFromStream(partial).at(0);
    CHECK(noSkin.vertices[0].tx == 1 && noSkin.vertices[0].weights[0] == 0);
    CHECK(File::SaveToStream(noSkin) == partial);

    for (std::uint8_t build = 0; build <= 1; ++build) {
        auto legacy = data;
        legacy[10] = build;
        if (!build) legacy.erase(legacy.begin() + 456, legacy.begin() + 468);
        legacy.erase(legacy.begin() + 388, legacy.begin() + 392);
        for (int i = 0; i < 4 + build; ++i) legacy.insert(legacy.begin() + 388, {1,0,0,0});
        const auto old = File::LoadFromStream(legacy).at(0);
        CHECK(old.vertexType == (build ? 0x1fbu : 0xfbu));
        CHECK(old.vertices.at(0).weights[1] == .5f && old.vertices[0].tx == build);
    }

    // Two different compact string tags, one texture, position only, no tail padding.
    Bytes shortMesh(data.begin(), data.begin() + 264);
    shortMesh.insert(shortMesh.end(), {
        1, 3,0,0,0, 0xe7,0xbd,0x91, 1,0,0,0, 0, 1,0,0,0, 'x',0xab,0xcd,
        0,0,0,0, 1,0,0,0, 1,0,0,0, 0,0,0x80,0x3f, 0,0,0,0, 0,0,0,0, 1,0,0,0,0,0
    });
    const auto compact = File::LoadFromStream(shortMesh).at(0);
    CHECK(compact.name == "\xe7\xbd\x91" && compact.texture == "x" && !compact.transparent);
    CHECK(compact.vertices.at(0).x == 1 && compact.vertices[0].color == 0xffffffffu);

    for (std::size_t n = 0; n < 478; ++n) rejects([&] { File::LoadFromStream(std::span(data).first(n)); });
    for (auto offset : {264, 272, 276, 387, 391, 471, 472}) {
        auto bad = data;
        bad[offset] = offset == 272 ? 0xd8 : 0xff;
        rejects([&] { File::LoadFromStream(bad); });
    }
    auto bad = data;
    bad[388] = bad[389] = 0; // zero wire stride
    rejects([&] { File::LoadFromStream(bad); });
    bad = data;
    bad.push_back(0);
    rejects([&] { File::LoadFromStream(bad); });
}

void markup() {
    const auto meshes = xml("\xef\xbb\xbf" R"(<root>
        <mesh name="a&amp;b" texname="a&amp;b.png" texname1="" texname2="t2" is_transparent="true">
          <vertices>
            <vertex posx="-1" posy="+2e1" posz="0" u=".2" v=".3" color="0x80ff0012" nx="0" ny="3" nz="4">
              <skin bone="255" weight=".8"/><skin bone="7" weight=".2"/>
            </vertex>
            <vertex posx="0" posy="1" posz="2" u=".5" v="0" nx="0" ny="0" nz="0"/>
            <vertex posx="1" posy="1" posz="2" u="1" v=".5" color="-65536" nx="0" ny="1" nz="0"/>
          </vertices>
          <indexes><index value="0"/><index value="2"/><index value="1"/></indexes>
        </mesh>
        <mesh name="second" texname=""><vertices><vertex posx="2" posy="1" posz="0"/></vertices></mesh>
    </root>)");
    CHECK(meshes.size() == 2 && meshes[1].indices.empty());
    CHECK(meshes[0].name == "a&b" && meshes[0].texture == "a&b.png" && meshes[0].transparent);
    CHECK(meshes[0].extraTextures.at(1) == "t2" && meshes[0].indices.at(1) == 2);
    const auto& v = meshes[0].vertices;
    CHECK(v.size() == 3 && v[0].y == 20 && v[0].color == 0x80ff0012 && v[0].ny == .6f);
    CHECK(v[0].bones[0] == 255 && v[0].weights[1] == .2f && v[1].nx == 1);
    CHECK(v[1].color == 0xffffffffu && v[2].color == 0xffff0000u && v[2].v == .5f);
    auto decoded = xml(File::DumpToXMLString(meshes));
    CHECK(decoded[0].extraTextures == meshes[0].extraTextures && decoded[0].name == meshes[0].name);
    CHECK(decoded[0].vertices[0].color == v[0].color && decoded[1].name == "second");
    auto bin = File::SaveToStream(meshes[0]);
    CHECK(File::LoadFromStream(bin).at(0).indices == meshes[0].indices);
    CHECK(File::LoadFromStream(bin).at(0).vertices[2].color == v[2].color);
    rejects([&] { File::SaveToStream(meshes[1]); });

    Bytes utf16{0xff,0xfe};
    for (char16_t c : std::u16string_view(u"<mesh name='\U0001f642'><vertices><vertex color='1'/></vertices></mesh>")) {
        utf16.push_back(static_cast<std::uint8_t>(c));
        utf16.push_back(static_cast<std::uint8_t>(c >> 8));
    }
    auto bare = File::LoadFromStream(utf16).at(0);
    CHECK(bare.name == "\xf0\x9f\x99\x82" && bare.texture.empty());
    bare.indices = {0};
    CHECK(File::LoadFromStream(File::SaveToStream(bare)).at(0).name == bare.name);
}

void malformed() {
    for (auto text : {"", "<root/>", "<root><other/></root>", "<mesh name='n'/>",
                      "<mesh><vertices><vertex color='1'/></vertices></mesh>",
                      "<mesh name='x'><vertices><vertex posx='0'/></vertices></mesh>"})
        rejects([&] { xml(text); });
    for (auto text : {"<v color='0x100000000'/>", "<v u='nan' v='1'/>", "<v u='1x' v='2'/>",
                      "<v u='0' v='1'/><v color='2'/>", "<v><skin bone='256' weight='1'/></v>"})
        rejects([&] { xml(std::string("<mesh name='n'><vertices>") + text + "</vertices></mesh>"); });
    for (auto text : {"-1", "1", "65536", "0.1"})
        rejects([&] { xml(std::string("<mesh name='n'><vertices><v color='1'/></vertices><indexes><i value='") +
            text + "'/></indexes></mesh>"); });
    auto mesh = File::LoadFromStream(armFixture()).front();
    mesh.vertices[0].x = std::numeric_limits<float>::infinity();
    rejects([&] { File::SaveToStream(mesh); });
    rejects([&] { File::DumpToXMLString({&mesh, 1}); });
    mesh.vertices[0].x = 0;
    mesh.name = "\xc0\x80";
    rejects([&] { File::SaveToStream(mesh); });
}
} // namespace

int main() {
    try {
        binary();
        markup();
        malformed();
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}
