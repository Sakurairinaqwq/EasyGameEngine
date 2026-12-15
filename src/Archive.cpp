#include <EGE/Resources.h>
#include <7z.h>
#include <7zCrc.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace EGE {
namespace {
constexpr size_t limit=256u*1024*1024;
const ISzAlloc allocator{
    [](ISzAllocPtr,size_t n)->void* {return n && n<=limit ? std::malloc(n):nullptr;},
    [](ISzAllocPtr,void* p){std::free(p);}
};
struct Reader : ILookInStream {
    ByteView bytes;
    mutable size_t offset=0;
    static const Reader& reader(ILookInStreamPtr self) {return *static_cast<const Reader*>(self);}
    explicit Reader(ByteView in):bytes(in) {
        Look=[](ILookInStreamPtr self,const void** p,size_t* n)->SRes {
            auto& s=reader(self); *n=std::min(*n,s.bytes.size()-s.offset);
            *p=s.bytes.data()+s.offset; return SZ_OK;
        };
        Skip=[](ILookInStreamPtr self,size_t n)->SRes {
            auto& s=reader(self);
            if(n>s.bytes.size()-s.offset) return SZ_ERROR_INPUT_EOF;
            s.offset+=n; return SZ_OK;
        };
        Read=[](ILookInStreamPtr self,void* dest,size_t* n)->SRes {
            auto& s=reader(self); *n=std::min(*n,s.bytes.size()-s.offset);
            if(*n) std::memcpy(dest,s.bytes.data()+s.offset,*n);
            s.offset+=*n; return SZ_OK;
        };
        Seek=[](ILookInStreamPtr self,Int64* p,ESzSeek origin)->SRes {
            auto& s=reader(self);
            Int64 base=origin==SZ_SEEK_SET?0:origin==SZ_SEEK_CUR?Int64(s.offset):Int64(s.bytes.size());
            if(*p< -base || *p>Int64(s.bytes.size())-base) return SZ_ERROR_INPUT_EOF;
            *p+=base; s.offset=size_t(*p);return SZ_OK;
        };
    }
};
struct SevenArchive {
    CSzArEx db{};
    Byte* block=nullptr;
    SevenArchive(){SzArEx_Init(&db);}
    ~SevenArchive(){std::free(block);SzArEx_Free(&db,&allocator);}
};
}
void StorageModule::Mount7z(Bytes data) {
    if(data.size()<32 || data.size()>limit) throw std::runtime_error("7z file size");
    static std::once_flag init;
    std::call_once(init,[]{CrcGenerateTable();});
    Reader reader(data);
    SevenArchive archive;
    auto* db=&archive.db;
    if(SzArEx_Open(db,&reader,&allocator,&allocator)!=SZ_OK || db->NumFiles>100000)
        throw std::runtime_error("invalid or unsupported 7z archive");
    std::map<std::string,Bytes> files;
    UInt32 blockIndex=0xffffffff;
    size_t blockSize=0,total=0;
    for(UInt32 i=0;i<db->NumFiles;++i) {
        if(SzArEx_IsDir(db,i)) continue;
        auto n=SzArEx_GetFileNameUtf16(db,i,nullptr);
        auto size=SzArEx_GetFileSize(db,i);
        if(n<2 || n>4096 || size>limit/2 || size>limit-total) throw std::length_error("7z entry limit");
        std::vector<UInt16> name(n);
        SzArEx_GetFileNameUtf16(db,i,name.data());
        std::u16string text(name.begin(),name.end()-1);
        auto utf8=std::filesystem::path(text).generic_u8string();
        std::string path(utf8.begin(),utf8.end());
        size_t offset=0,written=0;
        if(SzArEx_Extract(db,&reader,i,&blockIndex,&archive.block,&blockSize,&offset,&written,&allocator,&allocator)!=SZ_OK ||
           written!=size || offset>blockSize || written>blockSize-offset) throw std::runtime_error("cannot read 7z entry: "+path);
        Bytes contents;
        if(written) contents.assign(archive.block+offset,archive.block+offset+written);
        if(!files.emplace(path,std::move(contents)).second) throw std::runtime_error("duplicate 7z entry");
        total+=written;
    }
    MountMemory(std::move(files));
}
}
