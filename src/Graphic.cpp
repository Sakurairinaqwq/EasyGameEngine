#include <EGE/Graphic.h>
#include <stb_image.h>
#include <stb_image_write.h>
#include <stb_truetype.h>
#include <src/webp/decode.h>
#include <bit>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace EGE {
namespace {
int bound(float x,int max) { return int(std::clamp(x,0.f,float(max))); }
}
std::optional<GraphicTexture2D> DecodeContainerTexture(ByteView data);
GraphicTexture2D GraphicTexture2D::Decode(ByteView data) {
    if(auto tex=DecodeContainerTexture(data)) return std::move(*tex);
    int w=0,h=0,channels=0;
    // Some EGE packs keep the .png filename after transcoding to WebP.
    if(data.size()>=12 && std::equal(data.begin(),data.begin()+4,"RIFF") &&
       std::equal(data.begin()+8,data.begin()+12,"WEBP")) {
        WebPBitstreamFeatures f{};
        if(WebPGetFeatures(data.data(),data.size(),&f)!=VP8_STATUS_OK || f.has_animation ||
           f.width<=0 || f.height<=0 || std::int64_t(f.width)*f.height>32*1024*1024)
            throw std::runtime_error("invalid or animated WebP");
        GraphicTexture2D tex{f.width,f.height,{}};
        tex.pixels.resize(size_t(f.width)*f.height);
        auto* dst=reinterpret_cast<std::uint8_t*>(tex.pixels.data());
        auto decode=std::endian::native==std::endian::little?WebPDecodeBGRAInto:WebPDecodeARGBInto;
        if(!decode(data.data(),data.size(),dst,tex.pixels.size()*4,4*f.width))
            throw std::runtime_error("WebP decode failed");
        return tex;
    }
    if(data.empty() || data.size()>INT_MAX || !stbi_info_from_memory(data.data(),int(data.size()),&w,&h,&channels)
       || w<1 || h<1 || std::int64_t(w)*h>32*1024*1024) throw std::runtime_error("invalid or unsupported texture");
    std::unique_ptr<stbi_uc,decltype(&stbi_image_free)> rgba(
        stbi_load_from_memory(data.data(),int(data.size()),&w,&h,&channels,4),stbi_image_free);
    if(!rgba) throw std::runtime_error("image decode failed");
    GraphicTexture2D tex{w,h,{}};
    tex.pixels.resize(size_t(w)*h);
    auto* p=rgba.get();
    for(auto& v:tex.pixels) { v=(Pixel(p[3])<<24)|(Pixel(p[0])<<16)|(Pixel(p[1])<<8)|p[2]; p+=4; }
    return tex;
}
Pixel GraphicTexture2D::Sample(float u,float v) const {
    if (width<=0 || height<=0 || pixels.size()!=size_t(width)*height || !std::isfinite(u) || !std::isfinite(v)) return 0;
    return pixels[size_t(bound(v*height,height-1))*width+bound(u*width,width-1)];
}
void GraphicCanvas::SavePNG(const std::filesystem::path& path) const {
    const auto pixels=Pixels();
    Bytes raw; raw.reserve(pixels.size()*4);
    for(Pixel p:pixels) for(int i:{16,8,0,24}) raw.push_back(std::uint8_t(p>>i));
    std::ofstream out(path,std::ios::binary);
    auto write=[](void* ctx,void* buf,int n){static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(buf),n);};
    if (!out || !stbi_write_png_to_func(write,&out,width_,height_,4,raw.data(),width_*4) || !out.flush())
        throw std::runtime_error("PNG write failed");
}
struct GraphicFont::Face {
    Blob owner;
    stbtt_fontinfo info{};
    struct Glyph { std::shared_ptr<const GraphicTexture2D> texture; int dx=0,dy=0; };
    std::map<std::pair<float,int>,Glyph> cache;
    std::size_t pixels=0;
    Glyph glyph(float scale,int index) {
        auto key=std::pair{scale,index};
        if(auto it=cache.find(key);it!=cache.end()) return it->second;
        Glyph result;
        int w=0,h=0;
        auto release=[](unsigned char* p){stbtt_FreeBitmap(p,nullptr);};
        std::unique_ptr<unsigned char,decltype(release)> bmp(
            stbtt_GetGlyphBitmap(&info,scale,scale,index,&w,&h,&result.dx,&result.dy),release);
        if(bmp && w>0 && h>0) {
            auto image=std::make_shared<GraphicTexture2D>();
            image->width=w;image->height=h;image->pixels.resize(size_t(w)*h);
            std::transform(bmp.get(),bmp.get()+image->pixels.size(),image->pixels.begin(),
                           [](unsigned char a){return (Pixel(a)<<24)|0xffffffu;});
            result.texture=std::move(image);
        }
        const size_t area=result.texture?result.texture->pixels.size():0;
        constexpr size_t limit=4*1024*1024;
        if(cache.size()>=1024 || pixels+area>limit) {cache.clear();pixels=0;}
        if(area<=limit) {cache.emplace(key,result);pixels+=area;}
        return result;
    }
};
GraphicFont::GraphicFont(Blob font,int index) : face_(std::make_shared<Face>()) {
    if (!font || font->size()<12 || index<0 || index>=stbtt_GetNumberOfFonts(font->data())) throw std::runtime_error("font face not found");
    int offset=stbtt_GetFontOffsetForIndex(font->data(),index);
    if (offset<0 || size_t(offset)+12>font->size() || !stbtt_InitFont(&face_->info,font->data(),offset)) throw std::runtime_error("bad font face");
    face_->owner=std::move(font);
}
void GraphicCanvas::DrawTextRun(const GraphicFont& font,std::u32string_view text,float x,float y,float height,Pixel color) {
    if (!(height>0 && height<2048)) throw std::invalid_argument("text height");
    auto* info=&font.face_->info;
    float scale=stbtt_ScaleForPixelHeight(info,height),left=x;
    int prev=0;
    for(char32_t ch:text) {
        if(ch=='\n') { x=left; y+=height; prev=0; continue; }
        int glyph=stbtt_FindGlyphIndex(info,int(ch)),step=0;
        x+=scale*stbtt_GetGlyphKernAdvance(info,prev,glyph);
        auto cell=font.face_->glyph(scale,glyph);
        if(cell.texture) {
            Vector2 size(float(cell.texture->width),float(cell.texture->height));
            auto origin=Vector2(std::trunc(x)+cell.dx,std::trunc(y)+cell.dy)+size*.5f;
            DrawSprite(cell.texture,Matrix3::CreateTranslation(origin),size,{0,0,1,1},color);
        }
        stbtt_GetGlyphHMetrics(info,glyph,&step,nullptr); x+=step*scale; prev=glyph;
    }
}
}

