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
Pixel modulate(Pixel a,Pixel b) {
    if (b==0xffffffff) return a;
    Pixel out=0;
    for (unsigned i=0;i<32;i+=8) out|=((((a>>i)&255)*((b>>i)&255)+127)/255)<<i;
    return out;
}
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
GraphicCanvas::GraphicCanvas(int width,int height) : width_(width),height_(height) {
    if (width<=0 || height<=0 || width>16384 || height>16384 || std::int64_t(width)*height>32*1024*1024)
        throw std::invalid_argument("invalid canvas size");
    pixels_.resize(size_t(width)*height); depth_.resize(pixels_.size()); Clear();
}
void GraphicCanvas::Clear(Pixel c) {
    std::fill(pixels_.begin(),pixels_.end(),c);
    std::fill(depth_.begin(),depth_.end(),std::numeric_limits<float>::infinity());
}
void GraphicCanvas::SavePNG(const std::filesystem::path& path) const {
    Bytes raw; raw.reserve(pixels_.size()*4);
    for(Pixel p:pixels_) for(int i:{16,8,0,24}) raw.push_back(std::uint8_t(p>>i));
    std::ofstream out(path,std::ios::binary);
    auto write=[](void* ctx,void* buf,int n){static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(buf),n);};
    if (!out || !stbi_write_png_to_func(write,&out,width_,height_,4,raw.data(),width_*4) || !out.flush())
        throw std::runtime_error("PNG write failed");
}
void GraphicCanvas::DrawPoint(int x,int y,Pixel src) {
    if (x<0 || x>=width_ || y<0 || y>=height_) return;
    auto& dst=pixels_[size_t(y)*width_+x];
    const unsigned a=src>>24;
    if(!a) return;
    if (a==255 || !(dst>>24)) { dst=src; return; }
    const unsigned sa=a*255,da=(dst>>24)*(255-a),sum=sa+da;
    Pixel out=((sum+127)/255)<<24;
    for(int i:{0,8,16}) out|=((((src>>i)&255)*sa+((dst>>i)&255)*da+sum/2)/sum)<<i;
    dst=out;
}
void GraphicCanvas::FillRect(int x,int y,int w,int h,Pixel c) {
    if (w<=0 || h<=0) return;
    int right=int(std::min<std::int64_t>(width_,std::int64_t(x)+w));
    int bottom=int(std::min<std::int64_t>(height_,std::int64_t(y)+h));
    for(int j=std::max(y,0);j<bottom;++j) for(int i=std::max(x,0);i<right;++i) DrawPoint(i,j,c);
}
void GraphicCanvas::DrawLine(Vector2 p,Vector2 q,Pixel c) {
    Vector2 d=q-p;
    float lo=0,hi=1;
    auto clip=[&](float dir,float offset){
        if (dir==0) return offset>=0;
        if(dir<0) lo=std::max(lo,offset/dir); else hi=std::min(hi,offset/dir);
        return lo<=hi;
    };
    if(!std::isfinite(d.x+d.y) || !clip(-d.x,p.x) || !clip(d.x,width_-1-p.x) || !clip(-d.y,p.y) || !clip(d.y,height_-1-p.y)) return;
    p+=d*lo; d*=hi-lo;
    int n=std::max(1,int(std::ceil(std::max(std::abs(d.x),std::abs(d.y)))));
    for(int i=0;i<=n;++i) { auto v=p+d*(float(i)/n); DrawPoint(int(std::round(v.x)),int(std::round(v.y)),c); }
}
struct GraphicFont::Face { Blob owner; stbtt_fontinfo info{}; };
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
        int glyph=stbtt_FindGlyphIndex(info,int(ch)),w=0,h=0,dx=0,dy=0,step=0;
        x+=scale*stbtt_GetGlyphKernAdvance(info,prev,glyph);
        auto* bmp=stbtt_GetGlyphBitmap(info,scale,scale,glyph,&w,&h,&dx,&dy);
        if(bmp) {
            for(int j=0;j<h;++j) for(int i=0;i<w;++i)
                DrawPoint(int(x)+dx+i,int(y)+dy+j,(color&0xffffff)|((((color>>24)*bmp[j*w+i]+127)/255)<<24));
            stbtt_FreeBitmap(bmp,nullptr);
        }
        stbtt_GetGlyphHMetrics(info,glyph,&step,nullptr); x+=step*scale; prev=glyph;
    }
}
void GraphicCanvas::DrawSprite(const GraphicTexture2D& tex,const Matrix3& world,Vector2 size,RectF uv,Pixel tint,bool rotated) {
    if(!(size.x>0 && size.y>0 && std::abs(world.Determinant())>1e-10f)) return;
    Matrix3 inv=world; inv.Inverse();
    auto half=size*.5f;
    float l=float(width_),r=0,t=float(height_),b=0;
    for (auto x:{-half.x,half.x}) for(auto y:{-half.y,half.y}) {
        auto v=Vector2(x,y)*world;
        if(!std::isfinite(v.x+v.y)) return;
        l=std::min(l,v.x); t=std::min(t,v.y); r=std::max(r,v.x); b=std::max(b,v.y);
    }
    int right=bound(std::ceil(r),width_),bottom=bound(std::ceil(b),height_);
    for(int y=bound(t,height_);y<bottom;++y) for(int x=bound(l,width_);x<right;++x) {
        auto p=Vector2(x+.5f,y+.5f)*inv;
        float u=p.x/size.x+.5f,v=p.y/size.y+.5f;
        if (u<0 || u>=1 || v<0 || v>=1) continue;
        if(rotated) { std::swap(u,v); u=1-u; }
        DrawPoint(x,y,modulate(tex.Sample(std::lerp(uv.l,uv.r,u),std::lerp(uv.t,uv.b,v)),tint));
    }
}
namespace {
struct Vertex { Vector4 p; Vector2 uv; std::array<float,4> color; };
Vertex intersect(const Vertex& a,const Vertex& b,float t) {
    Vertex c{a.p+(b.p-a.p)*t,a.uv+(b.uv-a.uv)*t,{}};
    for(int i=0;i<4;++i) c.color[i]=std::lerp(a.color[i],b.color[i],t);
    return c;
}
float distance(const Vector4& p,int side) {
    switch (side) {
    case 0:return p.w+p.x; case 1:return p.w-p.x;
    case 2:return p.w+p.y; case 3:return p.w-p.y;
    case 4:return p.z; default:return p.w-p.z;
    }
}
float edge(const Vector4& a,const Vector4& b,float x,float y) { return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x); }
}
void GraphicCanvas::DrawMesh(const GeometryMeshChunk& mesh,const Matrix4& wvp,const GraphicTexture2D* texture,Pixel tint) {
    if(mesh.indices.size()%3) throw std::invalid_argument("expected triangle indices");
    std::vector<Vertex> vertices;
    vertices.reserve(mesh.vertices.size());
    for(auto& v:mesh.vertices) {
        Vertex a{Vector4(v.x,v.y,v.z,1)*wvp,{v.u,v.v},{}};
        for(int j=0;j<4;++j) a.color[j]=float((v.color>>(j*8))&255);
        vertices.push_back(a);
    }
    auto raster=[&](const Vertex& a,const Vertex& b,const Vertex& c) {
        float det=edge(a.p,b.p,c.p.x,c.p.y);
        if(!(std::abs(det)>1e-7f)) return;
        int l=bound(std::min({a.p.x,b.p.x,c.p.x}),width_),r=bound(std::ceil(std::max({a.p.x,b.p.x,c.p.x})),width_);
        int t=bound(std::min({a.p.y,b.p.y,c.p.y}),height_),bot=bound(std::ceil(std::max({a.p.y,b.p.y,c.p.y})),height_);
        for(int y=t;y<bot;++y) for (int x=l;x<r;++x) {
            float i=edge(b.p,c.p,x+.5f,y+.5f)/det,j=edge(c.p,a.p,x+.5f,y+.5f)/det,k=1-i-j;
            if (i<0 || j<0 || k<0) continue;
            float z=i*a.p.z+j*b.p.z+k*c.p.z;
            auto& depth=depth_[size_t(y)*width_+x];
            if (z>=depth) continue;
            i*=a.p.w; j*=b.p.w; k*=c.p.w;
            float inv=1/(i+j+k);
            Pixel color=0;
            for(int d=0;d<4;++d) color|=Pixel(std::clamp((a.color[d]*i+b.color[d]*j+c.color[d]*k)*inv+.5f,0.f,255.f))<<(8*d);
            if(texture) { auto uv=(a.uv*i+b.uv*j+c.uv*k)*inv; color=modulate(color,texture->Sample(uv.x,uv.y)); }
            color=modulate(color,tint);
            if (color>>24) { DrawPoint(x,y,color); depth=z; }
        }
    };
    std::vector<Vertex> poly,next;
    for(size_t n=0;n<mesh.indices.size();n+=3) {
        poly.clear();
        for(int d=0;d<3;++d) poly.push_back(vertices.at(mesh.indices[n+d]));
        // Clip in homogeneous space before division. EGE's RH projection maps z to [0,w].
        for(int plane=0;plane<6 && !poly.empty();++plane) {
            next.clear();
            auto prev=poly.back(); float da=distance(prev.p,plane);
            for(auto& v:poly) {
                float db=distance(v.p,plane);
                if ((da>=0)!=(db>=0)) next.push_back(intersect(prev,v,da/(da-db)));
                if(db>=0) next.push_back(v);
                prev=v; da=db;
            }
            poly.swap(next);
        }
        bool valid=true;
        for(auto& v:poly) {
            auto& p=v.p;
            if(!(p.w>1e-8f) || !std::isfinite(p.x+p.y+p.z+p.w)) {valid=false;break;}
            p.w=1/p.w; p.x=(1+p.x*p.w)*width_*.5f; p.y=(1-p.y*p.w)*height_*.5f; p.z*=p.w;
        }
        if(valid) for(size_t d=2;d<poly.size();++d) raster(poly[0],poly[d-1],poly[d]);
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
void F2DSprite::RenderOverlay(GraphicCanvas& canvas,const Matrix3& world,Pixel tint) const {
    if (texture) canvas.DrawSprite(*texture,Matrix3::CreateTranslation(offset)*world,size,uv,tint,rotate);
}
bool F2DSprite::TestPoint(const Vector2& point,const Matrix3& world) const {
    if(std::abs(world.Determinant())<1e-10f) return false;
    Matrix3 inv=world; inv.Inverse();
    auto p=point*inv-offset;
    return std::abs(p.x)<=size.x*.5f && std::abs(p.y)<=size.y*.5f;
}
}
