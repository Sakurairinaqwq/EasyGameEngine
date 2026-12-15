#include <EGE/Core.h>
#include <algorithm>
#include <climits>
#include <stdexcept>

namespace EGE {
namespace {
struct DispatchGuard {
    unsigned& depth;
    explicit DispatchGuard(unsigned& d) : depth(d) { ++depth; }
    ~DispatchGuard() { --depth; }
};
}
ModuleManager::~ModuleManager() { PowerOff(); }
void ModuleManager::RequireStopped() const {
    if (state_!=State::Stopped || dispatchDepth_) throw std::logic_error("module list is active");
}
void ModuleManager::RegisterModule(std::shared_ptr<IModule> module, std::uint32_t priority) {
    RequireStopped();
    if (!module || std::any_of(modules_.begin(),modules_.end(),[&](auto& e){return e.module==module;}))
        throw std::invalid_argument("null or duplicate module");
    auto it=std::upper_bound(modules_.begin(),modules_.end(),priority,[](auto p,auto& e){return p<e.priority;});
    modules_.insert(it,Entry{priority,std::move(module)});
}
bool ModuleManager::UnregisterModule(const IModule* module) {
    RequireStopped();
    return std::erase_if(modules_,[&](auto& e){return e.module.get()==module;})!=0;
}
bool ModuleManager::PowerOn() {
    if (IsPowered()) return true;
    RequireStopped();
    state_=State::Starting;
    std::size_t started=0;
    auto rollback=[&] {
        state_=State::Stopping;
        while (started) modules_[--started].module->PowerOff();
        state_=State::Stopped;
    };
    try {
        for (auto& e:modules_) {
            if (!e.module->PowerOn()) { rollback(); return false; }
            ++started;
        }
    } catch (...) { rollback(); throw; }
    state_=State::Running;
    return true;
}
void ModuleManager::PowerOff() noexcept {
    if (!IsPowered()) return;
    state_=State::Stopping;
    for (auto& e:modules_) e.module->PowerOff();
    std::lock_guard guard(lock_);
    pending_.clear();
    state_=State::Stopped;
}
void ModuleManager::Tick(std::int32_t limitedMs,std::uint32_t realMs) {
    if (!IsPowered()) return;
    DispatchGuard guard(dispatchDepth_);
    for (auto& e:modules_) {
        if (!IsPowered()) break;
        e.module->Tick(limitedMs,realMs);
    }
}
void ModuleManager::RegisterObserver(Handler h) {
    RequireStopped();
    if (!h) throw std::invalid_argument("empty observer");
    observers_.push_back(std::move(h));
}
void ModuleManager::RegisterAppDelegate(Handler h) { RequireStopped(); delegate_=std::move(h); }
void ModuleManager::ProcessMessage(Messages::MessageBase& m) {
    if (state_==State::Stopping) return;
    DispatchGuard guard(dispatchDepth_);
    for (auto& e:modules_) e.module->HandleMessage(m);
    for (auto& o:observers_) o(m);
    if (delegate_) delegate_(m);
}
void ModuleManager::ProcessEvent(Events::EventBase& ev) {
    DispatchGuard guard(dispatchDepth_);
    for (auto& e:modules_) e.module->HandleEvent(ev);
}
void ModuleManager::AddDelayMessage(Messages::MessageBase m) {
    std::lock_guard guard(lock_);
    pending_.push_back(std::move(m));
}
std::size_t ModuleManager::ProcessDelayMessages(std::size_t budget) {
    std::size_t n=0;
    for (;n<budget;++n) {
        Messages::MessageBase m;
        {
            std::lock_guard guard(lock_);
            if (pending_.empty()) break;
            m=std::move(pending_.front());
            pending_.pop_front();
        }
        ProcessMessage(m); // callbacks can enqueue more messages
    }
    return n;
}
bool ModuleManager::ResetResources() {
    DispatchGuard guard(dispatchDepth_);
    Messages::MessageBase begin{Messages::BeginResetResources},end{Messages::EndResetResources};
    ProcessMessage(begin);
    bool success=true;
    for (auto& e:modules_) success &= e.module->ResetResources();
    ProcessMessage(end);
    return success;
}
void ModuleManager::UnloadResources() {
    DispatchGuard guard(dispatchDepth_);
    Messages::MessageBase begin{Messages::BeginUnloadResources},end{Messages::EndUnloadResources};
    ProcessMessage(begin);
    for (auto& e:modules_) e.module->UnloadResources();
    ProcessMessage(end);
}
void ModuleManager::Advance(std::uint32_t ms,std::uint32_t limit) {
    if (!IsPowered()) return;
    ProcessDelayMessages();
    Tick(static_cast<std::int32_t>(std::min({ms,limit,std::uint32_t(INT32_MAX)})),ms);
}
void InputModule::HandleEvent(Events::EventBase& e) {
    using enum Events::Type;
    switch(e.type) {
    case KeyDown: if (down_.insert(e.code).second) pressed_.insert(e.code); break;
    case KeyUp: if (down_.erase(e.code)) released_.insert(e.code); break;
    case PointerDown: case PointerUp: case PointerMove:
        x=e.x; y=e.y;
        if (e.type!=PointerMove) pointerDown=e.type==PointerDown;
        break;
    case FocusLost:
        released_.insert(down_.begin(),down_.end()); down_.clear(); pointerDown=false; focused=false; break;
    case FocusGained: focused=true; break;
    case Quit: quit=true; break;
    }
}
void InputModule::PowerOff() noexcept { down_.clear(); BeginFrame(); pointerDown=quit=false; focused=true; }
}
