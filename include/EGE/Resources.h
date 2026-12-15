#pragma once
#include <EGE/Core.h>
#include <EGEBinaryXML.h>
#include <EGEGeometry.h>
#include <tinyxml2.h>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <map>
#include <string_view>
#include <unordered_map>

namespace EGE {
using XMLFile = tinyxml2::XMLDocument;
struct GraphicTexture2D;
struct MissingResource : std::runtime_error {
    explicit MissingResource(const std::string& path):std::runtime_error("missing resource: "+path) {}
};
using XMLElement = tinyxml2::XMLElement;
using Blob = std::shared_ptr<const Bytes>;
Bytes ReadFileBytes(const std::filesystem::path& path);
std::string MarkupText(ByteView bytes);
std::unique_ptr<XMLFile> ParseXML(ByteView bytes);
std::string RelativeResource(std::string_view owner, std::string_view reference);
struct JSONFile {
    static JSONFile Parse(std::string_view text);
    std::string String(std::string_view key) const;
    double Number(std::string_view key) const;
    std::string Dump() const;
private:
    std::shared_ptr<void> root_;
};
struct ManifestFile {
    std::string version;
    std::map<std::string,std::string> md5;
    static ManifestFile LoadFromStream(ByteView bytes);
    static std::string Digest(ByteView bytes);
};
class StorageModule {
public:
    StorageModule();
    void MountDirectory(const std::filesystem::path& root);
    void MountMemory(std::map<std::string,Bytes> files);
    void MountZip(Bytes zip);
    void Mount7z(Bytes data); // plain 7z, memory only; no extraction into the filesystem
    // Read only the nested assets.7z member of a supplied APK, or mount a standalone 7z.
    void MountBundle(const std::filesystem::path& path);
    void MountBundleBytes(Bytes data); // same archive selection for an in-memory package
    std::vector<std::string> ListFiles() const;
    std::string Resolve(std::string_view owner,std::string_view reference,std::string_view suffix={}) const;
    Blob Read(std::string_view name) const;
    std::future<Blob> ReadAsync(std::string name) const;
    void ClearAllCaches();
    std::vector<std::string> Verify(const ManifestFile&) const;
private:
    struct State;
    std::shared_ptr<State> state_;
    void Mount(std::function<Blob(const std::string&)> reader,std::function<std::vector<std::string>()> list);
};
}

namespace EGEFramework {
class FResourceManager {
public:
    EGE::StorageModule storage;
    FResourceManager();
    // If supplied, report missing optional material/texture references instead of failing.
    // Geometry, invalid paths and ambiguous references always fail.
    std::function<void(std::string_view)> onMissingOptional;
    std::string Resolve(std::string_view owner,std::string_view reference,std::string_view suffix={}) const {
        return storage.Resolve(owner,reference,suffix);
    }
    std::shared_ptr<const EGE::GraphicTexture2D> Texture(std::string_view name) const;
    static std::string_view GetResTypeName(std::string_view path);
    static std::string_view GetResTypeName(std::uint32_t id);
    static std::uint32_t GetResTypeID(std::string_view type);
    static std::uint32_t GetResTypeByExtensionName(std::string_view extension);
    struct Task { std::string path; std::uint32_t type,flags; EGE::Blob data; };
    std::future<std::vector<Task>> LoadPackageFileInBackground(std::string path) const;
    std::string Text(std::string_view name) const;
    std::unique_ptr<EGE::XMLFile> XML(std::string_view name) const;
    EGE::JSONFile JSON(std::string_view name) const;
    std::vector<EGE::GeometryMeshChunk> Mesh(std::string_view name) const;
    std::future<std::vector<EGE::Blob>> LoadGroup(std::vector<std::string> paths) const;
private:
    struct TextureCache;
    std::shared_ptr<TextureCache> textures_;
};
}
