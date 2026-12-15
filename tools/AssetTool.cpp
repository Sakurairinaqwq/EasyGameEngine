#include <EasyGameEngine.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace EGE;
namespace fs=std::filesystem;
namespace {
void save(const fs::path& file,ByteView bytes) {
    if(fs::exists(file)) throw std::runtime_error("output exists; choose another path");
    std::ofstream out(file,std::ios::binary);
    if(!out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size())).flush())
        throw std::runtime_error("write failed");
}
void save(const fs::path& file,const std::string& text) {
    save(file,{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()});
}
}
int main(int argc,char** argv) try {
    if(argc<3 || argc>4) {
        std::cerr<<"ege_asset info FILE | verify MANIFEST [DIRECTORY] | bxml|xml|geom|mesh-xml IN OUT\n";
        return 2;
    }
    std::string cmd=argv[1];
    auto in=fs::absolute(argv[2]);
    auto data=ReadFileBytes(in);
    EGEFramework::FResourceManager res;
    res.storage.MountDirectory(in.parent_path());
    auto name=in.filename().generic_u8string();
    std::string key(name.begin(),name.end());
    const bool bxml=BinaryXMLFile::IsBinaryXML(data);
    const bool geom=data.size()>=4 && std::equal(data.begin(),data.begin()+4,"Geom");
    if(cmd=="info") {
        auto type=res.GetResTypeName(key);
        std::cout<<key<<"\t"<<data.size()<<" bytes";
        if(!type.empty()) std::cout<<"\t"<<type<<" (resource ID "<<res.GetResTypeID(type)<<')';
        std::cout<<'\n';
        if(bxml) std::cout<<"BXML (file ID 14): "<<ParseXML(data)->RootElement()->Name()<<'\n';
        if(geom) std::cout<<"Geom (file ID 8)\n";
        if(geom || in.extension()==".3dmsh") for(auto& m:res.Mesh(key))
            std::cout<<m.name<<"  vertices="<<m.vertices.size()<<" indices="<<m.indices.size()<<" texture="<<m.texture<<'\n';
        if(type=="Texture2D" || in.extension()==".pkm") {
            auto t=GraphicTexture2D::Decode(data);std::cout<<t.width<<'x'<<t.height<<'\n';
        }
        if(type=="Sound") std::cout<<Sound::Decode(data).stereo.size()/2<<" stereo frames @ 48 kHz\n";
        return 0;
    }
    if(cmd=="verify") {
        StorageModule files;
        files.MountDirectory(argc==4?fs::path(argv[3]):in.parent_path());
        auto m=ManifestFile::LoadFromStream(data);
        auto errors=files.Verify(m);
        for(auto& path:errors) std::cerr<<"missing or different: "<<path<<'\n';
        std::cout<<"version "<<m.version<<", "<<m.md5.size()<<" files, "<<errors.size()<<" errors\n";
        return errors.empty()?0:1;
    }
    if(argc!=4) throw std::invalid_argument("output path required");
    if(cmd=="xml") save(argv[3],BinaryXMLFile::Decode(data));
    else if(cmd=="bxml") save(argv[3],BinaryXMLFile::Encode(MarkupText(data)));
    else if(cmd=="mesh-xml") save(argv[3],GeometryFile::DumpToXMLString(res.Mesh(key)));
    else if(cmd=="geom") {
        auto meshes=res.Mesh(key);
        if(meshes.size()!=1) throw std::runtime_error("Geom requires exactly one mesh");
        save(argv[3],GeometryFile::SaveToStream(meshes.front()));
    } else throw std::invalid_argument("unknown conversion");
    return 0;
} catch(const std::exception& error) {std::cerr<<"ege_asset: "<<error.what()<<'\n';return 1;}
