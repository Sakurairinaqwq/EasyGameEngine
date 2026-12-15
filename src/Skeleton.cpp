#include <EGE/Animation.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace EGEFramework {
using namespace EGE;
namespace {
using Pose=F3DSkeleton::Pose;
using Bone=F3DSkeleton::Bone;
using Tracks=std::map<std::string,std::vector<F3DSkeleton::Frame>>;

const XMLElement& resource(const XMLFile& doc,const char* tag,const char* legacy) {
    if(auto* root=doc.RootElement()) {
        const std::string_view name=root->Name();
        if(name==tag || name==legacy) return *root;
        if(auto* e=root->FirstChildElement(tag)) return *e;
        if(auto* e=root->FirstChildElement(legacy)) return *e;
    }
    throw std::runtime_error(std::string("missing ")+tag);
}
std::string readName(const XMLElement& e) {
    auto* value=e.Attribute("name");
    if(!value || !*value) throw std::runtime_error(std::string(e.Name())+" missing name");
    return value;
}
template<class T> T number(const XMLElement& e,const char* field,T fallback) {
    auto* text=e.Attribute(field);
    if(!text) return fallback;
    std::string_view value=text;
    auto start=value.find_first_not_of(" \t\r\n");
    if(start==value.npos) throw std::runtime_error(std::string("empty ")+field);
    value=value.substr(start,value.find_last_not_of(" \t\r\n")-start+1);
    if(value.front()=='+' && value.size()>1 && value[1]!='-') value.remove_prefix(1);
    T result{};
    const auto* end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,result);
    if(parsed.ec!=std::errc{} || parsed.ptr!=end || !std::isfinite(result))
        throw std::runtime_error(std::string("invalid ")+field+" on "+e.Name());
    return result;
}
void normalize(Quaternion& q) {
    const float length=q.Magnitude();
    if(!std::isfinite(length) || length<=1e-8f) throw std::runtime_error("invalid bone rotation");
    q.Normalize();
}
Pose readPose(const XMLElement& e,bool native,Pose pose={}) {
    auto& t=pose.translation; auto& q=pose.rotation; auto& s=pose.scale;
    t={number(e,"tx",t.x),number(e,"ty",t.y),number(e,"tz",t.z)};
    s={number(e,"sx",s.x),number(e,"sy",s.y),number(e,"sz",s.z)};
    // Bone and key import conjugate XML rotation. Defaults already use engine space.
    if(native) q=-q;
    q={number(e,"rx",q.x),number(e,"ry",q.y),number(e,"rz",q.z),number(e,"rw",q.w)};
    if(native) {q=-q; q.Fix();}
    normalize(q);
    return pose;
}
Pose readOffset(const XMLElement& e) {
    Pose offset;
    const auto* flag=e.Attribute("ot");
    if(!flag) return offset;
    const std::string_view ot=flag;
    if(ot=="0" || ot=="false" || ot=="False" || ot=="FALSE") return offset;
    if(ot!="1" && ot!="true" && ot!="True" && ot!="TRUE") throw std::runtime_error("invalid bone offset flag");
    // The exporter writes this transform directly in skinning space (0x9705fc).
    for(auto* field:{"orx","ory","orz","orw","otx","oty","otz"})
        if(!e.Attribute(field)) throw std::runtime_error(std::string("missing ")+field);
    offset.rotation={number(e,"orx",0.f),number(e,"ory",0.f),number(e,"orz",0.f),number(e,"orw",1.f)};
    offset.translation={number(e,"otx",0.f),number(e,"oty",0.f),number(e,"otz",0.f)};
    normalize(offset.rotation);
    return offset;
}
Tracks readTracks(const XMLFile& doc,const std::map<std::string,Pose>* defaults=nullptr) {
    auto& anim=resource(doc,"sklani","F3DSkeletonAni");
    const bool native=std::string_view(anim.Name())=="sklani";
    Tracks tracks;
    for(auto* track=anim.FirstChildElement("track");track;track=track->NextSiblingElement("track")) {
        auto name=readName(*track);
        auto [it,added]=tracks.try_emplace(name);
        if(!added) throw std::runtime_error("duplicate bone track: "+name);
        auto& keys=it->second;
        Pose bind;
        if(defaults) {
            auto bone=defaults->find(name);
            if(bone==defaults->end()) throw std::out_of_range("unknown bone track: "+name);
            bind=bone->second;
        }
        for(auto* key=track->FirstChildElement("key");key;key=key->NextSiblingElement("key")) {
            const double raw=number(*key,"time",-1.0);
            // TFModelAniTrack::Import reads unsigned milliseconds, including decimal XML values.
            if(raw<0 || raw>std::numeric_limits<float>::max() || (native && raw>std::numeric_limits<std::uint32_t>::max()))
                throw std::runtime_error("invalid key time: "+name);
            const float time=float(native?std::trunc(raw):raw);
            if(!std::isfinite(time) || (!keys.empty() && time<=keys.back().time))
                throw std::runtime_error("invalid key order: "+name);
            keys.push_back({time,readPose(*key,native,bind)});
        }
        if(keys.empty()) throw std::runtime_error("empty bone track: "+name);
    }
    return tracks; // An empty sklani is a valid static clip.
}
Pose localPose(const Bone& bone,float time) {
    const auto& keys=bone.keys;
    if(keys.empty()) return bone.bind;
    for(size_t i=0;i<keys.size();++i)
        if(!std::isfinite(keys[i].time) || (i && keys[i].time<=keys[i-1].time))
            throw std::invalid_argument("bone keys");
    auto it=std::upper_bound(keys.begin(),keys.end(),time,[](float t,const auto& k){return t<k.time;});
    if(it==keys.begin()) return keys.front().pose;
    if(it==keys.end()) return keys.back().pose;
    const auto& a=it[-1]; const auto& b=*it;
    const float t=(time-a.time)/(b.time-a.time);
    Pose pose;
    pose.translation=a.pose.translation+(b.pose.translation-a.pose.translation)*t;
    pose.scale=a.pose.scale+(b.pose.scale-a.pose.scale)*t;
    pose.rotation=Quaternion::Slerp(a.pose.rotation,b.pose.rotation,t);
    pose.rotation.Normalize();
    return pose;
}
std::vector<Matrix4> compose(const std::vector<Bone>& bones,std::optional<float> time) {
    std::vector<Matrix4> world;
    world.reserve(bones.size());
    for(const auto& bone:bones) {
        if(bone.parent< -1 || bone.parent>=int(world.size())) throw std::invalid_argument("bone order");
        auto m=(time?localPose(bone,*time):bone.bind).Matrix();
        if(bone.parent>=0) m*=world[bone.parent];
        world.push_back(m);
    }
    return world;
}
}

