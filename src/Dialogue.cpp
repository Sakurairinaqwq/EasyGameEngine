#include <EGE/Dialogue.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>

namespace EGEFramework {
namespace {
using EGE::XMLElement;
constexpr auto manual = std::numeric_limits<std::uint64_t>::max();
[[noreturn]] void invalid(const std::string& what) { throw std::runtime_error("dialog: " + what); }

std::string attr(const XMLElement& node, const char* name, bool required = false) {
    const char* value = node.Attribute(name);
    if (required && (!value || !*value)) invalid(std::string("missing '") + name + "' on <" + node.Name() + ">");
    return value ? value : "";
}
template<class T = std::uint32_t>
T number(const XMLElement& node, const char* name, bool required = false) {
    if (!required && !node.Attribute(name)) return 0;
    const auto raw = attr(node, name, true);
    T result{};
    const auto end = raw.data() + raw.size();
    const auto parsed = std::from_chars(raw.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(result))
        invalid(std::string("invalid number '") + name + "'");
    return result;
}
const XMLElement& element(const EGE::XMLFile& doc, const char* name) {
    const auto* root = doc.RootElement();
    if (root && std::string_view(root->Name()) != name) root = root->FirstChildElement(name);
    if (!root) invalid(std::string("expected <") + name + ">");
    return *root;
}
FDialogEvent parseEvent(const XMLElement& node, std::uint32_t& cursor) {
    FDialogEvent event;
    event.type = node.Name();
    for (auto* a = node.FirstAttribute(); a; a = a->Next()) event.attributes.emplace(a->Name(), a->Value());
    const auto delay = number(node, "delay");
    if (delay > std::numeric_limits<std::uint32_t>::max() - cursor) invalid("page event time overflow");
    event.delayMs = cursor += delay;
    if (event.type == "waitui") {
        attr(node, "name", true);
        attr(node, "pageid", true);
        event.autoPassMs = number(node, "autopass");
    }
    return event;
}
} // namespace

FDialog FDialog::Load(const FResourceManager& resources, std::string_view path) {
    return Load(*resources.XML(path));
}
FDialog FDialog::Load(const EGE::XMLFile& document) {
    FDialog result;
    const auto& scene = element(document, "scene");
    result.name_ = attr(scene, "name");
    result.ui_ = attr(scene, "ui");
    std::unordered_map<std::string, const XMLElement*> macros;
    for (auto* macro = scene.FirstChildElement("macro"); macro; macro = macro->NextSiblingElement("macro")) {
        const auto id = attr(*macro, "id", true);
        if (!macros.emplace(id, macro).second) invalid("duplicate macro '" + id + "'");
    }
    // Limit all expansions, including calls of macros which yield no events.
    std::size_t expanded = 0;
    for (auto* node = scene.FirstChildElement("page"); node; node = node->NextSiblingElement("page")) {
        FDialogPage page;
        page.id = attr(*node, "id", true);
        if (!result.pageIds_.emplace(page.id, result.pages_.size()).second) invalid("duplicate page '" + page.id + "'");
        const auto finish = attr(*node, "finish");
        page.finish = finish == "1" || finish == "true";
        std::uint32_t cursor = 0;
        std::set<std::string> expanding;
        auto append = [&](auto& self, const XMLElement& parent) -> void {
            for (auto* event = parent.FirstChildElement(); event; event = event->NextSiblingElement()) {
                if (++expanded > 100000) invalid("event expansion limit");
                if (std::string_view(event->Name()) != "macro") {
                    page.events.push_back(parseEvent(*event, cursor));
                    continue;
                }
                const auto id = attr(*event, "id", true);
                auto it = macros.find(id);
                if (it == macros.end()) invalid("unknown macro '" + id + "'");
                if (!expanding.insert(id).second) invalid("recursive macro '" + id + "'");
                if (expanding.size() > 32) invalid("macro nesting exceeds 32");
                self(self, *it->second);
                expanding.erase(id);
            }
        };
        append(append, *node);
        result.pages_.push_back(std::move(page));
    }
    if (result.pages_.empty()) invalid("scene has no pages");
    for (const auto& page : result.pages_) for (const auto& event : page.events) {
        if (event.type != "waitui") continue;
        const auto& destination = event.attributes.at("pageid");
        if (!result.pageIds_.contains(destination)) invalid("waitui references unknown page '" + destination + "'");
    }
    return result;
}

const FDialogPage* FDialog::CurrentPage() const noexcept {
    return pageIndex_ < pages_.size() ? &pages_[pageIndex_] : nullptr;
}
void FDialog::EnterPage(std::size_t index) {
    pageIndex_ = index;
    nextEvent_ = 0;
    elapsed_ = 0;
    waits_.clear();
    finished_ = index >= pages_.size();
    playing_ = !finished_;
}
void FDialog::Reset() {
    if (dispatching_) throw std::logic_error("cannot reset a dialog in its event callback");
    EnterPage(0);
    playing_ = finished_ = false;
}
void FDialog::Play() {
    if (dispatching_) throw std::logic_error("cannot restart a dialog in its event callback");
    EnterPage(0);
    Tick(0);
}
void FDialog::Tick(std::uint32_t elapsedMs) {
    if (dispatching_) throw std::logic_error("cannot advance a dialog in its event callback");
    std::uint64_t remaining = elapsedMs;
    unsigned transitions = 0;
    auto advance = [&](std::size_t target) {
        if (++transitions > 4096) invalid("too many page transitions in one tick");
        EnterPage(target);
    };
    while (playing_) {
        const auto& page = pages_[pageIndex_];
        // A waitui inside a macro can come before the page's text and other buttons.
        // Register it without blocking the rest of the page.
        while (nextEvent_ < page.events.size() && page.events[nextEvent_].delayMs <= elapsed_) {
            const auto& event = page.events[nextEvent_++];
            if (event.type == "waitui") {
                waits_.push_back({event.attributes.at("name"), pageIds_.at(event.attributes.at("pageid")),
                                  event.autoPassMs ? elapsed_ + event.autoPassMs : manual});
            }
            if (callback_) {
                dispatching_ = true;
                try { callback_(page.id, event); }
                catch (...) { dispatching_ = false; throw; }
                dispatching_ = false;
            }
        }
        if (nextEvent_ == page.events.size() && (page.finish || waits_.empty())) {
            advance(page.finish ? pages_.size() : pageIndex_ + 1);
            continue;
        }
        const auto timeout = std::ranges::min_element(waits_, {}, &Wait::deadline);
        if (timeout != waits_.end() && timeout->deadline <= elapsed_) {
            advance(timeout->target);
            continue;
        }
        std::uint64_t next = timeout == waits_.end() ? manual : timeout->deadline;
        if (nextEvent_ < page.events.size()) next = std::min<std::uint64_t>(next, page.events[nextEvent_].delayMs);
        if (next == manual) return;
        if (next - elapsed_ > remaining) { elapsed_ += remaining; return; }
        remaining -= next - elapsed_;
        elapsed_ = next;
    }
}
bool FDialog::SignalUI(std::string_view name) {
    if (dispatching_) throw std::logic_error("cannot signal a dialog in its event callback");
    const auto it = std::ranges::find_if(waits_, [&](const auto& w) { return name.empty() || w.name == name; });
    if (!playing_ || it == waits_.end()) return false;
    EnterPage(it->target);
    Tick(0);
    return true;
}

FDialogScript FDialogScript::Load(const FResourceManager& resources, std::string_view path) {
    return Load(*resources.XML(path));
}
FDialogScript FDialogScript::Load(const EGE::XMLFile& document) {
    FDialogScript result;
    const auto& script = element(document, "dialogscript");
    result.name_ = attr(script, "name");
    for (auto* node = script.FirstChildElement(); node; node = node->NextSiblingElement()) {
        const std::string_view tag = node->Name();
        FDialogTrigger trigger;
        using Kind = FDialogTrigger::Kind;
        if (tag == "time") trigger.kind = Kind::Time;
        else if (tag == "distance") trigger.kind = Kind::Distance;
        else if (tag == "percentage_distance") trigger.kind = Kind::PercentageDistance;
        else invalid("unknown trigger <" + std::string(tag) + ">");
        trigger.threshold = number<double>(*node, tag == "time" ? "time" : "distance", true);
        if (trigger.threshold < 0 || (trigger.kind == Kind::PercentageDistance && trigger.threshold > 1))
            invalid("trigger threshold out of range");
        const auto* chat = node->FirstChildElement("chat");
        if (!chat || chat->NextSiblingElement("chat")) invalid("trigger expects one chat");
        trigger.chat.icon = attr(*chat, "icon");
        trigger.chat.durationMs = number(*chat, "duration");
        trigger.chat.chatbox = number(*chat, "chatbox");
        auto text = [&](const char* key) {
            auto* child = chat->FirstChildElement(key);
            if (child && child->NextSiblingElement(key)) invalid("duplicate chat text");
            return child ? attr(*child, "text", true) : std::string{};
        };
        trigger.chat.text = text("text");
        trigger.chat.winText = text("text_win");
        trigger.chat.loseText = text("text_lose");
        if (trigger.chat.text.empty() && trigger.chat.winText.empty() && trigger.chat.loseText.empty()) invalid("missing chat text");
        result.triggers_.push_back(std::move(trigger));
    }
    return result;
}
std::string_view FDialogScript::Text(std::size_t index, Outcome outcome) const {
    const auto& chat = triggers_.at(index).chat;
    if (outcome == Outcome::Win && !chat.winText.empty()) return chat.winText;
    if (outcome == Outcome::Lose && !chat.loseText.empty()) return chat.loseText;
    return chat.text;
}
std::vector<std::size_t> FDialogScript::Evaluate(std::uint32_t elapsedMs, double distance, Outcome outcome,
                                                std::optional<double> progress) const {
    if (!std::isfinite(distance) || distance < 0) throw std::invalid_argument("invalid dialog distance");
    if (progress && (!std::isfinite(*progress) || *progress < 0 || *progress > 1))
        throw std::invalid_argument("invalid dialog progress");
    std::vector<std::size_t> matches;
    for (std::size_t i = 0; i < triggers_.size(); ++i) {
        const auto& trigger = triggers_[i];
        if (Text(i, outcome).empty()) continue;
        using Kind = FDialogTrigger::Kind;
        const bool due = trigger.kind == Kind::Time ? elapsedMs >= trigger.threshold :
                         trigger.kind == Kind::Distance ? distance >= trigger.threshold :
                         progress && *progress >= trigger.threshold;
        if (due) matches.push_back(i);
    }
    return matches;
}
} // namespace EGEFramework
