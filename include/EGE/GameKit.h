#pragma once
#include <EGE/Framework.h>

namespace EGEGameKit {
struct FGKActorRes {
    struct Behaviour {
        std::string name,resource;
        std::uint32_t start,duration;
        EGE::Vector3 offset;
        std::string kind,bone,tag;
        bool indefinite=false;
    };
    using Action=std::vector<Behaviour>;
    std::map<std::string,Action> actions;
    static FGKActorRes Load(const EGE::XMLFile&);
    std::string name,model;
    std::vector<std::string> actionFiles;
    static FGKActorRes Load(const EGEFramework::FResourceManager&,std::string_view path);
};
class FGKObjectActionProcessor {
public:
    EGE::Vector3 position{0,0,0};
    std::function<void(const FGKActorRes::Behaviour&)> onStart;
    void PlayAction(const FGKActorRes& actor,const std::string& action);
    void ClearAction();
    bool HasFinished() const { return active_.empty(); }
    void Tick(std::uint32_t ms);
private:
    FGKActorRes::Action active_;
    std::size_t next_=0;
    std::uint64_t elapsed_=0;
};
class FGKModule final : public EGE::IModule {
public:
    std::map<std::string,FGKObjectActionProcessor> objects;
    void Tick(std::int32_t ms,std::uint32_t) override;
    void PowerOff() noexcept override {objects.clear();}
};
}
