#pragma once
#include <EasyGameEngine.h>
#include <algorithm>
#include <iostream>
#include <set>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace bundle {
using namespace EGE;
using namespace EGEFramework;
// Index atlas headers once. Decoding all images for a single UI preview would retain
// hundreds of MiB, so the selected cells are bound on demand.
struct SpriteIndex {
    std::map<std::string,std::string> paths;
    void add(const FResourceManager& r,const std::string& path) {
        auto doc=r.XML(path);
        auto* e=doc->RootElement();
        if(std::string_view(e->Name())!="F2DSprite") e=e->FirstChildElement("F2DSprite");
        for(;e;e=e->NextSiblingElement("F2DSprite")) {
            const char* name=e->Attribute("name");
            if(name && *name && !paths.emplace(name,path).second) paths.at(name).clear();
        }
    }
    bool available(const FResourceManager& r,const std::string& name) const {
        auto it=paths.find(name);
        if(it!=paths.end()) {
            if(it->second.empty()) throw std::runtime_error("ambiguous sprite: "+name);
            return true;
        }
        if(!r.onMissingOptional) throw MissingResource(name);
        r.onMissingOptional("missing sprite: "+name);
        return false;
    }
    std::map<std::string,F2DSprite> load(const FResourceManager& r,const std::set<std::string>& names) const {
        std::map<std::string,F2DSprite> cells;
        for(auto& name:names) {
            if(available(r,name)) {cells.emplace(name,F2DSprite::Load(r,paths.at(name),name));continue;}
            // Preview fallback only. A full image does not establish the original trim or pivot.
            try {
                auto path=r.Resolve("",name,".png");
                auto& sprite=cells[name];sprite.name=name;sprite.textureName=path;
                sprite.texture=r.Texture(path);
                sprite.size=sprite.originalSize={float(sprite.texture->width),float(sprite.texture->height)};
                std::cerr<<"preview using full texture: "<<path<<'\n';
            } catch(const MissingResource&) {continue;}
        }
        return cells;
    }
    std::map<std::string,F2DSprite> loadAvailable(const FResourceManager& r,const std::set<std::string>& names) const {
        std::map<std::string,F2DSprite> cells;
        for(const auto& name:names) {
            auto it=paths.find(name);
            if(it==paths.end()) continue; // Missing references were reported by available().
            if(it->second.empty()) throw std::runtime_error("ambiguous sprite: "+name);
            try { cells.emplace(name,F2DSprite::Load(r,it->second,name)); }
            catch(const MissingResource& missing) {
                if(r.onMissingOptional) r.onMissingOptional(missing.what()); else throw;
            }
        }
        return cells;
    }
};
inline Matrix3 frameAnimation(const XMLFile& doc,const GraphicCanvas& canvas,std::string_view selected={}) {
    auto* root=doc.RootElement();
    auto* list=root->FirstChildElement("animeList");
    auto* action=list?list->FirstChildElement("anime"):nullptr;
    while(action && !selected.empty()) {
        auto* e=action->FirstChildElement("name");
        auto* name=action->Attribute("name");
        if(!name && e) name=e->GetText();
        if(name && selected==name) break;
        action=action->NextSiblingElement("anime");
    }
    auto* settings=action?action->FirstChildElement("settings"):nullptr;
    auto pair=[&](const char* name,Vector2 fallback) {
        auto* e=settings?settings->FirstChildElement(name):nullptr;
        if(!e && root->FirstChildElement("settings")) e=root->FirstChildElement("settings")->FirstChildElement(name);
        if(!e || !e->GetText()) return fallback;
        Vector2 v;std::istringstream input(e->GetText());
        if(!(input>>v.x>>v.y) || !std::isfinite(v.x+v.y)) throw std::runtime_error("invalid animation canvas");
        return v;
    };
    auto size=pair("canvasSize",{640,360}),pivot=pair("pivot",{0,0});
    if(size.x<=0 || size.y<=0) throw std::runtime_error("empty animation canvas");
    auto scale=.94f*std::min(canvas.Width()/size.x,canvas.Height()/size.y);
    auto origin=Vector2(canvas.Width()*.5f,canvas.Height()*.5f)+Vector2(pivot.x,-pivot.y)*size*scale;
    return Matrix3(origin,{scale,scale},0);
}
inline void drawInterface(const FResourceManager& r,const std::string& path,const SpriteIndex& index,GraphicCanvas& canvas) {
    auto ui=FGUIApplication::Load(*r.XML(path));ui.Layout(canvas.Width(),canvas.Height());
    std::map<std::string,FGUIGrid> grids;
    std::map<std::string,FGraphicParticlePlayer> players;
    std::set<std::string> wanted;
    for(auto& w:ui.Widgets()) for(auto& layer:w.layers) {
        using Kind=FGUIApplication::Layer::Kind;
        auto& name=layer.resource;
        if(name.empty() || layer.kind==Kind::Text) continue;
        try {
            if(layer.kind==Kind::Grid) {
                if(grids.contains(name)) continue;
                auto grid=FGUIGrid::Load(*r.XML(r.Resolve(path,name,".xml")));
                wanted.insert(grid.cells.begin(),grid.cells.end());
                grids.emplace(name,std::move(grid));
            } else if(layer.kind==Kind::Particle) {
                if(players.contains(name)) continue;
                auto p=FGraphicParticlePlayer::Load(*r.XML(r.Resolve(path,name,".pfx")));
                for(auto& sprite:p.SpriteNames()) wanted.insert(sprite);
                p.Tick(250);players.emplace(name,std::move(p));
            } else wanted.insert(name);
        } catch(const MissingResource& e) {
            if(!r.onMissingOptional) throw;
            r.onMissingOptional(e.what());
        }
    }
    auto cells=index.load(r,wanted);
    std::erase_if(grids,[&](const auto& item){
        return std::any_of(item.second.cells.begin(),item.second.cells.end(),[&](auto& name){return !cells.contains(name);});
    });
    std::optional<GraphicFont> font;
#ifdef _WIN32
    wchar_t directory[MAX_PATH]{};
    UINT length=GetWindowsDirectoryW(directory,MAX_PATH);
    if(length>0 && length<MAX_PATH) for(auto* name:{L"msyh.ttc",L"simhei.ttf",L"segoeui.ttf"}) {
        auto file=std::filesystem::path(directory)/L"Fonts"/name;
        if(std::filesystem::is_regular_file(file)) {font.emplace(std::make_shared<Bytes>(ReadFileBytes(file)));break;}
    }
#endif
    ui.Render(canvas,font?&*font:nullptr,cells,&players,&grids);
    std::cout<<"sprites="<<cells.size()<<'/'<<wanted.size()<<" grids="<<grids.size()<<" particles="<<players.size()<<" system_font="<<bool(font)<<'\n';
}
}
