#include <EGE/Graphic.h>
#include <algorithm>
#include <bit>
#include <stdexcept>

namespace EGE {
namespace {
void require(bool valid) {if(!valid) throw std::runtime_error("invalid or unsupported KTX/PKM texture");}
GraphicTexture2D texture(unsigned w,unsigned h) {
    require(w && h && w<=16384 && h<=16384 && w*h<=32*1024*1024);
    return {int(w),int(h),std::vector<Pixel>(size_t(w)*h)};
}
GraphicTexture2D etc1(ByteView data,unsigned w,unsigned h) {
    require(data.size()==((size_t(w)+3)/4)*((size_t(h)+3)/4)*8);
    auto image=texture(w,h);
    constexpr int modifiers[8][4]={{2,8,-2,-8},{5,17,-5,-17},{9,29,-9,-29},{13,42,-13,-42},
                                    {18,60,-18,-60},{24,80,-24,-80},{33,106,-33,-106},{47,183,-47,-183}};
    for(unsigned y=0;y<h;y+=4) for(unsigned x=0;x<w;x+=4) {
        int base[2][3]{};
        for(unsigned c=0;c<3;++c) {
            int byte=data[c];
            if(data[3]&2) {
                int v=byte>>3,delta=byte&7;
                if(delta>=4) delta-=8;
                require(v+delta>=0 && v+delta<=31);
                base[0][c]=(v<<3)|(v>>2); v+=delta; base[1][c]=(v<<3)|(v>>2);
            } else {base[0][c]=(byte>>4)*17; base[1][c]=(byte&15)*17;}
        }
        int table[]={data[3]>>5,(data[3]>>2)&7};
        unsigned high=data[4]*256+data[5],low=data[6]*256+data[7];
        for(unsigned j=0;j<4 && y+j<h;++j) for(unsigned i=0;i<4 && x+i<w;++i) {
            unsigned side=(data[3]&1?j:i)/2,shift=4*i+j;
            unsigned code=(((high>>shift)&1)<<1)|((low>>shift)&1);
            int m=modifiers[table[side]][code];
            Pixel pixel=0xff;
            for(auto channel:base[side]) pixel=(pixel<<8)|Pixel(std::clamp(channel+m,0,255));
            image.pixels[(y+j)*w+x+i]=pixel;
        }
        data=data.subspan(8);
    }
    return image;
}
}
std::optional<GraphicTexture2D> DecodeContainerTexture(ByteView data) {
    constexpr std::uint8_t ktx[]={0xab,'K','T','X',' ','1','1',0xbb,13,10,26,10};
    if (data.size()>=4 && std::equal(data.begin(),data.begin()+4,"PKM ")) {
        require(data.size()>=16 && (data[4]=='1' || data[4]=='2') && data[5]=='0');
        auto u16=[&](int pos)->unsigned{return (data[pos]<<8)|data[pos+1];};
        auto w=u16(12),h=u16(14);
        require(!u16(6) && u16(8)==((w+3)&~3u) && u16(10)==((h+3)&~3u));
        return etc1(data.subspan(16),w,h);
    }
    if(data.size()<12 || !std::equal(std::begin(ktx),std::end(ktx),data.begin())) return std::nullopt;
    require(data.size()>=68);
    auto u32=[&](size_t i) {return unsigned(data[i])|(unsigned(data[i+1])<<8)|(unsigned(data[i+2])<<16)|(unsigned(data[i+3])<<24);};
    auto w=u32(36),h=u32(40),levels=std::max(1u,u32(56));
    require(u32(12)==0x04030201 && w && h && w<=16384 && h<=16384 && !u32(44) && !u32(48) &&
            u32(52)==1 && levels<=unsigned(std::bit_width(std::max(w,h))) && u32(60)%4==0);
    bool compressed=u32(16)==0 && u32(24)==0 && u32(28)==0x8d64;
    unsigned channels=u32(24)==0x1908?4:3;
    require(compressed || (u32(16)==0x1401 && u32(20)==1 && (u32(24)==0x1907 || u32(24)==0x1908)));
    size_t pos=64ull+u32(60);
    GraphicTexture2D out;
    for(unsigned level=0;level<levels;++level) {
        require(pos<=data.size() && data.size()-pos>=4);
        size_t n=u32(pos);pos+=4;
        size_t aligned=(n+3)&~size_t(3),row=(w*channels+3)&~3u;
        size_t expected=compressed?size_t((w+3)/4)*((h+3)/4)*8:row*h;
        require(n==expected && aligned<=data.size()-pos);
        if(!level) {
            if(compressed) out=etc1(data.subspan(pos,n),w,h);
            else {
                out=texture(w,h);
                for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x) {
                    auto* p=data.data()+pos+row*y+x*channels;
                    out.pixels[y*w+x]=(Pixel(channels==4?p[3]:255)<<24)|(Pixel(p[0])<<16)|(Pixel(p[1])<<8)|p[2];
                }
            }
        }
        pos+=aligned;w=std::max(1u,w/2);h=std::max(1u,h/2);
    }
    return out;
}
}
