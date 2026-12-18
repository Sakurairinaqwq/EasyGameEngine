#include <EasyGameEngine.h>
static_assert(TINYXML2_MAJOR_VERSION==11 && TINYXML2_MINOR_VERSION==0 && TINYXML2_PATCH_VERSION==0);
#include <miniz.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace EGE;
using namespace EGEFramework;
using namespace EGEGameKit;
namespace {
int checks=0;
#define CHECK(x) do { ++checks; if(!(x)) throw std::runtime_error(std::string("line ")+std::to_string(__LINE__)+": " #x); } while(false)
template<typename Fn> void rejects(Fn fn) {
    bool failed=false;
    try {fn();} catch(const std::exception&) {failed=true;}
    CHECK(failed);
}
bool close(float a,float b) {return std::abs(a-b)<.0001f;}
struct Probe final:IModule {
    std::string& log;
    char label;
    bool ok=true;
    Probe(std::string& log,char label) : log(log),label(label) {}
    bool PowerOn() override {log+=label;return ok;}
    void PowerOff() noexcept override {log+=char(label+32);}
    void HandleMessage(Messages::MessageBase&) override {log+=label;}
    void HandleEvent(Events::EventBase&) override {log+=label;}
    bool ResetResources() override {log+='!';return ok;}
    void Tick(std::int32_t ms,std::uint32_t real) override { CHECK(ms==100 && real==450);log+=label; }
};
void core() {
    std::string log;
    std::vector<unsigned> seen;
    ModuleManager mm;
    auto a=std::make_shared<Probe>(log,'A'),b=std::make_shared<Probe>(log,'B');
    mm.RegisterModule(b,50); mm.RegisterModule(a,5);
    mm.RegisterObserver([&](auto& m){log+='O'; seen.push_back(m.id);if(m.id==7) mm.AddDelayMessage({8});});
    mm.RegisterAppDelegate([&](auto&){log+='D';});
    b->ok=false; CHECK(!mm.PowerOn() && log=="ABa");
    log.clear(); b->ok=true; CHECK(mm.PowerOn() && log=="AB");
    rejects([&]{mm.UnregisterModule(a.get());});
    log.clear(); mm.AddDelayMessage({7});mm.Advance(450);CHECK(log=="ABODABODAB");
    log.clear(); Events::EventBase e{Events::Type::KeyDown,2};mm.ProcessEvent(e);CHECK(log=="AB");
    log.clear();a->ok=false;CHECK(!mm.ResetResources());CHECK(log=="ABOD!!ABOD");
    mm.UnloadResources();CHECK((seen==std::vector<unsigned>{7,8,39,40,41,42}));
    std::thread sender([&]{for(int i=0;i<100;++i)mm.AddDelayMessage({9});}); sender.join();
    CHECK(mm.ProcessDelayMessages(10)==10 && mm.ProcessDelayMessages()==90);
    log.clear();mm.PowerOff();CHECK(log=="ab");CHECK(mm.UnregisterModule(a.get()));
    InputModule input;input.HandleEvent(e);CHECK(input.Down(2) && input.Pressed(2));
    input.BeginFrame();input.HandleEvent(e); CHECK(!input.Pressed(2));
    e.type=Events::Type::FocusLost;input.HandleEvent(e);CHECK(!input.Down(2) && input.Released(2));
}
void packets() {
    ProtoBufProcessor p;
    auto data=p.WriteBuffer(0x1234,Bytes{5,6,7});
    CHECK((data==Bytes{0,0,0,3,0,0,18,52,5,6,7}));
    CHECK(p.Feed(ByteView(data).first(5)).empty());
    Bytes more(data.begin()+5,data.end());auto second=p.WriteBuffer(3,{});
    more.insert(more.end(),second.begin(),second.end());
    auto frames=p.Feed(more);CHECK(frames.size()==2 && frames[0].id==0x1234 && frames[0].data[2]==7 && frames[1].data.empty());
    ProtoBufProcessor le(ProtoBufProcessor::Endian::Little);
    CHECK((le.WriteBuffer(1,{})==Bytes{0,0,0,0,1,0,0,0}));
    rejects([&]{p.Feed(Bytes{255,255,255,255,0,0,0,0});});CHECK(p.Feed(data).size()==1);
    rejects([]{NetworkHTTPConnection::Get(L"file:///local");});
}
void resources(FResourceManager& res) {
    auto manifest=ManifestFile::LoadFromStream(*res.storage.Read("Manifest.xml"));
    CHECK(manifest.md5.size()==10);
#ifdef _WIN32
    CHECK(res.storage.Verify(manifest).empty());
    CHECK(ManifestFile::Digest(Bytes{'a','b','c'})=="900150983cd24fb0d6963f7d28e17f72");
#endif
    CHECK(res.GetResTypeName("TEST.3DMSH")=="3DMesh" && res.GetResTypeName("unknown.dat").empty());
    CHECK(res.storage.ReadAsync("control.ui").get()==res.storage.Read("./control.ui"));
    CHECK(res.LoadGroup({"spark.spr","control.ui"}).get().size()==2);
    rejects([&]{res.storage.Read("../outside");}); rejects([&]{res.storage.Read("C:/file");});
    rejects([&]{res.storage.MountZip(Bytes{1,2,3});});
    StorageModule patches;
    patches.MountMemory({{"test",{1,2}}}); auto old=patches.Read("test");
    patches.MountMemory({{"test",{3}}}); CHECK(old->size()==2 && patches.Read("test")->at(0)==3);
    mz_zip_archive z{};
    CHECK(mz_zip_writer_init_heap(&z,0,0));
    CHECK(mz_zip_writer_add_mem(&z,"dir/test.txt","abc",3,6));
    void* raw=nullptr;size_t len=0;
    CHECK(mz_zip_writer_finalize_heap_archive(&z,&raw,&len));mz_zip_writer_end(&z);
    auto* ptr=static_cast<std::uint8_t*>(raw);Bytes zip(ptr,ptr+len);mz_free(raw);
    patches.MountZip(std::move(zip));CHECK((*patches.Read("dir\\test.txt")==Bytes{'a','b','c'}));
    // py7zr LZMA2: data.bin contains 200 repetitions of 01 02 03 04 05.
    Bytes packed={55,122,188,175,39,28,0,4,58,7,238,59,105,0,0,0,0,0,0,0,20,0,0,0,0,0,0,0,49,126,17,236,
        224,3,231,0,16,93,0,0,128,157,97,211,36,12,61,3,142,32,53,45,249,181,0,0,224,0,74,0,73,93,0,0,129,51,
        7,174,15,207,128,174,12,15,235,234,156,191,12,221,123,45,42,100,2,64,225,35,210,103,118,77,49,181,181,
        192,156,186,90,224,101,83,152,59,76,238,37,67,128,208,134,105,201,46,35,246,189,55,248,174,209,100,
        82,95,24,169,228,197,141,125,224,185,45,0,0,0,0,23,6,24,1,9,81,0,7,11,1,0,1,33,33,1,24,12,75,0,0};
    patches.Mount7z(packed);
    auto decoded=patches.Read("data.bin");CHECK(decoded->size()==1000);
    for(size_t i=0;i<decoded->size();++i) if(decoded->at(i)!=i%5+1) throw std::runtime_error("7z content mismatch");
    // Assemble a ZIP containing a synthetic 7z entirely in memory. Only nested assets are visible.
    auto wrap=[&](int bundles) {
        mz_zip_archive outer{};
        CHECK(mz_zip_writer_init_heap(&outer,0,0));
        CHECK(mz_zip_writer_add_mem(&outer,"other.txt","x",1,0));
        for(int i=0;i<bundles;++i) {
            auto name="assets/group"+std::to_string(i)+"/assets.7z";
            CHECK(mz_zip_writer_add_mem(&outer,name.c_str(),packed.data(),packed.size(),6));
        }
        void* buffer=nullptr;size_t size=0;
        CHECK(mz_zip_writer_finalize_heap_archive(&outer,&buffer,&size));mz_zip_writer_end(&outer);
        auto* start=static_cast<std::uint8_t*>(buffer);Bytes result(start,start+size);mz_free(buffer);
        return result;
    };
    StorageModule direct,container;
    direct.MountBundleBytes(packed);container.MountBundleBytes(wrap(1));
    CHECK(container.ListFiles()==std::vector<std::string>{"data.bin"});
    CHECK(*container.Read("data.bin")==*direct.Read("data.bin"));
    rejects([&]{container.MountBundleBytes(wrap(0));});
    rejects([&]{container.MountBundleBytes(wrap(2));});
    CHECK(*container.Read("data.bin")==*decoded);
    packed.pop_back();rejects([&]{patches.Mount7z(packed);});
    auto doc=JSONFile::Parse(R"({"name":"sky","n":3.5})");
    CHECK(doc.Number("n")==3.5 && JSONFile::Parse(doc.Dump()).String("name")=="sky");
    rejects([]{JSONFile::Parse("{broken");});rejects([&]{doc.Number("name");});
    auto xml=BinaryXMLFile::Encode(res.Text("spark.spr"));
    res.storage.MountMemory({{"packed.spr",xml}});
    auto s=F2DSprite::Load(res,"packed.spr","spark");CHECK(s.size.x==48 && s.texture->width==48);
    CHECK(s.TestPoint({4,0},Matrix3::CreateTranslation(4,0)));CHECK(!s.TestPoint({99,0},Matrix3::cIdentity));
    auto meshes=res.Mesh("crystal.3dmsh");CHECK(meshes.size()==1 && meshes[0].vertices.size()==144);
    auto binary=GeometryFile::SaveToStream(meshes.front());
    CHECK(GeometryFile::LoadFromStream(binary).front().indices==meshes.front().indices);
    res.storage.MountMemory({{"packed.3dmsh",BinaryXMLFile::Encode(res.Text("crystal.3dmsh"))}});
    CHECK(res.Mesh("packed.3dmsh").front().indices==meshes.front().indices);
    CHECK(res.GetResTypeByExtensionName(".3dmsh")==24 && res.GetResTypeID("Sprite")==15);
    CHECK(res.GetResTypeName(33)=="2DAnimation" && res.GetResTypeID("FGKActor")==38);
    CHECK(res.GetResTypeByExtensionName("ui")==14 && res.GetResTypeByExtensionName("unknown")==0);
    res.storage.MountMemory({
        {"queue.package",BinaryXMLFile::Encode("<Group><Task type='3DModel' res='a.mdl' flags='5'/><Task res='spark.spr'/></Group>")},
        {"a.mdl",BinaryXMLFile::Encode("<F3DModel><mesh res='crystal.3dmsh' material='a.mtl'/><skeleton res='a.3dskl'/></F3DModel>")},
        {"a.mtl",BinaryXMLFile::Encode("<F3DMaterial><TexRes tex0='spark.tga' tex0_color='0xff00ffff'/><UVAnim speed_x='2'/></F3DMaterial>")},
        {"a.scene",BinaryXMLFile::Encode("<F3DScene><models><model name='a.mdl' obj_name='c' tx='10'/></models></F3DScene>")},
        {"a.3dskl",BinaryXMLFile::Encode("<F3DSkeleton number='2'><bone name='p' id='0'><bone name='q' id='1' ty='1'/></bone></F3DSkeleton>")},
        {"a.3dsan",BinaryXMLFile::Encode("<F3DSkeletonAni><track name='p'><key time='0'/><key time='2' tx='4'/></track></F3DSkeletonAni>")}
    });
    auto tasks=res.LoadPackageFileInBackground("queue.package").get();
    CHECK(tasks.size()==2 && tasks[0].flags==5 && tasks[0].type==29 && tasks[1].type==15);
    auto model=F3DModel::Load(res,"a.mdl");auto scene=F3DScene::Load(res,"a.scene");
    CHECK(scene.meshes.at(0).texture->width==48 && scene.meshes[0].objectName=="c");
    CHECK(scene.meshes[0].material.uvSpeed.x==2 && scene.meshes[0].tint==0xff00ffff && close(scene.meshes[0].local.m[3][0],10));
    auto skeleton=F3DSkeleton::Load(*res.XML(model.skeleton),res.XML("a.3dsan").get());
    CHECK(skeleton.bones[1].parent==0 && close(skeleton.Sample(1)[1].m[3][0],2));
}
void render(FResourceManager& res) {
    // ETC1 individual mode, column split, modifier +2; then differential mode.
    Bytes pkm={'P','K','M',' ','1','0',0,0,0,4,0,4,0,4,0,4,0xf0,0x0f,0,0,0,0,0,0};
    auto block=GraphicTexture2D::Decode(pkm);
    CHECK(block.pixels[0]==0xffff0202 && block.pixels[3]==0xff02ff02);
    pkm[16]=0x81;pkm[17]=0x80;pkm[18]=0x80;pkm[19]=3;
    block=GraphicTexture2D::Decode(pkm);
    CHECK(block.pixels[0]==0xff868686 && block.pixels[12]==0xff8e8686);
    pkm.pop_back(); rejects([&]{GraphicTexture2D::Decode(pkm);});
    Bytes ktx={0xab,'K','T','X',' ','1','1',0xbb,13,10,26,10,1,2,3,4};
    for(unsigned val:{0x1401,1,0x1908,0x8058,0x1908,1,1,0,0,1,1,0,4,0x78563412})
        for(int i=0;i<4;++i) ktx.push_back(std::uint8_t(val>>(8*i)));
    CHECK(GraphicTexture2D::Decode(ktx).pixels[0]==0x78123456);
    ktx[60]=0xfc; rejects([&]{GraphicTexture2D::Decode(ktx);});
    GraphicCanvas canvas(64,64);canvas.Clear(0xff0000ff);
    canvas.FillRect(-2,-2,3,3,0x80ff0000); CHECK(canvas.Pixels()[0]==0xff80007f && canvas.Pixels()[1]==0xff0000ff);
    GraphicTexture2D tex{2,1,{0xff123456,0xff654321}};
    canvas.DrawSprite(tex,Matrix3::CreateTranslation(32,32),{10,10});
    CHECK(canvas.Pixels()[32*64+30]==0xff123456 && canvas.Pixels()[32*64+34]==0xff654321);
    GeometryMeshChunk m; m.vertices={{-2,-1,.2f},{0,1,.2f},{1,-1,.2f}};m.indices={0,1,2};
    canvas.DrawMesh(m,Matrix4::cIdentity,nullptr,0xff00ff00);
    for(auto& v:m.vertices) v.z=.4f;
    canvas.DrawMesh(m,Matrix4::cIdentity,nullptr,0xffff0000);
    CHECK(canvas.Pixels()[32*64+32]==0xff00ff00);
    canvas.Clear(0);for(auto& v:m.vertices)v.z=-1;canvas.DrawMesh(m,Matrix4::cIdentity);
    CHECK(std::all_of(canvas.Pixels().begin(),canvas.Pixels().end(),[](Pixel p){return !p;}));
    auto scene=F3DScene::Load(res,"preview.scene");
    scene.Render(canvas,Matrix4::CreateLookAtRH({0,1,5},{0,0,0},{0,1,0})*Matrix4::CreatePerspectiveFovRH(1,1,.1f,100));
    CHECK(canvas.Pixels()[32*64+32]!=0);
    canvas.SavePNG("runtime-test.png");auto img=GraphicTexture2D::Decode(ReadFileBytes("runtime-test.png"));
    CHECK(std::equal(img.pixels.begin(),img.pixels.end(),canvas.Pixels().begin(),canvas.Pixels().end()));
}
void animation(FResourceManager& res) {
    auto ani=F2DAnimation::Load(*res.XML("orbit.ssae"));ani.PlayAction("orbit");
    auto& node=ani.GetNodes().at(1);
    CHECK(node.cell=="spark" && close(node.world.m[2][0],179));
    ani.Tick(1000); CHECK(close(node.world.m[2][1],-179));
    ani.PauseAction();ani.Tick(1000); CHECK(close(node.world.m[2][1],-179));
    ani.ResumeAction();ani.Tick(3000);CHECK(close(node.world.m[2][0],179));
    ani.PlayAction("orbit",false);ani.Tick(4000);CHECK(!ani.IsPlayingAction());
    rejects([&]{ani.PlayAction("bad");});
    F3DSkeleton skeleton; skeleton.bones.resize(2); skeleton.bones[1].parent=0;
    skeleton.bones[0].keys={{0,{}},{2,{{4,0,0}}}};
    GeometryMeshChunk m;m.vertices={{1,1,2}};m.vertices[0].bones[0]=1;m.vertices[0].weights[0]=1;
    auto skinned=skeleton.Skin(m,1);CHECK(close(skinned.vertices[0].x,3) && close(skinned.vertices[0].y,1));
    skeleton.bones[0].parent=1;rejects([&]{skeleton.Sample(1);});
    auto p=FGraphicParticlePlayer::Load(*res.XML("glow.xml"));p.Tick(50);CHECK(p.Count()>0);p.Tick(4000);CHECK(p.Count()<=150);
    auto actor=FGKActorRes::Load(*res.XML("preview.actor"));FGKObjectActionProcessor obj;
    unsigned calls=0;obj.onStart=[&](auto&){++calls;};obj.PlayAction(actor,"arrive");obj.Tick(375);
    CHECK(close(obj.position.y,-.32f) && calls==2 && !obj.HasFinished());obj.Tick(700);
    CHECK(close(obj.position.y,-.64f) && calls==3 && obj.HasFinished());
}
void services(FResourceManager& res) {
    Engine engine;
    bool posted=false;
    engine.modules.RegisterObserver([&](auto& m){posted=m.id==1100 && m.text=="arrive";});
    CHECK(engine.modules.PowerOn());
    engine.script.Load(res.Text("preview.lua"));engine.script.Call("restart");CHECK(!posted);engine.modules.Advance(16);CHECK(posted);
    engine.script.Load("function lua55_integer_semantics() return _VERSION == 'Lua 5.5' and math.type(7) == 'integer' and 7 // 2 end");
    CHECK(engine.script.Call("lua55_integer_semantics")==3);
    engine.script.Load(R"(
        function utf8_coroutine()
            local co = coroutine.create(function() return utf8.len('引擎') end)
            local ok, length = coroutine.resume(co)
            assert(ok and io == nil and os == nil and load == nil and dofile == nil)
            return length
        end
    )");
    CHECK(engine.script.Call("utf8_coroutine")==2);
    rejects([&]{engine.script.Call(std::string("heading\0ignored",15));});
    rejects([&]{engine.script.Load("\x1bLua");});
    res.storage.MountMemory({{"invalid.xml",Bytes{'<','a','/','>','<','b','/','>'}}});
    rejects([&]{res.XML("invalid.xml");});
    rejects([&]{engine.script.Load("bad(");});rejects([&]{engine.script.Call("missing");});
    CHECK(engine.script.Call("heading",std::array{0.0})==0);
    auto& ui=engine.framework->gui; ui=FGUIApplication::Load(*res.XML("control.ui"));int count=0;
    ui.onChange=[&](auto&){++count;};
    auto event=[&](Events::Type type,float x){Events::EventBase e{type,0,x,490};engine.modules.ProcessEvent(e);return e.handled;};
    using enum Events::Type;
    CHECK(event(PointerDown,50));CHECK(event(PointerUp,50));CHECK(count==1);
    event(PointerDown,50);event(PointerUp,150);CHECK(count==1);
    event(PointerDown,400);event(PointerMove,850);event(PointerUp,850);CHECK(ui.Get("speed").value==1);
    auto sound=std::make_shared<Sound>(Sound::Decode(*res.storage.Read("arrival.wav")));CHECK(sound->stereo.size()>=47900);
    auto id=engine.audio->Play(sound,.5f,true,-1);std::array<float,1024> buf{};engine.audio->Mix(buf);
    CHECK(*std::max_element(buf.begin(),buf.end())>.01f && buf[501]==0);
    engine.audio->Pause(id,true);engine.audio->Mix(buf);CHECK(std::all_of(buf.begin(),buf.end(),[](float x){return x==0;}));
    engine.audio->Stop(id);
    auto& physics=*engine.physics;PhysxRigidBody floor;floor.shape=PhysxRigidBody::Shape::Box;floor.center={0,-.5f,0};floor.halfSize={5,.5f,5};floor.inverseMass=0;
    physics.AddBody(floor);PhysxRigidBody ball;ball.center={0,.4f,0};ball.velocity={0,-1,0};auto ballID=physics.AddBody(ball);
    physics.Step(.01f);CHECK(physics.Contacts().size()==1 && close(physics.GetBody(ballID).center.y,.5f) && physics.GetBody(ballID).velocity.y>0);
    CHECK(physics.RemoveBody(ballID));engine.modules.UnloadResources();rejects([&]{ui.Get("speed");});
}
}
int main(int argc,char** argv) try {
    if(argc!=2) throw std::invalid_argument("asset directory required");
    FResourceManager res;res.storage.MountDirectory(argv[1]);
    core();packets();resources(res);render(res);animation(res);services(res);
    std::cout<<checks<<" runtime checks passed\n";return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
