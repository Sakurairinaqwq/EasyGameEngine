#pragma once
#include <EGE/Resources.h>
#include <EGEMath.h>
#include <array>
#include <memory>

namespace EGE {
namespace gpu { struct Image; }
class VulkanPresenter;
using Pixel=std::uint32_t; // straight 0xAARRGGBB
enum class BlendMode : std::uint8_t { Mix,Additive,Multiply };
enum class DepthMode : std::uint8_t { Normal,ReadOnly,AlwaysPass,AlwaysPassReadOnly };
struct GraphicTexture2D {
    int width=0,height=0;
    std::vector<Pixel> pixels;
    static GraphicTexture2D Decode(ByteView data);
    Pixel Sample(float u,float v) const;
};
struct GraphicFont {
    explicit GraphicFont(Blob font,int face=0);
private:
    struct Face;
    std::shared_ptr<Face> face_;
    friend class GraphicCanvas;
};
class GraphicCanvas {
public:
    GraphicCanvas(int width,int height);
    ~GraphicCanvas();
    GraphicCanvas(GraphicCanvas&&) noexcept;
    GraphicCanvas& operator=(GraphicCanvas&&) noexcept;
    GraphicCanvas(const GraphicCanvas&)=delete;
    GraphicCanvas& operator=(const GraphicCanvas&)=delete;
    struct Statistics {
        std::uint64_t submissions=0,drawCalls=0,triangles=0,uploads=0,readbacks=0;
    };
    [[nodiscard]] Statistics Stats() const;
    [[nodiscard]] std::string_view DeviceName() const;
    [[nodiscard]] std::uint32_t VulkanVersion() const;
    void Flush() const;
    // Coordinates in pixels. Right and bottom are exclusive. Clips nest by intersection.
    void PushClip(int left,int top,int right,int bottom);
    void PopClip();
    int Width() const { return width_; }
    int Height() const { return height_; }
    std::span<const Pixel> Pixels() const;
    void Clear(Pixel argb=0xff000000);
    void SavePNG(const std::filesystem::path& path) const;
    void DrawPoint(int x,int y,Pixel color);
    void FillRect(int x,int y,int w,int h,Pixel color);
    void DrawLine(Vector2 p,Vector2 q,Pixel color);
    void DrawTextRun(const GraphicFont&,std::u32string_view text,float x,float baseline,float height,Pixel color);
    void DrawSprite(const GraphicTexture2D&,const Matrix3& world,Vector2 size,
                    RectF uv={0,0,1,1},Pixel tint=0xffffffff,bool rotated=false,BlendMode blend=BlendMode::Mix);
    void DrawMesh(const GeometryMeshChunk&,const Matrix4& worldViewProjection,
                  const GraphicTexture2D* texture=nullptr,Pixel tint=0xffffffff,BlendMode blend=BlendMode::Mix,
                  DepthMode depth=DepthMode::Normal);
    // Shared immutable textures are retained on the GPU across frames. Raw inputs are snapshotted.
    void DrawSprite(const std::shared_ptr<const GraphicTexture2D>&,const Matrix3& world,Vector2 size,
                    RectF uv={0,0,1,1},Pixel tint=0xffffffff,bool rotated=false,BlendMode blend=BlendMode::Mix);
    void DrawMesh(const GeometryMeshChunk&,const Matrix4& worldViewProjection,
                  const std::shared_ptr<const GraphicTexture2D>& texture,Pixel tint=0xffffffff,
                  BlendMode blend=BlendMode::Mix,DepthMode depth=DepthMode::Normal);

private:
    int width_,height_;
    struct State;
    std::unique_ptr<State> state_;
    friend class VulkanPresenter;
    std::shared_ptr<gpu::Image> RenderTarget() const;
};
}

namespace EGEFramework {
struct F2DSprite {
    std::string name,textureName;
    std::shared_ptr<const EGE::GraphicTexture2D> texture;
    EGE::Vector2 size{0,0},originalSize{0,0},offset{0,0};
    EGE::RectF uv{0,0,1,1};
    bool rotate=false;
    static F2DSprite Load(const FResourceManager& res,std::string_view path,std::string_view name={});
    static std::map<std::string,F2DSprite> LoadAtlas(const FResourceManager&,std::string_view path);
    static std::map<std::string,F2DSprite> LoadCellMaps(const FResourceManager&,std::string_view animationPath);
    void RenderOverlay(EGE::GraphicCanvas&,const EGE::Matrix3& world,EGE::Pixel tint=0xffffffff,EGE::BlendMode blend=EGE::BlendMode::Mix) const;
    bool TestPoint(const EGE::Vector2& point,const EGE::Matrix3& world) const;
};
}
