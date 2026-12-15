#include <EGE/Framework.h>
#include <algorithm>
#include <iostream>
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
}
void legacy() {
    auto ui=FGUIApplication::Load(*xml("<Application><HBox><Button name='go'/><Slider name='level'/></HBox></Application>"));
    CHECK(ui.WidgetCount()==2 && ui.HitTest(105,10)==&ui.Get("level"));
    auto fx=FGraphicParticlePlayer::Load(*xml("<Root><PFX><Emitter type='Point' FPS='50'/></PFX></Root>"));
    fx.Tick(20);CHECK(fx.Count()==1);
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
    gui();components();particles();legacy();
    if(argc>1) checkDirectory(argv[1]);
    std::cout<<"GUI and particle tests passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';return 1;
}
