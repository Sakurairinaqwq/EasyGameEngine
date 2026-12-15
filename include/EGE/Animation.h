#pragma once
#include <EGE/Graphic.h>
#include <map>
#include <optional>

namespace EGEFramework {
struct FInterpolator {
    std::string_view name,code;
    float (*Calculate)(float);
    float (*GetIntegral)();
    static const FInterpolator& Find(std::string_view name);
};
struct F2DAnimationNode {
    std::string name,cell;
    int parent=-1;
    EGE::Matrix3 world=EGE::Matrix3::cIdentity;
    EGE::Vector2 size{0,0},pivot{0,0},uvTranslate{0,0},uvScale{1,1};
    float alpha=1,priority=0;
    bool hidden=false;
};
class F2DAnimation {
public:
    static F2DAnimation Load(const EGE::XMLFile& document);
    void PlayAction(const std::string& name,bool loop=true);
    void PauseAction() { paused_=true; }
    void ResumeAction() { paused_=false; }
    void StopAction();
    bool IsPlayingAction() const {return !current_.empty() && !paused_ && !finished_;}
    const std::vector<F2DAnimationNode>& GetNodes() const {return nodes_;}
    void Tick(std::uint32_t ms);
    void SetFrame(double frame);
    void RenderOverlay(EGE::GraphicCanvas&,const std::map<std::string,F2DSprite>& cells,
                       const EGE::Matrix3& transform=EGE::Matrix3::cIdentity) const;
private:
    struct Key { float frame,value; const FInterpolator* curve; std::string cell; };
    struct Track {
        std::vector<Key> keys;
        const Key* Previous(float frame) const;
        float Evaluate(float frame) const;
    };
    struct Action { int frames=1,fps=30; std::vector<std::map<std::string,Track>> parts; };
    std::map<std::string,Action> actions_;
    std::string current_;
    std::vector<F2DAnimationNode> nodes_;
    double frame_=0;
    bool loop_=true,paused_=false,finished_=false;
};
struct F3DSkeleton {
    struct Pose {
        EGE::Vector3 translation{0,0,0},scale{1,1,1};
        EGE::Quaternion rotation{0,0,0,1};
        EGE::Matrix4 Matrix() const;
    };
    struct Frame {float time; Pose pose;};
    struct Bone {
        int parent=-1; // index in bones
        Pose bind;
        std::vector<Frame> keys;
        std::string name;
        int id=-1;
        std::optional<Pose> offset; // absent: derive inverse world bind
    };
    static F3DSkeleton Load(const EGE::XMLFile& skeleton,const EGE::XMLFile* animation=nullptr);
    static std::map<std::string,std::vector<Frame>> LoadAnimation(const EGE::XMLFile& doc);
    std::vector<Bone> bones;
    // Palette slot -> bones index; -1 denotes identity. Empty uses bones order (legacy).
    std::vector<int> skinBones;
    std::vector<EGE::Matrix4> World(float time) const;  // bones order, for attachments
    // Skinning palette indexed by GeometryVertex::bones.
    std::vector<EGE::Matrix4> Sample(float time) const;
    EGE::GeometryMeshChunk Skin(const EGE::GeometryMeshChunk&,float time) const;
};
}
