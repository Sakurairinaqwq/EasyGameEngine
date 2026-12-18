#include <EasyGameEngine.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <iostream>
#include <set>
#include <stdexcept>
#include <charconv>
#include "BundleSprites.h"

namespace fs=std::filesystem;
using namespace EGE;
using namespace EGEFramework;
using namespace EGEGameKit;
namespace {
std::string utf8(const fs::path& path) {
    auto s=path.generic_u8string();return {s.begin(),s.end()};
}
std::string extension(std::string_view path) {
    auto dot=path.rfind('.');
    if(dot==path.npos) return "(none)";
    std::string ext(path.substr(dot));
    for(auto& c:ext) c=char(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}
struct Totals {
    size_t bytes=0,vertices=0,triangles=0,sprites=0,webp=0,tracks=0,keys=0,bones=0,widgets=0,emitters=0,uiRefs=0;
    size_t modelActions=0,attachments=0,external=0,grids=0,slices=0,textureTasks=0,spriteEmitters=0;
    size_t activeEffects=0,noSpriteEffects=0,animatedSamples=0,hidden=0,geometryEmitters=0;
    size_t animationEmitters=0,emptyEmitters=0,unsupportedParticleFeatures=0;
    size_t pages=0,events=0,waits=0,triggers=0;
};
enum class Result { Loaded, Partial, Empty, XmlOnly, Skipped, Failed };
using Count=std::array<size_t,6>;
std::string firstAction(const XMLFile& doc) {
    auto* list=doc.RootElement()->FirstChildElement("animeList");
    auto* action=list?list->FirstChildElement("anime"):nullptr;
    if(action) {
        if(auto* name=action->Attribute("name")) return name;
        if(auto* e=action->FirstChildElement("name");e && e->GetText()) return e->GetText();
    }
    throw std::runtime_error("no action name");
}
Result validate(const FResourceManager& r,const std::string& path,const std::string& ext,Totals& t,const bundle::SpriteIndex& index,std::set<std::string>& issues) {
    auto data=r.storage.Read(path);
    t.bytes+=data->size();
    if(ext==".3dmsh") {
        for(auto& m:r.Mesh(path)) {
            if(m.indices.empty() || m.indices.size()%3) throw std::runtime_error("invalid triangle list");
            t.vertices+=m.vertices.size();t.triangles+=m.indices.size()/3;
        }
    } else if(ext==".png" || ext==".webp" || ext==".tga" || ext==".jpg" || ext==".ktx" || ext==".pkm") {
        auto img=r.Texture(path);
        if(data->size()>=12 && std::equal(data->begin()+8,data->begin()+12,"WEBP")) ++t.webp;
    } else if(ext==".ogg" || ext==".wav" || ext==".flac") {
        auto pcm=Sound::Decode(*data);
        if(!std::all_of(pcm.stereo.begin(),pcm.stereo.end(),[](float v){return std::isfinite(v);})) throw std::runtime_error("invalid PCM");
    } else if(ext==".ttf" || ext==".otf" || ext==".ttc") {
        GraphicFont face(data);
    } else if(ext==".spr") t.sprites+=F2DSprite::LoadAtlas(r,path).size();
    else if(ext==".ssce") F2DSprite::LoadCellMaps(r,path);
    else if(ext==".ssae") {
        auto doc=r.XML(path);auto ani=F2DAnimation::Load(*doc);ani.PlayAction(firstAction(*doc));
        if(doc->RootElement()->FirstChildElement("cellmapNames")) {
            auto cells=F2DSprite::LoadCellMaps(r,path);
            for(auto* a=doc->RootElement()->FirstChildElement("animeList")->FirstChildElement("anime");a;a=a->NextSiblingElement("anime")) {
                auto* parts=a->FirstChildElement("partAnimes");
                for(auto* part=parts->FirstChildElement("partAnime");part;part=part->NextSiblingElement("partAnime")) {
                    auto* attrs=part->FirstChildElement("attributes");
                    for(auto* ch=attrs?attrs->FirstChildElement("attribute"):nullptr;ch;ch=ch->NextSiblingElement("attribute")) {
                        if(!ch->Attribute("tag","CELL")) continue;
                        for(auto* k=ch->FirstChildElement("key");k;k=k->NextSiblingElement("key")) {
                            auto* v=k->FirstChildElement("value");auto* name=v?v->FirstChildElement("name"):nullptr;
                            if(name && name->GetText() && !cells.contains(name->GetText())) throw std::runtime_error("unresolved sprite cell");
                        }
                    }
                }
            }
            GraphicCanvas test(384,384);ani.Tick(100);ani.RenderOverlay(test,cells,bundle::frameAnimation(*doc,test));
            test.Flush();
        }
    } else if(ext==".3dskl") {
        auto rig=F3DSkeleton::Load(*r.XML(path));
        t.bones+=rig.World(0).size();
    } else if(ext==".3dsan") {
        auto channels=F3DSkeleton::LoadAnimation(*r.XML(path));
        if(channels.empty()) return Result::Empty;
        t.tracks+=channels.size();for(auto& [name,keys]:channels) t.keys+=keys.size();
    } else if(ext==".mtl") F3DMaterial::Load(r,path);
    else if(ext==".mdl") {
        auto doc=r.XML(path);auto* e=doc->RootElement();
        if(std::string_view(e->Name())=="Root" || std::string_view(e->Name())=="root") e=e->FirstChildElement();
        if(e && (std::string_view(e->Name())=="Model" || std::string_view(e->Name())=="model") && !e->FirstChildElement("mesh")) return Result::Empty;
        auto model=F3DModel::Load(r,path);
        for(auto& m:model.meshes) {
            if(m.hidden) ++t.hidden;
            if(m.boneIndex>=0) ++t.attachments;
            else if(!m.attachment.empty()) {
                ++t.external;
                r.onMissingOptional("no local skeleton for attachment: "+m.attachment);
            }
        }
        for(auto& [tag,clip]:model.actions) {
            ++t.modelActions;
            for(float at:{0.f,.5f,1.f}) {
                auto posed=model.Sample(tag,clip.duration*at);
                for(auto& m:posed) for(auto& v:m.geometry.vertices) {
                    auto p=Vector3(v.x,v.y,v.z)*m.local;
                    if(!std::isfinite(p.x+p.y+p.z)) throw std::runtime_error("invalid pose: "+tag);
                }
                ++t.animatedSamples;
            }
        }
    } else if(ext==".scene") F3DScene::Load(r,path);
    else if(ext==".gk_actor" || ext==".actor") {
        auto actor=FGKActorRes::Load(r,path);
        if(!actor.model.empty()) {
            try {r.Resolve(path,actor.model,".mdl");}
            catch(const MissingResource& e){r.onMissingOptional(e.what());}
        }
    } else if(ext==".action") {
        auto doc=r.XML(path);
        auto* root=doc->RootElement();
        if(!root->FirstChildElement() && (std::string_view(root->Name())=="Root" || std::string_view(root->Name())=="root")) return Result::Empty;
        FGKActorRes::Load(*doc);
    } else if(ext==".dlg") {
        auto dialog=FDialog::Load(r,path);
        if(!dialog.UI().empty()) {
            try {r.Resolve(path,dialog.UI(),".ui");}
            catch(const MissingResource& e) {r.onMissingOptional(e.what());}
        }
        dialog.Play();dialog.Tick(16);
        t.pages+=dialog.Pages().size();
        for(const auto& page:dialog.Pages()) {
            t.events+=page.events.size();
            for(const auto& event:page.events) if(event.type=="waitui") ++t.waits;
        }
    } else if(ext==".sdg") {
        auto script=FDialogScript::Load(r,path);
        if(script.Triggers().empty()) return Result::Empty;
        t.triggers+=script.Triggers().size();
        for(auto result:{FDialogScript::Outcome::Win,FDialogScript::Outcome::Lose})
            script.Evaluate(10000,500,result,.75);
    } else if(ext==".package") {
        if(!BinaryXMLFile::IsBinaryXML(*data) && std::find(data->begin(),data->end(),0)!=data->end()) return Result::Skipped;
        auto tasks=r.LoadPackageFileInBackground(path).get();
        for(auto& task:tasks) if(task.type==14) ++t.uiRefs;
    } else if(ext==".pfx") {
        auto p=FGraphicParticlePlayer::Load(r,path);p.Tick(16);t.emitters+=p.EmitterCount();
        if(!p.EmitterCount()) return Result::Empty;
        t.spriteEmitters+=p.SpriteEmitterCount();
        t.geometryEmitters+=p.GeometryEmitterCount();
        t.animationEmitters+=p.AnimationEmitterCount();t.emptyEmitters+=p.EmptyEmitterCount();
        p.ValidateResources(r,path);
        auto unsupported=p.UnsupportedFeatures();t.unsupportedParticleFeatures+=unsupported.size();
        std::set<std::string> spriteNames;
        for(const auto& name:p.SpriteNames()) {index.available(r,name);spriteNames.insert(name);}
        const auto spriteCells=index.loadAvailable(r,spriteNames);
        GraphicCanvas test(640,360);test.Clear(0);
        p.RenderOverlay(test,{320,180},spriteCells);
        if(p.GeometryEmitterCount() || p.BillboardEmitterCount()) {
            const Vector3 eye{0,-20,10},target{0,0,0},worldUp{0,0,1};
            const auto forward=(target-eye).Normalize();
            FGraphicParticleCamera camera;
            camera.position=eye;camera.right=Vector3::Cross(forward,worldUp).Normalize();
            camera.up=Vector3::Cross(camera.right,forward).Normalize();
            camera.viewProjection=Matrix4::CreateLookAtRH(eye,target,worldUp)*
                Matrix4::CreatePerspectiveFovRH(.7f,640.f/360.f,.1f,1000.f);
            p.Render3D(r,test,camera,spriteCells);
        }
        test.Flush();
        if(!p.SpriteEmitterCount()) ++t.noSpriteEffects;
        if(p.Count()) ++t.activeEffects;
        if(!unsupported.empty()) {
            std::string detail="unsupported particle features="+std::to_string(unsupported.size());
            for(size_t i=0;i<std::min<size_t>(3,unsupported.size());++i) detail+="; "+unsupported[i];
            issues.emplace(std::move(detail));return Result::Partial;
        }
    } else if(ext==".ui") {
        auto app=FGUIApplication::Load(*r.XML(path));app.Layout(1280,720);t.widgets+=app.WidgetCount();
        for(auto& widget:app.Widgets()) for(auto& layer:widget.layers) {
            using Kind=FGUIApplication::Layer::Kind;
            if(layer.resource.empty() || layer.kind==Kind::Text) continue;
            try {
                if(layer.kind==Kind::Grid) r.Resolve(path,layer.resource,".xml");
                else if(layer.kind==Kind::Particle) {
                    auto particlePath=r.Resolve(path,layer.resource,".pfx");
                    auto player=FGraphicParticlePlayer::Load(r,particlePath);
                    player.ValidateResources(r,particlePath);
                    for(const auto& feature:player.UnsupportedFeatures()) issues.emplace("particle "+feature);
                    if(player.GeometryEmitterCount() || player.BillboardEmitterCount())
                        issues.emplace("GUI particle 3D emitters require a host camera/render pass");
                    for(const auto& name:player.SpriteNames()) index.available(r,name);
                } else index.available(r,layer.resource);
            } catch(const MissingResource& e) {r.onMissingOptional(e.what());}
        }
    } else if(ext==".cam") {
        auto camera=F3DCameraAnimation::Load(*r.XML(path));
        for(auto& key:camera.keys) if(key.binding.empty()) camera.Sample(key.time).ViewProjection(16.f/9);
    }
    else if(ext==".lgt") FLight::Load(*r.XML(path));
    else if(ext==".cube") FTextureCube::Load(r,path);
    else if(ext==".san") {
        auto clip=F2DSkeletonAni::Load(*r.XML(path));
        for(auto& [name,keys]:clip.tracks) clip.Sample(name,clip.duration/2);
    } else if(ext==".man") {
        auto clip=F2DMeshAni::Load(*r.XML(path));clip.Sample(clip.duration/2);
        for(auto& [time,name]:clip.frames) index.available(r,name);
    } else if(ext==".skl") F2DSkeleton::Load(*r.XML(path));
    else if(ext==".msh") {
        auto mesh=F2DMesh::Load(*r.XML(path));
        for(auto& s:mesh.skins) index.available(r,s.sprite);
    } else if(ext==".spx") {
        auto model=F2DModel::Load(r,path);
        for(auto& part:model.Sample("",0)) index.available(r,part.sprite);
        for(auto& [name,clip]:model.boneActions) model.Sample(name,clip.duration/2);
        for(auto& [name,clip]:model.meshActions) model.Sample(name,clip.duration/2);
    } else if(ext==".lua") return Result::Skipped;
    else {
        // XML syntax only. Do not interpret proprietary containers, credentials or scripts.
        auto it=std::find_if(data->begin(),data->end(),[](auto b){return b>32 && b<128;});
        if(!BinaryXMLFile::IsBinaryXML(*data) && (it==data->end() || *it!='<' || std::find(data->begin(),data->end(),0)!=data->end())) return Result::Skipped;
        auto doc=r.XML(path);
        auto* root=doc->RootElement();
        if(ext==".xml" && (root->FirstChildElement("TaskGroup") || std::string_view(root->Name())=="TaskGroup")) {
            auto tasks=r.LoadPackageFileInBackground(path).get();
            for(auto& task:tasks) if(task.type==4) ++t.textureTasks;
        } else if(ext==".xml" && (path.starts_with("grid/") || path.find("/grid/")!=path.npos) && root->FirstChildElement("Properties")) {
            auto grid=FGUIGrid::Load(*doc);
            ++t.grids;t.slices+=grid.cells.size();
            for(auto& cell:grid.cells) index.available(r,cell);
        } else if(ext==".xml" && (root->FirstChildElement("PFX") || root->FirstChildElement("Particle") || root->FirstChildElement("particle") ||
                                   std::string_view(root->Name())=="PFX" || std::string_view(root->Name())=="Particle" || std::string_view(root->Name())=="particle")) {
            auto p=FGraphicParticlePlayer::Load(r,path);p.Tick(16);t.emitters+=p.EmitterCount();
            t.spriteEmitters+=p.SpriteEmitterCount();t.geometryEmitters+=p.GeometryEmitterCount();
            t.animationEmitters+=p.AnimationEmitterCount();t.emptyEmitters+=p.EmptyEmitterCount();
            p.ValidateResources(r,path);
            auto unsupported=p.UnsupportedFeatures();t.unsupportedParticleFeatures+=unsupported.size();
            std::set<std::string> spriteNames;
            for(const auto& name:p.SpriteNames()) {index.available(r,name);spriteNames.insert(name);}
            const auto spriteCells=index.loadAvailable(r,spriteNames);
            GraphicCanvas test(640,360);test.Clear(0);
            p.RenderOverlay(test,{320,180},spriteCells);
            if(p.GeometryEmitterCount() || p.BillboardEmitterCount()) {
                const Vector3 eye{0,-20,10},target{0,0,0},worldUp{0,0,1};
                const auto forward=(target-eye).Normalize();
                FGraphicParticleCamera camera;
                camera.position=eye;camera.right=Vector3::Cross(forward,worldUp).Normalize();
                camera.up=Vector3::Cross(camera.right,forward).Normalize();
                camera.viewProjection=Matrix4::CreateLookAtRH(eye,target,worldUp)*
                    Matrix4::CreatePerspectiveFovRH(.7f,640.f/360.f,.1f,1000.f);
                p.Render3D(r,test,camera,spriteCells);
            }
            test.Flush();
            if(!p.SpriteEmitterCount()) ++t.noSpriteEffects;
            if(p.Count()) ++t.activeEffects;
            if(!unsupported.empty()) {
                std::string detail="unsupported particle features="+std::to_string(unsupported.size());
                for(size_t i=0;i<std::min<size_t>(3,unsupported.size());++i) detail+="; "+unsupported[i];
                issues.emplace(std::move(detail));return Result::Partial;
            }
        } else return Result::XmlOnly;
    }
    return Result::Loaded;
}
int check(FResourceManager& r,const std::vector<std::string>& files) {
    std::map<std::string,Count> rows;Totals t;Count total{};
    std::set<std::string> issues;
    bundle::SpriteIndex index;
    for(auto& path:files) if(extension(path)==".spr") {
        try {index.add(r,path);} catch(const std::exception&) { /* reported during per-file validation */ }
    }
    r.onMissingOptional=[&](std::string_view missing){issues.emplace(missing);};
    for(auto& path:files) {
        auto ext=extension(path);issues.clear();Result status=Result::Failed;
        try {
            status=validate(r,path,ext,t,index,issues);
            if(status==Result::Loaded && !issues.empty()) status=Result::Partial;
        } catch(const std::exception& e) {issues.insert(e.what());}
        for(auto& issue:issues) std::cerr<<(status==Result::Partial?"partial":"failed")<<'\t'<<path<<'\t'<<issue<<'\n';
        ++rows[ext][size_t(status)];++total[size_t(status)];
    }
    r.onMissingOptional={};
    std::cout<<"extension\tloaded\tpartial\tempty\txml_only\tskipped\tfailed\ttotal\n";
    auto output=[](std::string_view name,const Count& row){
        size_t sum=0;std::cout<<name;
        for(auto n:row){std::cout<<'\t'<<n;sum+=n;} std::cout<<'\t'<<sum<<'\n';
    };
    for(auto& [ext,row]:rows) output(ext,row);
    output("TOTAL",total);
    std::cerr<<"bytes="<<t.bytes<<" vertices="<<t.vertices<<" triangles="<<t.triangles<<" sprites="<<t.sprites
             <<" webp="<<t.webp<<" bones="<<t.bones<<" tracks="<<t.tracks<<" keys="<<t.keys
             <<" widgets="<<t.widgets<<" emitters="<<t.emitters<<" ui_refs="<<t.uiRefs<<'\n';
    std::cerr<<"model_actions="<<t.modelActions<<" pose_samples="<<t.animatedSamples<<" attachments="<<t.attachments
             <<" external="<<t.external<<" hidden="<<t.hidden<<" grids="<<t.grids<<" slices="<<t.slices
             <<" texture_tasks="<<t.textureTasks<<" sprite_emitters="<<t.spriteEmitters
             <<" animation_emitters="<<t.animationEmitters<<" empty_emitters="<<t.emptyEmitters
             <<" active_at_16ms="<<t.activeEffects<<" nonempty_without_sprites="<<t.noSpriteEffects
             <<" geometry_emitters="<<t.geometryEmitters<<" unsupported_particle_features="<<t.unsupportedParticleFeatures<<'\n';
    std::cerr<<"dialog_pages="<<t.pages<<" events="<<t.events<<" waitui="<<t.waits<<" chat_triggers="<<t.triggers<<'\n';
    return total[size_t(Result::Failed)]?1:0;
}
void drawScene(GraphicCanvas& canvas,F3DScene& scene) {
    std::erase_if(scene.meshes,[](const auto& m){return m.hidden;});
    Vector3 lo=Vector3::cMax,hi=Vector3::cMin;
    size_t vertices=0,triangles=0;
    for(auto& m:scene.meshes) {
        for(auto& v:m.geometry.vertices) {
            auto world=Vector3(v.x,v.y,v.z)*m.local;
            lo=Vector3::Min(lo,world);hi=Vector3::Max(hi,world);
        }
        vertices+=m.geometry.vertices.size();triangles+=m.geometry.indices.size()/3;
    }
    const auto center=(lo+hi)*.5f;
    const float radius=(hi-lo).Magnitude()*.5f;
    if(!vertices || !triangles || !(radius>0) || !std::isfinite(radius)) throw std::runtime_error("no renderable bounds");
    // Original models use Z up. Frame the actual projected bounds rather than world axes.
    Vector3 dir=Vector3(1.35f,1.1f,.52f).Normalize();
    auto basis=Matrix4::CreateLookAtRH(center+dir*radius,center,{0,0,1});
    float distance=0;
    constexpr float vertical=.65f;
    const auto slope=std::tan(vertical*.5f);
    for(auto& m:scene.meshes) for(auto& v:m.geometry.vertices) {
        auto p=Vector3(v.x,v.y,v.z)*m.local*basis;
        auto extent=std::max(std::abs(p.x)*canvas.Height()/canvas.Width(),std::abs(p.y));
        distance=std::max(distance,radius+p.z+extent*1.18f/slope);
    }
    auto view=Matrix4::CreateLookAtRH(center+dir*distance,center,{0,0,1});
    auto proj=Matrix4::CreatePerspectiveFovRH(vertical,float(canvas.Width())/canvas.Height(),radius*.001f,distance+2*radius);
    scene.Render(canvas,view*proj);
    std::cout<<scene.meshes.size()<<" mesh instances, "<<vertices<<" vertices, "<<triangles<<" triangles\n";
}
void preview(FResourceManager& res,const std::string& path,const fs::path& output,std::string action,unsigned ms) {
    GraphicCanvas canvas(1280,720);
    constexpr Pixel background=0xff18232f;
    canvas.Clear(background);
    auto ext=extension(path);
    if(!action.empty() && ext!=".mdl" && ext!=".ssae" && ext!=".spx" && ext!=".scene") throw std::invalid_argument("animation expects .mdl, .ssae, .spx or .scene");
    bundle::SpriteIndex index;
    if(ext==".ui" || ext==".pfx" || ext==".ssae" || ext==".spx")
        for(auto& file:res.storage.ListFiles()) if(extension(file)==".spr") index.add(res,file);
    if(ext==".ssae") {
        auto doc=res.XML(path);auto animation=F2DAnimation::Load(*doc);
        animation.PlayAction(action.empty()?firstAction(*doc):action);animation.Tick(ms);
        std::map<std::string,F2DSprite> cells;
        if(doc->RootElement()->FirstChildElement("cellmapNames")) cells=F2DSprite::LoadCellMaps(res,path);
        else {
            std::set<std::string> names;
            for(auto& n:animation.GetNodes()) if(!n.cell.empty()) names.insert(n.cell);
            cells=index.load(res,names);
        }
        animation.RenderOverlay(canvas,cells,bundle::frameAnimation(*doc,canvas,action));
    } else if(ext==".spx") {
        auto model=F2DModel::Load(res,path);
        std::set<std::string> names;
        for(auto& part:model.Sample(action,ms)) names.insert(part.sprite);
        model.RenderOverlay(canvas,index.load(res,names),Matrix3({640,360},{3,3},0),action,ms);
    } else if(ext==".ui") {
        bundle::drawInterface(res,path,index,canvas);
    } else if(ext==".pfx") {
        auto p=FGraphicParticlePlayer::Load(res,path);p.Tick(ms?ms:250);
        const auto spriteNames=p.SpriteNames();
        const std::set<std::string> names(spriteNames.begin(),spriteNames.end());
        const auto spriteCells=index.load(res,names);
        p.RenderOverlay(canvas,{640,360},spriteCells);
        if(p.GeometryEmitterCount() || p.BillboardEmitterCount()) {
            const Vector3 eye{0,-20,10},target{0,0,0},worldUp{0,0,1};
            const auto forward=(target-eye).Normalize();
            FGraphicParticleCamera camera;
            camera.position=eye;camera.right=Vector3::Cross(forward,worldUp).Normalize();
            camera.up=Vector3::Cross(camera.right,forward).Normalize();
            camera.viewProjection=Matrix4::CreateLookAtRH(eye,target,worldUp)*
                Matrix4::CreatePerspectiveFovRH(.7f,float(canvas.Width())/canvas.Height(),.1f,1000.f);
            p.Render3D(res,canvas,camera,spriteCells);
        }
    } else if(ext==".spr") {
        auto sprite=F2DSprite::Load(res,path);
        float scale=std::min(1120.f/sprite.size.x,640.f/sprite.size.y);
        sprite.RenderOverlay(canvas,Matrix3({640,360},{scale,scale},0));
    } else {
        F3DScene scene;
        if(ext==".scene") scene=F3DScene::Load(res,path);
        else if(ext==".mdl") {
            auto model=F3DModel::Load(res,path);
            if(!action.empty() && !model.actions.contains(action)) throw std::runtime_error("unknown model action: "+action);
            scene.meshes=action.empty()?std::move(model.meshes):model.Sample(action,float(ms));
        }
        else if(ext==".3dmsh") {
            for(auto& chunk:res.Mesh(path)) {
                F3DMesh mesh;
                if(!chunk.texture.empty()) mesh.texture=res.Texture(res.Resolve(path,chunk.texture));
                mesh.geometry=std::move(chunk);scene.meshes.push_back(std::move(mesh));
            }
        } else throw std::invalid_argument("preview expects .mdl, .3dmsh, .scene, .ui, .pfx, .spr, .spx or .ssae");
        if(ext==".scene" && !action.empty()) {
            auto track=F3DCameraAnimation::Load(*res.XML(res.Resolve(path,action,".cam")));
            scene.Render(canvas,track.Sample(ms).ViewProjection(float(canvas.Width())/canvas.Height()));
            std::cout<<"camera="<<track.name<<" ms="<<ms<<'\n';
        } else drawScene(canvas,scene);
    }
    const auto pixels=canvas.Pixels();
    auto changed=std::count_if(pixels.begin(),pixels.end(),[&](Pixel p){return p!=background;});
    if(!changed) throw std::runtime_error("empty preview");
    canvas.SavePNG(output);
    const auto stats=canvas.Stats();
    std::cout<<path<<": "<<changed<<" painted pixels | "<<canvas.DeviceName()<<" draws="<<stats.drawCalls
             <<" uploads="<<stats.uploads<<" readbacks="<<stats.readbacks<<'\n';
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    if(argc<3 || argc>7) throw std::invalid_argument("ege_bundle list BUNDLE [suffix] | check BUNDLE | preview BUNDLE RESOURCE OUT.png [ACTION_OR_CAMERA MS]");
    auto command=utf8(argv[1]);
    FResourceManager res;res.storage.MountBundle(argv[2]);
    auto files=res.storage.ListFiles();
    if(files.empty()) throw std::runtime_error("empty bundle");
    if(command=="list" && argc<=4) {
        std::string filter=argc==4?utf8(argv[3]):"";
        for(auto& file:files) if(filter.empty() || file.ends_with(filter)) std::cout<<file<<'\n';
        return 0;
    }
    if(command=="check" && argc==3) return check(res,files);
    if(command=="preview" && (argc==5 || argc==7)) {
        if(fs::exists(argv[4])) throw std::runtime_error("output exists; choose a new PNG path");
        if(extension(utf8(argv[4]))!=".png") throw std::runtime_error("expected PNG output");
        res.onMissingOptional=[](auto msg){std::cerr<<"partial: "<<msg<<'\n';};
        std::string action;unsigned ms=0;
        if(argc==7) {
            action=utf8(argv[5]);auto time=utf8(argv[6]);auto end=time.data()+time.size();
            auto parsed=std::from_chars(time.data(),end,ms);
            if(action.empty() || parsed.ec!=std::errc{} || parsed.ptr!=end) throw std::invalid_argument("expected action and unsigned milliseconds");
        }
        preview(res,res.Resolve("",utf8(argv[3])),argv[4],action,ms);return 0;
    }
    throw std::invalid_argument("invalid command or argument count");
} catch(const std::exception& e) {std::cerr<<"ege_bundle: "<<e.what()<<'\n';return 2;}
