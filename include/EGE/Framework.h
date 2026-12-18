#pragma once
#include <EGE/Animation.h>
#include <EGE/Services.h>
#include <random>

namespace EGEFramework {
struct F3DMaterial {
    std::array<std::string,4> textures;
    EGE::Pixel tint=0xffffffff;
    EGE::Vector2 uvSpeed{0,0};
    float diffuse=1,specular=0;
    std::string diffuseRamp,colorMask,textureCube;
    std::string rasterizer,blend,depth;
    float discardAlpha=0;
    unsigned shaderFunctions=0;
    static F3DMaterial Load(const FResourceManager& res,std::string_view path);
};
struct F3DMesh {
    EGE::GeometryMeshChunk geometry;
    std::shared_ptr<const EGE::GraphicTexture2D> texture;
    EGE::Matrix4 local=EGE::Matrix4::cIdentity;
    EGE::Pixel tint=0xffffffff;
    std::string objectName;
    F3DMaterial material;
    std::string attachment;
    EGE::Matrix4 attachmentLocal=EGE::Matrix4::cIdentity;
    int boneIndex=-1; // external or absent attachment if negative
    bool hidden=false;
};
struct F3DModel {
    std::vector<F3DMesh> meshes;
    std::string skeleton;
    struct Action {
        std::string path;
        F3DSkeleton rig;
        float duration=0; // milliseconds
        bool loop=false;
    };
    std::map<std::string,Action> actions;
    // Return a posed copy. Repeated samples never deform the bind mesh in place.
    std::vector<F3DMesh> Sample(std::string_view action,float milliseconds) const;
    static F3DModel Load(const FResourceManager& res,std::string_view path);
    bool LoadAction(const FResourceManager&,std::string_view owner,std::string_view tag);
};
class F3DScene {
public:
    std::vector<F3DMesh> meshes;
    static F3DScene Load(const FResourceManager&,std::string_view path);
    void Render(EGE::GraphicCanvas&,const EGE::Matrix4& viewProjection) const;
};
struct FGraphicParticleCamera {
    EGE::Matrix4 viewProjection=EGE::Matrix4::cIdentity;
    EGE::Vector3 position{0,0,0};
    EGE::Vector3 right{1,0,0},up{0,0,1};
};
class FGraphicParticlePlayer {
public:
    FGraphicParticlePlayer();
    static FGraphicParticlePlayer Load(const EGE::XMLFile& doc,std::uint32_t seed=1);
    static FGraphicParticlePlayer Load(const FResourceManager&,std::string_view path,std::uint32_t seed=1);
    void ClearRenderCache();
    void Tick(std::uint32_t ms);
    void RenderOverlay(EGE::GraphicCanvas&,EGE::Vector2 origin,const std::map<std::string,F2DSprite>& cells) const;
    void RenderTransformed(EGE::GraphicCanvas&,const EGE::Matrix3&,const std::map<std::string,F2DSprite>& cells) const;
    void Render3D(const FResourceManager&,EGE::GraphicCanvas&,const EGE::Matrix4&) const;
    // World-space sprite emitters need both their atlas cells and the host camera basis.
    void Render3D(const FResourceManager&,EGE::GraphicCanvas&,const FGraphicParticleCamera&,
                  const std::map<std::string,F2DSprite>& spriteCells) const;
    void ValidateResources(const FResourceManager&,std::string_view owner={}) const;
    std::vector<std::string> UnsupportedFeatures() const;
    std::size_t Count() const;
    std::size_t EmitterCount() const { return emitters_.size(); }
    std::size_t SpriteEmitterCount() const;
    std::size_t BillboardEmitterCount() const;
    std::size_t GeometryEmitterCount() const;
    std::size_t AnimationEmitterCount() const;
    std::size_t EmptyEmitterCount() const;
    std::vector<std::string> SpriteNames() const;
private:
    struct RenderCache;
    enum class Kind {Sprite,Animation,Model,Mesh,Empty};
    struct Range { float low=0,high=0; };
    struct ActionKey {float time=0,blend=0;std::string name;};
    struct VisibilityKey {float time=0;bool visible=false;std::string name;};
    struct Track {
        struct Key { float t; EGE::Vector3 value; };
        std::vector<Key> keys;
        bool milliseconds=false,loop=false;
        void Load(const EGE::XMLElement& node);
        EGE::Vector3 Sample(float age,float fraction,EGE::Vector3 fallback) const;
    };
    struct Particle {
        EGE::Vector3 position{0,0,0},velocity{0,0,0},size{1,1,1},rotation{0,0,0},spin{0,0,0};
        float life=-1,age=0;
        EGE::Pixel color=0xffffffff;
    };
    struct Emitter {
        Kind kind=Kind::Sprite;
        std::string name,shape,direction,animation,renderType,blendState,depthState,mask,baseEffect;
        EGE::Vector3 position3{0,0,0},direction3{1,0,0},rotationAxis{0,0,0};
        int maxCount=4096,fps=0;
        double duration=-1,clock=0,next=0;
        float accumulated=0,angle=0,coneDirection=0,gravity=0,damping=0,percentDamping=0,distance=0,streakLength=0;
        EGE::Vector2 uvSpeed{0,0},uvScale{1,1};
        Range speed,life,count,x,y,z,interval,spreadX,spreadY,spreadZ,cone;
        Range rotationX,rotationY,rotationZ,spinX,spinY,spinZ;
        bool scaleSame=false,colorAllRandom=false,faceDirection=false,attach=false,attachX=false,attachY=false,attachZ=false,
             attachRotation=false,maskVisible=false,alphaMask=false,manualDepth=false,axialCurrentDirection=false;
        EGE::Pixel colorMin=0xffffffff,colorMax=0xffffffff;
        Track alpha,tint,translation,turn,scale;
        std::vector<ActionKey> actions;
        std::vector<VisibilityKey> visibility;
        std::vector<std::string> unsupported;
        std::optional<EGEFramework::F2DAnimation> animationPlayer;
        std::map<std::string,F2DSprite> animationCells;
        std::vector<Particle> particles;
    };
    static Emitter ReadEmitter(const EGE::XMLElement&);
    void Advance(Emitter&,std::uint32_t ms);
    EGE::Pixel tint_=0xffffffff;
    std::mt19937 random_;
    std::string owner_;
    std::shared_ptr<RenderCache> renderCache_;
    std::vector<Emitter> emitters_;
};
struct FGUIGrid {
    std::vector<std::string> cells; // row-major, either a..c or 1..9
    static FGUIGrid Load(const EGE::XMLFile&);
    void Render(EGE::GraphicCanvas&,const std::map<std::string,F2DSprite>&,
                const EGE::Matrix3& centered,EGE::Vector2 size,EGE::Pixel tint=0xffffffff) const;
};
class FGUIApplication {
public:
    struct Axis {
        enum class Anchor {Start,Center,End};
        Anchor anchor=Anchor::Center;
        bool percent=true;
        float size=1,offset=0;
    };
    struct TextBlock {
        std::string font,text;
        float size=18;
        EGE::Pixel color=0xffffffff;
    };
    struct Layer {
        enum class Kind {Image,Grid,Text,Progress,Particle};
        Kind kind=Kind::Image;
        std::string state,resource;
        int order=0;
        EGE::Vector2 align{.5f,.5f},anchor{.5f,.5f},offset{0,0},scale{1,1},size{0,0};
        float rotation=0;
        EGE::Pixel color=0xffffffff;
        std::vector<TextBlock> blocks;
    };
    struct Widget {
        enum class Type {Button,Slider,Progress,Label,Container,EditBox};
        Type type=Type::Container;
        std::string name,title;
        int x=0,y=0,width=0,height=0;
        float value=0;
        bool enabled=true,visible=true;
        int parent=-1; // index in Widgets(); GUIApplication is the root in component layouts
        Axis hor,ver;
        bool clip=false,dontClipSelf=false,checkable=false,checked=false,radio=false,manualCheck=false,vertical=false;
        std::vector<Layer> layers;
    };
    static FGUIApplication Load(const EGE::XMLFile&);
    Widget& Get(const std::string& name);
    std::size_t WidgetCount() const { return widgets_.size(); }
    const std::vector<Widget>& Widgets() const { return widgets_; }
    void Layout(int width,int height);
    const Widget* HitTest(float x,float y) const;
    void HandleEvent(EGE::Events::EventBase& event);
    void Render(EGE::GraphicCanvas&,const EGE::GraphicFont* font=nullptr) const;
    void Render(EGE::GraphicCanvas&,const EGE::GraphicFont*,const std::map<std::string,F2DSprite>& cells,
                const std::map<std::string,FGraphicParticlePlayer>* players=nullptr,
                const std::map<std::string,FGUIGrid>* grids=nullptr) const;
    std::function<void(const Widget&)> onChange;
private:
    static Widget ReadWidget(const EGE::XMLElement&,int parent);
    bool componentLayout_=false;
    std::vector<Widget> widgets_;
    int hover_=-1,capture_=-1;
};
class FFrameworkModule final : public EGE::IModule {
public:
    FResourceManager resources;
    FGUIApplication gui;
    std::map<std::string,F2DSprite> sprites;
    std::map<std::string,F2DAnimation> animations;
    std::map<std::string,FGraphicParticlePlayer> particles;
    F3DScene scene;
    bool paused=false;
    F2DSprite& Create2DSprite(const std::string& path);
    F2DAnimation& Create2DAnimation(const std::string& path);
    FGraphicParticlePlayer& CreateGraphicParticlePlayer(const std::string& path);
    void Tick(std::int32_t ms,std::uint32_t) override;
    void HandleEvent(EGE::Events::EventBase& event) override { gui.HandleEvent(event); }
    void UnloadResources() override;
};
}