F3DSkeleton F3DSkeleton::Load(const XMLFile& doc,const XMLFile* animation) {
    auto& root=resource(doc,"skeleton","F3DSkeleton");
    const bool native=std::string_view(root.Name())=="skeleton";
    const int count=number(root,"number",-1);
    if(root.Attribute("number") && (count<0 || count>(native?255:256)))
        throw std::runtime_error("invalid skeleton number");
    F3DSkeleton result;
    std::set<int> ids;
    std::map<std::string,Pose> defaults;
    auto append=[&](auto& self,const XMLElement& group,int parent)->void {
        for(auto* node=group.FirstChildElement("bone");node;node=node->NextSiblingElement("bone")) {
            const int index=int(result.bones.size());
            Bone bone;
            bone.parent=parent;
            bone.id=number(*node,"id",index+(native?1:0));
            bone.name=readName(*node);
            bone.bind=readPose(*node,native);
            if(index>=256 || bone.id<0 || !ids.insert(bone.id).second || !defaults.emplace(bone.name,bone.bind).second)
                throw std::runtime_error("invalid or duplicate bone: "+bone.name);
            if(native && count>=0 && bone.id<=count) bone.offset=readOffset(*node);
            result.bones.push_back(std::move(bone));
            self(self,*node,index);
        }
    };
    append(append,root,-1);
    const int size=int(result.bones.size());
    if(!size || (!native && ((count>=0 && count!=size) || *ids.rbegin()>=size)))
        throw std::runtime_error("skeleton bone count");

    // MapAllBoneSkinTransform (0x967a74) keeps slot 0 for identity in native files.
    // With number, only IDs through number map to slots. Otherwise use tree order.
    const int slots=native?(count>=0?count:size)+1:size;
    result.skinBones.assign(slots,-1);
    for(int i=0;i<size;++i) {
        auto& bone=result.bones[i];
        const int slot=native && count<0?i+1:bone.id;
        if(slot<slots) result.skinBones[slot]=i;
    }
    if(animation) {
        auto tracks=readTracks(*animation,&defaults);
        for(auto& bone:result.bones)
            if(auto it=tracks.find(bone.name);it!=tracks.end()) bone.keys=std::move(it->second);
    }
    return result;
}
std::map<std::string,std::vector<F3DSkeleton::Frame>> F3DSkeleton::LoadAnimation(const XMLFile& doc) {
    return readTracks(doc);
}
Matrix4 F3DSkeleton::Pose::Matrix() const {
    Matrix4 m;
    return m.FromTranslationRotationScale(translation,rotation,scale);
}
std::vector<Matrix4> F3DSkeleton::World(float time) const {
    if(!std::isfinite(time)) throw std::invalid_argument("invalid bone time");
    return compose(bones,time);
}
std::vector<Matrix4> F3DSkeleton::Sample(float time) const {
    const auto world=World(time);
    std::vector<Matrix4> bind;
    std::vector<Matrix4> palette(skinBones.empty()?bones.size():skinBones.size(),Matrix4::cIdentity);
    for(size_t slot=0;slot<palette.size();++slot) {
        const int index=skinBones.empty()?int(slot):skinBones[slot];
        if(index==-1) continue;
        auto& bone=bones.at(index);
        if(bone.offset) {
            palette[slot]=bone.offset->Matrix()*world[index];
        } else {
            if(bind.empty()) bind=compose(bones,std::nullopt);
            auto base=bind[index];
            if(std::abs(base.Determinant())<1e-9f) throw std::invalid_argument("singular bind pose");
            palette[slot]=base.Inverse()*world[index];
        }
    }
    return palette;
}
GeometryMeshChunk F3DSkeleton::Skin(const GeometryMeshChunk& mesh,float time) const {
    auto out=mesh;
    const auto palette=Sample(time);
    const bool normals=(mesh.vertexType&GeometryMeshChunk::Normal)!=0;
    const bool tangents=(mesh.vertexType&GeometryMeshChunk::Tangent)!=0;
    std::vector<Matrix3> normalMatrices;
    if(normals) {
        normalMatrices.reserve(palette.size());
        for(auto& m:palette) normalMatrices.push_back(m.GetRotationMatrix().Inverse().Transpose());
    }
    for(auto& v:out.vertices) {
        Vector3 p{0,0,0},n{0,0,0},t{0,0,0};
        float sum=0;
        for(size_t i=0;i<v.weights.size();++i) {
            const float w=v.weights[i];
            if(!std::isfinite(w) || w<0) throw std::invalid_argument("invalid skin weight");
            if(w==0) continue;
            auto slot=v.bones[i];
            auto& m=palette.at(slot);
            p+=(Vector3(v.x,v.y,v.z)*m)*w;
            if(normals) n+=(Vector3(v.nx,v.ny,v.nz)*normalMatrices[slot])*w;
            if(tangents) t+=(Vector3(v.tx,v.ty,v.tz)*m.GetRotationMatrix())*w;
            sum+=w;
        }
        if(sum==0) continue;
        v.x=p.x/sum; v.y=p.y/sum; v.z=p.z/sum;
        if(normals && n.MagnitudeSquared()>0) {n.Normalize(); v.nx=n.x; v.ny=n.y; v.nz=n.z;}
        if(tangents && t.MagnitudeSquared()>0) {t.Normalize(); v.tx=t.x; v.ty=t.y; v.tz=t.z;}
    }
    return out;
}
}
