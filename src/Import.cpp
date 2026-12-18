#include <EGE/Framework.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace EGEFramework {
using namespace EGE;
namespace {
// GetResourceType constants from analysis/type_ids.tsv, NOT GetFileID constants.
constexpr std::string_view types[]={
    "","","Interpolator","Font","Texture2D","TextureCube","Light","Sound","Script","CameraAni",
    "Dialog","","ParticleEmitter","ParticlePlayer","GUI","Sprite","2DSkin","2DMesh","2DMeshAni","2DSklBone",
    "2DSkeleton","2DSklAni","2DModel","3DMaterial","3DMesh","3DMeshAni","3DSklBone","3DSkeleton","3DSklAni","3DModel",
    "3DScene","3DTerrain","2DAnimationNode","2DAnimation","2DModelAni","3DModelAni","Theater","","FGKActor"
};
const XMLElement& root(const XMLFile& doc,std::initializer_list<const char*> tags) {
    auto* e=doc.RootElement();
    if(e) for(auto* tag:tags) {
        if(std::string_view(e->Name())==tag) return *e;
        if(auto* child=e->FirstChildElement(tag)) return *child;
    }
    throw std::runtime_error(std::string("missing ")+*tags.begin());
}
std::string optionalRef(const FResourceManager& res,std::string_view owner,std::string_view ref,std::string_view ext={}) {
    try { return res.Resolve(owner,ref,ext); }
    catch(const MissingResource& missing) {
        if(!res.onMissingOptional) throw;
        res.onMissingOptional(missing.what());
        return {};
    }
}
std::string required(const XMLElement& e,const char* field) {
    auto* value=e.Attribute(field);
    if(!value || !*value) throw std::runtime_error(std::string(e.Name())+" missing "+field);
    return value;
}
F3DSkeleton::Pose readPose(const XMLElement& e,F3DSkeleton::Pose pose={}) {
    auto& t=pose.translation;auto& q=pose.rotation;auto& s=pose.scale;
    t={e.FloatAttribute("tx",t.x),e.FloatAttribute("ty",t.y),e.FloatAttribute("tz",e.FloatAttribute("yz",t.z))};
    q={e.FloatAttribute("rx",q.x),e.FloatAttribute("ry",q.y),e.FloatAttribute("rz",q.z),e.FloatAttribute("rw",q.w)};
    s={e.FloatAttribute("sx",s.x),e.FloatAttribute("sy",s.y),e.FloatAttribute("sz",s.z)};
    if(!std::isfinite(t.x+t.y+t.z+s.x+s.y+s.z+q.Magnitude()) || !(q.Magnitude()>1e-8f))
        throw std::runtime_error("invalid 3D transformation");
    q.Normalize(); return pose;
}
Pixel multiply(Pixel a, Pixel b) {
    Pixel result=0;
    for(int i=0;i<32;i+=8) result|=((((a>>i)&255)*((b>>i)&255)+127)/255)<<i;
    return result;
}
struct MountPoint {int index; Matrix4 world;};
using MountPoints=std::map<std::string,MountPoint>;
void meshes(std::vector<F3DMesh>& out,const FResourceManager& res,std::string_view owner,
            const XMLElement& group,const char* ref,const MountPoints& bones={}) {
    std::map<std::string,F3DMaterial> materials;
    for(auto* e=group.FirstChildElement("mesh");e;e=e->NextSiblingElement("mesh")) {
        auto path=res.Resolve(owner,required(*e,ref),".3dmsh");
        F3DMaterial mat;
        if(auto* name=e->Attribute("material");name && *name) {
            auto material=optionalRef(res,owner,name,".mtl");
            if(!material.empty()) {
                auto [it,inserted]=materials.try_emplace(material);
                if(inserted) it->second=F3DMaterial::Load(res,material);
                mat=it->second;
            }
        }
        auto local=readPose(*e).Matrix();
        if(auto* pose=e->FirstChildElement("position")) local=readPose(*pose).Matrix()*local;
        const char* dummy=e->Attribute("dummy");
        auto bone=dummy && *dummy?bones.find(dummy):bones.end();
        if(dummy && *dummy && !bones.empty() && bone==bones.end())
            throw std::runtime_error(std::string("missing attachment: ")+dummy);
        auto chunks=res.Mesh(path);
        for(auto& chunk:chunks) {
            F3DMesh item;
            item.objectName=e->Attribute("obj_name")?e->Attribute("obj_name"):chunk.name;
            if(auto* key=e->Attribute("key");key && *key) item.objectName=key;
            chunk.transparent=e->BoolAttribute("transparent",chunk.transparent);
            item.material=mat; item.local=local;
            item.hidden=e->BoolAttribute("hide");
            if(dummy) item.attachment=dummy;
            if(bone!=bones.end()) {
                item.attachmentLocal=local;
                item.boneIndex=bone->second.index;
                item.local*=bone->second.world;
            }
            item.tint=multiply(multiply(mat.tint,e->UnsignedAttribute("color",0xffffffff)),group.UnsignedAttribute("color",0xffffffff));
            auto tex=mat.textures[0];
            if(tex.empty() && !chunk.texture.empty()) tex=optionalRef(res,path,chunk.texture);
            if(!tex.empty()) item.texture=res.Texture(tex);
            item.geometry=std::move(chunk);
            out.push_back(std::move(item));
        }
    }
}
}
std::string_view FResourceManager::GetResTypeName(std::uint32_t id) {return id<std::size(types)?types[id]:std::string_view{};}
std::uint32_t FResourceManager::GetResTypeID(std::string_view name) {
    if(!name.empty()) for(unsigned i=0;i<std::size(types);++i) if(name==types[i]) return i;
    return 0;
}
std::uint32_t FResourceManager::GetResTypeByExtensionName(std::string_view ext) {
    if(ext.find('.')==ext.npos) return GetResTypeID(GetResTypeName("."+std::string(ext)));
    return GetResTypeID(GetResTypeName(ext));
}
std::future<std::vector<FResourceManager::Task>> FResourceManager::LoadPackageFileInBackground(std::string path) const {
    return std::async(std::launch::async,[res=*this,path=std::move(path)]{
        auto doc=res.XML(path);
        std::vector<Task> tasks;
        auto* group=doc->RootElement();
        if(auto* inner=group->FirstChildElement("TaskGroup")) group=inner;
        for(auto* e=group->FirstChildElement();e;e=e->NextSiblingElement()) {
            if(std::string_view(e->Name())=="ui") {
                auto name=res.Resolve(path,required(*e,"name"),".ui");
                tasks.push_back({name,GetResTypeID("GUI"),0,res.storage.Read(name)});
                continue;
            }
            if(std::string_view(e->Name())!="Task") continue;
            auto name=res.Resolve(path,required(*e,"res"));
            auto id=e->Attribute("type")?GetResTypeID(e->Attribute("type")):GetResTypeByExtensionName(name);
            if(!id) throw std::runtime_error("unknown resource type for "+name);
            tasks.push_back({name,id,e->UnsignedAttribute("flags"),res.storage.Read(name)});
        }
        if(tasks.empty()) throw std::runtime_error("empty task group");
        return tasks;
    });
}
F3DMaterial F3DMaterial::Load(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);auto& e=root(*doc,{"F3DMaterial","Material","material"});
    F3DMaterial m;
    if(auto* tex=e.FirstChildElement("TexRes")) {
        constexpr const char* roles[]={"Diffuse","NormalMap","SpecularMap","BakeLightMap"};
        for(size_t i=0;i<4;++i) {
            auto* name=tex->Attribute(("tex"+std::to_string(i)).c_str());
            if(!name || !*name) name=tex->Attribute(roles[i]);
            if(name && *name) m.textures[i]=optionalRef(res,path,name);
        }
        m.tint=tex->UnsignedAttribute("tex0_color",0xffffffff);
        for(auto [key,slot]:{std::pair{"DiffuseRampMap",&m.diffuseRamp},{"ColorMaskMap",&m.colorMask}})
            if(auto* name=tex->Attribute(key);name && *name) *slot=optionalRef(res,path,name);
        if(auto* name=tex->Attribute("texcube0");name && *name) m.textureCube=optionalRef(res,path,name,".cube");
    }
    if(auto* shader=e.FirstChildElement("Shader")) m.shaderFunctions=shader->UnsignedAttribute("enabled_functions");
    if(auto* discard=e.FirstChildElement("DiscardAlpha")) m.discardAlpha=discard->FloatAttribute("discard_alpha");
    if(auto* states=e.FirstChildElement("RenderStates")) {
        if(auto* v=states->Attribute("rasterizer_type")) m.rasterizer=v;
        if(auto* v=states->Attribute("blend_type")) m.blend=v;
        if(auto* v=states->Attribute("depth_type")) m.depth=v;
    }
    if(auto* uv=e.FirstChildElement("UVAnim")) m.uvSpeed={uv->FloatAttribute("speed_x"),uv->FloatAttribute("speed_y")};
    if(auto* light=e.FirstChildElement("Light")) {
        m.diffuse=light->FloatAttribute("diffuse_factor",1); m.specular=light->FloatAttribute("specular_factor");
    }
    return m;
}
F3DModel F3DModel::Load(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);auto& e=root(*doc,{"F3DModel","Model","model"});
    F3DModel result;
    MountPoints bones;
    std::unique_ptr<XMLFile> rigFile;
    if(auto* skeleton=e.FirstChildElement("skeleton")) {
        result.skeleton=res.Resolve(path,required(*skeleton,"res"),".3dskl");
        rigFile=res.XML(result.skeleton);
        auto rig=F3DSkeleton::Load(*rigFile);
        auto world=rig.World(0);
        for(size_t i=0;i<rig.bones.size();++i) bones.emplace(rig.bones[i].name,MountPoint{int(i),world.at(i)});
    }
    for(auto* kind:{"ani","sklani"}) for(auto* a=e.FirstChildElement(kind);a;a=a->NextSiblingElement(kind)) {
        if(!rigFile) throw std::runtime_error("model animation requires skeleton");
        const auto tag=required(*a,"tag");
        auto [it,added]=result.actions.try_emplace(tag);
        if(!added) throw std::runtime_error("duplicate animation tag: "+tag);
        auto& clip=it->second;
        clip.path=res.Resolve(path,required(*a,"res"),".3dsan");
        auto file=res.XML(clip.path);
        auto& section=root(*file,{"sklani","F3DSkeletonAni"});
        clip.loop=a->BoolAttribute("loop",section.Attribute("mode","repeat")!=nullptr);
        clip.rig=F3DSkeleton::Load(*rigFile,file.get());
        float last=0;
        for(auto& bone:clip.rig.bones) if(!bone.keys.empty()) last=std::max(last,bone.keys.back().time);
        clip.duration=section.FloatAttribute("duration",last);
        if(!std::isfinite(clip.duration) || clip.duration<0) throw std::runtime_error("invalid clip duration: "+tag);
    }
    EGEFramework::meshes(result.meshes,res,path,e,"res",bones);
    if(result.meshes.empty()) throw std::runtime_error("empty model");
    return result;
}
bool F3DModel::LoadAction(const FResourceManager& res,std::string_view owner,std::string_view tag) {
    if(actions.contains(std::string(tag))) return true;
    if(skeleton.empty()) throw std::runtime_error("external model action requires a skeleton: "+std::string(tag));
    auto path=res.Resolve(owner,tag,".3dsan");
    auto rigFile=res.XML(skeleton),file=res.XML(path);
    auto& section=root(*file,{"sklani","F3DSkeletonAni"});
    Action clip;
    clip.path=path;
    clip.loop=section.Attribute("mode","repeat")!=nullptr;
    clip.rig=F3DSkeleton::Load(*rigFile,file.get());
    float last=0;
    for(auto& bone:clip.rig.bones) if(!bone.keys.empty()) last=std::max(last,bone.keys.back().time);
    clip.duration=section.FloatAttribute("duration",last);
    if(!std::isfinite(clip.duration) || clip.duration<0) throw std::runtime_error("invalid external model action: "+std::string(tag));
    return actions.emplace(std::string(tag),std::move(clip)).second;
}
std::vector<F3DMesh> F3DModel::Sample(std::string_view action,float milliseconds) const {
    if(!std::isfinite(milliseconds) || milliseconds<0) throw std::invalid_argument("invalid animation time");
    const auto& clip=actions.at(std::string(action));
    const auto t=clip.loop && clip.duration>0?std::fmod(milliseconds,clip.duration):std::min(milliseconds,clip.duration);
    const auto world=clip.rig.World(t);
    auto posed=meshes;
    for(auto& m:posed) {
        if(m.boneIndex>=0) m.local=m.attachmentLocal*world.at(m.boneIndex);
        if((m.geometry.vertexType&GeometryMeshChunk::Skin)==GeometryMeshChunk::Skin)
            m.geometry=clip.rig.Skin(m.geometry,t);
    }
    return posed;
}
F3DScene F3DScene::Load(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);auto& e=root(*doc,{"F3DScene","Scene","scene"});
    F3DScene out;
    if(auto* group=e.FirstChildElement("meshs")) EGEFramework::meshes(out.meshes,res,path,*group,"name");
    if(auto* group=e.FirstChildElement("models")) {
        for(auto* model=group->FirstChildElement("model");model;model=model->NextSiblingElement("model")) {
            auto source=F3DModel::Load(res,res.Resolve(path,required(*model,"name"),".mdl"));
            auto transform=readPose(*model).Matrix();
            for(auto& mesh:source.meshes) {
                mesh.local*=transform;
                mesh.tint=multiply(mesh.tint,model->UnsignedAttribute("color",0xffffffff));
                if(auto* name=model->Attribute("obj_name")) mesh.objectName=name;
                out.meshes.push_back(std::move(mesh));
            }
        }
    }
    if(out.meshes.empty()) throw std::runtime_error("empty scene");
    return out;
}
}
