#pragma once
#include <EGE/Resources.h>
#include <EGEMath.h>
#include <array>

namespace EGE {
using Pixel=std::uint32_t; // straight 0xAARRGGBB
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
    int Width() const { return width_; }
    int Height() const { return height_; }
    std::span<const Pixel> Pixels() const { return pixels_; }
    void Clear(Pixel argb=0xff000000);
    void SavePNG(const std::filesystem::path& path) const;
    void DrawPoint(int x,int y,Pixel color);
    void FillRect(int x,int y,int w,int h,Pixel color);
    void DrawLine(Vector2 p,Vector2 q,Pixel color);
    void DrawTextRun(const GraphicFont&,std::u32string_view text,float x,float baseline,float height,Pixel color);
    void DrawSprite(const GraphicTexture2D&,const Matrix3& world,Vector2 size,
                    RectF uv={0,0,1,1},Pixel tint=0xffffffff,bool rotated=false);
    void DrawMesh(const GeometryMeshChunk&,const Matrix4& worldViewProjection,
                  const GraphicTexture2D* texture=nullptr,Pixel tint=0xffffffff);
private:
    int width_,height_;
    std::vector<Pixel> pixels_;
    std::vector<float> depth_;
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
    void RenderOverlay(EGE::GraphicCanvas&,const EGE::Matrix3& world,EGE::Pixel tint=0xffffffff) const;
    bool TestPoint(const EGE::Vector2& point,const EGE::Matrix3& world) const;
};
}
