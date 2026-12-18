#include <EasyGameEngine.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace EGE;
namespace {
#define REQUIRE(expr) do {if(!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__)+": " #expr);} while(false)
template<class F> void rejects(F f) {
    try {f();} catch(const std::exception&) {return;}
    throw std::runtime_error("expected input rejection");
}
void pixelsAndBatches(GraphicCanvas& c) {
    REQUIRE(c.VulkanVersion()>=((1u<<22)|(3u<<12)) && !c.DeviceName().empty());
    c.Clear(0);
    for(int i=0;i<60;++i) c.FillRect(i,0,1,3,0xff123456);
    c.DrawLine({0,6},{63,6},0xffde1703);
    c.DrawPoint(0,7,0x80ff0000);
    c.Flush();
    auto stats=c.Stats();
    REQUIRE(stats.drawCalls==1 && stats.triangles==124 && stats.submissions==1 && stats.readbacks==0);
    REQUIRE(c.Pixels()[0]==0xff123456 && c.Pixels()[60]==0 && c.Pixels()[6*64+32]==0xffde1703);
    REQUIRE(c.Pixels()[7*64]==0x80ff0000 && c.Stats().readbacks==1);
    c.PushClip(3,3,10,10);c.PushClip(6,1,40,40);
    c.FillRect(-10,-20,100,100,0xffccee55);c.PopClip();c.PopClip();
    auto p=c.Pixels();
    REQUIRE(p[5*64+5]==0 && p[5*64+6]==0xffccee55 && p[5*64+10]==0);
    REQUIRE(p[0]==0xff123456);
    rejects([&]{c.PopClip();});
}
void sprites(GraphicCanvas& c) {
    auto shared=std::make_shared<const GraphicTexture2D>(GraphicTexture2D{2,1,{0xffaa1100,0xff00bb44}});
    auto draw=[&]{c.DrawSprite(shared,Matrix3::CreateTranslation(16,16),{16,16},{0,0,1,1},0xffffffff,true);};
    c.Clear();draw();draw();
    REQUIRE(c.Pixels()[10*64+12]==0xff00bb44 && c.Pixels()[21*64+12]==0xffaa1100);
    auto before=c.Stats();c.Clear();draw();c.Flush();
    REQUIRE(c.Stats().uploads==before.uploads && c.Stats().drawCalls==before.drawCalls+1);
    GraphicTexture2D mutableImage{1,1,{0xffaabbcc}};
    c.DrawSprite(mutableImage,Matrix3::CreateTranslation(4,4),{6,6});
    mutableImage.pixels[0]=0xff000077;
    c.DrawSprite(mutableImage,Matrix3::CreateTranslation(55,4),{6,6});
    REQUIRE(c.Pixels()[4*64+4]==0xffaabbcc && c.Pixels()[4*64+55]==0xff000077);
    mutableImage.pixels.clear();rejects([&]{c.DrawSprite(mutableImage,Matrix3::cIdentity,{1,1});});
    auto white=std::make_shared<const GraphicTexture2D>(GraphicTexture2D{1,1,{0xffffffff}});
    auto halfRed=[&](BlendMode mode){c.DrawSprite(white,Matrix3::CreateTranslation(16,16),{12,12},{0,0,1,1},0x80ff0000,false,mode);};
    c.Clear(0xff000000);halfRed(BlendMode::Mix);halfRed(BlendMode::Mix);
    auto mix=c.Pixels()[16*64+16];
    c.Clear(0xff000000);halfRed(BlendMode::Additive);halfRed(BlendMode::Additive);
    auto additive=c.Pixels()[16*64+16];
    REQUIRE(((mix>>16)&255)>=190 && ((mix>>16)&255)<=193 && ((additive>>16)&255)==255);
    c.Clear(0xff804020);
    c.DrawSprite(white,Matrix3::CreateTranslation(16,16),{12,12},{0,0,1,1},0x80ff0000,false,BlendMode::Multiply);
    const auto multiplied=c.Pixels()[16*64+16];
    REQUIRE(((multiplied>>16)&255)>=126 && ((multiplied>>16)&255)<=130);
    REQUIRE(((multiplied>>8)&255)>=30 && ((multiplied>>8)&255)<=34 && (multiplied&255)>=14 && (multiplied&255)<=18);
}
void depthAndLifetime(GraphicCanvas& c) {
    GeometryMeshChunk m;m.vertices={{-1,-1,.1f},{0,1,.1f},{1,-1,.1f}};m.indices={0,1,2};
    c.Clear();c.DrawMesh(m,Matrix4::cIdentity,nullptr,0xffde2300);c.Flush();
    for(auto& v:m.vertices) v.z=.9f;
    c.DrawMesh(m,Matrix4::cIdentity,nullptr,0xff00ff00);
    REQUIRE(c.Pixels()[32*64+32]==0xffde2300);
    c.Clear();c.DrawMesh(m,Matrix4::cIdentity,nullptr,0xff00ff00);
    REQUIRE(c.Pixels()[32*64+32]==0xff00ff00);
    m.indices[0]=42;rejects([&]{c.DrawMesh(m,Matrix4::cIdentity);});
    GraphicCanvas other(31,17);
    for(unsigned i=0;i<30;++i) {
        other.Clear(0xff000000u+i);other.Flush();
        c.Clear(0xff124422);c.DrawPoint(1,1,0xff0011aa);c.Flush();
    }
    GraphicCanvas moved(std::move(other));
    REQUIRE(moved.Pixels().back()==0xff00001d && c.Pixels()[65]==0xff0011aa);
    GraphicCanvas temporary(25,32);temporary.DrawPoint(2,1,0xff006600);temporary.Flush();
    GeometryMeshChunk d;d.vertices={{-1,-1,.2f},{0,1,.2f},{1,-1,.2f}};d.indices={0,1,2};
    c.Clear();c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xffde2300,BlendMode::Mix,DepthMode::ReadOnly);
    for(auto& v:d.vertices) v.z=.8f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xff00ff00,BlendMode::Mix,DepthMode::Normal);
    REQUIRE(c.Pixels()[32*64+32]==0xff00ff00); // read_only tests but does not write depth
    c.Clear();for(auto& v:d.vertices) v.z=.2f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xffde2300);
    for(auto& v:d.vertices) v.z=.8f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xff00ff00,BlendMode::Mix,DepthMode::AlwaysPass);
    for(auto& v:d.vertices) v.z=.9f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xff0000ff);
    REQUIRE(c.Pixels()[32*64+32]==0xff00ff00); // always_pass writes depth
    c.Clear();for(auto& v:d.vertices) v.z=.2f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xffde2300);
    for(auto& v:d.vertices) v.z=.8f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xff00ff00,BlendMode::Mix,DepthMode::AlwaysPassReadOnly);
    for(auto& v:d.vertices) v.z=.1f;
    c.DrawMesh(d,Matrix4::cIdentity,nullptr,0xff0000ff);
    REQUIRE(c.Pixels()[32*64+32]==0xff0000ff); // always pass without depth write
    GeometryMeshChunk multiply;
    multiply.vertices={{-1,-1,.5f},{0,1,.5f},{1,-1,.5f}};multiply.indices={0,1,2};
    c.Clear(0xff804020);
    c.DrawMesh(multiply,Matrix4::cIdentity,nullptr,0x80ff0000,BlendMode::Multiply,DepthMode::ReadOnly);
    const auto meshMultiply=c.Pixels()[32*64+32];
    REQUIRE(((meshMultiply>>16)&255)>=126 && ((meshMultiply>>16)&255)<=130);
    REQUIRE(((meshMultiply>>8)&255)>=30 && ((meshMultiply>>8)&255)<=34 && (meshMultiply&255)>=14 && (meshMultiply&255)<=18);
}
}
int main() try {
    rejects([]{GraphicCanvas invalid(-1,2);});
    GraphicCanvas canvas(64,64);
    pixelsAndBatches(canvas);sprites(canvas);depthAndLifetime(canvas);
    auto stats=canvas.Stats();
    std::cout<<canvas.DeviceName()<<" C++="<<__cplusplus<<" draw_calls="<<stats.drawCalls<<" triangles="<<stats.triangles
             <<" uploads="<<stats.uploads<<" readbacks="<<stats.readbacks<<" submissions="<<stats.submissions<<'\n';
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
