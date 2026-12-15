#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace EGE {
using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;
namespace Messages {
enum : std::uint32_t { BeginResetResources=0x27, EndResetResources, BeginUnloadResources, EndUnloadResources };
struct MessageBase {
    std::uint32_t id{};
    std::string text;
    Bytes data;
};
}
namespace Events {
// Portable desktop event vocabulary, not the original numeric Android IDs.
enum class Type { KeyDown, KeyUp, PointerDown, PointerMove, PointerUp, FocusLost, FocusGained, Quit };
struct EventBase {
    Type type;
    int code=0;
    float x=0, y=0;
    bool handled=false;
};
}
class IModule {
public:
    virtual ~IModule() = default;
    virtual bool PowerOn() { return true; }
    virtual void PowerOff() noexcept {}
    virtual void Tick(std::int32_t, std::uint32_t) {}
    virtual void HandleMessage(Messages::MessageBase&) {}
    virtual void HandleEvent(Events::EventBase&) {}
    virtual bool ResetResources() { return true; }
    virtual void UnloadResources() {}
};
class ModuleManager {
public:
    using Handler = std::function<void(Messages::MessageBase&)>;
    ~ModuleManager();
    void RegisterModule(std::shared_ptr<IModule> module, std::uint32_t priority);
    bool UnregisterModule(const IModule* module);
    bool PowerOn();
    void PowerOff() noexcept;
    bool IsPowered() const { return state_==State::Running; }
    void Tick(std::int32_t limitedMs, std::uint32_t realMs);
    void ProcessMessage(Messages::MessageBase& message);
    void ProcessEvent(Events::EventBase& event);
    void RegisterObserver(Handler handler);
    void RegisterAppDelegate(Handler handler);
    void AddDelayMessage(Messages::MessageBase message); // thread-safe, owns its payload
    std::size_t ProcessDelayMessages(std::size_t budget=65536);
    bool ResetResources();
    void UnloadResources();
    void Advance(std::uint32_t realMs, std::uint32_t limitMs=100);
private:
    enum class State { Stopped, Starting, Running, Stopping } state_=State::Stopped;
    struct Entry { std::uint32_t priority; std::shared_ptr<IModule> module; };
    std::vector<Entry> modules_;
    std::vector<Handler> observers_;
    Handler delegate_;
    std::deque<Messages::MessageBase> pending_;
    std::mutex lock_;
    unsigned dispatchDepth_=0;
    void RequireStopped() const;
};
class InputModule final : public IModule {
public:
    bool Down(int key) const { return down_.contains(key); }
    bool Pressed(int key) const { return pressed_.contains(key); }
    bool Released(int key) const { return released_.contains(key); }
    void BeginFrame() { pressed_.clear(); released_.clear(); }
    void HandleEvent(Events::EventBase& e) override;
    void PowerOff() noexcept override;
    float x=0, y=0;
    bool pointerDown=false, focused=true, quit=false;
private:
    std::unordered_set<int> down_,pressed_,released_;
};

// EGE envelope only. The payload is opaque; there is no game-specific schema.
class ProtoBufProcessor {
public:
    enum class Endian { Big=1, Little=2 };
    struct Frame { std::uint32_t id; Bytes data; };
    explicit ProtoBufProcessor(Endian endian=Endian::Big) : endian_(endian) {}
    Bytes WriteBuffer(std::uint32_t id, ByteView data) const;
    std::size_t ParseMessageFromBuffer(ByteView data, Frame& out) const;
    std::vector<Frame> Feed(ByteView data);
    static constexpr std::size_t MaxPayload=16*1024*1024;
private:
    Endian endian_;
    Bytes remainder_;
};
class NetworkHTTPConnection {
public:
    // Synchronous HTTP(S) GET with normal system TLS validation. Throws on failure.
    static Bytes Get(const std::wstring& url, int timeoutMs=10000);
};
}
