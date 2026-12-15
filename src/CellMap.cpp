#include <EGE/Graphic.h>
#include <sstream>
#include <stdexcept>

namespace EGEFramework {
using namespace EGE;
namespace {
std::string childText(const XMLElement& parent,const char* name) {
    auto* e=parent.FirstChildElement(name);
    if(!e || !e->GetText()) throw std::runtime_error(std::string("missing SpriteStudio field: ")+name);
    return e->GetText();
}
Vector2 pairOf(const XMLElement& e,const char* name) {
    Vector2 value;
    std::istringstream in(childText(e,name));
    if(!(in>>value.x>>value.y) || !std::isfinite(value.x+value.y) || !(in>>std::ws).eof())
        throw std::runtime_error(std::string("bad cell coordinate: ")+name);
    return value;
}
void appendCells(const FResourceManager& res,std::string_view path,const XMLElement& root,
                 std::map<std::string,F2DSprite>& result) {
    auto textureName=res.Resolve(path,childText(root,"imagePath"));
    auto texture=res.Texture(textureName);
    auto dimensions=pairOf(root,"pixelSize");
    if (dimensions.x!=texture->width || dimensions.y!=texture->height) throw std::runtime_error("cell map image dimensions differ");
    auto* cells=root.FirstChildElement("cells");
    if(!cells || !cells->FirstChildElement("cell")) throw std::runtime_error("missing sprite cells");
    for(auto* e=cells->FirstChildElement("cell");e;e=e->NextSiblingElement("cell")) {
        F2DSprite sprite;
        sprite.name=childText(*e,"name");
        sprite.textureName=textureName; sprite.texture=texture;
        auto p=pairOf(*e,"pos"),size=pairOf(*e,"size");
        if(p.x<0 || p.y<0 || !(size.x>0 && size.y>0) || p.x+size.x>dimensions.x || p.y+size.y>dimensions.y)
            throw std::runtime_error("cell outside source image: "+sprite.name);
        sprite.uv={p.x/dimensions.x,p.y/dimensions.y,(p.x+size.x)/dimensions.x,(p.y+size.y)/dimensions.y};
        if(auto* flag=e->FirstChildElement("rotated")) sprite.rotate=flag->IntText()!=0;
        if(sprite.rotate) std::swap(size.x,size.y);
        sprite.originalSize=sprite.size=size;
        if(e->FirstChildElement("pivot")) {
            auto pivot=pairOf(*e,"pivot");
            sprite.offset={-pivot.x*size.x,pivot.y*size.y};
        }
        if(!result.emplace(sprite.name,std::move(sprite)).second) throw std::runtime_error("ambiguous cell name");
    }
}
}
std::map<std::string,F2DSprite> F2DSprite::LoadCellMaps(const FResourceManager& res,std::string_view path) {
    auto doc=res.XML(path);
    auto* root=doc->RootElement();
    std::map<std::string,F2DSprite> cells;
    if(std::string_view(root->Name())=="SpriteStudioCellMap") appendCells(res,path,*root,cells);
    else {
        auto* group=root->FirstChildElement("cellmapNames");
        if(!group || !group->FirstChildElement("value")) throw std::runtime_error("missing cellmapNames");
        for(auto* v=group->FirstChildElement("value");v;v=v->NextSiblingElement("value")) {
            if(!v->GetText()) throw std::runtime_error("missing cell map name");
            auto file=res.Resolve(path,v->GetText(),".ssce");
            auto atlas=res.XML(file);
            appendCells(res,file,*atlas->RootElement(),cells);
        }
    }
    return cells;
}
}
