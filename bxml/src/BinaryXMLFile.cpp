#include "Format.h"

#include <bit>
#include <charconv>
#include <cmath>
#include <set>
#include <utility>

namespace EGE {
namespace {
using namespace bxml;

// All fields are little-endian, including unaligned fields following compact values.
struct Reader {
    std::span<const Byte> bytes;

    std::span<const Byte> take(std::size_t count) {
        require(count <= bytes.size(), "truncated input");
        const auto result = bytes.first(count);
        bytes = bytes.subspan(count);
        return result;
    }

    Index number(unsigned width = 4) {
        const auto field = take(width);
        Index value = 0;
        for (unsigned i = 0; i < width; ++i) value |= Index(field[i]) << (8 * i);
        return value;
    }

    Index index(unsigned width, std::size_t count, bool nullable = true) {
        const Index value = number(width);
        const Index sign = 1u << (width * 8 - 1);
        if (nullable && value == (sign - 1u) + sign) return none;
        require(value < sign && value < count, "index out of range");
        return value;
    }
};

struct Layout {
    unsigned stringWidth, attributeWidth, elementWidth;
};

std::vector<std::string> readStrings(Reader& in, Index encoding) {
    std::vector<std::string> strings;
    const Index units = in.number();
    require(units && units <= maxUnits, "invalid string pool size");
    if (encoding == 2) {
        Reader pool{in.take(2u * units)};
        while (!pool.bytes.empty()) {
            require(strings.size() < maxStrings, "too many strings");
            auto& text = strings.emplace_back();
            while (Index c = pool.number(2)) {
                if (c >= 0xd800 && c <= 0xdbff) {
                    const Index lo = pool.number(2);
                    require(lo >= 0xdc00 && lo <= 0xdfff, "invalid UTF-16 pair");
                    c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00);
                }
                appendChar(text, c);
            }
        }
    } else {
        // This library's Platform::AnsiToUtf16 delegates to Utf8ToUtf16.
        const Index length = in.number();
        const auto pool = in.take(length);
        require(length && pool.back() == 0, "unterminated byte pool");
        std::string_view rest(reinterpret_cast<const char*>(pool.data()), length);
        std::size_t actual = 0;
        while (!rest.empty()) {
            require(strings.size() < maxStrings, "too many strings");
            const auto size = rest.find('\0');
            auto text = rest.substr(0, size);
            strings.emplace_back(text);
            while (!text.empty()) actual += nextChar(text) > 0xffff ? 2 : 1;
            ++actual;
            require(actual <= units, "byte pool length mismatch");
            rest.remove_prefix(size + 1);
        }
        require(actual == units, "byte pool length mismatch");
    }
    // Both pool payloads start on a 4-byte boundary; only their ends are padded.
    return strings;
}

template<class T>
std::string decimal(T value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    require(result.ec == std::errc{}, "number formatting failed");
    return {buffer, result.ptr};
}

struct Attribute {
    Index name = none, stringValue = none, previous = none, next = none;
    std::string scalar;
};

void readValue(Reader& in, Attribute& a, unsigned width, std::size_t strings) {
    switch (in.number()) {
    case 0x00020000: a.scalar = in.number(1) ? "true" : "false"; break;
    case 0x00050004: a.scalar = decimal(static_cast<std::int8_t>(in.number(1))); break;
    case 0x00090004: a.scalar = decimal(static_cast<std::int16_t>(in.number(2))); break;
    case 0x00110004: a.scalar = decimal(static_cast<std::int32_t>(in.number())); break;
    case 0x00400004: a.scalar = decimal(in.number(1)); break;
    case 0x00800004: a.scalar = decimal(in.number(2)); break;
    case 0x01000004: a.scalar = decimal(in.number()); break;
    case 0x04000002: {
        const float value = std::bit_cast<float>(in.number());
        require(std::isfinite(value), "non-finite float");
        a.scalar = decimal(value);
        break;
    }
    case 0x08000002: {
        const std::uint64_t low = in.number();
        const double value = std::bit_cast<double>(low | (std::uint64_t(in.number()) << 32));
        require(std::isfinite(value), "non-finite double");
        a.scalar = decimal(value);
        break;
    }
    case stringType: a.stringValue = in.index(width, strings, false); break;
    default: throw Error("unsupported attribute type");
    }
}

struct Records {
    std::vector<Attribute> attributes;
    std::vector<Element> elements;
};

// The original binary stores two attribute links per record. The MIT revision
// instead stores a count and index array in each element; normalize that here.
Records readRecords(Reader in, Layout layout, std::size_t strings, bool linked) {
    const auto [sw, aw, ew] = layout;
    Records records;
    const Index count = in.number();
    const unsigned minAttr = sw + 4 + 1 + (linked ? 2 * aw : 0);
    require(count <= maxAttributes && count <= in.bytes.size() / minAttr &&
            count <= (1u << (8 * aw - 1)), "invalid attribute count");
    records.attributes.resize(count);
    for (auto& a : records.attributes) {
        a.name = in.index(sw, strings, false);
        readValue(in, a, sw, strings);
        if (linked) {
            a.previous = in.index(aw, count);
            a.next = in.index(aw, count);
        }
    }
    const Index nodes = in.number();
    const unsigned stride = 2 * sw + (linked ? aw : 4) + 4 * ew;
    require(nodes && nodes <= maxElements && nodes <= (1u << (8 * ew - 1)), "invalid element count");
    // Counts are bounded before multiplication. Every attribute has one owner.
    require(in.bytes.size() == nodes * stride + (linked ? 0 : count * aw), "record size mismatch");
    records.elements.resize(nodes);
    std::vector<bool> assigned(linked ? 0 : count);
    for (auto& node : records.elements) {
        node.name = in.index(sw, strings, false);
        node.text = in.index(sw, strings, false);
        if (linked) {
            node.attribute = in.index(aw, count);
        } else {
            const Index n = in.number();
            require(n <= count && n <= maxPerElement, "invalid attribute list length");
            Index previous = none;
            for (Index i = 0; i < n; ++i) {
                const Index current = in.index(aw, count, false);
                require(!assigned[current], "reused attribute");
                assigned[current] = true;
                if (previous == none) node.attribute = current;
                else records.attributes[previous].next = current;
                records.attributes[current].previous = previous;
                previous = current;
            }
        }
        node.parent = in.index(ew, nodes);
        node.previous = in.index(ew, nodes);
        node.next = in.index(ew, nodes);
        node.child = in.index(ew, nodes);
    }
    require(in.bytes.empty(), "trailing bytes");
    return records;
}

Records readRecords(Reader in, Layout layout, std::size_t strings) {
    try {
        return readRecords(in, layout, strings, true);
    } catch (const Error& original) {
        try {
            return readRecords(in, layout, strings, false);
        } catch (const Error&) {
            throw original;
        }
    }
}

class XmlWriter {
    const std::vector<std::string>& strings;
    const Records& records;
    std::vector<bool> seenElements, seenAttributes;
    std::size_t elements = 0, attributes = 0;
    std::string out;

