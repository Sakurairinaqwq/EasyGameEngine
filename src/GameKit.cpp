#include <EGE/GameKit.h>
#include <algorithm>
#include <stdexcept>

namespace EGEGameKit {
namespace {
std::string field(const EGE::XMLElement& e,const char* key) {
    auto* value=e.Attribute(key);
    return value?value:"";
}
void readActions(FGKActorRes& result,const EGE::XMLElement* list,bool allowEmpty) {
    if(!list || (!allowEmpty && !list->FirstChildElement("Action"))) throw std::runtime_error("actor missing ActionList");
    std::unordered_set<std::string> local;
    for(auto* a=list->FirstChildElement("Action");a;a=a->NextSiblingElement("Action")) {
        auto* tag=a->Attribute("tag");
        if(!tag) tag=a->Attribute("name");
        if(!tag || !*tag || !local.insert(tag).second) throw std::runtime_error("empty or duplicate action");
        // The same tag may be extended by a second, model-specific action file.
        auto& action=result.actions[tag];
        for(auto* b=a->FirstChildElement();b;b=b->NextSiblingElement()) {
            auto* name=b->Attribute("name");
            if(!name || !*name) throw std::runtime_error("unnamed actor behaviour");
            auto* res=b->Attribute("resource");
            if(!res) res=b->Attribute("res");
            int start=b->IntAttribute("start_time"),duration=b->IntAttribute("duration");
            if(start<0 || duration< -1) throw std::runtime_error("negative action timing");
            action.push_back({name,res?res:"",unsigned(start),unsigned(std::max(0,duration)),
                {b->FloatAttribute("delta_offset_x"),b->FloatAttribute("delta_offset_y"),b->FloatAttribute("delta_offset_z")},
                b->Name(),field(*b,"bone"),field(*b,"tag"),duration==-1});
        }
        std::stable_sort(action.begin(),action.end(),[](auto& x,auto& y){return x.start<y.start;});
    }
}
}
FGKActorRes FGKActorRes::Load(const EGE::XMLFile& doc) {
    auto* list=doc.RootElement();
    if(list && std::string_view(list->Name())!="ActionList" && !list->FirstChildElement("Action")) list=list->FirstChildElement("ActionList");
    FGKActorRes result;
    readActions(result,list,false);
    return result;
}
FGKActorRes FGKActorRes::Load(const EGEFramework::FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);
    auto* root=doc->RootElement();
    auto* actor=std::string_view(root->Name())=="Actor"?root:root->FirstChildElement("Actor");
    if(!actor) return Load(*doc);
    FGKActorRes result;
    result.name=field(*actor,"name");
    result.model=field(*actor,"model");
    auto* list=actor->FirstChildElement("ActionList");
    if(!list) throw std::runtime_error("missing Actor/ActionList");
    if(list->FirstChildElement("Action")) readActions(result,list,false);
    else if(auto* text=list->GetText()) {
        std::string_view files(text);
        while(!files.empty()) {
            size_t end=files.find(';');
            auto part=files.substr(0,end);
            auto first=part.find_first_not_of(" \r\n\t");
            if(first!=part.npos) {
                auto ref=part.substr(first,part.find_last_not_of(" \r\n\t")-first+1);
                auto file=res.Resolve(path,ref,".action");
                auto actions=res.XML(file);
                auto* group=actions->RootElement();
                if(std::string_view(group->Name())!="Root" && std::string_view(group->Name())!="root")
                    throw std::runtime_error("invalid action resource: "+file);
                readActions(result,group,true);
                result.actionFiles.push_back(std::move(file));
            }
            if(end==files.npos) break;
            files.remove_prefix(end+1);
        }
    }
    return result;
}
void FGKObjectActionProcessor::PlayAction(const FGKActorRes& actor,const std::string& action) {
    active_=actor.actions.at(action); next_=0; elapsed_=0;
}
void FGKObjectActionProcessor::ClearAction() { active_.clear();next_=0;elapsed_=0; }
void FGKObjectActionProcessor::Tick(std::uint32_t ms) {
    if(active_.empty()) return;
    auto start=elapsed_; elapsed_+=ms;
    std::vector<FGKActorRes::Behaviour> events;
    while(next_<active_.size() && active_[next_].start<=elapsed_) {
        auto& b=active_[next_++];
        if(b.name=="Transform" && b.duration==0) position+=b.offset;
        if(onStart) events.push_back(b);
    }
    bool done=next_==active_.size();
    for(size_t i=0;i<next_;++i) {
        const auto& b=active_[i];
        auto end=std::uint64_t(b.start)+b.duration;
        if(b.indefinite || elapsed_<end) done=false;
        if(b.name=="Transform" && b.duration && start<end) {
            auto dt=std::min(end,elapsed_)-std::max<std::uint64_t>(start,b.start);
            position+=b.offset*(float(dt)/float(b.duration));
        }
    }
    if(done) ClearAction();
    // A callback may start a new action. Never retain iterators into active_ here.
    auto callback=onStart;
    for(auto& e:events) callback(e);
}
void FGKModule::Tick(std::int32_t ms,std::uint32_t) {
    if(ms<0) return;
    for(auto& [name,obj]:objects) obj.Tick(std::uint32_t(ms));
}
}
