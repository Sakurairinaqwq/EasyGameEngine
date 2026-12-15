#pragma once
#include <EGE/Core.h>
#include <EGEMath.h>
#include <string_view>
#include <map>

namespace EGE {
struct Sound {
    static constexpr unsigned SampleRate=48000;
    std::vector<float> stereo;
    static Sound Decode(ByteView bytes);
};
class SoundModule final : public IModule {
public:
    using Voice=std::uint64_t;
    SoundModule();
    ~SoundModule();
    bool OpenDevice(); // optional, Mix also works without a physical device
    void PowerOff() noexcept override;
    Voice Play(std::shared_ptr<const Sound>,float gain=1,bool loop=false,float pan=0);
    void Stop(Voice);
    void Pause(Voice,bool paused);
    void Mix(std::span<float> stereo);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
class ScriptVM {
public:
    explicit ScriptVM(ModuleManager* manager=nullptr);
    ~ScriptVM();
    ScriptVM(const ScriptVM&)=delete;
    ScriptVM& operator=(const ScriptVM&)=delete;
    void Load(std::string_view source,const std::string& file="script");
    double Call(const std::string& function,std::span<const double> args={});
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
struct PhysxRigidBody {
    enum class Shape { Sphere, Box } shape=Shape::Sphere;
    Vector3 center{0,0,0},velocity{0,0,0},halfSize{.5f,.5f,.5f};
    float radius=.5f,inverseMass=1,restitution=.35f,damping=0;
    void ApplyCentralImpulse(const Vector3& j) { velocity+=j*inverseMass; }
};
class PhysxScene final : public IModule {
public:
    using ID=std::uint32_t;
    Vector3 gravity{0,-9.81f,0};
    ID AddBody(const PhysxRigidBody&);
    bool RemoveBody(ID id) { return bodies_.erase(id)!=0; }
    PhysxRigidBody& GetBody(ID id) { return bodies_.at(id); }
    void Tick(std::int32_t limitedMs,std::uint32_t) override;
    void Step(float dt);
    const std::vector<std::pair<ID,ID>>& Contacts() const { return contacts_; }
private:
    std::map<ID,PhysxRigidBody> bodies_;
    std::vector<std::pair<ID,ID>> contacts_;
    ID next_=1;
    std::int64_t substeps_=0;
};
}