    void add(std::string_view text) {
        require(text.size() <= maxBytes - out.size(), "XML output too large");
        out.append(text);
    }

    void escaped(std::string_view text, bool attribute) {
        std::size_t begin = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            std::string_view replacement;
            switch (text[i]) {
            case '&': replacement = "&amp;"; break;
            case '<': replacement = "&lt;"; break;
            case '>': replacement = "&gt;"; break;
            case '\r': replacement = "&#13;"; break;
            case '\n': if (attribute) replacement = "&#10;"; break;
            case '\t': if (attribute) replacement = "&#9;"; break;
            case '"': if (attribute) replacement = "&quot;"; break;
            default: break;
            }
            if (replacement.empty()) continue;
            add(text.substr(begin, i - begin));
            add(replacement);
            begin = i + 1;
        }
        add(text.substr(begin));
    }

    void writeAttributes(Index index) {
        std::set<std::string_view> names;
        Index previous = none;
        while (index != none) {
            const auto& a = records.attributes[index];
            require(!seenAttributes[index] && a.previous == previous, "invalid attribute link");
            seenAttributes[index] = true;
            ++attributes;
            const auto& name = strings[a.name];
            require(names.size() < maxPerElement, "too many attributes on one element");
            checkName(name);
            require(names.insert(name).second, "duplicate attribute name");
            add(" ");
            add(name);
            add("=\"");
            escaped(a.stringValue == none ? a.scalar : strings[a.stringValue], true);
            add("\"");
            previous = index;
            index = a.next;
        }
    }

    void element(Index index, unsigned depth) {
        require(depth <= maxDepth, "element depth limit");
        require(!seenElements[index], "element cycle or repeated child");
        seenElements[index] = true;
        ++elements;
        const auto& node = records.elements[index];
        const auto& name = strings[node.name];
        checkName(name);
        add("<");
        add(name);
        writeAttributes(node.attribute);
        const auto& text = strings[node.text];
        if (text.empty() && node.child == none) {
            add("/>");
            return;
        }
        add(">");
        escaped(text, false);
        Index previous = none;
        for (Index i = node.child; i != none; i = records.elements[i].next) {
            const auto& child = records.elements[i];
            require(child.parent == index && child.previous == previous, "inconsistent tree links");
            element(i, depth + 1);
            previous = i;
        }
        add("</");
        add(name);
        add(">");
    }

public:
    XmlWriter(const std::vector<std::string>& pool, const Records& data)
        : strings(pool), records(data), seenElements(data.elements.size()), seenAttributes(data.attributes.size()) {}

    std::string write() {
        Index root = none;
        for (Index i = 0; i < records.elements.size(); ++i) {
            const auto& e = records.elements[i];
            if (e.parent != none) continue;
            require(root == none && e.previous == none && e.next == none, "invalid root");
            root = i;
        }
        require(root != none, "no root");
        element(root, 1);
        require(elements == records.elements.size() && attributes == records.attributes.size(), "unreachable record");
        return std::move(out);
    }
};
} // namespace

bool BinaryXMLFile::IsBinaryXML(std::span<const std::uint8_t> bytes) {
    return bytes.size() >= 4 && bytes[0] == 'B' && bytes[1] == 'x' && bytes[2] == 'm' && bytes[3] == 'l';
}

std::string BinaryXMLFile::Decode(std::span<const std::uint8_t> bytes) {
    using namespace bxml;
    require(IsBinaryXML(bytes), "bad signature");
    require(bytes.size() <= maxBytes, "input too large");
    Reader in{bytes.subspan(4)};
    const auto header = in.take(8);
    require(header[0] <= 1 && (header[1] == 0 || header[1] == 2), "unsupported mode or encoding");
    require(header[2] <= 2 && header[3] <= 2 && header[4] <= 2, "unsupported index width");
    const Layout layout{1u << header[2], 1u << header[3], 1u << header[4]};
    const auto strings = readStrings(in, header[1]);
    in.take((4 - (bytes.size() - in.bytes.size()) % 4) % 4);
    const auto records = readRecords(in, layout, strings.size());
    return XmlWriter(strings, records).write();
}

} // namespace EGE
