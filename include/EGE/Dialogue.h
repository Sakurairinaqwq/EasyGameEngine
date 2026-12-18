#pragma once

#include <EGE/Resources.h>
#include <utility>

namespace EGEFramework {

// A dialog event retains the original XML element name and every source
// attribute. Unrecognized game-specific attributes therefore round-trip into
// the host callback without being silently discarded.
struct FDialogEvent {
    std::string type;
    std::map<std::string, std::string> attributes;
    std::uint32_t delayMs = 0;
    std::uint32_t autoPassMs = 0;
};

struct FDialogPage {
    std::string id;
    bool finish = false;
    std::vector<FDialogEvent> events;
};

class FDialog {
public:
    using EventCallback = std::function<void(std::string_view, const FDialogEvent&)>;

    static FDialog Load(const EGE::XMLFile& document);
    static FDialog Load(const FResourceManager& resources, std::string_view path);

    const std::string& Name() const noexcept { return name_; }
    const std::string& UI() const noexcept { return ui_; }
    const std::vector<FDialogPage>& Pages() const noexcept { return pages_; }
    const FDialogPage* CurrentPage() const noexcept;
    bool IsPlaying() const noexcept { return playing_; }
    bool IsFinished() const noexcept { return finished_; }
    void SetEventCallback(EventCallback callback) {
        if (dispatching_) throw std::logic_error("cannot replace the active dialog callback");
        callback_ = std::move(callback);
    }
    void Play();
    void Reset();
    void Tick(std::uint32_t elapsedMs);
    // All due waitui handlers on a page are active together. Empty selects the first.
    bool SignalUI(std::string_view name = {});

private:
    void EnterPage(std::size_t index);
    struct Wait {
        std::string name;
        std::size_t target;
        std::uint64_t deadline;
    };
    std::string name_, ui_;
    std::vector<FDialogPage> pages_;
    std::map<std::string, std::size_t, std::less<>> pageIds_;
    std::vector<Wait> waits_;
    EventCallback callback_;
    std::size_t pageIndex_ = 0, nextEvent_ = 0;
    std::uint64_t elapsed_ = 0;
    bool playing_ = false, finished_ = false, dispatching_ = false;
};

struct FDialogChat {
    std::string icon, text;
    std::uint32_t durationMs = 0;
    unsigned chatbox = 0;
    std::string winText, loseText;
};

struct FDialogTrigger {
    enum class Kind { Time, Distance, PercentageDistance };
    Kind kind = Kind::Time;
    double threshold = 0;
    FDialogChat chat;
};

// The .sdg format is a game-specific trigger script, separate from .dlg pages.
// Evaluation is stateless. Hosts may retain fired trigger indices for one-shot
// playback, while deterministic replay can evaluate the same sample again.
class FDialogScript {
public:
    enum class Outcome { Any, Win, Lose };
    static FDialogScript Load(const EGE::XMLFile& document);
    static FDialogScript Load(const FResourceManager& resources, std::string_view path);
    const std::string& Name() const noexcept { return name_; }
    const std::vector<FDialogTrigger>& Triggers() const noexcept { return triggers_; }
    std::string_view Text(std::size_t index, Outcome outcome = Outcome::Any) const;
    // Distance and normalized progress [0,1] are independent. Omit progress to ignore percentage triggers.
    std::vector<std::size_t> Evaluate(std::uint32_t elapsedMs, double distance,
                                     Outcome outcome = Outcome::Any,
                                     std::optional<double> progress = std::nullopt) const;
private:
    std::string name_;
    std::vector<FDialogTrigger> triggers_;
};

} // namespace EGEFramework
