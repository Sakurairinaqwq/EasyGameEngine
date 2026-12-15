#include <EasyGameEngine.h>
#include <iostream>
#include <cmath>
#include <stdexcept>

using namespace EGE;
using namespace EGEFramework;
using namespace EGEGameKit;
namespace {
#define EXPECT(expr) do {if(!(expr)) throw std::runtime_error("line "+std::to_string(__LINE__)+": " #expr);} while(false)
template<class F> void rejects(F action) {
    try { action(); } catch(const std::exception&) { return; }
    throw std::runtime_error("expected rejection");
}
Bytes xml(std::string_view text) {return {text.begin(),text.end()};}
void formats(const std::filesystem::path& fixture) {
    // Synthetic 2x2 RGBA (22,44,66,88), encoded losslessly as VP8L.
    Bytes webp{82,73,70,70,30,0,0,0,87,69,66,80,86,80,56,76,17,0,0,0,47,1,64,0,16,7,80,150,90,84,168,88,129,136,232,127,0,0};
    auto texture=GraphicTexture2D::Decode(webp);
    EXPECT(texture.width==2 && texture.height==2 && texture.pixels.at(3)==0x58162c42u);
    auto audio=ReadFileBytes(fixture);
    auto frames=Sound::Decode(audio).stereo.size()/2;
    EXPECT(frames>=958 && frames<=962);
    // All-ones is the only exception to stb_vorbis' upper bound.
    EXPECT(audio.at(64)==255); audio[64]=254;
    rejects([&]{Sound::Decode(audio);});
    FResourceManager res;
    res.storage.MountMemory({
        {"pics/icons.png",webp},
        {"def/shapes.spr",xml("<Root><F2DSprite name='one' texture='ICONS.png'/><F2DSprite name='two' texture='icons.png' sizex='1'/></Root>")},
        {"images/box.ssce",xml("<SpriteStudioCellMap><imagePath>pics/icons.png</imagePath><pixelSize>2 2</pixelSize><cells><cell><name>box</name><size>1 1</size><pos>1 0</pos></cell></cells></SpriteStudioCellMap>")},
        {"anim/main.ssae",xml("<SpriteStudioAnimePack><cellmapNames><value>images/box.ssce</value></cellmapNames></SpriteStudioAnimePack>")},
        {"ui/menu.ui",xml("<Application/>")},
        {"g/a.package",xml("<Root><ui name='menu'/></Root>")},
        {"alpha/file.xml",xml("<a/>")},{"beta/file.xml",xml("<b/>")}
    });
    EXPECT(res.storage.ListFiles().size()==8);
    EXPECT(res.Resolve("alpha/base","file",".xml")=="alpha/file.xml");
    rejects([&]{res.Resolve("base","file.xml");});
    rejects([&]{res.Resolve("base","../pics/icons.png");});
    rejects([&]{res.Resolve("base","wrong/icons.png");});
    res.storage.MountMemory({{"models/seat .3dmsh",{42}}});
    EXPECT(res.Resolve("models/a.mdl","seat ",".3dmsh")=="models/seat .3dmsh");
    for(auto bad:{"../seat ","..","bad /seat ","",".","dir/","/seat "})
        rejects([&]{res.Resolve("",bad,".3dmsh");});
    rejects([&]{res.Resolve("","seat ");});
    auto atlas=F2DSprite::LoadAtlas(res,"def/shapes.spr");
    EXPECT(atlas.size()==2 && atlas.at("one").texture==atlas.at("two").texture);
    auto cells=F2DSprite::LoadCellMaps(res,"anim/main.ssae");
    EXPECT(cells.at("box").uv.l==.5f && cells.at("box").uv.b==.5f);
    auto tasks=res.LoadPackageFileInBackground("g/a.package").get();
    EXPECT(tasks.size()==1 && tasks.front().path=="ui/menu.ui" && tasks.front().type==14);
    res.storage.MountMemory({{"textures.xml",xml("<Root><TaskGroup><Task type='Texture2D' res='icons.png'/></TaskGroup></Root>")}});
    auto group=res.LoadPackageFileInBackground("textures.xml").get();
    EXPECT(group.size()==1 && group[0].type==4 && group[0].path=="pics/icons.png");
    res.storage.MountMemory({{"pics/icons.png",webp},{"new/file.ui",xml("<Application/>")}});
    EXPECT(res.Resolve("","file.ui")=="new/file.ui");
    EXPECT(res.Texture("pics/icons.png")!=atlas.at("one").texture);
    webp.resize(22); rejects([&]{GraphicTexture2D::Decode(webp);});
}
void import() {
    FResourceManager r;
    GeometryMeshChunk mesh; mesh.name="example";
    mesh.vertices={{-1,-1,0},{0,1,0},{1,-1,0}};mesh.indices={0,1,2};
    r.storage.MountMemory({
        {"meshes/box.3dmsh",GeometryFile::SaveToStream(mesh)},
        {"bones/car.3dskl",xml("<root><skeleton name='car' number='1'><bone name='wheel' id='1' tx='5' rw='1'/></skeleton></root>")},
        {"materials/body.mtl",xml("<Root><Material><TexRes tex0_color='0xff0088cc'/><Shader enabled_functions='17'/><RenderStates depth_type='read_only'/></Material></Root>")},
        {"bones/move.3dsan",xml("<sklani duration='100' mode='repeat'><track name='wheel'><key time='0' tx='5'/><key time='100' tx='9'/></track></sklani>")},
        {"model/car.mdl",xml("<Root><Model name='car'><skeleton res='car'/><mesh res='box' key='front' dummy='wheel' material='body'><position yz='2'/></mesh><ani res='move' tag='loop'/><sklani res='move' tag='once' loop='False'/></Model></Root>")},
        {"model/hide.mdl",xml("<model><mesh res='box' hide='True'/></model>")},
        {"model/dup.mdl",xml("<model><skeleton res='car'/><ani res='move' tag='a'/><sklani res='move' tag='a'/><mesh res='box'/></model>")},
        {"model/bad.mdl",xml("<root><model><mesh res='box' material='gone'/></model></root>")},
        {"scene/demo.scene",xml("<root><scene><models><model name='car' obj_name='unit'/></models></scene></root>")},
        {"actor/car.gk_actor",xml("<Root><Actor name='car' model='car'><ActionList> first.action;\n second.action; </ActionList></Actor></Root>")},
        {"actions/first.action",xml("<Root><Action name='go'><PlaySound name='tone' res='beep' tag='start'/></Action></Root>")},
        {"actions/second.action",xml("<Root><Action name='go'><PlayParticle name='trail' bone='wheel' res='dust' duration='-1'/></Action></Root>")}
    });
    auto model=F3DModel::Load(r,"model/car.mdl");
    EXPECT(model.meshes.size()==1 && model.meshes[0].objectName=="front");
    EXPECT(model.meshes[0].local.m[3][0]==5 && model.meshes[0].local.m[3][2]==2);
    EXPECT(model.meshes[0].material.shaderFunctions==17 && model.meshes[0].material.depth=="read_only");
    EXPECT(model.actions.size()==2 && model.actions.at("loop").loop && !model.actions.at("once").loop);
    EXPECT(model.Sample("once",150)[0].local.m[3][0]==9);
    auto pose=model.Sample("loop",150);
    EXPECT(pose[0].local.m[3][0]==7 && pose[0].local.m[3][2]==2 && model.meshes[0].local.m[3][0]==5);
    rejects([&]{model.Sample("loop",-1);});
    rejects([&]{model.Sample("missing",1);});
    rejects([&]{F3DModel::Load(r,"model/dup.mdl");});
    F3DScene hidden{F3DModel::Load(r,"model/hide.mdl").meshes};
    GraphicCanvas output(16,16);hidden.Render(output,Matrix4::cIdentity);
    EXPECT(output.Pixels()[136]==0xff000000);hidden.meshes[0].hidden=false;
    hidden.Render(output,Matrix4::cIdentity);EXPECT(output.Pixels()[136]==0xffffffff);
    auto weighted=mesh;weighted.vertexType|=GeometryMeshChunk::Skin;
    for(auto& v:weighted.vertices) {v.bones[0]=1;v.weights[0]=1;}
    model.meshes[0].geometry=weighted;model.meshes[0].boneIndex=-1;
    EXPECT(model.Sample("loop",50)[0].geometry.vertices[0].x==6);
    EXPECT(model.Sample("loop",50)[0].geometry.vertices[0].x==6 && model.meshes[0].geometry.vertices[0].x==-1);
    auto scene=F3DScene::Load(r,"scene/demo.scene");
    EXPECT(scene.meshes.at(0).objectName=="unit" && scene.meshes[0].tint==0xff0088cc);
    rejects([&]{F3DModel::Load(r,"model/bad.mdl");});
    unsigned warnings=0; r.onMissingOptional=[&](auto){++warnings;};
    EXPECT(F3DModel::Load(r,"model/bad.mdl").meshes.size()==1 && warnings==1);
    auto actor=FGKActorRes::Load(r,"actor/car.gk_actor");
    auto& action=actor.actions.at("go");
    EXPECT(actor.actionFiles.size()==2 && action.at(0).kind=="PlaySound" && action.at(1).bone=="wheel");
    FGKObjectActionProcessor player; player.PlayAction(actor,"go");player.Tick(500);
    EXPECT(!player.HasFinished()); player.ClearAction(); EXPECT(player.HasFinished());
}
void grids() {
    std::map<std::string,F2DSprite> sprites;
    for(auto keys:{std::string("abc"),std::string("123456789")}) {
        std::string text="<Root><Properties>";
        for(char key:keys) {
            std::string name(1,key);
            text+="<Property key='"+name+"' value='F2DSprite|"+name+"'/>";
            auto& cell=sprites[name];cell.size={1,1};
            cell.texture=std::make_shared<GraphicTexture2D>(GraphicTexture2D{1,1,{0xff000000u+key}});
        }
        auto grid=FGUIGrid::Load(*ParseXML(xml(text+"</Properties></Root>")));
        GraphicCanvas canvas(8,6);grid.Render(canvas,sprites,Matrix3::CreateTranslation(4,3),{8,6});
        EXPECT(canvas.Pixels()[0]==0xff000000u+keys.front());
        EXPECT(canvas.Pixels()[27]==0xff000000u+keys[keys.size()/2]);
        EXPECT(canvas.Pixels()[47]==0xff000000u+keys.back());
    }
    rejects([]{FGUIGrid::Load(*ParseXML(xml("<Properties><Property key='a' value='x'/></Properties>")));});
    auto ani=F2DAnimation::Load(*ParseXML(xml("<root><animeList><anime name='test' frameCount='1'><partAnimes><partAnime partName='body'><attributes><attribute tag='CELL'><key time='0'><value><name>a</name></value></key></attribute><attribute tag='PVTY'><key time='0' value='0.5'/></attribute></attributes></partAnime></partAnimes></anime></animeList></root>")));
    ani.PlayAction("test");sprites["a"].size={2,2};GraphicCanvas canvas(8,6);
    ani.RenderOverlay(canvas,sprites,Matrix3::CreateTranslation(4,3));
    EXPECT(canvas.Pixels()[4*8+4]==0xff000000u+'a' && canvas.Pixels()[2*8+4]==0xff000000u);
}
void tracks() {
    auto camera=F3DCameraAnimation::Load(*ParseXML(xml("<root><track name='a' duration='100'><key time='0' x='1' y='2' z='3' range='4' r='0' aoa='0' l='0' fov='60'/><key time='100' getpos='special'/></track></root>")));
    EXPECT(camera.Sample(0).target.y==2); rejects([&]{camera.Sample(50);});
    EXPECT(camera.Sample(50,[](auto){return F3DCameraAnimation::View{};}).range==2);
    auto view=camera.Sample(0);
    auto center=view.target*view.ViewProjection(1.5f);
    EXPECT(std::abs(center.x)<1e-5f && std::abs(center.y)<1e-5f && center.z>0 && center.z<1);
    rejects([&]{view.ViewProjection(0);});
    auto bones=F2DSkeletonAni::Load(*ParseXML(xml("<sklani duration='100'><track name='p'><key time='0' offsetx='0' offsety='2' scalex='1' scaley='1' rotation='0'/><key time='100' offsetx='2' offsety='0' scalex='2' scaley='2' rotation='0'/></track></sklani>")));
    EXPECT(bones.Sample("p",50).offset.x==1 && bones.Sample("p",50).scale.x==1.5f);
    auto ani=F2DMeshAni::Load(*ParseXML(xml("<mshani duration='100' mode='repeat'><track name='p'><key time='0' class='F2DSprite' res='a'/><key time='50' class='F2DSprite' res='b'/></track></mshani>")));
    EXPECT(ani.Sample(66)=="b" && ani.Sample(120)=="a");
    FResourceManager res;
    res.storage.MountMemory({
        {"test.skl",xml("<skeleton><bone name='parent' tx='2'><bone name='tip'/></bone></skeleton>")},
        {"test.msh",xml("<mesh><skin name='icon' res='a' type='F2DSprite' bone='tip'/></mesh>")},
        {"test.san",xml("<sklani duration='100'><track name='tip'><key time='0' offsetx='1' offsety='2' scalex='1' scaley='1' rotation='0'/></track></sklani>")},
        {"test.man",xml("<mshani duration='100'><track name='icon'><key time='0' class='F2DSprite' res='a'/><key time='50' class='F2DSprite' res='b'/></track></mshani>")},
        {"test.spx",xml("<Root><F2DModel><skeleton res='test'/><mesh res='test'/><sklani res='test' tag='go'/><mshani res='test' tag='go'/></F2DModel></Root>")},
        {"bad.spx",xml("<F2DModel><mesh res='test'/></F2DModel>")}
    });
    auto model=F2DModel::Load(res,"test.spx");
    EXPECT(model.Sample("go",20).front().sprite=="a");
    auto part=model.Sample("go",70).front();
    EXPECT(part.sprite=="b" && Vector2(0,0)*part.world==Vector2(3,2));
    std::map<std::string,F2DSprite> atlas;atlas["b"].size={2,2};
    atlas["b"].texture=std::make_shared<GraphicTexture2D>(GraphicTexture2D{1,1,{0xff123456}});
    GraphicCanvas output(8,8);model.RenderOverlay(output,atlas,Matrix3::cIdentity,"go",70);
    EXPECT(output.Pixels()[2*8+3]==0xff123456);
    rejects([&]{model.Sample("missing",0);});
    rejects([&]{F2DModel::Load(res,"bad.spx");});
}
}
int main(int argc,char** argv) try {
    if(argc!=2) throw std::runtime_error("missing synthetic fixture");
    formats(argv[1]); import(); grids(); tracks();
    std::cout<<"Bundle format and reference tests passed\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
