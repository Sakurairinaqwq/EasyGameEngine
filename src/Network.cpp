#include <EGE/Core.h>
#include <array>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace EGE {
Bytes ProtoBufProcessor::WriteBuffer(std::uint32_t id, ByteView data) const {
    if (data.size()>MaxPayload) throw std::length_error("payload limit");
    Bytes out;
    out.reserve(data.size()+8);
    auto put=[&](std::uint32_t value){
        for (unsigned i=0;i<4;++i) out.push_back(std::uint8_t(value>>((endian_==Endian::Big?3-i:i)*8)));
    };
    put(static_cast<std::uint32_t>(data.size())); put(id);
    out.insert(out.end(),data.begin(),data.end());
    return out;
}
std::size_t ProtoBufProcessor::ParseMessageFromBuffer(ByteView data,Frame& out) const {
    if (data.size()<8) return 0;
    auto get=[&](unsigned offset){
        std::uint32_t v=0;
        for (unsigned i=0;i<4;++i) v=(v<<8)|data[offset+(endian_==Endian::Big?i:3-i)];
        return v;
    };
    const auto length=get(0);
    if (length>MaxPayload) throw std::length_error("invalid EGE frame length");
    if (length>data.size()-8) return 0;
    out={get(4),Bytes(data.begin()+8,data.begin()+8+length)};
    return 8+length;
}
std::vector<ProtoBufProcessor::Frame> ProtoBufProcessor::Feed(ByteView data) {
    if (data.size()>MaxPayload+8) throw std::length_error("feed in chunks");
    remainder_.insert(remainder_.end(),data.begin(),data.end());
    std::vector<Frame> result;
    std::size_t offset=0;
    Frame f;
    try {
        while (auto n=ParseMessageFromBuffer(ByteView(remainder_).subspan(offset),f)) {
            offset+=n; result.push_back(std::move(f));
        }
    } catch (...) { remainder_.clear(); throw; }
    remainder_.erase(remainder_.begin(),remainder_.begin()+offset);
    return result;
}
#ifdef _WIN32
namespace {
struct HttpHandle {
    HINTERNET h;
    explicit HttpHandle(HINTERNET value) : h(value) { if(!h) throw std::runtime_error("WinHTTP initialization failed"); }
    ~HttpHandle(){ WinHttpCloseHandle(h); }
    HttpHandle(const HttpHandle&)=delete;
};
}
Bytes NetworkHTTPConnection::Get(const std::wstring& url,int timeoutMs) {
    URL_COMPONENTS c{}; c.dwStructSize=sizeof(c);
    c.dwHostNameLength=c.dwUrlPathLength=c.dwExtraInfoLength=DWORD(-1);
    if (timeoutMs<=0 || !WinHttpCrackUrl(url.c_str(),0,0,&c) || !c.dwHostNameLength ||
        (c.nScheme!=INTERNET_SCHEME_HTTPS && c.nScheme!=INTERNET_SCHEME_HTTP)) throw std::invalid_argument("HTTP URL or timeout");
    std::wstring host(c.lpszHostName,c.dwHostNameLength);
    std::wstring path=c.dwUrlPathLength?std::wstring(c.lpszUrlPath,c.dwUrlPathLength):L"/";
    if (c.dwExtraInfoLength) path.append(c.lpszExtraInfo,c.dwExtraInfoLength);
    HttpHandle session(WinHttpOpen(L"EasyGameEngine/Desktop",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0));
    if (!WinHttpSetTimeouts(session.h,timeoutMs,timeoutMs,timeoutMs,timeoutMs)) throw std::runtime_error("HTTP timeout configuration");
    HttpHandle connection(WinHttpConnect(session.h,host.c_str(),c.nPort,0));
    HttpHandle request(WinHttpOpenRequest(connection.h,L"GET",path.c_str(),nullptr,nullptr,nullptr,
        c.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0));
    DWORD status=0,size=sizeof(status);
    if (!WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0) || !WinHttpReceiveResponse(request.h,nullptr) ||
        !WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr) ||
        status<200 || status>=300) throw std::runtime_error("HTTP GET failed: "+std::to_string(status));
    Bytes data;
    std::array<std::uint8_t,16384> buf;
    for (;;) {
        DWORD n=0;
        if (!WinHttpReadData(request.h,buf.data(),DWORD(buf.size()),&n)) throw std::runtime_error("HTTP read failed");
        if (!n) return data;
        if (data.size()+n>128u*1024*1024) throw std::length_error("HTTP body too large");
        data.insert(data.end(),buf.begin(),buf.begin()+n);
    }
}
#else
Bytes NetworkHTTPConnection::Get(const std::wstring&,int) { throw std::runtime_error("WinHTTP requires Windows"); }
#endif
}