namespace EGEFramework {
using namespace EGE;
struct FResourceManager::TextureCache {
    std::mutex mutex;
    struct Record { std::weak_ptr<const Bytes> bytes; std::weak_ptr<const GraphicTexture2D> image; };
    std::unordered_map<std::string,Record> images;
};
FResourceManager::FResourceManager():textures_(std::make_shared<TextureCache>()) {}
std::shared_ptr<const GraphicTexture2D> FResourceManager::Texture(std::string_view name) const {
    auto data=storage.Read(name);
    std::lock_guard guard(textures_->mutex);
    auto& entry=textures_->images[std::string(name)];
    if(entry.bytes.lock()==data) if(auto image=entry.image.lock()) return image;
    auto image=std::make_shared<GraphicTexture2D>(GraphicTexture2D::Decode(*data));
    entry={data,image};
    return image;
}
namespace {
const XMLElement* firstSprite(const XMLFile& doc) {
    auto* root=doc.RootElement();
    return std::string_view(root->Name())=="F2DSprite"?root:root->FirstChildElement("F2DSprite");
}
F2DSprite readSprite(const FResourceManager& res,std::string_view path,const XMLElement* e) {
    if (!e || !e->Attribute("texture")) throw std::runtime_error("missing F2DSprite texture");
    F2DSprite s;
    if (e->Attribute("name")) s.name=e->Attribute("name");
    s.textureName=res.Resolve(path,e->Attribute("texture"));
    s.texture=res.Texture(s.textureName);
    s.uv={e->FloatAttribute("uvl"),e->FloatAttribute("uvt"),e->FloatAttribute("uvr",1),e->FloatAttribute("uvb",1)};
    s.rotate=e->BoolAttribute("is_rotate");
    s.size={std::abs(s.uv.r-s.uv.l)*s.texture->width,std::abs(s.uv.b-s.uv.t)*s.texture->height};
    if(s.rotate) std::swap(s.size.x,s.size.y);
    s.size={e->FloatAttribute("sizex",s.size.x),e->FloatAttribute("sizey",s.size.y)};
    s.originalSize={e->FloatAttribute("original_sizex",s.size.x),e->FloatAttribute("original_sizey",s.size.y)};
    s.offset={e->FloatAttribute("offsetx"),e->FloatAttribute("offsety")};
    if (!(s.size.x>0 && s.size.y>0)) throw std::runtime_error("invalid sprite size");
    return s;
}
}
F2DSprite F2DSprite::Load(const FResourceManager& res,std::string_view path,std::string_view key) {
    auto doc=res.XML(path);
    auto* e=firstSprite(*doc);
    while(e && !key.empty() && (!e->Attribute("name") || key!=e->Attribute("name"))) e=e->NextSiblingElement("F2DSprite");
    return readSprite(res,path,e);
}
std::map<std::string,F2DSprite> F2DSprite::LoadAtlas(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);
    std::map<std::string,F2DSprite> atlas;
    for(auto* e=firstSprite(*doc);e;e=e->NextSiblingElement("F2DSprite")) {
        auto sprite=readSprite(res,path,e);
        if(sprite.name.empty() || !atlas.emplace(sprite.name,std::move(sprite)).second)
            throw std::runtime_error("empty or duplicate sprite name");
    }
    if(atlas.empty()) throw std::runtime_error("empty sprite atlas");
    return atlas;
}
void F2DSprite::RenderOverlay(GraphicCanvas& canvas,const Matrix3& world,Pixel tint,BlendMode blend) const {
    if(texture) canvas.DrawSprite(texture,Matrix3::CreateTranslation(offset)*world,size,uv,tint,rotate,blend);
}
bool F2DSprite::TestPoint(const Vector2& point,const Matrix3& world) const {
    if(std::abs(world.Determinant())<1e-10f) return false;
    Matrix3 inv=world; inv.Inverse();
    auto p=point*inv-offset;
    return std::abs(p.x)<=size.x*.5f && std::abs(p.y)<=size.y*.5f;
}
}
