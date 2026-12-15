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
};
class F3DScene {
public:
    std::vector<F3DMesh> meshes;
    static F3DScene Load(const FResourceManager&,std::string_view path);
    void Render(EGE::GraphicCanvas&,const EGE::Matrix4& viewProjection) const;
};
class FGraphicParticlePlayer {
public:
    static FGraphicParticlePlayer Load(const EGE::XMLFile& doc,std::uint32_t seed=1);
    void Tick(std::uint32_t ms);
    void RenderOverlay(EGE::GraphicCanvas&,EGE::Vector2 origin,const std::map<std::string,F2DSprite>& cells) const;
    void RenderTransformed(EGE::GraphicCanvas&,const EGE::Matrix3&,const std::map<std::string,F2DSprite>& cells) const;
    std::size_t Count() const;
    std::size_t EmitterCount() const { return emitters_.size(); }
    std::size_t SpriteEmitterCount() const;
    std::vector<std::string> SpriteNames() const;
private:
    struct Range { float low=0,high=0; };
    struct Track {
        struct Key { float t; EGE::Vector3 value; };
        std::vector<Key> keys;
        bool milliseconds=false,loop=false;
        void Load(const EGE::XMLElement& node);
        EGE::Vector3 Sample(float age,float fraction,EGE::Vector3 fallback) const;
    };
    struct Particle {
        EGE::Vector2 position,velocity,size;
        float life,age,rotation=0,spin=0;
        EGE::Pixel color=0xffffffff;
    };
    struct Emitter {
        std::string name,shape,direction;
        EGE::Vector2 position{0,0};
        int maxCount=4096,fps=0; // FPS is used only by the original desktop Point format.
        double duration=-1,clock=0,next=0;
        float accumulated=0,angle=0,gravity=0;
        Range speed,life,count,x,y,interval,spreadX,spreadY,cone,rotation,spin;
        bool sprite=true,scaleSame=false,faceDirection=false;
        EGE::Pixel colorMin=0xffffffff,colorMax=0xffffffff;
        Track alpha,tint,translation,turn,scale;
        std::vector<Particle> particles;
    };
    static Emitter ReadEmitter(const EGE::XMLElement&);
    void Advance(Emitter&,std::uint32_t ms);
    EGE::Pixel tint_=0xffffffff;
    std::mt19937 random_;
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
