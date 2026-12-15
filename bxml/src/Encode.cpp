#include "Format.h"

#include <charconv>
#include <map>
#include <set>
#include <utility>

namespace EGE {
namespace {
using namespace bxml;
using View = std::string_view;
constexpr View whitespace = " \t\r\n";

void reference(std::string& value, View name) {
    if (name == "amp") value += '&';
    else if (name == "lt") value += '<';
    else if (name == "gt") value += '>';
    else if (name == "quot") value += '"';
    else if (name == "apos") value += '\'';
    else {
        require(name.starts_with('#'), "unknown XML entity");
        name.remove_prefix(1);
        const bool hex = name.starts_with('x');
        if (hex) name.remove_prefix(1);
        Index c = 0;
        const auto end = name.data() + name.size();
        const auto result = std::from_chars(name.data(), end, c, hex ? 16 : 10);
        require(result.ec == std::errc{} && result.ptr == end, "bad numeric reference");
        appendChar(value, c);
    }
}

void characters(std::string& value, View raw, bool attribute, bool cdata = false) {
    while (!raw.empty()) {
        char c = raw.front();
        raw.remove_prefix(1);
        if (c == '&' && !cdata) {
            const auto end = raw.find(';');
            require(end != View::npos, "unterminated entity");
            reference(value, raw.substr(0, end));
            raw.remove_prefix(end + 1);
            continue;
        }
        if (c == '\r') {
            if (raw.starts_with('\n')) raw.remove_prefix(1);
            c = '\n';
        }
        value += attribute && (c == '\n' || c == '\t') ? ' ' : c;
    }
}

struct StringAttribute {
    Index name, value, previous, next = none;
};

class Encoder {
    View input;
    std::map<std::u16string, Index> pool;
    std::size_t units = 0;
    std::vector<Element> nodes;
    std::vector<StringAttribute> attributes;

    Index intern(View s) {
        std::u16string key;
        while (!s.empty()) {
            Index c = nextChar(s);
            if (c > 0xffff) {
                c -= 0x10000;
                key += static_cast<char16_t>(0xd800 | (c >> 10));
                c = 0xdc00 | (c & 0x3ff);
            }
            key += static_cast<char16_t>(c);
        }
        const auto [it, inserted] = pool.try_emplace(std::move(key), static_cast<Index>(pool.size()));
        if (inserted) {
            units += it->first.size() + 1;
            require(units <= maxUnits && pool.size() <= maxStrings, "string pool limit");
        }
        return it->second;
    }

    bool take(View token) {
        if (!input.starts_with(token)) return false;
        input.remove_prefix(token.size());
        return true;
    }

    bool space() {
        const auto before = input.size();
        while (!input.empty() && whitespace.find(input.front()) != View::npos) input.remove_prefix(1);
        return before != input.size();
    }

    View until(View delimiter) {
        const auto end = input.find(delimiter);
        require(end != View::npos, "unterminated XML construct");
        const View result = input.substr(0, end);
        input.remove_prefix(end + delimiter.size());
        return result;
    }

    bool comment() {
        if (!take("<!--")) return false;
        auto text = until("--");
        require(take(">"), "invalid comment");
        while (!text.empty()) nextChar(text);
        return true;
    }

    View name() {
        const auto end = input.find_first_of(" \t\n\r=/>?");
        require(end != View::npos, "unterminated tag");
        const View result = input.substr(0, end);
        checkName(result);
        input.remove_prefix(end);
        return result;
    }

    View quoted() {
        space();
        require(take("="), "expected '='");
        space();
        require(input.starts_with('"') || input.starts_with('\''), "expected quoted value");
        const auto quote = input.substr(0, 1);
        input.remove_prefix(1);
        const auto result = until(quote);
        require(result.find('<') == View::npos, "unescaped '<' in attribute");
        return result;
    }

    void declaration() {
        if (!take("<?xml")) return;
        require(space() && take("version") && quoted() == "1.0", "expected XML 1.0 declaration");
        bool separated = space();
        if (separated && take("encoding")) {
            const auto encoding = quoted();
            require(encoding == "UTF-8" || encoding == "utf-8", "expected UTF-8");
            separated = space();
        }
        if (separated && take("standalone")) {
            const auto standalone = quoted();
            require(standalone == "yes" || standalone == "no", "bad standalone value");
            space();
        }
        require(take("?>"), "bad XML declaration");
    }

