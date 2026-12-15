#pragma once
#include <EGE/Graphic.h>

namespace EGEFramework {
struct F3DCameraAnimation {
    struct View {
        EGE::Vector3 target{0,0,0};
        float range=0,azimuth=0,elevation=0,roll=0,fov=60;
        // Desktop Z-up orbit camera. Angles in the asset are in degrees.
        EGE::Matrix4 ViewProjection(float aspect,float nearPlane=.05f,float farPlane=2000.f) const;
    };
    struct Key { unsigned time; View view; std::string binding; };
    std::string name;
    unsigned duration=0;
    std::vector<Key> keys;
    static F3DCameraAnimation Load(const EGE::XMLFile&);
    // getpos="special" and "current" keys must be supplied by the host.
    View Sample(unsigned ms,const std::function<View(std::string_view)>& lookup={}) const;
};
struct FLight {
    std::string name,type,diffuseType,specularType;
    EGE::Vector3 position{0,0,0};
    EGE::Quaternion rotation{0,0,0,1};
    EGE::Pixel ambient=0;
    float range=0,diffusePower=0,attenuation=0;
    static FLight Load(const EGE::XMLFile&);
};
struct FTextureCube {
    // Face order +X,-X,+Y,-Y,+Z,-Z.
    std::array<std::shared_ptr<const EGE::GraphicTexture2D>,6> faces;
    bool autoRotate=false;
    static FTextureCube Load(const FResourceManager&,std::string_view path);
};
struct F2DSkeletonAni {
    struct Pose {EGE::Vector2 offset{0,0},scale{1,1}; float rotation=0; EGE::Pixel color=0xffffffff;};
    struct Key {unsigned time; Pose pose;};
    std::map<std::string,std::vector<Key>> tracks;
    unsigned duration=0;
    bool repeat=false;
    static F2DSkeletonAni Load(const EGE::XMLFile&);
    Pose Sample(const std::string& bone,unsigned ms) const;
};
struct F2DMeshAni {
    std::string track;
    std::map<unsigned,std::string> frames;
    unsigned duration=0;
    bool repeat=false;
    static F2DMeshAni Load(const EGE::XMLFile&);
    std::string_view Sample(unsigned ms) const;
};
struct F2DSkeleton {
    struct Bone {std::string name;int parent=-1;F2DSkeletonAni::Pose bind;};
    std::vector<Bone> bones;
    F2DSkeletonAni::Pose root;
    static F2DSkeleton Load(const EGE::XMLFile&);
};
struct F2DMesh {
    struct Skin {
        std::string name,sprite,bone;
        int order=0;
        F2DSkeletonAni::Pose local;
    };
    std::vector<Skin> skins;
    static F2DMesh Load(const EGE::XMLFile&);
};
struct F2DModel {
    struct Part {
        std::string sprite;
        EGE::Matrix3 world;
        EGE::Pixel color;
    };
    F2DSkeleton skeleton;
    std::vector<F2DMesh::Skin> skins;
    std::map<std::string,F2DSkeletonAni> boneActions;
    std::map<std::string,F2DMeshAni> meshActions;
    EGE::Pixel color=0xffffffff;
    static F2DModel Load(const FResourceManager&,std::string_view path);
    std::vector<Part> Sample(const std::string& tag,unsigned ms) const;
    void RenderOverlay(EGE::GraphicCanvas&,const std::map<std::string,F2DSprite>&,
                       const EGE::Matrix3& transform,const std::string& tag={},unsigned ms=0) const;
};
}
