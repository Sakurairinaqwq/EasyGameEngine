#include <EGE/Animation.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace EGEFramework {
using namespace EGE;
const FInterpolator& FInterpolator::Find(std::string_view name) {
#define CURVE(func,id) {#func,id,Interpolation::func,Interpolation::Integral##func}
#define FAMILY(f,id) CURVE(f##In,id "_i"),CURVE(f##Out,id "_o"),CURVE(f##InOut,id "_io"),CURVE(f##OutIn,id "_oi")
    static const FInterpolator curves[]={
        CURVE(Current,"cr"),CURVE(Next,"ne"),CURVE(Middle,"md"),CURVE(Linear,"li"),
        FAMILY(Sine,"si"),FAMILY(Quad,"qd"),FAMILY(Cubic,"cu"),FAMILY(Quart,"qr"),FAMILY(Quint,"qn"),
        FAMILY(Expo,"ex"),FAMILY(Circ,"ci"),FAMILY(Elastic,"el"),FAMILY(Back,"ba"),FAMILY(Bounce,"bo")
    };
#undef FAMILY
#undef CURVE
    if(name=="none" || name=="step") name="cr";
    if(name=="linear") name="li";
    if(name=="acceleration") name="qd_i";
    if(name=="deceleration") name="qd_o";
    for(auto& curve:curves) if(curve.name==name || curve.code==name) return curve;
    throw std::invalid_argument("unknown interpolation: "+std::string(name));
}
namespace {
std::string field(const XMLElement* e,const char* name) {
    if(auto* a=e->Attribute(name)) return a;
    if(auto* child=e->FirstChildElement(name);child && child->GetText()) return child->GetText();
    return {};
}
int number(const XMLElement* e,const char* key,int fallback) {
    if (auto* child=e->FirstChildElement(key)) return child->IntText(fallback);
    return e->IntAttribute(key,fallback);
}
}
F2DAnimation F2DAnimation::Load(const XMLFile& doc) {
    F2DAnimation out;
    auto* root=doc.RootElement();
    if(!root) throw std::runtime_error("empty animation");
    const auto* defaults=root->FirstChildElement("settings");
    std::map<std::string,size_t> index;
    if(auto* model=root->FirstChildElement("Model")) {
        auto* parts=model->FirstChildElement("partList");
        for(auto* p=parts?parts->FirstChildElement():nullptr;p;p=p->NextSiblingElement()) {
            F2DAnimationNode node;
            node.name=field(p,"name"); node.parent=number(p,"parentIndex",-1);
            if(node.parent< -1 || node.parent>=int(out.nodes_.size()) || node.name.empty() || !index.emplace(node.name,out.nodes_.size()).second)
                throw std::runtime_error("invalid part hierarchy");
            out.nodes_.push_back(node);
        }
    }
    auto* list=root->FirstChildElement("animeList");
    if(!list) throw std::runtime_error("animation missing animeList");
    for(auto* a=list->FirstChildElement("anime");a;a=a->NextSiblingElement("anime")) {
        auto name=field(a,"name");
        if(name.empty() || out.actions_.contains(name)) throw std::runtime_error("invalid animation name");
        auto& action=out.actions_[name];
        auto* settings=a->FirstChildElement("settings");
        if(!settings) settings=defaults?defaults:a;
        action.fps=number(settings,"fps",defaults?number(defaults,"fps",30):30);
        action.frames=number(settings,"frameCount",defaults?number(defaults,"frameCount",0):0);
        if(action.frames<=0 || action.fps<=0) throw std::runtime_error("invalid animation timing");
        auto* parts=a->FirstChildElement("partAnimes");
        if(!parts) throw std::runtime_error("animation missing partAnimes");
        for(auto* p=parts->FirstChildElement("partAnime");p;p=p->NextSiblingElement("partAnime")) {
            auto part=field(p,"partName");
            if(part.empty()) throw std::runtime_error("missing part name");
            if(!index.contains(part)) {
                index[part]=out.nodes_.size();
                F2DAnimationNode node; node.name=part; out.nodes_.push_back(node);
            }
            action.parts.resize(out.nodes_.size());
            auto& tracks=action.parts[index.at(part)];
            auto* attrs=p->FirstChildElement("attributes");
            for(auto* attr=attrs?attrs->FirstChildElement("attribute"):nullptr;attr;attr=attr->NextSiblingElement("attribute")) {
                auto tag=field(attr,"tag");
                if(tag.empty() || tracks.contains(tag)) throw std::runtime_error("invalid attribute tag");
                auto& keys=tracks[tag].keys;
                for(auto* k=attr->FirstChildElement("key");k;k=k->NextSiblingElement("key")) {
                    auto* val=k->FirstChildElement("value");
                    int time=number(k,"time",-1);
                    if(time<0 || (!keys.empty() && time<=keys.back().frame)) throw std::runtime_error("keys must be increasing");
                    auto ip=field(k,"ipType");
                    float value=val?val->FloatText():k->FloatAttribute("value");
                    if(!std::isfinite(value)) throw std::runtime_error("nonfinite animation key");
                    bool discrete=tag=="CELL" || tag=="FLPH" || tag=="FLPV" || tag=="HIDE";
                    auto& curve=FInterpolator::Find(discrete || ip.empty()?"cr":ip);
                    keys.push_back({float(time),value,&curve,tag=="CELL" && val?field(val,"name"):std::string()});
                }
                if(keys.empty()) throw std::runtime_error("empty animation track");
            }
        }
    }
    if(out.nodes_.empty() || out.actions_.empty()) throw std::runtime_error("empty animation model");
    for(auto& [name,action]:out.actions_) action.parts.resize(out.nodes_.size());
    return out;
}
const F2DAnimation::Key* F2DAnimation::Track::Previous(float frame) const {
    auto it=std::upper_bound(keys.begin(),keys.end(),frame,[](float f,const auto& key){return f<key.frame;});
    return it==keys.begin()?nullptr:&*std::prev(it);
}
float F2DAnimation::Track::Evaluate(float frame) const {
    auto* k=Previous(frame);
    if(!k) return keys.front().value;
    if(k==&keys.back()) return k->value;
    float t=(frame-k->frame)/(k[1].frame-k->frame);
    return std::lerp(k->value,k[1].value,k->curve->Calculate(t));
}
void F2DAnimation::PlayAction(const std::string& name,bool loop) {
    if(!actions_.contains(name)) throw std::invalid_argument("missing action: "+name);
    current_=name; loop_=loop; paused_=false; SetFrame(0);
}
void F2DAnimation::StopAction() {current_.clear();frame_=0;}
void F2DAnimation::Tick(std::uint32_t ms) {
    if (IsPlayingAction()) SetFrame(frame_+double(ms)*actions_.at(current_).fps/1000.0);
}
void F2DAnimation::SetFrame(double frame) {
    if(!std::isfinite(frame) || frame<0 || current_.empty()) throw std::invalid_argument("invalid animation seek");
    auto& action=actions_.at(current_);
    finished_=!loop_ && frame>=action.frames;
    frame_=loop_?std::fmod(frame,action.frames):std::min(frame,double(action.frames));
    const float f=std::min(float(frame_),float(action.frames-1));
    for(size_t i=0;i<nodes_.size();++i) {
        auto& node=nodes_[i]; auto& tracks=action.parts[i];
        auto get=[&](const char* tag,float fallback=0.f){
            auto it=tracks.find(tag); return it==tracks.end()?fallback:it->second.Evaluate(f);
        };
        node.cell.clear();
        if(auto it=tracks.find("CELL");it!=tracks.end()) if(auto* k=it->second.Previous(f)) node.cell=k->cell;
        node.size={get("SIZX"),get("SIZY")}; node.pivot={get("PVTX"),get("PVTY")};
        node.uvTranslate={get("UVTX"),get("UVTY")}; node.uvScale={get("UVSX",1),get("UVSY",1)};
        node.alpha=std::clamp(get("ALPH",1),0.f,1.f); node.priority=get("PRIO"); node.hidden=get("HIDE")!=0;
        Vector2 scale(get("SCLX",1)*(get("FLPH")?-1.f:1.f),get("SCLY",1)*(get("FLPV")?-1.f:1.f));
        node.world=Matrix3({get("POSX"),-get("POSY")},scale,-get("ROTZ")*Math::cPi/180.f);
        if(node.parent>=0) {
            auto& parent=nodes_[node.parent];
            node.world*=parent.world; node.alpha*=parent.alpha; node.hidden|=parent.hidden;
        }
    }
}
void F2DAnimation::RenderOverlay(GraphicCanvas& canvas,const std::map<std::string,F2DSprite>& cells,const Matrix3& transform) const {
    if(current_.empty()) return;
    std::vector<const F2DAnimationNode*> order;
    for(auto& n:nodes_) if(!n.hidden && !n.cell.empty()) order.push_back(&n);
    std::stable_sort(order.begin(),order.end(),[](auto a,auto b){return a->priority<b->priority;});
    for(auto* node:order) {
        auto s=cells.find(node->cell);
        if(s==cells.end()) continue;
        auto sprite=s->second;
        if(node->size.x>0) sprite.size.x=node->size.x;
        if(node->size.y>0) sprite.size.y=node->size.y;
        // SpriteStudio uses positive Y up for part origins and cell pivots.
        sprite.offset+=Vector2(-node->pivot.x,node->pivot.y)*sprite.size;
        sprite.uv.r=sprite.uv.l+(sprite.uv.r-sprite.uv.l)*node->uvScale.x+node->uvTranslate.x;
        sprite.uv.b=sprite.uv.t+(sprite.uv.b-sprite.uv.t)*node->uvScale.y+node->uvTranslate.y;
        sprite.uv.l+=node->uvTranslate.x; sprite.uv.t+=node->uvTranslate.y;
        sprite.RenderOverlay(canvas,node->world*transform,(Pixel(node->alpha*255+.5f)<<24)|0xffffff);
    }
}
}
