#include <EGEBinaryXML.h>

#include <iostream>
#include <stdexcept>

namespace {
using File = EGE::BinaryXMLFile;
using Bytes = std::vector<std::uint8_t>;
using U32 = std::uint32_t;
constexpr U32 nil = 0xffffffffu;

void check(bool ok, const char* label) {
    if (!ok) throw std::runtime_error(label);
}

template<class F>
void rejects(F operation, const char* label) {
    try { operation(); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error(label);
}

void put(Bytes& out, U32 value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

// Independent of Encode: root in slot 1, sibling order 2 -> 0, attributes 1 -> 0.
// UTF-8 byte pool, 8/16/8-bit indices, packed records, nonzero alignment bytes.
const Bytes compact{
    'B','x','m','l', 1,0,0,1,0, 0,0,0, 15,0,0,0, 17,0,0,0,
    0, 'r',0, 'a',0, 'b',0, 'c',0, 0xe4,0xb8,0xad,'&',0, 'z','z',0, 7,8,9,
    2,0,0,0,
    3, 4,0,9,0, 254,255, 1,0, 255,255,
    2, 1,0,0,16, 5, 255,255, 0,0,
    3,0,0,0,
    6,0, 255,255, 1,2,255,255,
    1,0, 1,0, 255,255,255,2,
    4,5, 255,255, 1,255,0,255
};

void linkedLayout() {
    check(!File::IsBinaryXML({}) && !File::IsBinaryXML(Bytes{'B','x','m'}), "short probe");
    check(!File::IsBinaryXML(Bytes{'B','X','M','L'}), "wrong case");
    check(File::IsBinaryXML(Bytes{'B','x','m','l'}), "signature");
    check(File::Decode(compact) == "<r a=\"\xe4\xb8\xad&amp;\" b=\"-2\"><c>\xe4\xb8\xad&amp;</c><zz/></r>",
          "compact linked layout");
    for (std::size_t n = 0; n < compact.size(); ++n) {
        rejects([n] { File::Decode(std::span(compact).first(n)); }, "truncation");
    }
    const auto bad = [](std::size_t offset, std::uint8_t value, const char* label) {
        auto bytes = compact;
        bytes.at(offset) = value;
        rejects([&] { File::Decode(bytes); }, label);
    };
    bad(0, 'b', "signature");
    bad(4, 2, "value mode");
    bad(5, 1, "encoding mode");
    bad(6, 3, "width");
    bad(12, 14, "pool unit count");
    bad(19, 255, "pool byte count");
    bad(21, '1', "name start");
    bad(29, 0xc0, "UTF-8");
    bad(36, 1, "terminator");
    bad(43, 255, "attribute limit");
    bad(44, 2, "duplicate name");
    bad(45, 7, "type");
    bad(51, 0, "attribute backlink");
    bad(60, 128, "negative string index");
    bad(63, 1, "attribute cycle");
    bad(68, 255, "element limit");
    bad(69, 7, "string index");
    bad(73, 255, "multiple roots");
    bad(75, 2, "sibling cycle");
    bad(79, 2, "attribute index");
    bad(81, 2, "no root");
    bad(84, 255, "disconnected tree");
    bad(91, 3, "element index");
    auto extra = compact;
    extra.push_back(0);
    rejects([&] { File::Decode(extra); }, "trailing data");
}

void scalars(bool linked) {
    Bytes bytes{'B','x','m','l', 1,2,1,0,2, 0,0,0};
    put(bytes, 21);
    put(bytes, 0, 2);
    for (char name = 'a'; name <= 'j'; ++name) {
        put(bytes, name, 2);
        put(bytes, 0, 2);
    }
    put(bytes, 0, 2); // padding
    put(bytes, 9);
    U32 n = 0;
    const auto attr = [&](U32 type, U32 bits, unsigned width, U32 high = 0) {
        put(bytes, ++n, 2);
        put(bytes, type);
        put(bytes, bits, width);
        if (high) put(bytes, high);
        if (linked) {
            put(bytes, n == 1 ? nil : n - 2, 1);
            put(bytes, n == 9 ? nil : n, 1);
        }
    };
    attr(0x00020000, 1, 1);
    attr(0x00050004, 128, 1);
    attr(0x00090004, 32768, 2);
    attr(0x00110004, 0x80000000, 4);
    attr(0x00400004, 255, 1);
    attr(0x00800004, 65535, 2);
    attr(0x01000004, nil, 4);
    const auto floatOffset = bytes.size() + 6;
    attr(0x04000002, 0x3fc00000, 4);
    attr(0x08000002, 0, 4, 0xc0020000);
    put(bytes, 1);
    put(bytes, 10, 2);
    put(bytes, 0, 2);
    if (linked) put(bytes, 0, 1);
    else {
        put(bytes, 9);
        for (U32 i = 0; i < 9; ++i) put(bytes, i, 1);
    }
    for (int i = 0; i < 4; ++i) put(bytes, nil);
    check(File::Decode(bytes) == R"(<j a="true" b="-128" c="-32768" d="-2147483648" e="255" f="65535" g="4294967295" h="1.5" i="-2.25"/>)", "scalar types");
    bytes[floatOffset + 3] = 0x7f;
    rejects([&] { File::Decode(bytes); }, "non-finite float");
}

void encoding() {
    // Manually built, sorted UTF-16LE pool and 32-bit links, no numeric inference.
    Bytes expected{'B','x','m','l', 0,2,2,2,2, 0,0,0};
    put(expected, 7);
    for (U32 c : {0u,49u,0u,97u,0u,114u,0u,0u}) put(expected, c, 2);
    for (U32 item : {1u,2u,0x10000001u,1u,nil,nil,1u,3u,0u,0u,nil,nil,nil,nil}) put(expected, item);
    check(File::Encode("<r a='1'/>") == expected, "binary bytes");
    check(File::Decode(expected) == "<r a=\"1\"/>", "32-bit layout");
    expected[19] = 0xd8;
    rejects([&] { File::Decode(expected); }, "bad UTF-16");
    const auto wire = File::Encode("\xef\xbb\xbf<?xml version='1.0' encoding='UTF-8'?>\n<!--note--><r x='&quot;&amp;&apos;&#9;&#10;&#13;' y='001'>"
                                   "<![CDATA[<tag>]]>&#x1F600;<a/><a><\xe4\xb8\xad/></a>\n</r>");
    const auto xml = File::Decode(wire);
    check(xml == "<r x=\"&quot;&amp;'&#9;&#10;&#13;\" y=\"001\">&lt;tag&gt;\xf0\x9f\x98\x80<a/><a><\xe4\xb8\xad/></a></r>", "XML escaping");
    check(File::Encode(xml) == wire, "round trip");
    check(File::Decode(File::Encode("<empty/>")) == "<empty/>", "empty attributes");
    for (auto invalid : {"", "<0/>", "<r><a/></x>", "<x a='1' a='2'/>", "<r>&#0;</r>", "<r>&bad;</r>",
                         "<r a='<'/>", "<r>&#xD800;</r>", "<a/><b/>", "<a><b/>tail</a>", "<a>\x01</a>",
                         "<!DOCTYPE x><x/>", "<x>\xf4\x90\x80\x80</x>", "<x>\xe0\x80\x80</x>"}) {
        rejects([&] { File::Encode(invalid); }, invalid);
    }
    std::string deep;
    for (int i = 0; i < 128; ++i) deep += "<a>";
    for (int i = 0; i < 128; ++i) deep += "</a>";
    check(!File::Decode(File::Encode(deep)).empty(), "depth boundary");
    rejects([&] { File::Encode("<b>" + deep + "</b>"); }, "depth limit");
}
} // namespace

int main() try {
    linkedLayout();
    scalars(true);
    scalars(false);
    encoding();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
