#pragma once
#include <EGE/Core.h>
#include <EGE/Resources.h>
#include <EGE/Graphic.h>
#include <EGE/Services.h>
#include <EGE/Animation.h>
#include <EGE/Framework.h>
#include <EGE/Dialogue.h>
#include <EGE/GameKit.h>
#include <EGE/Tracks.h>
#include <EGE/Vulkan.h>

namespace EGE {
// A desktop composition of the recovered layers. Priorities are local defaults.
class Engine {
public:
    ModuleManager modules;
    std::shared_ptr<InputModule> input=std::make_shared<InputModule>();
    std::shared_ptr<PhysxScene> physics=std::make_shared<PhysxScene>();
    std::shared_ptr<SoundModule> audio=std::make_shared<SoundModule>();
    std::shared_ptr<EGEFramework::FFrameworkModule> framework=std::make_shared<EGEFramework::FFrameworkModule>();
    std::shared_ptr<EGEGameKit::FGKModule> gameKit=std::make_shared<EGEGameKit::FGKModule>();
    ScriptVM script{&modules};
    Engine() {
        modules.RegisterModule(input,10);
        modules.RegisterModule(audio,20);
        modules.RegisterModule(physics,30);
        modules.RegisterModule(framework,40);
        modules.RegisterModule(gameKit,50);
    }
    ~Engine() { modules.PowerOff(); }
};
}
