#include <EGE/Framework.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <mutex>
#include <set>

namespace EGEFramework {
using namespace EGE;
namespace {
const XMLElement* findRoot(const XMLFile& doc,const char* name) {
    auto* root=doc.RootElement();
    if(root && std::string_view(root->Name())!=name) root=root->FirstChildElement(name);
    return root;
}
const char* attribute(const XMLElement& e,const char* key,const char* fallback="") {
    auto* value=e.Attribute(key);
    return value?value:fallback;
}
float number(const XMLElement& e,const char* key,float fallback=0) {
    if(!e.Attribute(key)) return fallback;
    float value;
    if(e.QueryFloatAttribute(key,&value)!=tinyxml2::XML_SUCCESS || !std::isfinite(value) || std::abs(value)>1000000.f)
        throw std::runtime_error(std::string("invalid ")+e.Name()+"."+key);
    return value;
}
float particleTime(const XMLElement& e,const char* key,float fallback=-1) {
    // Older files serialized the unlimited sentinel as uint32_t.
    if(e.Attribute(key,"4294967295")) return -1;
    float t=number(e,key,fallback);
    return t<0?-1:t;
}
std::u32string utf32(std::string_view s) {
    std::u32string result;
    for(size_t i=0;i<s.size();) {
        auto first=static_cast<unsigned char>(s[i++]);
        if(first<128) {result+=first;continue;}
        unsigned n=first<0xc2 || first>0xf4?0:first<0xe0?1:first<0xf0?2:3;
        char32_t cp=first&(63u>>n);
        if(!n || i+n>s.size()) throw std::runtime_error("bad UTF-8");
        for(unsigned k=0;k<n;++k) {
            auto b=static_cast<unsigned char>(s[i++]);
            if((b&192)!=128) throw std::runtime_error("bad UTF-8 continuation");
            cp=(cp<<6)|(b&63);
        }
        if((n==2 && cp<2048) || (n==3 && cp<65536) || (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff)
            throw std::runtime_error("invalid Unicode scalar");
        result+=cp;
    }
    return result;
}
}
struct FGraphicParticlePlayer::RenderCache {
    struct Asset {std::optional<F3DModel> model;std::vector<F3DMesh> meshes;};
    std::mutex mutex;
    const FResourceManager* manager=nullptr;
    std::map<std::string,Asset> assets;
};
FGraphicParticlePlayer::FGraphicParticlePlayer():renderCache_(std::make_shared<RenderCache>()) {}
void FGraphicParticlePlayer::ClearRenderCache() {
    std::lock_guard guard(renderCache_->mutex);
    renderCache_->assets.clear();renderCache_->manager=nullptr;
}
void F3DScene::Render(GraphicCanvas& canvas,const Matrix4& vp) const {
    for(bool transparent:{false,true}) for(auto& m:meshes)
        if(!m.hidden && m.geometry.transparent==transparent)
            canvas.DrawMesh(m.geometry,m.local*vp,m.texture,m.tint);
}
void FGraphicParticlePlayer::Track::Load(const XMLElement& node) {
    milliseconds=node.BoolAttribute("time"); loop=node.BoolAttribute("loop");
    std::string_view type=node.Name();
    for(auto* f=node.FirstChildElement("frame");f;f=f->NextSiblingElement("frame")) {
        float t=number(*f,"t");
        if(t<0 || keys.size()>=4096) throw std::runtime_error("particle keyframe limits");
        Vector3 v(0,0,0);
        if(type=="alpha") v.x=std::clamp(number(*f,"a",255),0.f,255.f);
        else if(type=="rotation") v.x=number(*f,"r");
        else if(type=="color") {
            Color c(f->UnsignedAttribute("c",0xffffff));
            v={float(c.r),float(c.g),float(c.b)};
        } else {
            float base=type=="scale"?1.f:0.f;
            v.x=number(*f,"x",base);
            bool same=node.BoolAttribute("xyzsame");
            v.y=same?v.x:number(*f,"y",base);
            v.z=same?v.x:number(*f,"z",base);
        }
        keys.push_back({t,v});
    }
    std::stable_sort(keys.begin(),keys.end(),[](auto& a,auto& b){return a.t<b.t;});
}
Vector3 FGraphicParticlePlayer::Track::Sample(float age,float fraction,Vector3 fallback) const {
    if(keys.empty()) return fallback;
    float t=milliseconds?age:fraction;
    if(loop && keys.back().t>0) t=std::fmod(t,keys.back().t);
    auto b=std::upper_bound(keys.begin(),keys.end(),t,[](float time,auto& key){return time<key.t;});
    if(b==keys.begin()) return b->value;
    auto a=b-1;
    if(b==keys.end()) return a->value;
    const float span=b->t-a->t;
    return span>0?a->value+(b->value-a->value)*((t-a->t)/span):b->value;
}
FGraphicParticlePlayer::Emitter FGraphicParticlePlayer::ReadEmitter(const XMLElement& node) {
    Emitter e;
    e.name=attribute(node,"res");
    e.animation=attribute(node,"ani");
    e.renderType=attribute(node,"render_type","overlay");
    if(auto* cls=node.Attribute("class")) {
        std::string_view name=cls;
        if(name.empty()) e.kind=Kind::Empty;
        else if(name=="F2DSprite") e.kind=Kind::Sprite;
        else if(name=="F2DAnimation") e.kind=Kind::Animation;
        else if(name=="F3DModel") e.kind=Kind::Model;
        else if(name=="F3DMesh") e.kind=Kind::Mesh;
        else throw std::runtime_error("unsupported particle class: "+std::string(name));
    }
    e.clock=-number(node,"delay");
    e.duration=particleTime(node,"duration");
    auto times=[&](const char* lo,const char* hi) {
        float a=particleTime(node,lo),b=particleTime(node,hi,a);
        if(a>b || (a<0)!=(b<0)) throw std::runtime_error(std::string("invalid particle range: ")+lo);
        return Range{a,b};
    };
    e.life=times("life_min","life_max"); e.interval=times("interval_min","interval_max");
    float count=number(node,"number",1);
    if(e.clock>0 || count<1 || count>e.maxCount || std::floor(count)!=count || e.life.low==0)
        throw std::runtime_error("particle timing or count limits");
    e.count={count,count};
    auto range=[&](const char* lo,const char* hi,float base=0.f) {
        float a=number(node,lo,base),b=number(node,hi,a);
        return Range{std::min(a,b),std::max(a,b)};
    };
    e.position3={number(node,"pos_x")+number(node,"obj_offset_x"),
                 number(node,"pos_y")+number(node,"obj_offset_y"),
                 number(node,"pos_z")+number(node,"obj_offset_z")};
    e.direction=attribute(node,"dir_type","same");
    e.angle=number(node,"dir_z");
    e.coneDirection=number(node,"cone_dir");
    // The source importer passes dir_x/y/z as Euler angles to SetInitDirection.
    e.direction3={number(node,"dir_x"),number(node,"dir_y"),number(node,"dir_z")};
    e.rotationAxis={number(node,"rot_axis_x"),number(node,"rot_axis_y"),number(node,"rot_axis_z")};
    auto spread=[&](char axis) {
        const std::string prefix="pos_size_"+std::string(1,axis)+"_";
        const std::string in=prefix+"in";
        const std::string out=prefix+"out";
        const std::string low=prefix+"min";
        const std::string high=prefix+"max";
        const bool hasNewRange=node.Attribute(low.c_str()) || node.Attribute(high.c_str());
        if(hasNewRange) return range(low.c_str(),high.c_str());
        return range(in.c_str(),out.c_str());
    };
    e.spreadX=spread('x');
    e.spreadY=spread('y');
    e.spreadZ=spread('z');
    e.colorMin=node.UnsignedAttribute("color_min",0xffffffff);
    e.colorMax=node.UnsignedAttribute("color_max",e.colorMin);
    e.colorAllRandom=node.BoolAttribute("color_allrnd");
    e.shape=attribute(node,"pos_type","pos");
    if(e.shape!="pos" && e.shape!="box" && e.shape!="circle" && e.shape!="cylinder")
        throw std::runtime_error("unsupported particle position: "+e.shape);
    e.speed=range("speed_min","speed_max"); e.gravity=number(node,"gravity");
    e.cone=range("cone_min","cone_max");
    e.rotationX=range("rotation_x_min","rotation_x_max");
    e.rotationY=range("rotation_y_min","rotation_y_max");
    e.rotationZ=range("rotation_z_min","rotation_z_max");
    e.spinX=range("rotation_delta_x_min","rotation_delta_x_max");
    e.spinY=range("rotation_delta_y_min","rotation_delta_y_max");
    e.spinZ=range("rotation_delta_min","rotation_delta_max");
    e.faceDirection=std::string_view(attribute(node,"rotation_type","zero"))=="dir";
    e.x=range("scale_x_min","scale_x_max",1); e.y=range("scale_y_min","scale_y_max",1);
    e.z=range("scale_z_min","scale_z_max",1); e.scaleSame=node.BoolAttribute("scale_same");
    e.blendState=attribute(node,"blend_state","mix");
    e.depthState=attribute(node,"depth_state","normal");
    e.baseEffect=attribute(node,"base_effect","default");
    e.mask=attribute(node,"mask");
    e.maskVisible=node.BoolAttribute("maskvisiable"); e.alphaMask=node.BoolAttribute("alphamask");
    e.attach=node.BoolAttribute("attach");
    e.attachX=node.BoolAttribute("attach_x");e.attachY=node.BoolAttribute("attach_y");e.attachZ=node.BoolAttribute("attach_z");
    e.attachRotation=node.BoolAttribute("attach_rotation");
    e.manualDepth=node.BoolAttribute("manual_depth");
    e.axialCurrentDirection=node.BoolAttribute("axial_currdirection");
    e.distance=number(node,"distance");
    e.damping=number(node,"damping"); e.percentDamping=number(node,"percent_damping");
    e.uvSpeed={number(node,"uv_speed_x"),number(node,"uv_speed_y")};
    e.uvScale={number(node,"uv_scale_x",1),number(node,"uv_scale_y",1)};
    if(node.Attribute("streak_length") &&
       (node.QueryFloatAttribute("streak_length",&e.streakLength)!=tinyxml2::XML_SUCCESS || !std::isfinite(e.streakLength)))
        throw std::runtime_error("invalid particle streak_length");
    if(auto* u=node.FirstChildElement("updater")) {
        for(auto* n=u->FirstChildElement();n;n=n->NextSiblingElement()) {
            std::string_view tag=n->Name();
            if(tag=="alpha") e.alpha.Load(*n);
            else if(tag=="color") e.tint.Load(*n);
            else if(tag=="position") e.translation.Load(*n);
            else if(tag=="rotation") e.turn.Load(*n);
            else if(tag=="scale") e.scale.Load(*n);
            else if(tag=="ani") {
                for(auto* f=n->FirstChildElement("frame");f;f=f->NextSiblingElement("frame")) {
                    ActionKey key{number(*f,"t"),number(*f,"blend_duration"),attribute(*f,"tag")};
                    if(key.time<0 || key.blend<0 || key.name.empty()) throw std::runtime_error("invalid particle animation key");
                    e.actions.push_back(std::move(key));
                }
                std::stable_sort(e.actions.begin(),e.actions.end(),[](auto& a,auto& b){return a.time<b.time;});
            } else if(tag=="mesh_visiable") {
                for(auto* f=n->FirstChildElement("frame");f;f=f->NextSiblingElement("frame")) {
                    VisibilityKey key{number(*f,"t"),f->BoolAttribute("enable"),attribute(*f,"key")};
                    if(key.time<0 || key.name.empty()) throw std::runtime_error("invalid particle visibility key");
                    e.visibility.push_back(std::move(key));
                }
                std::stable_sort(e.visibility.begin(),e.visibility.end(),[](auto& a,auto& b){return a.time<b.time;});
            } else e.unsupported.push_back("updater/"+std::string(tag));
        }
    }
    return e;
}
FGraphicParticlePlayer FGraphicParticlePlayer::Load(const XMLFile& doc,std::uint32_t seed) {
    FGraphicParticlePlayer player;
    player.random_.seed(seed);
    auto* particle=findRoot(doc,"Particle");
    if(!particle) particle=findRoot(doc,"particle");
    if(particle) {
        player.tint_=particle->UnsignedAttribute("color",0xffffffff);
        for(auto* e=particle->FirstChildElement();e;e=e->NextSiblingElement()) {
            if(std::string_view(e->Name())!="emitter") throw std::runtime_error(std::string("unsupported Particle child: ")+e->Name());
            if(player.EmitterCount()>=128) throw std::runtime_error("particle emitter limit");
            player.emitters_.push_back(ReadEmitter(*e));
        }
        if(player.emitters_.empty() && !particle->Attribute("name")) throw std::runtime_error("missing emitter");
        return player;
    }
    auto* legacy=findRoot(doc,"PFX");
    if(!legacy) throw std::runtime_error("expected Particle, particle or PFX");
    auto& root=*legacy;
    for(auto* e=root.FirstChildElement("Emitter");e;e=e->NextSiblingElement("Emitter")) {
        if(e->Attribute("type") && !e->Attribute("type","Point")) throw std::runtime_error("only Point emitters supported");
        Emitter emitter;emitter.renderType="overlay";emitter.blendState="mix";
        auto range=[&](const char* tag,float fallback){
            auto* node=e->FirstChildElement(tag);
            if(!node) return Range{fallback,fallback};
            float low=node->FloatAttribute("min",fallback),high=node->FloatAttribute("max",low);
            if(!(low<=high) || !std::isfinite(low+high)) throw std::runtime_error("invalid particle range");
            return Range{low,high};
        };
        if(auto* res=e->Attribute("resource_name")) emitter.name=res;
        emitter.maxCount=e->IntAttribute("max_particles_number",256);
        emitter.fps=e->IntAttribute("FPS",30);
        emitter.duration=e->FloatAttribute("duration",root.FloatAttribute("duration",-1));
        emitter.speed=range("Speed",10); emitter.life=range("Life",500); emitter.count=range("Number",1);
        emitter.x=range("SizeX",3); emitter.y=range("SizeY",3);emitter.z={1,1};
        if(emitter.fps<=0 || emitter.fps>1000 || emitter.maxCount<1 || emitter.maxCount>100000 ||
           emitter.life.low<=0 || emitter.count.low<0 || emitter.count.high>100000 || emitter.x.low<=0 || emitter.y.low<=0)
            throw std::runtime_error("particle limits");
        if(auto* p=e->FirstChildElement("Position")) emitter.position3={p->FloatAttribute("x"),p->FloatAttribute("y"),p->FloatAttribute("z")};
        player.emitters_.push_back(std::move(emitter));
    }
    if(player.emitters_.empty()) throw std::runtime_error("missing emitter");
    return player;
}
FGraphicParticlePlayer FGraphicParticlePlayer::Load(const FResourceManager& res,std::string_view path,std::uint32_t seed) {
    auto player=Load(*res.XML(path),seed);player.owner_=path;
    for(auto& emitter:player.emitters_) if(emitter.kind==Kind::Animation) {
        try {
            auto source=res.Resolve(path,emitter.name,".ssae");
            emitter.animationPlayer=F2DAnimation::Load(*res.XML(source));
            emitter.animationPlayer->PlayAction(emitter.animation);
            emitter.animationCells=F2DSprite::LoadCellMaps(res,source);
        } catch(const MissingResource& missing) {
            if(res.onMissingOptional) {res.onMissingOptional(missing.what());emitter.animationPlayer.reset();emitter.animationCells.clear();}
            else throw;
        }
    }
    return player;
}
void FGraphicParticlePlayer::Advance(Emitter& e,std::uint32_t ms) {
    e.clock+=ms;
    for(auto& p:e.particles) p.age+=float(ms);
    std::erase_if(e.particles,[](auto& p){return p.life>=0 && p.age>=p.life;});
    if(e.next<0 || e.clock<e.next) return;
    auto sample=[&](Range r){return r.low==r.high?r.low:std::uniform_real_distribution<float>(r.low,r.high)(random_);};
    if(e.interval.low>0 && e.interval.low==e.interval.high && e.life.high>0 && e.next<=e.clock-e.life.high)
        e.next+=(1+std::floor((e.clock-e.life.high-e.next)/e.interval.low))*e.interval.low;
    auto randomSphere=[&] {
        float z=sample({-1,1}),a=sample({0,Math::c2Pi}),r=std::sqrt(std::max(0.f,1-z*z));
        return Vector3(r*std::cos(a),r*std::sin(a),z);
    };
    int budget=16384;
    while(e.next<=e.clock && (e.duration<0 || e.next<e.duration)) {
        float age=float(e.clock-e.next);
        for(int j=0;j<int(e.count.low) && e.particles.size()<size_t(e.maxCount) && budget>0;++j) {
            --budget;
            float life=sample(e.life);
            if(life<0 && e.duration>=0) life=float(e.duration-e.next);
            if(life>=0 && age>=life) continue;
            Vector3 offset(0,0,0);
            if(e.shape=="box") offset={sample(e.spreadX),sample(e.spreadY),sample(e.spreadZ)};
            else if(e.shape=="circle" || e.shape=="cylinder") {
                float a=sample({0,Math::c2Pi}),r=std::sqrt(sample({0,1}));
                offset={std::cos(a)*std::lerp(e.spreadX.low,e.spreadX.high,r),
                        std::sin(a)*std::lerp(e.spreadY.low,e.spreadY.high,r),
                        e.shape=="cylinder"?sample(e.spreadZ):0.f};
            }
            float angle=e.angle+e.coneDirection;
            if(e.direction=="random") angle=sample({0,Math::c2Pi});
            else if(e.direction=="cone") angle+=(random_()&1?1.f:-1.f)*sample(e.cone);
            else if(e.direction=="centrifugal" || e.direction=="l_centrifugal" || e.direction=="centripetal")
                angle+=std::atan2(offset.y,offset.x)+(e.direction=="centripetal"?Math::cPi:0.f);
            Vector3 velocity(std::cos(angle)*sample(e.speed),std::sin(angle)*sample(e.speed),0);
            if(e.kind==Kind::Model || e.kind==Kind::Mesh) {
                Matrix4 rotationX=Matrix4::cIdentity;
                Matrix4 rotationY=Matrix4::cIdentity;
                Matrix4 rotationZ=Matrix4::cIdentity;
                rotationX.RotationX(e.direction3.x);
                rotationY.RotationY(e.direction3.y);
                rotationZ.RotationZ(e.direction3.z+e.coneDirection);

                Vector3 initialDirection=Vector3(1,0,0)*rotationX*rotationY*rotationZ;
                if(e.direction=="random") {
                    initialDirection=randomSphere();
                } else if(e.direction=="centrifugal" || e.direction=="l_centrifugal" || e.direction=="centripetal") {
                    initialDirection=offset;
                    if(e.direction=="centripetal") initialDirection=-initialDirection;
                } else if(e.direction=="cone") {
                    initialDirection.Normalize();
                    Vector3 up=std::abs(initialDirection.z)<.99f?Vector3(0,0,1):Vector3(0,1,0);
                    Vector3 side=Vector3::Cross(up,initialDirection).Normalize();
                    Vector3 other=Vector3::Cross(initialDirection,side);
                    const float coneAngle=sample(e.cone);
                    const float roll=sample({0,Math::c2Pi});
                    initialDirection=initialDirection*std::cos(coneAngle)+
                        (side*std::cos(roll)+other*std::sin(roll))*std::sin(coneAngle);
                }
                if(initialDirection.Magnitude()<1e-6f) {
                    initialDirection={1,0,0};
                } else {
                    initialDirection.Normalize();
                }
                velocity=initialDirection*sample(e.speed);
            }

            const float sizeX=sample(e.x);
            const float sizeY=e.scaleSame?sizeX:sample(e.y);
            const float sizeZ=e.scaleSame?sizeX:sample(e.z);
            Particle particle;
            particle.position=e.position3+offset;
            particle.velocity=velocity;
            particle.size={sizeX,sizeY,sizeZ};
            particle.rotation={sample(e.rotationX),sample(e.rotationY),
                               sample(e.rotationZ)+(e.faceDirection?angle:0.f)};
            particle.spin={sample(e.spinX),sample(e.spinY),sample(e.spinZ)};
            particle.life=life;
            particle.age=age;
            if(e.colorAllRandom) {
                auto randomChannel=[&](unsigned shift) {
                    const float low=float((e.colorMin>>shift)&255);
                    const float high=float((e.colorMax>>shift)&255);
                    const Range channelRange{std::min(low,high),std::max(low,high)};
                    return static_cast<std::uint8_t>(std::clamp(sample(channelRange),0.f,255.f)+.5f);
                };
                particle.color=Color(randomChannel(16),randomChannel(8),
                                     randomChannel(0),randomChannel(24));
            } else {
                particle.color=Color::Lerp(e.colorMin,e.colorMax,sample({0,1}));
            }
            e.particles.push_back(std::move(particle));
        }
        if(e.interval.low<=0) {e.next=-1;break;}
        double step=std::max(1.f,sample(e.interval));
        if(budget<=0 || e.particles.size()>=size_t(e.maxCount)) {e.next=e.clock+step;break;}
        e.next+=step;
    }
}
void FGraphicParticlePlayer::Tick(std::uint32_t ms) {
    auto sample=[&](Range r){return std::uniform_real_distribution<float>(r.low,r.high)(random_);};
    for(auto& e:emitters_) {
        if(!e.fps) {
            const double previous=e.clock;
            Advance(e,ms);
            if(e.animationPlayer) {
                const double activeEnd=e.duration<0?e.clock:std::min(e.clock,e.duration);
                const double active=std::max(0.0,activeEnd-std::max(0.0,previous));
                if(active>0 && !e.particles.empty()) e.animationPlayer->Tick(std::uint32_t(active+.5));
            }
            continue;
        }
        for(auto& p:e.particles) {p.age+=float(ms);p.position+=p.velocity*(ms*.001f);}
        std::erase_if(e.particles,[](auto& p){return p.age>=p.life;});
        float active=e.duration<0?float(ms):std::clamp(float(e.duration-e.clock),0.f,float(ms));
        e.clock+=float(ms); e.accumulated+=active*e.fps;
        int ticks=int(std::min(10000.f,e.accumulated/1000.f)); e.accumulated=std::fmod(e.accumulated,1000.f);
        for(int i=0;i<ticks && e.particles.size()<size_t(e.maxCount);++i) {
            int count=int(std::round(sample(e.count)));
            for(int j=0;j<count && e.particles.size()<size_t(e.maxCount);++j) {
                float angle=sample({0,Math::c2Pi}),life=sample(e.life),speed=sample(e.speed);
                Particle particle;
                particle.position=e.position3;particle.velocity={std::cos(angle)*speed,std::sin(angle)*speed,0};
                particle.size={sample(e.x),sample(e.y),1};particle.life=life;
                e.particles.push_back(std::move(particle));
            }
        }
    }
}
void FGraphicParticlePlayer::RenderOverlay(GraphicCanvas& canvas,Vector2 origin,const std::map<std::string,F2DSprite>& cells) const {
    RenderTransformed(canvas,Matrix3::CreateTranslation(origin),cells);
}
void FGraphicParticlePlayer::RenderTransformed(GraphicCanvas& canvas,const Matrix3& transform,const std::map<std::string,F2DSprite>& cells) const {
    static const GraphicTexture2D white{1,1,{0xffffffff}};
    for(auto& e:emitters_) {
        if(e.kind==Kind::Animation) {
            if(e.renderType!="overlay" || !e.animationPlayer || e.particles.empty()) continue;
            for(const auto& p:e.particles) {
                const float t=p.life>0?p.age/p.life:0;
                const auto delta=e.translation.Sample(p.age,t,{0,0,0});
                const auto scale=e.scale.Sample(p.age,t,{1,1,1});
                const auto turn=e.turn.Sample(p.age,t,{0,0,0});
                Vector2 pos{p.position.x+p.velocity.x*p.age+delta.x,
                            p.position.y+p.velocity.y*p.age+delta.y+.5f*e.gravity*p.age*p.age};
                Matrix3 world(pos,{p.size.x*scale.x,p.size.y*scale.y},p.rotation.z+p.spin.z*p.age+turn.x);
                e.animationPlayer->RenderOverlay(canvas,e.animationCells,world*transform);
            }
            continue;
        }
        if(e.kind!=Kind::Sprite || e.renderType!="overlay") continue;
        const auto blend=e.blendState=="additive"?BlendMode::Additive:e.blendState=="multi"?BlendMode::Multiply:BlendMode::Mix;
        auto it=cells.find(e.name);
        for(auto& p:e.particles) {
            if(e.fps) {
                Pixel c=(Pixel(255*(1-p.age/p.life))<<24)|0xffffff;
                auto world=Matrix3::CreateTranslation(p.position.x,p.position.y)*transform;
                if(it==cells.end()) canvas.DrawSprite(white,world,{p.size.x,p.size.y},{0,0,1,1},c,false,blend);
                else { auto sprite=it->second; sprite.size={p.size.x,p.size.y}; sprite.RenderOverlay(canvas,world,c,blend); }
                continue;
            }
            if(it==cells.end()) continue;
            float t=p.life>0?p.age/p.life:0;
            auto delta=e.translation.Sample(p.age,t,{0,0,0});
            auto scale=e.scale.Sample(p.age,t,{1,1,1});
            float angle=p.rotation.z+p.age*p.spin.z+e.turn.Sample(p.age,t,{0,0,0}).x;
            Vector2 pos{p.position.x+p.velocity.x*p.age+delta.x,
                        p.position.y+p.velocity.y*p.age+delta.y+.5f*e.gravity*p.age*p.age};
            auto rgb=e.tint.Sample(p.age,t,{255,255,255});
            float a=e.alpha.Sample(p.age,t,{255,0,0}).x;
            Color tint=Color(tint_)*Color(p.color)*Color(_byte(rgb.x+.5f),_byte(rgb.y+.5f),_byte(rgb.z+.5f),_byte(a+.5f));
            if(tint.a) it->second.RenderOverlay(canvas,Matrix3(pos,{p.size.x*scale.x,p.size.y*scale.y},angle)*transform,tint,blend);
        }
    }
}
namespace {
Pixel particleMultiply(Pixel a,Pixel b) {
    Pixel out=0;
    for(unsigned shift=0;shift<32;shift+=8) out|=(((((a>>shift)&255)*((b>>shift)&255)+127)/255)<<shift);
    return out;
}
bool particleSprite3D(std::string_view type) {
    return type=="rect" || type=="sceen_aligned" || type=="viewpoint_oriented" || type=="axial";
}
DepthMode particleDepthMode(std::string_view state) {
    if(state=="read_only") return DepthMode::ReadOnly;
    if(state=="always_pass") return DepthMode::AlwaysPass;
    if(state=="always_pass_read_only") return DepthMode::AlwaysPassReadOnly;
    return DepthMode::Normal;
}
Vector3 particleUnit(Vector3 value,Vector3 fallback) {
    const float length=value.Magnitude();
    return length>1e-6f && std::isfinite(length)?value/length:fallback;
}
void drawParticleBillboard(GraphicCanvas& canvas,const F2DSprite& sprite,const Matrix4& viewProjection,
                           const FGraphicParticleCamera& camera,Vector3 position,Vector2 scale,
                           Vector3 rotation,Vector3 velocity,bool axialCurrent,std::string_view type,
                           Pixel tint,BlendMode blend,DepthMode depth) {
    if(!sprite.texture || !(sprite.size.x>0 && sprite.size.y>0 && scale.x>0 && scale.y>0)) return;
    Vector3 right=particleUnit(camera.right,{1,0,0});
    Vector3 up=particleUnit(camera.up,{0,0,1});
    const auto toCamera=particleUnit(camera.position-position,particleUnit(Vector3::Cross(right,up),{0,1,0}));
    if(type=="rect") {
        // Rectangles retain their emitter-local XY plane; local particle rotation tilts it in 3D.
        right={1,0,0};up={0,1,0};
    } else if(type=="viewpoint_oriented") {
        right=particleUnit(Vector3::Cross(up,toCamera),right);
        up=particleUnit(Vector3::Cross(toCamera,right),up);
    } else if(type=="axial") {
        const Vector3 axis=axialCurrent?particleUnit(velocity,{0,0,1}):Vector3(0,0,1);
        right=particleUnit(Vector3::Cross(axis,toCamera),right);
        up=particleUnit(Vector3::Cross(toCamera,right),up);
    }
    const Vector3 normal=particleUnit(Vector3::Cross(right,up),toCamera);
    Matrix4 basis(right.x,right.y,right.z,0,up.x,up.y,up.z,0,normal.x,normal.y,normal.z,0,0,0,0,1);
    Matrix4 rx=Matrix4::cIdentity,ry=Matrix4::cIdentity,rz=Matrix4::cIdentity;
    rx.RotationX(rotation.x);ry.RotationY(rotation.y);rz.RotationZ(rotation.z);
    const Matrix4 orientation=rx*ry*rz*basis;
    right=particleUnit(Vector3(1,0,0)*orientation,right);
    up=particleUnit(Vector3(0,1,0)*orientation,up);
    const Vector2 half(sprite.size.x*scale.x*.5f,sprite.size.y*scale.y*.5f);
    position+=right*sprite.offset.x+up*sprite.offset.y;
    const std::array<Vector3,4> corners={
        position-right*half.x-up*half.y,position+right*half.x-up*half.y,
        position+right*half.x+up*half.y,position-right*half.x+up*half.y};
    GeometryMeshChunk quad;quad.name="particle_billboard";quad.vertexType=GeometryMeshChunk::Position|GeometryMeshChunk::Color|GeometryMeshChunk::UV;
    quad.vertices.reserve(4);
    for(unsigned i=0;i<4;++i) {
        bool rightUV=i==1 || i==2,bottomUV=i>=2;
        if(sprite.rotate){std::swap(rightUV,bottomUV);rightUV=!rightUV;}
        GeometryVertex vertex;vertex.x=corners[i].x;vertex.y=corners[i].y;vertex.z=corners[i].z;
        vertex.u=rightUV?sprite.uv.r:sprite.uv.l;vertex.v=bottomUV?sprite.uv.b:sprite.uv.t;vertex.color=0xffffffff;
        quad.vertices.push_back(vertex);
    }
    quad.indices={0,1,2,0,2,3};
    canvas.DrawMesh(quad,viewProjection,sprite.texture,tint,blend,depth);
}
}
void FGraphicParticlePlayer::ValidateResources(const FResourceManager& res,std::string_view owner) const {
    if(owner.empty()) owner=owner_;
    std::map<std::string,F3DModel> models;
    std::map<std::string,std::vector<GeometryMeshChunk>> meshes;
    for(const auto& e:emitters_) {
        if(e.kind==Kind::Empty || e.kind==Kind::Sprite) continue;
        std::string source;
        try { source=res.Resolve(owner,e.name,e.kind==Kind::Model?".mdl":e.kind==Kind::Mesh?".3dmsh":".ssae"); }
        catch(const MissingResource& missing) {
            if(res.onMissingOptional) {res.onMissingOptional(missing.what());continue;}
            throw;
        }
        if(e.kind==Kind::Model) {
            auto [it,inserted]=models.try_emplace(source);
            if(inserted) it->second=F3DModel::Load(res,source);
            auto checkAction=[&](std::string_view action) {
                if(action.empty()) return;
                try { (void)it->second.LoadAction(res,source,action); }
                catch(const MissingResource& missing) {
                    if(res.onMissingOptional) res.onMissingOptional(missing.what()); else throw;
                }
            };
            checkAction(e.animation);
            for(auto& key:e.actions) checkAction(key.name);
            for(auto& key:e.visibility)
                if(std::none_of(it->second.meshes.begin(),it->second.meshes.end(),[&](auto& mesh){return mesh.objectName==key.name;}))
                    throw std::runtime_error("missing model mesh: "+key.name+" in "+source);
        } else if(e.kind==Kind::Mesh) {
            auto [it,inserted]=meshes.try_emplace(source);
            if(inserted) it->second=res.Mesh(source);
            if(it->second.empty()) throw std::runtime_error("empty particle mesh: "+source);
            for(const auto& chunk:it->second) if(!chunk.texture.empty()) {
                try { (void)res.Texture(res.Resolve(source,chunk.texture)); }
                catch(const MissingResource& missing) {
                    if(res.onMissingOptional) res.onMissingOptional(missing.what()); else throw;
                }
            }
        } else {
            try {
                auto animation=F2DAnimation::Load(*res.XML(source));
                animation.PlayAction(e.animation);
                (void)F2DSprite::LoadCellMaps(res,source);
            } catch(const MissingResource& missing) {
                if(res.onMissingOptional) res.onMissingOptional(missing.what()); else throw;
            }
        }
    }
}
std::vector<std::string> FGraphicParticlePlayer::UnsupportedFeatures() const {
    std::set<std::string> result;
    for(const auto& e:emitters_) {
        auto add=[&](std::string text){result.insert((e.name.empty()?"emitter":e.name)+": "+std::move(text));};
        if(e.kind==Kind::Animation && !e.animationPlayer) add("F2DAnimation requires resource-bound Load(resources,path)");
        if(e.kind==Kind::Animation && e.renderType!="overlay") add("render_type="+e.renderType);
        if(e.kind==Kind::Sprite && e.renderType!="overlay" && !particleSprite3D(e.renderType)) add("render_type="+e.renderType);
        if((e.kind==Kind::Model || e.kind==Kind::Mesh) && e.renderType!="geometry") add("render_type="+e.renderType);
        if(e.kind==Kind::Animation && (tint_!=0xffffffff || e.colorMin!=0xffffffff || e.colorMax!=0xffffffff || !e.alpha.keys.empty() || !e.tint.keys.empty()))
            add("F2DAnimation particle tint/alpha");
        if(e.kind==Kind::Animation && e.blendState!="mix" && e.blendState!="normal") add("F2DAnimation blend="+e.blendState);
        for(auto& feature:e.unsupported) add("unsupported "+feature);
        if(e.attach || e.attachX || e.attachY || e.attachZ || e.attachRotation) add("attached emitter placement");
        if(e.distance!=0) add("distance-triggered emission");
        if(!e.mask.empty() || e.maskVisible || e.alphaMask) add("mask/alpha-mask");
        if(e.damping!=0 || e.percentDamping!=0) add("velocity damping");
        if(e.uvSpeed.x!=0 || e.uvSpeed.y!=0 || e.uvScale.x!=1 || e.uvScale.y!=1) add("UV animation/scale");
        if(e.baseEffect!="default") add("base_effect="+e.baseEffect);
        if(e.manualDepth) add("manual_depth");
        if((e.kind==Kind::Model || e.kind==Kind::Mesh) && std::any_of(e.actions.begin(),e.actions.end(),[](const auto& key){return key.blend>0;}))
            add("model animation cross-fade");
        if(e.blendState!="mix" && e.blendState!="normal" && e.blendState!="additive" && e.blendState!="multi")
            add("blend_state="+e.blendState);
        if(e.kind==Kind::Model || e.kind==Kind::Mesh || (e.kind==Kind::Sprite && particleSprite3D(e.renderType))) {
            if(e.depthState!="normal" && e.depthState!="read_only" && e.depthState!="always_pass" && e.depthState!="always_pass_read_only")
                add("depth_state="+e.depthState);
        }
    }
    return {result.begin(),result.end()};
}
void FGraphicParticlePlayer::Render3D(const FResourceManager& res,GraphicCanvas& canvas,const Matrix4& vp) const {
    FGraphicParticleCamera camera;camera.viewProjection=vp;
    Render3D(res,canvas,camera,{});
}
void FGraphicParticlePlayer::Render3D(const FResourceManager& res,GraphicCanvas& canvas,
                                      const FGraphicParticleCamera& camera,
                                      const std::map<std::string,F2DSprite>& spriteCells) const {
    std::unique_lock cacheGuard(renderCache_->mutex);
    if(renderCache_->manager!=&res) {renderCache_->assets.clear();renderCache_->manager=&res;}
    auto& assets=renderCache_->assets;
    auto sampleColor=[](float x){return std::uint32_t(std::clamp(x,0.f,255.f)+.5f);};
    auto positionAt=[](const Emitter& emitter,const Particle& particle,const Vector3& delta) {
        Vector3 position=particle.position+(emitter.fps?Vector3(0,0,0):particle.velocity*particle.age)+delta;
        position.z+=.5f*emitter.gravity*particle.age*particle.age;
        return position;
    };
    auto tintAt=[&](const Emitter& emitter,const Particle& particle,float fraction) {
        const auto rgb=emitter.tint.Sample(particle.age,fraction,{255,255,255});
        const auto alpha=emitter.alpha.Sample(particle.age,fraction,{255,0,0}).x;
        Pixel update=(sampleColor(alpha)<<24)|(sampleColor(rgb.x)<<16)|(sampleColor(rgb.y)<<8)|sampleColor(rgb.z);
        return particleMultiply(particleMultiply(tint_,particle.color),update);
    };
    for(const auto& emitter:emitters_) {
        if(emitter.particles.empty()) continue;
        if(emitter.kind==Kind::Sprite && particleSprite3D(emitter.renderType)) {
            auto cell=spriteCells.find(emitter.name);
            if(cell==spriteCells.end()) {
                if(res.onMissingOptional) {res.onMissingOptional("missing particle sprite cell: "+emitter.name);continue;}
                throw MissingResource(emitter.name);
            }
            const auto blend=emitter.blendState=="additive"?BlendMode::Additive:emitter.blendState=="multi"?BlendMode::Multiply:BlendMode::Mix;
            const auto depth=particleDepthMode(emitter.depthState);
            for(const auto& particle:emitter.particles) {
                const float fraction=particle.life>0?particle.age/particle.life:0;
                const auto delta=emitter.translation.Sample(particle.age,fraction,{0,0,0});
                const auto scale=emitter.scale.Sample(particle.age,fraction,{1,1,1});
                const auto turn=emitter.turn.Sample(particle.age,fraction,{0,0,0});
                const auto position=positionAt(emitter,particle,delta);
                const Vector2 size{particle.size.x*scale.x,particle.size.y*scale.y};
                Vector3 rotation=particle.rotation+particle.spin*particle.age;
                rotation+=emitter.rotationAxis;rotation.z+=turn.x;
                const Pixel tint=tintAt(emitter,particle,fraction);
                if(tint>>24) drawParticleBillboard(canvas,cell->second,camera.viewProjection,camera,position,
                    size,rotation,particle.velocity,emitter.axialCurrentDirection,emitter.renderType,tint,blend,depth);
            }
            continue;
        }
        if((emitter.kind!=Kind::Model && emitter.kind!=Kind::Mesh) || emitter.renderType!="geometry") continue;
        std::string source;
        try {source=res.Resolve(owner_,emitter.name,emitter.kind==Kind::Model?".mdl":".3dmsh");}
        catch(const MissingResource& missing) {
            if(res.onMissingOptional) {res.onMissingOptional(missing.what());continue;}
            throw;
        }
        auto [it,inserted]=assets.try_emplace(source);
        if(inserted) {
            if(emitter.kind==Kind::Model) it->second.model=F3DModel::Load(res,source);
            else for(auto chunk:res.Mesh(source)) {
                F3DMesh mesh;
                if(!chunk.texture.empty()) {
                    try {mesh.texture=res.Texture(res.Resolve(source,chunk.texture));}
                    catch(const MissingResource& missing) {
                        if(res.onMissingOptional) res.onMissingOptional(missing.what()); else throw;
                    }
                }
                mesh.geometry=std::move(chunk);it->second.meshes.push_back(std::move(mesh));
            }
            if(!it->second.model && it->second.meshes.empty()) throw std::runtime_error("empty particle geometry: "+source);
        }
        for(const auto& particle:emitter.particles) {
            const float fraction=particle.life>0?particle.age/particle.life:0;
            const auto delta=emitter.translation.Sample(particle.age,fraction,{0,0,0});
            const auto scale=emitter.scale.Sample(particle.age,fraction,{1,1,1});
            const auto turn=emitter.turn.Sample(particle.age,fraction,{0,0,0});
            const Vector3 position=positionAt(emitter,particle,delta);
            Vector3 size{particle.size.x*scale.x,particle.size.y*scale.y,particle.size.z*scale.z};
            Vector3 rotation=particle.rotation+particle.spin*particle.age;
            rotation.z+=turn.x;
            Matrix4 placement=Matrix4::cIdentity;placement.Scaling(size);
            Matrix4 rx=Matrix4::cIdentity,ry=Matrix4::cIdentity,rz=Matrix4::cIdentity;
            rx.RotationX(emitter.rotationAxis.x+rotation.x);
            ry.RotationY(emitter.rotationAxis.y+rotation.y);
            rz.RotationZ(emitter.rotationAxis.z+rotation.z);
            placement=placement*rx*ry*rz;placement.SetTranslationVector(position);
            const Pixel tint=tintAt(emitter,particle,fraction);
            std::vector<F3DMesh> posed;
            if(it->second.model) {
                std::string action=emitter.animation;float actionTime=particle.age;
                for(const auto& key:emitter.actions) if(key.time<=particle.age) {action=key.name;actionTime=particle.age-key.time;} else break;
                if(action.empty()) posed=it->second.model->meshes;
                else {
                    bool available=true;
                    if(!it->second.model->actions.contains(action)) {
                        try { (void)it->second.model->LoadAction(res,source,action); }
                        catch(const MissingResource& missing) {
                            if(res.onMissingOptional) {res.onMissingOptional(missing.what());available=false;} else throw;
                        }
                    }
                    if(!available) continue;
                    posed=it->second.model->Sample(action,actionTime);
                }
            } else posed=it->second.meshes;
            for(bool transparent:{false,true}) for(auto& mesh:posed) {
                bool visible=!mesh.hidden;
                for(const auto& key:emitter.visibility) if(key.name==mesh.objectName && key.time<=particle.age) visible=key.visible;
                if(!visible || mesh.geometry.transparent!=transparent) continue;
                const auto blend=emitter.blendState=="additive"?BlendMode::Additive:emitter.blendState=="multi"?BlendMode::Multiply:BlendMode::Mix;
                canvas.DrawMesh(mesh.geometry,mesh.local*placement*camera.viewProjection,mesh.texture,
                                particleMultiply(tint,mesh.tint),blend,particleDepthMode(emitter.depthState));
            }
        }
    }
}
size_t FGraphicParticlePlayer::Count() const {size_t n=0;for(auto& e:emitters_)n+=e.particles.size();return n;}
size_t FGraphicParticlePlayer::SpriteEmitterCount() const {
    return std::count_if(emitters_.begin(),emitters_.end(),[](auto& e){return e.kind==Kind::Sprite;});
}
size_t FGraphicParticlePlayer::BillboardEmitterCount() const {
    return std::count_if(emitters_.begin(),emitters_.end(),[](const auto& e){
        return e.kind==Kind::Sprite && particleSprite3D(e.renderType);
    });
}
size_t FGraphicParticlePlayer::GeometryEmitterCount() const {
    return std::count_if(emitters_.begin(),emitters_.end(),[](auto& e){return e.kind==Kind::Model || e.kind==Kind::Mesh;});
}
size_t FGraphicParticlePlayer::AnimationEmitterCount() const {
    return std::count_if(emitters_.begin(),emitters_.end(),[](auto& e){return e.kind==Kind::Animation;});
}
size_t FGraphicParticlePlayer::EmptyEmitterCount() const {
    return std::count_if(emitters_.begin(),emitters_.end(),[](auto& e){return e.kind==Kind::Empty;});
}
std::vector<std::string> FGraphicParticlePlayer::SpriteNames() const {
    std::vector<std::string> result;
    for(auto& e:emitters_) if(e.kind==Kind::Sprite && !e.name.empty()) result.push_back(e.name);
    return result;
}
FGUIGrid FGUIGrid::Load(const XMLFile& doc) {
    auto* props=findRoot(doc,"Properties");
    if(!props) throw std::runtime_error("missing grid properties");
    std::map<std::string,std::string> parts;
    constexpr std::string_view prefix="F2DSprite|";
    for(auto* p=props->FirstChildElement("Property");p;p=p->NextSiblingElement("Property")) {
        std::string_view ref=attribute(*p,"value");
        if(!ref.starts_with(prefix) || ref.size()==prefix.size() ||
           !parts.emplace(attribute(*p,"key"),ref.substr(prefix.size())).second)
            throw std::runtime_error("invalid grid property");
    }
    if(parts.size()!=3 && parts.size()!=9) throw std::runtime_error("expected three or nine slices");
    FGUIGrid grid;
    for(char key:std::string_view(parts.size()==3?"abc":"123456789"))
        grid.cells.push_back(parts.at(std::string(1,key)));
    return grid;
}
void FGUIGrid::Render(GraphicCanvas& canvas,const std::map<std::string,F2DSprite>& sprites,
                      const Matrix3& centered,Vector2 size,Pixel tint) const {
    if(cells.size()!=3 && cells.size()!=9) throw std::invalid_argument("invalid grid size");
    if(!(size.x>0 && size.y>0)) return;
    auto dims=[](const F2DSprite& s) {return s.originalSize.x>0 && s.originalSize.y>0?s.originalSize:s.size;};
    auto cuts=[](float length,float a,float b) {
        const float f=a+b>length?length/(a+b):1.f;
        return std::array<float,4>{0,a*f,length-b*f,length};
    };
    auto first=dims(sprites.at(cells.front())),last=dims(sprites.at(cells.back()));
    auto x=cuts(size.x,first.x,last.x),y=cuts(size.y,first.y,last.y);
    if(cells.size()==3) y[1]=size.y;
    for(size_t i=0;i<cells.size();++i) {
        auto& sprite=sprites.at(cells[i]); auto src=dims(sprite);
        size_t col=i%3,row=i/3;
        Vector2 at(x[col],y[row]),extent(x[col+1]-x[col],y[row+1]-y[row]);
        if(extent.x<=0 || extent.y<=0 || src.x<=0 || src.y<=0) continue;
        sprite.RenderOverlay(canvas,Matrix3(at+(extent-size)*.5f,extent/src,0)*centered,tint);
    }
}
namespace {
using Axis=FGUIApplication::Axis;
using Widget=FGUIApplication::Widget;
using Layer=FGUIApplication::Layer;
Axis readAxis(const XMLElement* e) {
    Axis axis;
    if(!e) return axis;
    std::string_view type=attribute(*e,"sizetype","constant"),anchor=attribute(*e,"anchortype","center");
    if(type=="constant") axis.percent=false;
    else if(type!="percent") throw std::runtime_error("unsupported GUI size: "+std::string(type));
    if(anchor=="l_or_t") axis.anchor=Axis::Anchor::Start;
    else if(anchor=="r_or_b") axis.anchor=Axis::Anchor::End;
    else if(anchor!="center") throw std::runtime_error("unsupported GUI anchor: "+std::string(anchor));
    axis.size=number(*e,"size",1); axis.offset=number(*e,"anchorpos");
    if(axis.size<0) throw std::runtime_error("negative GUI size");
    return axis;
}
Vector2 alignment(std::string_view code) {
    if(code.size()!=2) return {.5f,.5f};
    return {code[0]=='l'?0.f:code[0]=='r'?1.f:.5f,code[1]=='t'?0.f:code[1]=='b'?1.f:.5f};
}
Layer readLayer(const XMLElement& c,const XMLElement& e,Layer::Kind kind) {
    Layer layer;
    layer.kind=kind; layer.order=c.IntAttribute("sort_index");
    layer.state=attribute(c,"gui_state","Normal"); layer.resource=attribute(e,"res");
    layer.align=alignment(attribute(e,"align",attribute(c,"align")));
    layer.anchor=alignment(attribute(e,"anchor"));
    layer.offset={number(e,"posx",number(c,"posx")),number(e,"posy",number(c,"posy"))};
    layer.scale={number(e,"scalex",1),number(e,"scaley",1)};
    layer.rotation=number(e,"rotation")*Math::cPi/180.f;
    layer.color=e.UnsignedAttribute("color",0xffffffff);
    if(kind==Layer::Kind::Grid && e.BoolAttribute("user_WH"))
        layer.size={number(e,"grid_sizex"),number(e,"grid_sizey")};
    return layer;
}
Layer readText(const XMLElement& c) {
    auto layer=readLayer(c,c,Layer::Kind::Text);
    layer.anchor={c.Attribute("textalign","left")?0.f:c.Attribute("textalign","right")?1.f:.5f,
                  c.Attribute("textveralign","top")?0.f:c.Attribute("textveralign","bottom")?1.f:.5f};
    layer.size={number(c,"text_sizex"),number(c,"text_sizey")};
    for(auto* b=c.FirstChildElement();b;b=b->NextSiblingElement()) {
        std::string_view tag=b->Name();
        if(!tag.starts_with("block") && tag!="FGUITextCharBlock") continue;
        layer.blocks.push_back({attribute(*b,"font"),attribute(*b,"text"),std::clamp(number(*b,"fontsize",18),1.f,512.f),
                                b->UnsignedAttribute("color",0xffffffff)});
    }
    return layer;
}
}
FGUIApplication::Widget FGUIApplication::ReadWidget(const XMLElement& e,int parent) {
    Widget w;
    std::string_view tag=e.Name();
    bool button=tag=="FGUIControlButton";
    if(!button && tag!="FGUIContainer" && tag!="FGUIContainerForm" && tag!="FGUIContainerSlider" && tag!="GUIApplication")
        throw std::runtime_error("unsupported GUI widget: "+std::string(tag));
    w.parent=parent; w.name=attribute(e,"name");
    w.enabled=e.BoolAttribute("enabled",true); w.visible=e.BoolAttribute("visible",true);
    if(auto* p=e.FirstChildElement("GUIComponentPosition")) {
        w.hor=readAxis(p->FirstChildElement("hor")); w.ver=readAxis(p->FirstChildElement("ver"));
    }
    if(auto* s=e.FirstChildElement("GUIComponentState")) {
        w.enabled&=s->BoolAttribute("enabled",true); w.visible&=s->BoolAttribute("visible",true);
        w.clip=s->BoolAttribute("clip"); w.dontClipSelf=s->BoolAttribute("dont_clip_self");
        w.radio=s->BoolAttribute("radio"); w.checkable=w.radio || s->BoolAttribute("checkable");
        w.checked=s->BoolAttribute("checked"); w.manualCheck=s->BoolAttribute("manual_check");
        if(s->BoolAttribute("editbox")) w.type=Widget::Type::EditBox;
        button|=w.checkable || s->BoolAttribute("test_point_always");
    }
    if(tag=="FGUIContainerSlider") w.type=Widget::Type::Slider;
    for(auto* c=e.FirstChildElement();c;c=c->NextSiblingElement()) {
        std::string_view component=c->Name();
        if(c->Attribute("gui_state","Focus") || c->Attribute("gui_state","CheckFocus")) button=true;
        if(component=="FGUIComponentSlider") {
            w.type=Widget::Type::Slider; w.vertical=c->Attribute("direction","vert")!=nullptr;
            w.enabled&=!c->BoolAttribute("lock");
        } else if(component=="FGUIComponentEditBox") w.type=Widget::Type::EditBox;
        else if(component=="FGUIComponentSound") {
            for(auto* a=c->FirstChildElement("sound_event");a;a=a->NextSiblingElement("sound_event"))
                if(a->Attribute("event_id","Click") && *attribute(*a,"sound_res_name")) button=true;
        } else if(component=="FGUIComponentText") {
            w.layers.push_back(readText(*c));
        } else if(component=="FGUIComponentParticlePlayer") {
            w.layers.push_back(readLayer(*c,*c,Layer::Kind::Particle));
        } else if(component=="FGUIComponent2DGraphic" || component=="FGUIComponentProgressBar" || component=="FGUIComponent3x3Grid") {
            for(auto* a=c->FirstChildElement();a;a=a->NextSiblingElement()) {
                std::string_view part=a->Name();
                if(part.starts_with("progress")) {
                    if(w.type!=Widget::Type::Progress) {
                        float lo=number(*a,"min"),hi=number(*a,"max",100);
                        w.value=hi>lo?std::clamp((number(*a,"value")-lo)/(hi-lo),0.f,1.f):0;
                        w.type=Widget::Type::Progress;
                    }
                    // Radial and multi-part bars have no matching canvas primitive.
                    if(a->Attribute("direction","right")) w.layers.push_back(readLayer(*c,*a,Layer::Kind::Progress));
                } else if(part.starts_with("grid")) w.layers.push_back(readLayer(*c,*a,Layer::Kind::Grid));
                else if((part.starts_with("image") || part.starts_with("background") || part=="event") && *attribute(*a,"res")) {
                    auto layer=readLayer(*c,*a,Layer::Kind::Image);
                    if(a->Attribute("id","focuson")) layer.state="Focus";
                    w.layers.push_back(std::move(layer));
                }
            }
        }
    }
    std::stable_sort(w.layers.begin(),w.layers.end(),[](auto& a,auto& b){return a.order<b.order;});
    if(w.type==Widget::Type::Container && button) w.type=Widget::Type::Button;
    for(auto& layer:w.layers) if(layer.kind==Layer::Kind::Text && layer.state=="Normal") {
        if(w.type==Widget::Type::Container) w.type=Widget::Type::Label;
        for(auto& b:layer.blocks) w.title+=b.text;
        break;
    }
    return w;
}
FGUIApplication FGUIApplication::Load(const XMLFile& doc) {
    FGUIApplication ui;
    std::unordered_set<std::string> names;
    if(auto* app=findRoot(doc,"GUIApplication")) {
        ui.componentLayout_=true;
        auto read=[&](auto& self,const XMLElement& node,int parent)->void {
            if(ui.widgets_.size()>=65536) throw std::runtime_error("GUI widget limit");
            auto w=ReadWidget(node,parent);
            if((parent>=0 && w.name.empty()) || !names.insert(w.name).second) throw std::runtime_error("invalid widget name: "+w.name);
            int index=int(ui.widgets_.size());
            ui.widgets_.push_back(std::move(w));
            if(auto* group=node.FirstChildElement("Child"))
                for(auto* child=group->FirstChildElement();child;child=child->NextSiblingElement()) self(self,*child,index);
        };
        read(read,*app,-1);
        ui.Layout(1280,720);
        return ui;
    }
    auto* root=findRoot(doc,"Application");
    if(!root) throw std::runtime_error("expected GUIApplication or Application");
    auto load=[&](auto& self,const XMLElement& group,int x,int y)->void {
        for(auto* e=group.FirstChildElement();e;e=e->NextSiblingElement()) {
            std::string_view tag=e->Name();
            int left=x+std::clamp(e->IntAttribute("x"),-100000,100000);
            int top=y+std::clamp(e->IntAttribute("y"),-100000,100000);
            int w=e->IntAttribute("width",100),h=e->IntAttribute("height",32);
            if(w<=0 || h<=0 || w>32768 || h>32768) throw std::runtime_error("widget size");
            if(tag=="VBox" || tag=="HBox" || tag=="Container") self(self,*e,left,top);
            else {
                Widget widget;
                if(tag=="Button") widget.type=Widget::Type::Button;
                else if(tag=="Slider") widget.type=Widget::Type::Slider;
                else if(tag=="ProgressBar") widget.type=Widget::Type::Progress;
                else if(tag=="Label") widget.type=Widget::Type::Label;
                else throw std::runtime_error("unsupported widget: "+std::string(tag));
                if(!e->Attribute("name") || !names.insert(e->Attribute("name")).second) throw std::runtime_error("widget name");
                widget.name=e->Attribute("name"); if(e->Attribute("title")) widget.title=e->Attribute("title");
                widget.x=left;widget.y=top;widget.width=w;widget.height=h;
                widget.enabled=e->BoolAttribute("enabled",true); widget.visible=e->BoolAttribute("visible",true);
                widget.value=std::clamp(e->FloatAttribute("value"),0.f,1.f);
                ui.widgets_.push_back(std::move(widget));
            }
            if(std::string_view(group.Name())=="VBox") y+=h;
            if(std::string_view(group.Name())=="HBox") x+=w;
        }
    };
    load(load,*root,0,0); return ui;
}
FGUIApplication::Widget& FGUIApplication::Get(const std::string& name) {
    for(auto& w:widgets_) if(w.name==name) return w;
    throw std::out_of_range("widget: "+name);
}
void FGUIApplication::Layout(int width,int height) {
    if(!componentLayout_) return;
    if(width<=0 || height<=0 || width>32768 || height>32768) throw std::invalid_argument("GUI viewport");
    auto place=[](const Axis& axis,int start,int length,int& pos,int& size) {
        float extent=axis.percent?length*axis.size:axis.size;
        if(!(extent>=0 && extent<=1000000) || !(std::abs(axis.offset)<=1000000)) throw std::runtime_error("GUI bounds");
        size=int(std::round(extent));
        int gap=length-size;
        float offset=axis.anchor==Axis::Anchor::End?gap-axis.offset:
                     axis.anchor==Axis::Anchor::Start?axis.offset:gap*.5f+axis.offset;
        pos=start+int(std::round(offset));
    };
    Widget screen; screen.width=width; screen.height=height;
    for(int i=0;i<int(widgets_.size());++i) {
        auto& w=widgets_[i];
        if(w.parent>=i) throw std::runtime_error("invalid GUI parent");
        auto& parent=w.parent<0?screen:widgets_[w.parent];
        place(w.hor,parent.x,parent.width,w.x,w.width);
        place(w.ver,parent.y,parent.height,w.y,w.height);
    }
    capture_=hover_=-1;
}
namespace {
struct WidgetState {
    bool enabled=true,visible=true;
    int l=-1000000000,t=-1000000000,r=1000000000,b=1000000000;
    bool contains(float x,float y) const {return x>=l && x<r && y>=t && y<b;}
    void clip(const Widget& w) {
        l=std::max(l,w.x); t=std::max(t,w.y);
        r=std::min(r,w.x+w.width); b=std::min(b,w.y+w.height);
    }
};
WidgetState inherited(const std::vector<Widget>& widgets,int index) {
    WidgetState state;
    for(int i=index;i>=0;) {
        auto& w=widgets[i];
        state.enabled&=w.enabled; state.visible&=w.visible;
        if(w.clip && (i!=index || !w.dontClipSelf)) state.clip(w);
        if(w.parent>=i) throw std::runtime_error("invalid GUI parent");
        i=w.parent;
    }
    return state;
}
}
const FGUIApplication::Widget* FGUIApplication::HitTest(float x,float y) const {
    for(int i=int(widgets_.size())-1;i>=0;--i) {
        auto& w=widgets_[i];
        if(w.type!=Widget::Type::Button && w.type!=Widget::Type::Slider && w.type!=Widget::Type::EditBox) continue;
        auto state=inherited(widgets_,i);
        state.clip(w);
        if(state.visible && state.enabled && state.contains(x,y)) return &w;
    }
    return nullptr;
}
void FGUIApplication::HandleEvent(Events::EventBase& e) {
    using enum Events::Type;
    if(e.type==FocusLost) { capture_=hover_=-1; return; }
    if(e.type!=PointerDown && e.type!=PointerUp && e.type!=PointerMove) return;
    auto* hit=HitTest(e.x,e.y);
    hover_=hit?int(hit-widgets_.data()):-1;
    if(e.type==PointerDown) capture_=hover_;
    if(capture_<0) return;
    e.handled=true;
    int i=capture_;
    if(e.type==PointerUp) capture_=-1;
    auto& w=widgets_[i];
    auto state=inherited(widgets_,i);
    if(!state.enabled || !state.visible || w.width<=0 || w.height<=0) return;
    if(w.type==Widget::Type::Slider) {
        float value=std::clamp(w.vertical?(e.y-w.y)/w.height:(e.x-w.x)/w.width,0.f,1.f);
        if(w.value!=value) {w.value=value;if(onChange) onChange(w);}
    } else if(e.type==PointerUp && i==hover_) {
        if(w.checkable && !w.manualCheck) {
            if(w.radio) for(auto& peer:widgets_) if(peer.radio && peer.parent==w.parent) peer.checked=false;
            w.checked=w.radio || !w.checked;
        }
        if(onChange) onChange(w);
    }
}
namespace {
void drawText(GraphicCanvas& canvas,const GraphicFont& font,const Layer& layer,Vector2 at,const std::string* title) {
    if(layer.blocks.empty()) return;
    std::string original;
    if(title) for(auto& block:layer.blocks) original+=block.text;
    bool changed=title && *title!=original;
    // GraphicCanvas exposes no font metrics. Estimate advances for alignment and mixed runs.
    std::vector<std::u32string> runs;
    std::vector<float> widths;
    float width=0,height=0;
    for(auto& block:layer.blocks) {
        runs.push_back(utf32(changed?*title:block.text));
        float advance=0;
        for(auto ch:runs.back()) advance+=block.size*(ch<128?.5f:1.f);
        widths.push_back(advance); width+=advance; height=std::max(height,block.size);
        if(changed) break;
    }
    at-=layer.anchor*Vector2(width,height);
    for(size_t i=0;i<runs.size();++i) {
        auto& b=layer.blocks[i];
        canvas.DrawTextRun(font,runs[i],at.x,at.y+height*.8f,b.size,b.color);
        at.x+=widths[i];
    }
}
void drawImage(GraphicCanvas& canvas,const Widget& w,const Layer& layer,Vector2 at,const F2DSprite& cell) {
    auto size=cell.originalSize.x>0 && cell.originalSize.y>0?cell.originalSize:cell.size;
    if(size.x<=0 || size.y<=0) return;
    auto scale=layer.scale;
    if(layer.kind==Layer::Kind::Grid) {
        // Fallback for callers supplying a single sprite without a grid definition.
        scale.x*=(layer.size.x>0?layer.size.x:w.width)/size.x;
        scale.y*=(layer.size.y>0?layer.size.y:w.height)/size.y;
    }
    auto pivot=(Vector2(.5f,.5f)-layer.anchor)*size;
    Matrix3 world(at,scale,layer.rotation);
    if(layer.kind==Layer::Kind::Progress) {
        float fraction=std::clamp(w.value,0.f,1.f);
        auto part=cell;
        part.size.x*=fraction;
        pivot.x-=(cell.size.x-part.size.x)*.5f;
        if(cell.rotate) part.uv.b=std::lerp(part.uv.t,part.uv.b,fraction);
        else part.uv.r=std::lerp(part.uv.l,part.uv.r,fraction);
        part.RenderOverlay(canvas,Matrix3::CreateTranslation(pivot)*world,layer.color);
    } else cell.RenderOverlay(canvas,Matrix3::CreateTranslation(pivot)*world,layer.color);
}
int statePriority(std::string_view state,bool enabled,bool focus,bool checked) {
    if(state=="Normal") return 1;
    if(!enabled) return state=="Disable"?5:0;
    if(checked && focus && state=="CheckFocus") return 4;
    if(checked && state=="CheckNormal") return 3;
    if(focus && state=="Focus") return 2;
    return 0;
}
}
void FGUIApplication::Render(GraphicCanvas& c,const GraphicFont* font) const {
    static const std::map<std::string,F2DSprite> empty;
    Render(c,font,empty);
}
void FGUIApplication::Render(GraphicCanvas& c,const GraphicFont* font,const std::map<std::string,F2DSprite>& cells,
                             const std::map<std::string,FGraphicParticlePlayer>* players,
                             const std::map<std::string,FGUIGrid>* grids) const {
    for(int i=0;i<int(widgets_.size());++i) {
        auto& w=widgets_[i]; if(!w.visible) continue;
        if(componentLayout_) {
            if(w.layers.empty()) continue;
            auto state=inherited(widgets_,i);
            int l=std::max(0,state.l),t=std::max(0,state.t),r=std::min(c.Width(),state.r),b=std::min(c.Height(),state.b);
            if(!state.visible || l>=r || t>=b) continue;
            std::array<int,5> priority{};
            auto rank=[&](const Layer& a){return statePriority(a.state,state.enabled,i==hover_ || i==capture_,w.checked);};
            for(auto& a:w.layers) priority[size_t(a.kind)]=std::max(priority[size_t(a.kind)],rank(a));
            c.PushClip(l,t,r,b);
            struct ClipGuard { GraphicCanvas& canvas; ~ClipGuard(){canvas.PopClip();} } guard{c};
            auto& canvas=c;
            const std::string* title=&w.title;
            for(auto& a:w.layers) {
                if(!priority[size_t(a.kind)] || rank(a)!=priority[size_t(a.kind)]) continue;
                Vector2 at(w.x+a.align.x*w.width+(a.align.x==1?-a.offset.x:a.offset.x),
                           w.y+a.align.y*w.height+(a.align.y==1?-a.offset.y:a.offset.y));
                if(a.kind==Layer::Kind::Text) {
                    if(font) drawText(canvas,*font,a,at,a.state=="Normal"?title:nullptr);
                    title=nullptr;
                } else if(a.kind==Layer::Kind::Particle) {
                    if(players) if(auto p=players->find(a.resource);p!=players->end())
                        p->second.RenderTransformed(canvas,Matrix3(at,a.scale,a.rotation),cells);
                } else if(a.kind==Layer::Kind::Grid && grids && grids->contains(a.resource)) {
                    Vector2 size(a.size.x>0?a.size.x:w.width,a.size.y>0?a.size.y:w.height);
                    auto origin=Matrix3::CreateTranslation((Vector2(.5f,.5f)-a.anchor)*size);
                    grids->at(a.resource).Render(canvas,cells,origin*Matrix3(at,a.scale,a.rotation),size,a.color);
                } else if(auto s=cells.find(a.resource);s!=cells.end()) drawImage(canvas,w,a,at,s->second);
            }
            continue;
        }
        Pixel accent=w.enabled?0xff68e8cf:0xff688288;
        if(w.type==Widget::Type::Button) {
            c.FillRect(w.x,w.y,w.width,w.height,i==capture_?0xff396c71:i==hover_?0xff294c5b:0xff1c3442);
            c.FillRect(w.x,w.y,3,w.height,accent);
        } else if(w.type!=Widget::Type::Label) {
            int y=w.y+w.height/2;
            int filled=int(std::clamp(w.value,0.f,1.f)*w.width);
            c.FillRect(w.x,y-2,w.width,4,0xff345064); c.FillRect(w.x,y-2,filled,4,accent);
            if(w.type==Widget::Type::Slider) c.FillRect(w.x+filled-3,y-8,6,16,0xffeefaf7);
        }
        if(font && !w.title.empty()) c.DrawTextRun(*font,utf32(w.title),float(w.x+12),float(w.y+w.height/2+5),18,0xffeaf4f6);
    }
}
F2DSprite& FFrameworkModule::Create2DSprite(const std::string& path) {
    auto sprite=F2DSprite::Load(resources,path);
    auto name=sprite.name.empty()?path:sprite.name;
    return sprites.insert_or_assign(name,std::move(sprite)).first->second;
}
F2DAnimation& FFrameworkModule::Create2DAnimation(const std::string& path) {
    return animations.insert_or_assign(path,F2DAnimation::Load(*resources.XML(path))).first->second;
}
FGraphicParticlePlayer& FFrameworkModule::CreateGraphicParticlePlayer(const std::string& path) {
    return particles.insert_or_assign(path,FGraphicParticlePlayer::Load(resources,path)).first->second;
}
void FFrameworkModule::Tick(std::int32_t ms,std::uint32_t) {
    if(paused || ms<=0) return;
    for(auto& [name,ani]:animations) ani.Tick(ms);
    for(auto& [name,pfx]:particles) pfx.Tick(ms);
}
void FFrameworkModule::UnloadResources() {
    sprites.clear();animations.clear();particles.clear();scene.meshes.clear();gui={};resources.storage.ClearAllCaches();
}
}