    bool startTag(Index index) {
        std::set<View> names;
        Index previous = none;
        for (;;) {
            const bool separated = space();
            if (take("/>")) return true;
            if (take(">")) return false;
            require(separated, "missing attribute separator");
            require(attributes.size() < maxAttributes && names.size() < maxPerElement, "attribute limit");
            const auto key = name();
            require(names.insert(key).second, "duplicate attribute name");
            std::string value;
            characters(value, quoted(), true);
            const Index current = static_cast<Index>(attributes.size());
            attributes.push_back({intern(key), intern(value), previous});
            if (previous == none) nodes[index].attribute = current;
            else attributes[previous].next = current;
            previous = current;
        }
    }

    Index element(Index parent, Index previous, unsigned depth) {
        require(depth <= maxDepth && nodes.size() < maxElements, "element limit");
        require(take("<"), "expected XML element");
        const auto tag = name();
        const Index current = static_cast<Index>(nodes.size());
        nodes.push_back({intern(tag), none, none, parent, previous});
        std::string text;
        if (!startTag(current)) {
            Index last = none;
            while (!take("</")) {
                require(!input.empty(), "missing closing tag");
                if (comment()) continue;
                if (take("<![CDATA[")) {
                    require(last == none, "CDATA after a child is not representable");
                    characters(text, until("]]>"), false, true);
                } else if (input.starts_with('<')) {
                    const Index child = element(current, last, depth + 1);
                    if (last == none) nodes[current].child = child;
                    else nodes[last].next = child;
                    last = child;
                } else {
                    const auto end = input.find('<');
                    require(end != View::npos, "missing closing tag");
                    const auto raw = input.substr(0, end);
                    require(raw.find("]]>") == View::npos, "unescaped ']]>'");
                    if (last == none) characters(text, raw, false);
                    else require(raw.find_first_not_of(whitespace) == View::npos, "text after child is not representable");
                    input.remove_prefix(end);
                }
            }
            require(name() == tag, "mismatched closing tag");
            space();
            require(take(">"), "invalid closing tag");
        }
        nodes[current].text = intern(text);
        return current;
    }

    std::vector<Byte> serialize() const {
        const auto size = 16 + ((units * 2 + 3) & ~std::size_t(3)) + 8 + attributes.size() * 20 + nodes.size() * 28;
        require(size <= maxBytes, "binary output too large");
        std::vector<Byte> out{'B','x','m','l', 0,2,2,2,2, 0,0,0};
        out.reserve(size);
        const auto put = [&out](Index value, unsigned width = 4) {
            for (unsigned i = 0; i < width; ++i) out.push_back(static_cast<Byte>(value >> (8 * i)));
        };
        // Remap insertion IDs to sorted UTF-16 pool positions, as in the EGE writer.
        std::vector<Index> position(pool.size());
        Index index = 0;
        put(static_cast<Index>(units));
        for (const auto& [key, id] : pool) {
            position[id] = index++;
            for (char16_t c : key) put(c, 2);
            put(0, 2);
        }
        while (out.size() % 4) out.push_back(0);
        put(static_cast<Index>(attributes.size()));
        for (const auto& a : attributes) {
            put(position[a.name]);
            put(stringType);
            put(position[a.value]);
            put(a.previous);
            put(a.next);
        }
        put(static_cast<Index>(nodes.size()));
        for (const auto& e : nodes) {
            put(position[e.name]);
            put(position[e.text]);
            put(e.attribute);
            put(e.parent);
            put(e.previous);
            put(e.next);
            put(e.child);
        }
        return out;
    }

public:
    explicit Encoder(View source) : input(source) {}

    std::vector<Byte> encode() {
        // Also bounds the largest possible XML after re-escaping on Decode.
        require(input.size() <= maxBytes / 8, "XML input too large");
        take("\xef\xbb\xbf");
        declaration();
        do { space(); } while (comment());
        element(none, none, 1);
        do { space(); } while (comment());
        require(input.empty(), "content after document root");
        return serialize();
    }
};
} // namespace

std::vector<std::uint8_t> BinaryXMLFile::Encode(std::string_view xml) {
    return Encoder(xml).encode();
}

} // namespace EGE
