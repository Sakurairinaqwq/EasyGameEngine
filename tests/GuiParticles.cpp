#include <EGE/Framework.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <vector>
#include <stdexcept>

namespace {
using namespace EGE;
using namespace EGEFramework;
namespace fs=std::filesystem;
#define CHECK(x) do { if(!(x)) throw std::runtime_error("line "+std::to_string(__LINE__)+" failed: " #x); } while(false)

std::unique_ptr<XMLFile> xml(std::string_view text) {
    return ParseXML(Bytes(text.begin(),text.end()));
}
template<class F> void rejects(F f) {
    try { f(); } catch(const std::runtime_error&) { return; }
    throw std::runtime_error("invalid input accepted");
}
F2DSprite cell(float width,float height) {
    F2DSprite sprite;
    sprite.texture=std::make_shared<GraphicTexture2D>(GraphicTexture2D{1,1,{0xffffffff}});
    sprite.size=sprite.originalSize={width,height};
    return sprite;
}
Pixel pixel(const GraphicCanvas& c,int x,int y) { return c.Pixels()[size_t(y)*c.Width()+x]; }
bool send(FGUIApplication& ui,Events::Type t,float x,float y) {
    Events::EventBase event{t,0,x,y}; ui.HandleEvent(event); return event.handled;
}
void gui() {
    auto ui=FGUIApplication::Load(*xml(R"(<Root><GUIApplication name="screen">
        <GUIComponentPosition><hor sizetype="percent" size="1"/><ver sizetype="percent" size="1"/></GUIComponentPosition>
        <Child>
          <FGUIContainerForm name="panel">
            <GUIComponentPosition>
              <hor sizetype="percent" size=".5" anchortype="r_or_b" anchorpos="6"/>
              <ver sizetype="constant" size="40" anchortype="l_or_t" anchorpos="8"/>
            </GUIComponentPosition>
            <GUIComponentState clip="True"/>
            <Child><FGUIContainer name="choice">
              <GUIComponentPosition>
                <hor sizetype="constant" size="20" anchortype="r_or_b" anchorpos="-4"/>
                <ver sizetype="constant" size="20" anchortype="center" anchorpos="1"/>
              </GUIComponentPosition>
              <GUIComponentState checkable="True"/>
              <FGUIComponentText sort_index="3"><block0 font="sans" fontsize="14" text="A&amp;"/><block1 text="B"/></FGUIComponentText>
              <FGUIComponent2DGraphic gui_state="Normal"><image0 res="box" color="0xFFFF0000"/></FGUIComponent2DGraphic>
              <FGUIComponent2DGraphic gui_state="Focus"><image0 res="box" color="0xFF00FF00"/></FGUIComponent2DGraphic>
              <FGUIComponent2DGraphic gui_state="CheckNormal"><image0 res="box" color="0xFF0000FF"/></FGUIComponent2DGraphic>
              <FGUIComponent2DGraphic gui_state="Disable"><image0 res="box" color="0xFF555555"/></FGUIComponent2DGraphic>
            </FGUIContainer></Child>
          </FGUIContainerForm>
          <FGUIContainerSlider name="scroll">
            <GUIComponentPosition><hor size="8" anchortype="l_or_t"/></GUIComponentPosition>
            <FGUIComponentSlider direction="vert" lock="False"/>
          </FGUIContainerSlider>
        </Child></GUIApplication></Root>)"));
    CHECK(ui.WidgetCount()==4 && ui.Get("screen").width==1280);
    ui.Layout(120,80);
    auto& b=ui.Get("choice"); auto& panel=ui.Get("panel");
    CHECK(panel.width==60 && panel.x==54 && panel.y==8 && b.x==98 && b.y==19);
    CHECK(&ui.Widgets().at(b.parent)==&panel && b.title=="A&B" && b.layers.back().blocks.size()==2);
    CHECK(b.layers.front().resource=="box" && b.layers.back().blocks[0].size==14);
    CHECK(ui.HitTest(113,20)==&b && !ui.HitTest(114,20) && !ui.HitTest(99,39));
    std::map<std::string,F2DSprite> cells{{"box",cell(20,20)}};
    GraphicCanvas c(120,80);
    auto draw=[&](){c.Clear(0);ui.Render(c,nullptr,cells);return pixel(c,100,24);};
    CHECK(draw()==0xffff0000 && !pixel(c,114,24));
    int changes=0;
    ui.onChange=[&](auto&){++changes;};
    using enum Events::Type;
    CHECK(send(ui,PointerDown,100,24) && draw()==0xff00ff00);
    CHECK(send(ui,PointerUp,100,24) && changes==1 && b.checked);
    send(ui,PointerMove,50,0); CHECK(draw()==0xff0000ff);
    send(ui,PointerDown,100,24); send(ui,FocusLost,0,0); CHECK(!send(ui,PointerUp,100,24) && changes==1);
    panel.enabled=false; CHECK(!ui.HitTest(110,22) && draw()==0xff555555);
    panel.visible=false; CHECK(draw()==0);
    CHECK(send(ui,PointerDown,2,20) && ui.Get("scroll").value==.25f);
    CHECK(send(ui,PointerUp,40,85) && ui.Get("scroll").value==1);
    ui.Layout(200,80); CHECK(b.x==178 && panel.width==100);
    rejects([]{FGUIApplication::Load(*xml("<GUIApplication><Child><Unknown name='x'/></Child></GUIApplication>"));});
    rejects([]{FGUIApplication::Load(*xml("<GUIApplication><GUIComponentPosition><hor size='nan'/></GUIComponentPosition></GUIApplication>"));});
}
void components() {
    auto ui=FGUIApplication::Load(*xml(R"(<GUIApplication name="view"><Child>
      <FGUIContainer name="one"><GUIComponentPosition><hor size="20" anchortype="l_or_t"/></GUIComponentPosition>
        <GUIComponentState radio="1" checked="1"/></FGUIContainer>
      <FGUIContainer name="two"><GUIComponentPosition><hor size="20" anchortype="r_or_b"/></GUIComponentPosition>
        <GUIComponentState radio="True"/></FGUIContainer>
      <FGUIContainer name="bar"><FGUIComponentProgressBar><progress0 res="dot" align="lt" anchor="lt" direction="right"
        min="10" max="30" value="15"/></FGUIComponentProgressBar></FGUIContainer>
      <FGUIContainer name="fx"><FGUIComponentParticlePlayer res="shine" scalex="2"/></FGUIContainer>
    </Child></GUIApplication>)"));
    ui.Layout(60,20);
    send(ui,Events::Type::PointerDown,45,5);send(ui,Events::Type::PointerUp,45,5);
    CHECK(ui.Get("two").checked && !ui.Get("one").checked && ui.Get("bar").value==.25f);
    std::map<std::string,FGraphicParticlePlayer> players;
    players["shine"]=FGraphicParticlePlayer::Load(*xml("<Particle><emitter res='dot' pos_x='3'/></Particle>"));
    players.at("shine").Tick(1);
    GraphicCanvas c(60,20); c.Clear(0);
    ui.Render(c,nullptr,{{"dot",cell(8,4)}},&players);
    CHECK(pixel(c,1,1) && !pixel(c,2,1) && pixel(c,43,10) && !pixel(c,44,10));
}
void particles() {
    auto player=FGraphicParticlePlayer::Load(*xml(R"(<Root><Particle name="gradient">
      <emitter class="F2DSprite" res="dot" delay="10" interval_min="-1" life_min="100" number="1"
               pos_type="pos" pos_x="2" speed_min=".1" scale_same="True">
        <updater>
          <alpha time="False"><frame t="1" a="0"/><frame t="0" a="255"/></alpha>
          <color><frame t="0" c="0xFF0000"/></color>
          <position time="True" loop="True"><frame t="0" x="0"/><frame t="40" x="8"/></position>
          <scale xyzsame="True"><frame t="0" x="1"/><frame t="1" x="3"/></scale>
          <rotation><frame t="0" r="1.570796"/></rotation>
        </updater>
      </emitter><emitter class="F3DModel" res="dot" delay="10" duration="30"/>
    </Particle></Root>)"));
    CHECK(player.EmitterCount()==2 && player.SpriteEmitterCount()==1);
    player.Tick(9); CHECK(!player.Count()); player.Tick(1); CHECK(player.Count()==2);
    player.Tick(50); CHECK(player.Count()==1);
    GraphicCanvas canvas(36,20);canvas.Clear(0);
    player.RenderOverlay(canvas,{10,10},{{"dot",cell(2,4)}});
    CHECK(pixel(canvas,19,10)==0x80ff0000 && pixel(canvas,22,10) && !pixel(canvas,19,13));
    player.Tick(50); CHECK(!player.Count());
    auto burst=FGraphicParticlePlayer::Load(*xml(R"(<root><particle><emitter number="2" interval_min="10" interval_max="10"
        duration="25" life_min="15" life_max="15"/><emitter interval_min="4294967295" life_min="4294967295"
        duration="4294967295"/></particle></root>)"));
    burst.Tick(20); CHECK(burst.Count()==5); burst.Tick(5); CHECK(burst.Count()==3);
    burst.Tick(100000); CHECK(burst.Count()==1);
    CHECK(!FGraphicParticlePlayer::Load(*xml("<Root><Particle name='empty'/></Root>")).EmitterCount());
    rejects([]{FGraphicParticlePlayer::Load(*xml("<Particle><emitter life_min='0'/></Particle>"));});
    rejects([]{FGraphicParticlePlayer::Load(*xml("<Particle><emitter number='999999'/></Particle>"));});
    rejects([]{FGraphicParticlePlayer::Load(*xml("<Particle><emitter pos_x='nan'/></Particle>"));});
    auto blendPlayer=FGraphicParticlePlayer::Load(*xml(R"(<Particle>
      <emitter class="F2DSprite" res="dot" blend_state="normal" color_min="0x80FF0000"/>
      <emitter class="F2DSprite" res="dot" blend_state="additive" color_min="0x80FF0000"/>
    </Particle>)"));
    CHECK(blendPlayer.UnsupportedFeatures().empty());blendPlayer.Tick(1);
    GraphicCanvas blendCanvas(16,16);blendCanvas.Clear(0xff000000);
    blendPlayer.RenderOverlay(blendCanvas,{8,8},{{"dot",cell(8,8)}});
    CHECK(((pixel(blendCanvas,8,8)>>16)&255)==255);
    auto multi=FGraphicParticlePlayer::Load(*xml("<Particle><emitter class='F2DSprite' res='dot' interval_min='-1' life_min='-1' color_min='0x80FF0000' blend_state='multi'/></Particle>"));
    CHECK(multi.UnsupportedFeatures().empty());multi.Tick(1);
    GraphicCanvas multiCanvas(16,16);multiCanvas.Clear(0xff804020);
    multi.RenderOverlay(multiCanvas,{8,8},{{"dot",cell(8,8)}});
    const auto multiPixel=pixel(multiCanvas,8,8);
    CHECK(((multiPixel>>16)&255)>=126 && ((multiPixel>>16)&255)<=130);
    CHECK(((multiPixel>>8)&255)>=30 && ((multiPixel>>8)&255)<=34 && (multiPixel&255)>=14 && (multiPixel&255)<=18);
}
std::vector<Pixel> drawOverlayParticle(std::string_view pfx,std::uint32_t seed=1) {
    auto player=FGraphicParticlePlayer::Load(*xml(pfx),seed);
    player.Tick(1);

    GraphicCanvas canvas(24,24);
    canvas.Clear(0);
    player.RenderOverlay(canvas,{12,12},{{"dot",cell(4,4)}});
    return {canvas.Pixels().begin(),canvas.Pixels().end()};
}
void particleEmitterFields() {
    const std::string colorEmitter=R"xml(
        <Particle><emitter class="F2DSprite" res="dot" interval_min="-1" life_min="-1"
            color_min="0x20304050" color_max="0xE0D0C0B0" )xml";
    const auto renderColor=[&](bool allChannelsRandom,std::uint32_t seed) {
        std::string pfx=colorEmitter;
        pfx+="color_allrnd=\"";
        pfx+=allChannelsRandom?"True":"False";
        pfx+="\"/></Particle>";

        const auto pixels=drawOverlayParticle(pfx,seed);
        const auto pixel=std::find_if(pixels.begin(),pixels.end(),[](Pixel value){return value!=0;});
        CHECK(pixel!=pixels.end());
        return *pixel;
    };

    const Pixel colorA=renderColor(true,0x1234);
    const Pixel colorARepeat=renderColor(true,0x1234);
    const Pixel colorB=renderColor(true,0x5678);
    const Pixel sharedChannelColor=renderColor(false,0x1234);
    CHECK(colorA==colorARepeat);
    CHECK(colorA!=colorB && colorA!=sharedChannelColor);
    CHECK(((colorA>>24)&255)>=0x20 && ((colorA>>24)&255)<=0xe0);
    CHECK(((colorA>>16)&255)>=0x30 && ((colorA>>16)&255)<=0xd0);
    CHECK(((colorA>>8)&255)>=0x40 && ((colorA>>8)&255)<=0xc0);
    CHECK((colorA&255)>=0x50 && (colorA&255)<=0xb0);

    const std::string positionEmitter=R"xml(
        <Particle><emitter class="F2DSprite" res="dot" interval_min="-1" life_min="-1" )xml";
    const auto fromPosition=drawOverlayParticle(
        positionEmitter+R"xml(pos_type="pos" pos_x="3"/></Particle>)xml");
    const auto fromMinMax=drawOverlayParticle(
        positionEmitter+R"xml(pos_type="box" pos_size_x_min="3" pos_size_x_max="3"/></Particle>)xml");
    const auto fromLegacyRange=drawOverlayParticle(
        positionEmitter+R"xml(pos_type="box" pos_size_x_in="3" pos_size_x_out="3"/></Particle>)xml");
    CHECK(fromPosition==fromMinMax);
    CHECK(fromPosition==fromLegacyRange);

    GeometryMeshChunk triangle;
    triangle.vertices={{-.1f,-.1f,.5f},{0,.1f,.5f},{.1f,-.1f,.5f}};
    triangle.indices={0,1,2};
    const auto toBytes=[](std::string_view text){return Bytes(text.begin(),text.end());};
    const std::string basePfx=R"xml(
        <Particle><emitter class="F3DMesh" render_type="geometry" res="direction"
            interval_min="-1" life_min="-1" speed_min=".0005" speed_max=".0005"/></Particle>)xml";
    const std::string turnedPfx=R"xml(
        <Particle><emitter class="F3DMesh" render_type="geometry" res="direction"
            interval_min="-1" life_min="-1" speed_min=".0005" speed_max=".0005"
            dir_x=".7" dir_y=".5" dir_z=".9"/></Particle>)xml";

    std::map<std::string,Bytes> files;
    files.emplace("fx/direction.3dmsh",GeometryFile::SaveToStream(triangle));
    files.emplace("fx/base.pfx",toBytes(basePfx));
    files.emplace("fx/turned.pfx",toBytes(turnedPfx));
    FResourceManager resources;
    resources.storage.MountMemory(std::move(files));

    auto base=FGraphicParticlePlayer::Load(resources,"fx/base.pfx");
    auto turned=FGraphicParticlePlayer::Load(resources,"fx/turned.pfx");
    base.Tick(1000);
    turned.Tick(1000);

    GraphicCanvas baseCanvas(64,64);
    GraphicCanvas turnedCanvas(64,64);
    baseCanvas.Clear(0);
    turnedCanvas.Clear(0);
    base.Render3D(resources,baseCanvas,Matrix4::cIdentity);
    turned.Render3D(resources,turnedCanvas,Matrix4::cIdentity);
    baseCanvas.Flush();
    turnedCanvas.Flush();

    const std::vector<Pixel> basePixels(baseCanvas.Pixels().begin(),baseCanvas.Pixels().end());
    const std::vector<Pixel> turnedPixels(turnedCanvas.Pixels().begin(),turnedCanvas.Pixels().end());
    CHECK(std::any_of(basePixels.begin(),basePixels.end(),[](Pixel value){return value!=0;}));
    CHECK(std::any_of(turnedPixels.begin(),turnedPixels.end(),[](Pixel value){return value!=0;}));
    CHECK(basePixels!=turnedPixels);
}
void geometryParticles() {
    GeometryMeshChunk triangle;
    triangle.name="triangle";
    triangle.vertices={{-.6f,-.6f,.5f},{0,.6f,.5f},{.6f,-.6f,.5f}};
    triangle.indices={0,1,2};
    auto pfx=std::string(R"xml(<Root><Particle><emitter class="F3DModel" render_type="geometry" res="avatar"
        delay="50" duration="-1" interval_min="-1" life_min="-1" number="1"
        scale_x_min="1" scale_y_min="1" scale_z_min="1" depth_state="read_only">
      <updater>
        <ani><frame t="0" tag="walk" blend_duration="0"/></ani>
        <position time="True"><frame t="0" x="0" y="0" z="0"/><frame t="100" x=".4" y="0" z="0"/></position>
        <scale time="True"><frame t="0" x="1" y="1" z="1"/><frame t="100" x=".5" y=".5" z=".5"/></scale>
        <color><frame t="0" c="0xFF0000"/></color>
        <alpha time="True"><frame t="0" a="255"/><frame t="100" a="128"/></alpha>
        <mesh_visiable><frame t="0" key="panel" enable="True"/></mesh_visiable>
      </updater>
    </emitter></Particle></Root>)xml");
    auto bytes=[](std::string_view s){return Bytes(s.begin(),s.end());};
    FResourceManager resources;
    std::map<std::string,Bytes> files;
    files.emplace("fx/tri.3dmsh",GeometryFile::SaveToStream(triangle));
    files.emplace("fx/rig.3dskl",bytes(R"(<Root><skeleton number="1"><bone id="0" name="root"/></skeleton></Root>)"));
    files.emplace("fx/walk.3dsan",bytes(R"(<sklani name="walk" fps="30" duration="100" mode="repeat"><track name="root"><key time="0" tx="0"/><key time="100" tx="1"/></track></sklani>)"));
    files.emplace("fx/avatar.mdl",bytes(R"(<Root><Model><skeleton res="rig"/><mesh res="tri" key="panel" dummy="root"/></Model></Root>)"));
    std::string stationary=pfx;
    const std::string actionTag="<ani><frame t=\"0\" tag=\"walk\" blend_duration=\"0\"/></ani>";
    const auto actionAt=stationary.find(actionTag);CHECK(actionAt!=std::string::npos);
    stationary.erase(actionAt,actionTag.size());
    files.emplace("fx/static.pfx",bytes(stationary));
    files.emplace("fx/deferred.pfx",bytes(pfx));
    resources.storage.MountMemory(std::move(files));

    auto player=FGraphicParticlePlayer::Load(resources,"fx/deferred.pfx");
    auto stationaryPlayer=FGraphicParticlePlayer::Load(resources,"fx/static.pfx");
    CHECK(player.EmitterCount()==1 && player.GeometryEmitterCount()==1 && player.SpriteEmitterCount()==0);
    CHECK(player.UnsupportedFeatures().empty());
    player.ValidateResources(resources);
    auto actionModel=F3DModel::Load(resources,"fx/avatar.mdl");
    CHECK(actionModel.LoadAction(resources,"fx/avatar.mdl","walk"));
    auto actionPose=actionModel.Sample("walk",50);
    CHECK(!actionPose.empty() && std::abs(actionPose.front().local.GetTranslationVector().x-.5f)<.01f);
    player.Tick(1);stationaryPlayer.Tick(1);CHECK(!player.Count());
    player.Tick(100);stationaryPlayer.Tick(100);CHECK(player.Count()==1);
    GraphicCanvas canvas(64,64);canvas.Clear(0);
    player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    std::vector<Pixel> pixels(canvas.Pixels().begin(),canvas.Pixels().end());
    CHECK(std::any_of(pixels.begin(),pixels.end(),[](Pixel c){return c!=0;}));
    GraphicCanvas stationaryCanvas(64,64);stationaryCanvas.Clear(0);
    stationaryPlayer.Render3D(resources,stationaryCanvas,Matrix4::cIdentity);stationaryCanvas.Flush();
    std::vector<Pixel> stationaryPixels(stationaryCanvas.Pixels().begin(),stationaryCanvas.Pixels().end());
    CHECK(pixels!=stationaryPixels);

    player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    auto draws=canvas.Stats().drawCalls;
    player.ClearRenderCache();canvas.Clear(0);player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    pixels.assign(canvas.Pixels().begin(),canvas.Pixels().end());
    CHECK(std::any_of(pixels.begin(),pixels.end(),[](Pixel c){return c!=0;}) && draws>0);
    Bytes replacement=bytes(R"(<Root><Model><skeleton res="rig"/><mesh res="tri" key="panel" dummy="root" tx="4"/></Model></Root>)");
    resources.storage.MountMemory({{"fx/avatar.mdl",std::move(replacement)}});
    canvas.Clear(0);player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    const std::vector<Pixel> cachedImage(canvas.Pixels().begin(),canvas.Pixels().end());
    CHECK(cachedImage==pixels);
    player.ClearRenderCache();canvas.Clear(0);player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    const std::vector<Pixel> reloadedImage(canvas.Pixels().begin(),canvas.Pixels().end());
    CHECK(reloadedImage!=cachedImage && std::count_if(reloadedImage.begin(),reloadedImage.end(),[](Pixel c){return c!=0;})==0);
    auto direct=FGraphicParticlePlayer::Load(*xml(R"(<Particle><emitter class="F3DMesh" render_type="geometry" res="tri"
        interval_min="-1" life_min="-1"/></Particle>)"));
    CHECK(direct.GeometryEmitterCount()==1 && direct.AnimationEmitterCount()==0);
    direct.ValidateResources(resources,"fx/direct.pfx");
    direct.Tick(1);canvas.Clear(0);direct.Render3D(resources,canvas,Matrix4::cIdentity);
    auto directPixels=canvas.Pixels();
    CHECK(std::count_if(directPixels.begin(),directPixels.end(),[](Pixel c){return c!=0;})>0);

    auto kinds=FGraphicParticlePlayer::Load(*xml(R"(<Particle>
        <emitter class="F2DAnimation" res="walk" ani="walk"/>
        <emitter class="" res="unused"/>
    </Particle>)"));
    CHECK(kinds.GeometryEmitterCount()==0 && kinds.AnimationEmitterCount()==1 && kinds.EmptyEmitterCount()==1);
    CHECK(kinds.UnsupportedFeatures().size()==1);
    rejects([]{FGraphicParticlePlayer::Load(*xml("<Particle><emitter class='F3DParticle' res='x'/></Particle>"));});
    auto missing=FGraphicParticlePlayer::Load(*xml("<Particle><emitter class='F3DMesh' render_type='geometry' res='absent'/></Particle>"));
    rejects([&]{missing.ValidateResources(resources,"fx/missing.pfx");});
    int optional=0;resources.onMissingOptional=[&](std::string_view){++optional;};
    missing.ValidateResources(resources,"fx/missing.pfx");
    CHECK(optional==1);resources.onMissingOptional={};
}
std::array<Pixel,2> drawParticleDepth(FResourceManager& resources,const GeometryMeshChunk& nearer,const GeometryMeshChunk& between,std::string_view depth) {
    std::string pfx="<Particle><emitter class=\"F3DMesh\" render_type=\"geometry\" res=\"paint\" interval_min=\"-1\" life_min=\"-1\" color_min=\"0x8000FF00\" blend_state=\"additive\" depth_state=\"";
    pfx+=depth;pfx+="\"/></Particle>";
    auto player=FGraphicParticlePlayer::Load(*xml(pfx));
    CHECK(player.UnsupportedFeatures().empty());player.Tick(1);
    GraphicCanvas canvas(64,64);canvas.Clear(0xff000000);
    canvas.DrawMesh(nearer,Matrix4::cIdentity,nullptr,0xffff0000);
    player.Render3D(resources,canvas,Matrix4::cIdentity);canvas.Flush();
    auto afterParticle=pixel(canvas,32,32);
    canvas.DrawMesh(between,Matrix4::cIdentity,nullptr,0xff0000ff);canvas.Flush();
    return {afterParticle,pixel(canvas,32,32)};
}
void particleBlendDepth() {
    GeometryMeshChunk paint;
    paint.vertices={{-.8f,-.8f,.8f},{0,.8f,.8f},{.8f,-.8f,.8f}};paint.indices={0,1,2};
    FResourceManager resources;resources.storage.MountMemory({{"fx/paint.3dmsh",GeometryFile::SaveToStream(paint)}});
    GeometryMeshChunk nearer=paint,between=paint;
    for(auto& v:nearer.vertices)v.z=.2f;
    for(auto& v:between.vertices)v.z=.5f;
    auto normal=drawParticleDepth(resources,nearer,between,"normal");
    auto readOnly=drawParticleDepth(resources,nearer,between,"read_only");
    auto alwaysPass=drawParticleDepth(resources,nearer,between,"always_pass");
    auto alwaysPassReadOnly=drawParticleDepth(resources,nearer,between,"always_pass_read_only");
    CHECK(normal[0]==0xffff0000 && normal[1]==0xffff0000);
    CHECK(readOnly[0]==0xffff0000 && readOnly[1]==0xffff0000);
    CHECK(((alwaysPass[0]>>16)&255)==255 && ((alwaysPass[0]>>8)&255)>0 && (alwaysPass[0]&255)==0);
    CHECK(alwaysPass[1]==0xff0000ff);
    CHECK(alwaysPassReadOnly[0]==alwaysPass[0] && alwaysPassReadOnly[1]==alwaysPassReadOnly[0]);
    auto multi=FGraphicParticlePlayer::Load(*xml("<Particle><emitter class='F3DMesh' render_type='geometry' res='paint' interval_min='-1' life_min='-1' color_min='0x80FF0000' blend_state='multi'/></Particle>"));
    CHECK(multi.UnsupportedFeatures().empty());multi.Tick(1);
    GraphicCanvas multiCanvas(64,64);multiCanvas.Clear(0xff804020);
    multi.Render3D(resources,multiCanvas,Matrix4::cIdentity);multiCanvas.Flush();
    const auto meshPixel=pixel(multiCanvas,32,32);
    CHECK(((meshPixel>>16)&255)>=126 && ((meshPixel>>16)&255)<=130);
    CHECK(((meshPixel>>8)&255)>=30 && ((meshPixel>>8)&255)<=34 && (meshPixel&255)>=14 && (meshPixel&255)<=18);
}
void worldSpriteParticles() {
    auto player=FGraphicParticlePlayer::Load(*xml(R"(<Particle>
      <emitter class="F2DSprite" render_type="rect" res="dot" pos_x="-.6" pos_z=".4" interval_min="-1" life_min="-1" scale_x_min=".2" scale_y_min=".2" color_min="0xFFFF0000"/>
      <emitter class="F2DSprite" render_type="sceen_aligned" res="dot" pos_x="-.2" pos_z=".4" interval_min="-1" life_min="-1" scale_x_min=".2" scale_y_min=".2" color_min="0xFFFF0000"/>
      <emitter class="F2DSprite" render_type="viewpoint_oriented" res="dot" pos_x=".2" pos_z=".4" interval_min="-1" life_min="-1" scale_x_min=".2" scale_y_min=".2" color_min="0xFFFF0000"/>
      <emitter class="F2DSprite" render_type="axial" res="dot" pos_x=".6" pos_z=".4" interval_min="-1" life_min="-1" scale_x_min=".2" scale_y_min=".2" color_min="0xFFFF0000"/>
    </Particle>)"));
    CHECK(player.BillboardEmitterCount()==4 && player.UnsupportedFeatures().empty());
    player.Tick(1);CHECK(player.Count()==4);
    FGraphicParticleCamera camera;camera.viewProjection=Matrix4::cIdentity;
    camera.position={0,-2,2};camera.right={1,0,0};camera.up={0,.7071068f,.7071068f};
    GraphicCanvas canvas(64,64);canvas.Clear(0);
    player.Render3D(FResourceManager{},canvas,camera,{{"dot",cell(1,1)}});canvas.Flush();
    auto pixels=canvas.Pixels();
    CHECK(std::count_if(pixels.begin(),pixels.end(),[](Pixel p){return p!=0;})>20);
    for(int x:{13,26,38,51}) CHECK(pixel(canvas,x,32)==0xffff0000);
    rejects([&]{GraphicCanvas empty(64,64);player.Render3D(FResourceManager{},empty,camera,{});});
}
void animationParticle() {
    auto bytes=[](std::string_view s){return Bytes(s.begin(),s.end());};
    Bytes tga(22,0);tga[2]=2;tga[12]=tga[14]=1;tga[16]=32;tga[17]=8;
    std::fill(tga.begin()+18,tga.end(),0xff);
    std::map<std::string,Bytes> files;
    files.emplace("fx/pixel.tga",std::move(tga));
    files.emplace("fx/cells.ssce",bytes(R"(<SpriteStudioCellMap><imagePath>pixel.tga</imagePath><pixelSize>1 1</pixelSize><cells><cell><name>dot</name><pos>0 0</pos><size>1 1</size><pivot>0 0</pivot></cell></cells></SpriteStudioCellMap>)"));
    files.emplace("fx/anim.ssae",bytes(R"(<SpriteStudioAnimePack><settings><fps>30</fps><frameCount>2</frameCount></settings><Model><partList><value><name>part</name><parentIndex>-1</parentIndex></value></partList></Model><cellmapNames><value>cells</value></cellmapNames><animeList><anime><name>idle</name><partAnimes><partAnime><partName>part</partName><attributes><attribute tag="CELL"><key time="0"><value><name>dot</name></value></key></attribute><attribute tag="SIZX"><key time="0"><value>8</value></key></attribute><attribute tag="SIZY"><key time="0"><value>8</value></key></attribute></attributes></partAnime></partAnimes></anime></animeList></SpriteStudioAnimePack>)"));
    files.emplace("fx/anim.pfx",bytes("<Particle><emitter class=\"F2DAnimation\" render_type=\"overlay\" res=\"anim\" ani=\"idle\" delay=\"20\" interval_min=\"-1\" life_min=\"-1\"/></Particle>"));
    FResourceManager resources;resources.storage.MountMemory(std::move(files));
    auto player=FGraphicParticlePlayer::Load(resources,"fx/anim.pfx");
    CHECK(player.UnsupportedFeatures().empty());player.ValidateResources(resources);
    player.Tick(19);CHECK(player.Count()==0);player.Tick(1);CHECK(player.Count()==1);
    GraphicCanvas canvas(32,32);canvas.Clear(0);player.RenderOverlay(canvas,{16,16},{});
    auto animationPixels=canvas.Pixels();
    CHECK(std::count_if(animationPixels.begin(),animationPixels.end(),[](Pixel p){return p!=0;})>0);
}
void legacy() {
    auto ui=FGUIApplication::Load(*xml("<Application><HBox><Button name='go'/><Slider name='level'/></HBox></Application>"));
    CHECK(ui.WidgetCount()==2 && ui.HitTest(105,10)==&ui.Get("level"));
    auto fx=FGraphicParticlePlayer::Load(*xml("<Root><PFX><Emitter type='Point' FPS='50'/></PFX></Root>"));
    fx.Tick(20);CHECK(fx.Count()==1);
    GraphicCanvas canvas(16,16);canvas.Clear(0);fx.RenderOverlay(canvas,{8,8},{});
    auto pixels=canvas.Pixels();CHECK(std::count_if(pixels.begin(),pixels.end(),[](Pixel c){return c!=0;})>0);
}
void checkDirectory(fs::path root) {
    if(fs::is_directory(root/"ui")) root/="ui";
    size_t files=0,widgets=0,interactive=0;
    for(auto& f:fs::recursive_directory_iterator(root)) {
        if(f.path().extension()!=".ui" || f.is_symlink() || !f.is_regular_file()) continue;
        auto ui=FGUIApplication::Load(*ParseXML(ReadFileBytes(f.path())));
        ++files; widgets+=ui.WidgetCount(); ui.Layout(1280,720);
        for(auto& w:ui.Widgets()) {
            CHECK(&ui.Get(w.name)==&w);
            if(ui.HitTest(w.x+w.width*.5f,w.y+w.height*.5f)==&w) ++interactive;
        }
    }
    CHECK(files>0);
    std::cout<<files<<" UI files, "<<widgets<<" widgets, "<<interactive<<" center hits\n";
}
}
int main(int argc,char** argv) try {
    gui();components();particles();particleEmitterFields();geometryParticles();particleBlendDepth();worldSpriteParticles();animationParticle();legacy();
    if(argc>1) checkDirectory(argv[1]);
    std::cout<<"GUI and particle tests passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';return 1;
}
