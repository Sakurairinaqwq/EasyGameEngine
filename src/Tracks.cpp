#include <EGE/Tracks.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <set>

namespace EGEFramework {
using namespace EGE;
namespace {
const XMLElement& child(const XMLElement& parent,const char* name) {
    auto* node=parent.FirstChildElement(name);
    if(!node) throw std::runtime_error(std::string("missing element: ")+name);
    return *node;
}
const XMLElement& section(const XMLFile& doc,const char* name) {
    auto* root=doc.RootElement();
    if(!root) throw std::runtime_error("empty XML");
    return std::string_view(root->Name())==name?*root:child(*root,name);
}
std::string attr(const XMLElement& e,const char* key) {
    auto* v=e.Attribute(key);
    if(!v || !*v) throw std::runtime_error(std::string("missing attribute: ")+key);
    return v;
}
unsigned integer(const XMLElement& e,const char* key) {
    int n=-1;
    if(e.QueryIntAttribute(key,&n)!=tinyxml2::XML_SUCCESS || n<0) throw std::runtime_error(std::string("invalid timing: ")+key);
    return unsigned(n);
}
float number(const XMLElement& e,const char* key) {
    float value;
    if(e.QueryFloatAttribute(key,&value)!=tinyxml2::XML_SUCCESS || !std::isfinite(value))
        throw std::runtime_error(std::string("invalid numeric field: ")+key);
    return value;
}
template<class Key,class Read> void readKeys(const XMLElement& track,std::vector<Key>& out,Read read) {
    if(!out.empty()) throw std::runtime_error("duplicate track");
    for(auto* k=track.FirstChildElement("key");k;k=k->NextSiblingElement("key")) {
        unsigned time=integer(*k,"time");
        if(!out.empty() && time<=out.back().time) throw std::runtime_error("keys out of order");
        out.push_back(read(*k,time));
    }
    if(out.empty()) throw std::runtime_error("empty track");
}
template<class Key,class Read,class Blend> auto sample(const std::vector<Key>& keys,unsigned ms,Read read,Blend blend) {
    if(keys.empty()) throw std::logic_error("no keys");
    auto right=std::upper_bound(keys.begin(),keys.end(),ms,[](unsigned t,auto& key){return t<key.time;});
    if(right==keys.begin()) return read(*right);
    auto& left=*std::prev(right);
    if(right==keys.end() || ms==left.time) return read(left);
    return blend(read(left),read(*right),float(ms-left.time)/float(right->time-left.time));
}
}
F3DCameraAnimation F3DCameraAnimation::Load(const XMLFile& doc) {
    const auto& track=section(doc,"track");
    F3DCameraAnimation out;
    out.name=attr(track,"name"); out.duration=integer(track,"duration");
    readKeys(track,out.keys,[](const XMLElement& k,unsigned ms) {
        if(k.Attribute("getpos")) return Key{ms,{},attr(k,"getpos")};
        View view{{number(k,"x"),number(k,"y"),number(k,"z")},number(k,"range"),number(k,"r"),
                  number(k,"aoa"),number(k,"l"),number(k,"fov")};
        if(view.fov<=0 || view.fov>=180) throw std::runtime_error("camera fov");
        return Key{ms,view,{}};
    });
    return out;
}
F3DCameraAnimation::View F3DCameraAnimation::Sample(unsigned ms,const std::function<View(std::string_view)>& lookup) const {
    return sample(keys,ms,[&](const Key& key){
        if(key.binding.empty()) return key.view;
        if(!lookup) throw std::runtime_error("camera binding required: "+key.binding);
        return lookup(key.binding);
    },[](View a,View b,float t){
        return View{a.target+(b.target-a.target)*t,std::lerp(a.range,b.range,t),std::lerp(a.azimuth,b.azimuth,t),
                    std::lerp(a.elevation,b.elevation,t),std::lerp(a.roll,b.roll,t),std::lerp(a.fov,b.fov,t)};
    });
}
Matrix4 F3DCameraAnimation::View::ViewProjection(float aspect,float nearPlane,float farPlane) const {
    if(!(range>0 && fov>0 && fov<180 && aspect>0 && nearPlane>0 && farPlane>nearPlane) ||
       !std::isfinite(range+azimuth+elevation+roll+aspect+farPlane+target.x+target.y+target.z))
        throw std::invalid_argument("invalid camera view");
    constexpr float rad=3.14159265358979323846f/180.f;
    float a=azimuth*rad,h=elevation*rad,b=roll*rad;
    Vector3 right{std::cos(a),std::sin(a),0};
    Vector3 back{std::sin(a)*std::cos(h),-std::cos(a)*std::cos(h),std::sin(h)};
    auto up=Vector3::Cross(back,right)*std::cos(b)+right*std::sin(b);
    return Matrix4::CreateLookAtRH(target+back*range,target,up)*Matrix4::CreatePerspectiveFovRH(fov*rad,aspect,nearPlane,farPlane);
}
FLight FLight::Load(const XMLFile& doc) {
    const auto& root=section(doc,"Light");const auto& info=child(root,"info");
    FLight light;
    light.name=attr(root,"name"); light.type=attr(info,"type");
    light.position={number(info,"tx"),number(info,"ty"),number(info,"tz")};
    light.rotation={number(info,"rx"),number(info,"ry"),number(info,"rz"),number(info,"rw")};
    light.range=number(info,"range");
    if(info.BoolAttribute("atten")) light.attenuation=number(info,"atten_factor1");
    auto& diffuse=child(root,"diffuse");light.diffuseType=attr(diffuse,"type");light.diffusePower=number(diffuse,"power");
    light.specularType=attr(child(root,"specular"),"type");light.ambient=child(root,"ambient").UnsignedAttribute("color");
    return light;
}
FTextureCube FTextureCube::Load(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);auto& root=section(*doc,"TextureCube");
    FTextureCube out;out.autoRotate=root.BoolAttribute("auto_rotate");
    constexpr const char* names[]={"posx","negx","posy","negy","posz","negz"};
    for(size_t i=0;i<out.faces.size();++i) out.faces[i]=res.Texture(res.Resolve(path,attr(child(root,names[i]),"res")));
    return out;
}
F2DSkeletonAni F2DSkeletonAni::Load(const XMLFile& doc) {
    auto& root=section(doc,"sklani");F2DSkeletonAni out;
    out.duration=integer(root,"duration");out.repeat=root.Attribute("mode","repeat")!=nullptr;
    for(auto* e=root.FirstChildElement("track");e;e=e->NextSiblingElement("track")) {
        readKeys(*e,out.tracks[attr(*e,"name")],[](const XMLElement& k,unsigned time){
            return Key{time,{{number(k,"offsetx"),number(k,"offsety")},{number(k,"scalex"),number(k,"scaley")},
                        number(k,"rotation"),k.UnsignedAttribute("color",0xffffffff)}};
        });
    }
    if(out.tracks.empty()) throw std::runtime_error("missing 2D bone tracks");
    return out;
}
F2DSkeletonAni::Pose F2DSkeletonAni::Sample(const std::string& bone,unsigned ms) const {
    if(repeat && duration) ms%=duration;
    return sample(tracks.at(bone),ms,[](auto& k){return k.pose;},[](Pose a,Pose b,float t){
        Pixel color=0;
        for(int i=0;i<32;i+=8) color|=Pixel(std::round(std::lerp(float((a.color>>i)&255),float((b.color>>i)&255),t)))<<i;
        return Pose{a.offset+(b.offset-a.offset)*t,a.scale+(b.scale-a.scale)*t,std::lerp(a.rotation,b.rotation,t),color};
    });
}
F2DMeshAni F2DMeshAni::Load(const XMLFile& doc) {
    auto& root=section(doc,"mshani");auto& track=child(root,"track");
    if(track.NextSiblingElement("track")) throw std::runtime_error("multiple 2D mesh tracks not supported");
    F2DMeshAni out;out.track=attr(track,"name");out.duration=integer(root,"duration");out.repeat=root.Attribute("mode","repeat")!=nullptr;
    for(auto* k=track.FirstChildElement("key");k;k=k->NextSiblingElement("key")) {
        if(!k->Attribute("class","F2DSprite") || !out.frames.emplace(integer(*k,"time"),attr(*k,"res")).second)
            throw std::runtime_error("unsupported mesh key");
    }
    if(out.frames.empty()) throw std::runtime_error("no mesh keys");
    return out;
}
std::string_view F2DMeshAni::Sample(unsigned ms) const {
    if(frames.empty()) throw std::logic_error("no mesh keys");
    if(repeat && duration && ms>duration) ms%=duration;
    auto i=frames.upper_bound(ms);
    return (i==frames.begin()?i:std::prev(i))->second;
}
namespace {
using Pose2=F2DSkeletonAni::Pose;
Pose2 readPose2(const XMLElement& e,bool bone=false) {
    auto val=[&](const char* key,float fallback) {return e.Attribute(key)?number(e,key):fallback;};
    return {{val(bone?"tx":"posx",val("offsetx",0)),val(bone?"ty":"posy",val("offsety",0))},
            {val(bone?"sx":"scalex",1),val(bone?"sy":"scaley",1)},
            val(bone?"rz":"rotation",0),e.UnsignedAttribute("color",0xffffffff)};
}
Matrix3 matrix2(const Pose2& p) {return Matrix3(p.offset,p.scale,p.rotation*Math::cPi/180.f);}
}
F2DSkeleton F2DSkeleton::Load(const XMLFile& doc) {
    const auto& root=section(doc,"skeleton");
    F2DSkeleton out;out.root=readPose2(root);
    std::set<std::string> names;
    auto read=[&](auto& self,const XMLElement& group,int parent)->void {
        for(auto* b=group.FirstChildElement("bone");b;b=b->NextSiblingElement("bone")) {
            auto name=attr(*b,"name");
            if(out.bones.size()>=4096 || !names.insert(name).second) throw std::runtime_error("invalid 2D bone: "+name);
            out.bones.push_back({name,parent,readPose2(*b,true)});
            self(self,*b,int(out.bones.size())-1);
        }
    };
    read(read,root,-1);
    if(out.bones.empty()) throw std::runtime_error("empty 2D skeleton");
    return out;
}
F2DMesh F2DMesh::Load(const XMLFile& doc) {
    const auto& root=section(doc,"mesh");F2DMesh out;
    for(auto* e=root.FirstChildElement("skin");e;e=e->NextSiblingElement("skin")) {
        if(!e->Attribute("type","F2DSprite") || (e->Attribute("maskskin") && *e->Attribute("maskskin")))
            throw std::runtime_error("unsupported 2D skin");
        Skin s;s.name=attr(*e,"name");s.sprite=attr(*e,"res");
        if(auto* bone=e->Attribute("bone")) s.bone=bone;
        s.order=e->IntAttribute("zsort");s.local=readPose2(*e);
        s.local.color=Color(s.local.color)*Color(root.UnsignedAttribute("color",0xffffffff));
        out.skins.push_back(std::move(s));
    }
    if(out.skins.empty()) throw std::runtime_error("empty 2D mesh");
    return out;
}
F2DModel F2DModel::Load(const FResourceManager& r,std::string_view path) {
    auto doc=r.XML(path);const auto& root=section(*doc,"F2DModel");F2DModel out;
    out.color=root.UnsignedAttribute("color",0xffffffff);
    auto file=[&](const XMLElement& e,const char* ext){return r.XML(r.Resolve(path,attr(e,"res"),ext));};
    std::set<std::string> bones,skins;
    if(auto* e=root.FirstChildElement("skeleton")) {
        out.skeleton=F2DSkeleton::Load(*file(*e,".skl"));
        for(auto& b:out.skeleton.bones) bones.insert(b.name);
    }
    for(auto* e=root.FirstChildElement("mesh");e;e=e->NextSiblingElement("mesh")) {
        auto mesh=F2DMesh::Load(*file(*e,".msh"));
        for(auto& s:mesh.skins) {
            if(!s.bone.empty() && !bones.contains(s.bone)) throw std::runtime_error("unknown 2D bone: "+s.bone);
            if(!skins.insert(s.name).second) throw std::runtime_error("duplicate skin: "+s.name);
            out.skins.push_back(std::move(s));
        }
    }
    if(out.skins.empty()) throw std::runtime_error("empty 2D model");
    std::stable_sort(out.skins.begin(),out.skins.end(),[](auto& a,auto& b){return a.order<b.order;});
    for(auto* e=root.FirstChildElement("sklani");e;e=e->NextSiblingElement("sklani")) {
        auto clip=F2DSkeletonAni::Load(*file(*e,".san"));
        for(auto& [name,keys]:clip.tracks) if(!bones.contains(name)) throw std::runtime_error("unknown 2D bone track: "+name);
        if(!out.boneActions.emplace(attr(*e,"tag"),std::move(clip)).second) throw std::runtime_error("duplicate 2D bone action");
    }
    for(auto* e=root.FirstChildElement("mshani");e;e=e->NextSiblingElement("mshani")) {
        auto clip=F2DMeshAni::Load(*file(*e,".man"));
        if(!skins.contains(clip.track)) throw std::runtime_error("unknown skin track: "+clip.track);
        if(!out.meshActions.emplace(attr(*e,"tag"),std::move(clip)).second) throw std::runtime_error("duplicate 2D mesh action");
    }
    return out;
}
std::vector<F2DModel::Part> F2DModel::Sample(const std::string& tag,unsigned ms) const {
    auto boneClip=boneActions.find(tag);auto meshClip=meshActions.find(tag);
    if(!tag.empty() && boneClip==boneActions.end() && meshClip==meshActions.end()) throw std::invalid_argument("unknown 2D action: "+tag);
    std::map<std::string,Part> world;
    world.emplace("",Part{"",matrix2(skeleton.root),Color(color)*Color(skeleton.root.color)});
    for(auto& b:skeleton.bones) {
        const auto& parent=world.at(b.parent<0?"":skeleton.bones.at(b.parent).name);
        auto pose=b.bind;
        if(boneClip!=boneActions.end() && boneClip->second.tracks.contains(b.name)) pose=boneClip->second.Sample(b.name,ms);
        world.emplace(b.name,Part{"",matrix2(pose)*parent.world,Color(pose.color)*Color(parent.color)});
    }
    std::vector<Part> parts;
    for(auto& s:skins) {
        const auto& bone=world.at(s.bone);
        Part p{s.sprite,matrix2(s.local)*bone.world,Color(s.local.color)*Color(bone.color)};
        if(meshClip!=meshActions.end() && meshClip->second.track==s.name) p.sprite=meshClip->second.Sample(ms);
        parts.push_back(std::move(p));
    }
    return parts;
}
void F2DModel::RenderOverlay(GraphicCanvas& canvas,const std::map<std::string,F2DSprite>& cells,
                             const Matrix3& transform,const std::string& tag,unsigned ms) const {
    for(auto& part:Sample(tag,ms)) if(auto it=cells.find(part.sprite);it!=cells.end())
        it->second.RenderOverlay(canvas,part.world*transform,part.color);
}
}
