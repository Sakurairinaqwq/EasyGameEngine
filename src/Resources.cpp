#include <EGE/Resources.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <cJSON.h>
#include <miniz.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace fs=std::filesystem;
namespace {
constexpr size_t fileLimit=128u*1024*1024;
std::string lower(std::string s) {
    for (char& c:s) c=char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string normal(std::string name) {
    std::replace(name.begin(),name.end(),'\\','/');
    if (name.empty() || name[0]=='/' || name.find(':')!=name.npos || name.find('\0')!=name.npos)
        throw std::invalid_argument("invalid relative resource path");
    std::string result;
    for (size_t start=0;start<name.size();) {
        size_t end=name.find('/',start);
        std::string part=name.substr(start,end-start);
        if (part==".." || (!part.empty() && part!="." && (part.back()=='.' || part.back()==' ')))
            throw std::invalid_argument("invalid resource path component");
        if (!part.empty() && part!=".") { if (!result.empty()) result+='/'; result+=part; }
        if (end==name.npos) break;
        start=end+1;
    }
    if (result.empty()) throw std::invalid_argument("empty resource path");
    return result;
}
}
namespace EGE {
std::string RelativeResource(std::string_view owner,std::string_view reference) {
    auto path=normal(std::string(owner));
    return path.substr(0,path.rfind('/')+1)+normal(std::string(reference));
}
Bytes ReadFileBytes(const fs::path& path) {
    std::ifstream f(path,std::ios::ate|std::ios::binary);
    if(!f) throw std::runtime_error("cannot open: "+path.string());
    const auto len=f.tellg();
    if (len<0 || len>std::streamoff(fileLimit)) throw std::length_error("resource size");
    Bytes buf(static_cast<size_t>(len));
    if(!buf.empty() && !f.seekg(0).read(reinterpret_cast<char*>(buf.data()),len)) throw std::runtime_error("short read");
    return buf;
}
std::string MarkupText(ByteView bytes) {
    if (BinaryXMLFile::IsBinaryXML(bytes)) return BinaryXMLFile::Decode(bytes);
    if (std::find(bytes.begin(),bytes.end(),0)!=bytes.end()) throw std::runtime_error("not UTF-8 text");
    return {bytes.begin(),bytes.end()};
}
std::unique_ptr<XMLFile> ParseXML(ByteView bytes) {
    auto text=MarkupText(bytes);
    auto doc=std::make_unique<XMLFile>();
    if(doc->Parse(text.data(),text.size())!=tinyxml2::XML_SUCCESS)
        throw std::runtime_error(std::string("invalid XML: ")+doc->ErrorStr());
    if(!doc->RootElement() || doc->RootElement()->NextSiblingElement())
        throw std::runtime_error("invalid XML: expected exactly one root element");
    return doc;
}
JSONFile JSONFile::Parse(std::string_view text) {
    if(text.find('\0')!=text.npos) throw std::runtime_error("invalid JSON");
    JSONFile result;
    // cJSON writes a process-global parse error location even when returning an end pointer.
    static std::mutex parseLock;
    std::lock_guard guard(parseLock);
    result.root_.reset(cJSON_ParseWithOpts(std::string(text).c_str(),nullptr,true),cJSON_Delete);
    if (!result.root_) throw std::runtime_error("invalid JSON");
    return result;
}
std::string JSONFile::String(std::string_view key) const {
    auto* node=cJSON_GetObjectItemCaseSensitive(static_cast<cJSON*>(root_.get()),std::string(key).c_str());
    if (!cJSON_IsString(node)) throw std::runtime_error("expected JSON string");
    return node->valuestring;
}
double JSONFile::Number(std::string_view key) const {
    auto* node=cJSON_GetObjectItemCaseSensitive(static_cast<cJSON*>(root_.get()),std::string(key).c_str());
    if (!cJSON_IsNumber(node)) throw std::runtime_error("expected JSON number");
    return node->valuedouble;
}
std::string JSONFile::Dump() const {
    std::unique_ptr<char,decltype(&cJSON_free)> out(cJSON_PrintUnformatted(static_cast<cJSON*>(root_.get())),cJSON_free);
    if (!out) throw std::runtime_error("cannot serialize JSON");
    return out.get();
}
ManifestFile ManifestFile::LoadFromStream(ByteView bytes) {
    auto doc=ParseXML(bytes);
    auto* root=doc->FirstChildElement("Manifest");
    if (!root || !root->Attribute("version")) throw std::runtime_error("missing manifest version");
    ManifestFile m;
    m.version=root->Attribute("version");
    auto walk=[&](auto& self,const XMLElement* node,const std::string& prefix)->void {
        for(auto* e=node->FirstChildElement();e;e=e->NextSiblingElement()) {
            if (!e->Attribute("name")) throw std::runtime_error("missing manifest entry name");
            auto path=prefix+normal(e->Attribute("name"));
            if (std::string_view(e->Name())=="Dir") { self(self,e,path+"/"); continue; }
            if (std::string_view(e->Name())!="File" || !e->Attribute("md5")) throw std::runtime_error("invalid manifest entry");
            auto hash=lower(e->Attribute("md5"));
            if (hash.size()!=32 || hash.find_first_not_of("0123456789abcdef")!=hash.npos || !m.md5.emplace(path,hash).second)
                throw std::runtime_error("duplicate file or bad MD5: "+path);
        }
    };
    walk(walk,root,"");
    return m;
}
std::string ManifestFile::Digest(ByteView bytes) {
#ifdef _WIN32
    // MD5 is only the historical manifest checksum, not an authenticity check.
    BCRYPT_ALG_HANDLE provider=nullptr;
    if (bytes.size()>fileLimit || BCryptOpenAlgorithmProvider(&provider,BCRYPT_MD5_ALGORITHM,nullptr,0)<0)
        throw std::runtime_error("MD5 unavailable");
    UCHAR digest[16];
    auto status=BCryptHash(provider,nullptr,0,const_cast<PUCHAR>(bytes.data()),ULONG(bytes.size()),digest,16);
    BCryptCloseAlgorithmProvider(provider,0);
    if (status<0) throw std::runtime_error("checksum failed");
    constexpr char hex[]="0123456789abcdef";
    std::string result;
    for (auto b:digest) { result+=hex[b>>4]; result+=hex[b&15]; }
    return result;
#else
    throw std::runtime_error("manifest checksum requires Windows CNG");
#endif
}
struct StorageModule::State {
    struct Source {
        std::function<Blob(const std::string&)> read;
        std::function<std::vector<std::string>()> list;
    };
    struct Index {
        std::map<std::string,std::string> paths,basenames;
        void add(const std::string& path) {
            auto key=lower(path);
            auto leaf=key.substr(key.rfind('/')+1);
            auto [it,first]=basenames.emplace(leaf,path);
            if (!first && lower(it->second)!=key) it->second.clear(); // ambiguous across directories
            paths[key]=path;
        }
    };
    std::shared_ptr<const Index> index;
    std::shared_ptr<const Index> catalog() {
        std::unique_lock guard(lock);
        if(index) return index;
        auto sources=readers;
        auto gen=generation;
        guard.unlock();
        auto result=std::make_shared<Index>();
        for(const auto& src:sources) for(auto& file:src.list()) result->add(file);
        guard.lock();
        if(generation==gen) index=result;
        return result;
    }
    std::mutex lock;
    std::vector<Source> readers;
    std::unordered_map<std::string,Blob> cache;
    size_t generation=0,used=0;
    void clear() { ++generation; cache.clear(); used=0; index.reset(); }
};
StorageModule::StorageModule() : state_(std::make_shared<State>()) {}
void StorageModule::Mount(std::function<Blob(const std::string&)> reader,std::function<std::vector<std::string>()> list) {
    std::lock_guard guard(state_->lock);
    state_->readers.push_back({std::move(reader),std::move(list)});
    state_->clear();
}
void StorageModule::MountDirectory(const fs::path& path) {
    if (!fs::is_directory(path)) throw std::runtime_error("invalid asset root: "+path.string());
    Mount([root=fs::canonical(path)](const std::string& name)->Blob {
        auto file=fs::weakly_canonical(root/fs::path(std::u8string(name.begin(),name.end())));
        auto rel=file.lexically_relative(root);
        if (rel.empty() || *rel.begin()=="..") throw std::runtime_error("resource outside root");
        if (!fs::is_regular_file(file)) return {};
        return std::make_shared<Bytes>(ReadFileBytes(file));
    },[root=fs::canonical(path)] {
        std::vector<std::string> names;
        for(auto& entry:fs::recursive_directory_iterator(root)) {
            if(entry.is_symlink() || !entry.is_regular_file()) continue;
            auto utf8=entry.path().lexically_relative(root).generic_u8string();
            names.emplace_back(utf8.begin(),utf8.end());
        }
        return names;
    });
}
void StorageModule::MountMemory(std::map<std::string,Bytes> files) {
    auto entries=std::make_shared<std::map<std::string,Blob>>();
    for(auto& [path,bytes]:files) {
        if(bytes.size()>fileLimit || !entries->emplace(normal(path),std::make_shared<Bytes>(std::move(bytes))).second)
            throw std::runtime_error("invalid memory archive");
    }
    Mount([entries](const std::string& name)->Blob {
        auto it=entries->find(name);
        return it==entries->end()?Blob{}:it->second;
    },[entries]{
        std::vector<std::string> names;
        for(auto& [key,data]:*entries) names.push_back(key);
        return names;
    });
}
void StorageModule::MountZip(Bytes zip) {
    struct Archive {
        Bytes bytes;
        std::mutex lock;
        mz_zip_archive z{};
        std::map<std::string,unsigned> entries;
        ~Archive(){ if (z.m_pState) mz_zip_reader_end(&z); }
    };
    auto archive=std::make_shared<Archive>();
    archive->bytes=std::move(zip);
    auto* z=&archive->z;
    if (!mz_zip_reader_init_mem(z,archive->bytes.data(),archive->bytes.size(),0)) throw std::runtime_error("invalid ZIP");
    for (unsigned i=0;i<mz_zip_reader_get_num_files(z);++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(z,i,&stat) || stat.m_uncomp_size>fileLimit || stat.m_is_encrypted ||
            mz_zip_reader_get_filename(z,i,nullptr,0)>sizeof(stat.m_filename)) throw std::runtime_error("unsupported ZIP entry");
        if (!stat.m_is_directory && !archive->entries.emplace(normal(stat.m_filename),i).second) throw std::runtime_error("duplicate ZIP entry");
    }
    Mount([archive](const std::string& path)->Blob {
        const auto it=archive->entries.find(path);
        if (it==archive->entries.end()) return {};
        std::lock_guard guard(archive->lock);
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&archive->z,it->second,&stat)) throw std::runtime_error("ZIP lookup failed");
        auto data=std::make_shared<Bytes>(size_t(stat.m_uncomp_size));
        if (!data->empty() && !mz_zip_reader_extract_to_mem(&archive->z,it->second,data->data(),data->size(),0))
            throw std::runtime_error("ZIP extraction failed: "+path);
        return data;
    },[archive]{
        std::vector<std::string> names;
        for(auto& [key,id]:archive->entries) names.push_back(key);
        return names;
    });
}
std::vector<std::string> StorageModule::ListFiles() const {
    auto index=state_->catalog();
    std::vector<std::string> paths;
    paths.reserve(index->paths.size());
    for(auto& [key,path]:index->paths) paths.push_back(path);
    return paths;
}
std::string StorageModule::Resolve(std::string_view owner,std::string_view reference,std::string_view suffix) const {
    if(!suffix.empty() && (suffix.size()<2 || suffix.front()!='.' || suffix.find_first_of("/\\")!=suffix.npos))
        throw std::invalid_argument("expected dotted extension");
    // A stem may end in a space before the extension. Validate the complete filename,
    // retaining the usual checks on directory components and bare paths.
    std::string ref(reference);
    if(!suffix.empty() && !lower(ref).ends_with(lower(std::string(suffix)))) {
        auto leaf=reference.substr(reference.find_last_of("/\\")+1);
        auto last=leaf.find_last_not_of(' ');
        if(last==leaf.npos || leaf[last]=='.') throw std::invalid_argument("invalid resource stem");
        ref+=suffix;
    }
    ref=normal(std::move(ref));
    auto relative=owner.empty()?ref:RelativeResource(owner,ref);
    auto index=state_->catalog();
    for(auto& key:{relative,ref}) {
        auto it=index->paths.find(lower(key));
        if(it!=index->paths.end()) return it->second;
    }
    // Legacy EGE documents also use bare, globally unique filenames and short folder prefixes.
    auto key=lower(ref);
    auto it=index->basenames.find(key.substr(key.rfind('/')+1));
    if(it==index->basenames.end()) throw MissingResource(ref);
    if(it->second.empty()) throw std::runtime_error("ambiguous resource: "+ref);
    if(key.find('/')!=key.npos && !lower(it->second).ends_with("/"+key))
        throw MissingResource(ref);
    return it->second;
}
void StorageModule::MountBundle(const fs::path& path) {
    if(fs::is_directory(path)) {MountDirectory(path);return;}
    MountBundleBytes(ReadFileBytes(path));
}
void StorageModule::MountBundleBytes(Bytes bytes) {
    if(bytes.size()>fileLimit) throw std::length_error("bundle size");
    if(bytes.size()>=6 && std::equal(bytes.begin(),bytes.begin()+6,"7z\xbc\xaf\x27\x1c",
        [](std::uint8_t a,char b){return a==std::uint8_t(b);})) {Mount7z(std::move(bytes));return;}
    StorageModule outer;
    outer.MountZip(std::move(bytes));
    std::string nested;
    for(auto& file:outer.ListFiles()) {
        if(!file.starts_with("assets/") || !file.ends_with("/assets.7z")) continue;
        if(!nested.empty()) throw std::runtime_error("multiple assets.7z entries; supply a single bundle");
        nested=file;
    }
    if(nested.empty()) throw std::runtime_error("no assets/**/assets.7z entry");
    Mount7z(*outer.Read(nested));
}
Blob StorageModule::Read(std::string_view path) const {
    auto key=normal(std::string(path));
    std::unique_lock lock(state_->lock);
    if (auto it=state_->cache.find(key);it!=state_->cache.end()) return it->second;
    const auto readers=state_->readers;
    auto gen=state_->generation;
    lock.unlock();
    for(auto it=readers.rbegin();it!=readers.rend();++it) {
        if (auto data=it->read(key)) {
            lock.lock();
            if (gen!=state_->generation) return data;
            if (state_->used+data->size()>fileLimit*2) state_->clear();
            auto [entry,inserted]=state_->cache.emplace(key,data);
            if(inserted) state_->used+=data->size();
            return entry->second;
        }
    }
    throw std::runtime_error("missing resource: "+key);
}
std::future<Blob> StorageModule::ReadAsync(std::string name) const {
    return std::async(std::launch::async,[s=*this,n=std::move(name)]{return s.Read(n);});
}
void StorageModule::ClearAllCaches() { std::lock_guard guard(state_->lock); state_->clear(); }
std::vector<std::string> StorageModule::Verify(const ManifestFile& m) const {
    std::vector<std::string> errors;
    for (auto& [file,expected]:m.md5) {
        try { if (ManifestFile::Digest(*Read(file))!=expected) errors.push_back(file); }
        catch (const std::runtime_error&) { errors.push_back(file); }
    }
    return errors;
}
}
namespace EGEFramework {
std::string_view FResourceManager::GetResTypeName(std::string_view path) {
    // Pattern recognition only. See README for codecs that can actually be loaded.
    static const std::map<std::string,std::string_view> table={
        {"png","Texture2D"},{"tga","Texture2D"},{"jpg","Texture2D"},{"psd","Texture2D"},{"ktx","Texture2D"},{"webp","Texture2D"},
        {"cube","TextureCube"},{"spr","Sprite"},{"fnt","Font"},{"skn","2DSkin"},{"msh","2DMesh"},{"man","2DMeshAni"},
        {"2dbone","2DSklBone"},{"skl","2DSkeleton"},{"san","2DSklAni"},{"spx","2DModel"},{"cam","CameraAni"},
        {"mtl","3DMaterial"},{"3dmsh","3DMesh"},{"obj","3DMesh"},{"3dman","3DMeshAni"},{"3dbone","3DSklBone"},
        {"3dskl","3DSkeleton"},{"3dsan","3DSklAni"},{"mdl","3DModel"},{"scene","3DScene"},{"pfx","ParticlePlayer"},
        {"lgt","Light"},{"dlg","Dialog"},{"tht","Theater"},{"ssae","2DAnimation"},{"2dmdlani","2DModelAni"},
        {"3dmdlani","3DModelAni"},{"ui","GUI"},{"wav","Sound"},{"flac","Sound"},{"ogg","Sound"},
        {"es","Script"},{"py","Script"},{"js","Script"},{"lua","Script"},{"ipl","Interpolator"},
        {"gk_actor","FGKActor"},{"actor","FGKActor"},{"ttf","Font"},{"ttc","Font"},{"otf","Font"}
    };
    auto dot=path.rfind('.');
    if(dot==path.npos) return {};
    auto it=table.find(lower(std::string(path.substr(dot+1))));
    return it==table.end()?std::string_view{}:it->second;
}
std::string FResourceManager::Text(std::string_view name) const { return EGE::MarkupText(*storage.Read(name)); }
std::unique_ptr<EGE::XMLFile> FResourceManager::XML(std::string_view name) const { return EGE::ParseXML(*storage.Read(name)); }
EGE::JSONFile FResourceManager::JSON(std::string_view name) const { return EGE::JSONFile::Parse(Text(name)); }
std::vector<EGE::GeometryMeshChunk> FResourceManager::Mesh(std::string_view name) const {
    auto bytes=storage.Read(name);
    if(EGE::BinaryXMLFile::IsBinaryXML(*bytes)) {
        auto xml=EGE::BinaryXMLFile::Decode(*bytes);
        return EGE::GeometryFile::LoadFromStream({reinterpret_cast<const std::uint8_t*>(xml.data()),xml.size()});
    }
    return EGE::GeometryFile::LoadFromStream(*bytes);
}
std::future<std::vector<EGE::Blob>> FResourceManager::LoadGroup(std::vector<std::string> paths) const {
    return std::async(std::launch::async,[s=storage,paths=std::move(paths)]{
        std::vector<EGE::Blob> results;
        for (auto& name:paths) results.push_back(s.Read(name));
        return results;
    });
}
}
