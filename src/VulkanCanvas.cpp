#include <EGE/Graphic.h>
#include "VulkanDevice.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace EGE {
namespace {
using Texture=std::shared_ptr<const GraphicTexture2D>;
using gpu::Vertex;
using gpu::check;
static_assert(std::endian::native==std::endian::little,"BGRA8 uploads require little-endian pixels");
struct Clip {
    int l,t,r,b;
    bool empty() const {return l>=r || t>=b;}
    bool operator==(const Clip&) const=default;
};
struct Batch {
    Clip clip;
    Texture texture;
    gpu::Constants constants;
    uint32_t start,count;
    bool depth;
    BlendMode blend;
    DepthMode depthMode;
};
struct Resident {
    std::weak_ptr<const GraphicTexture2D> owner;
    std::unique_ptr<gpu::Image> image;
    VkDescriptorSet set{};
    bool ready=false;
};
struct Descriptors {
    VkDescriptorPool pool{};
    uint32_t capacity=0;
    ~Descriptors(){if(pool) vkDestroyDescriptorPool(gpu::device().handle,pool,nullptr);}
    void reset(uint32_t count) {
        if(!count) return;
        auto dev=gpu::device().handle;
        if(count<=capacity) {check(vkResetDescriptorPool(dev,pool,0),"vkResetDescriptorPool");return;}
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,std::bit_ceil(std::max(64u,count))};
        VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        ci.maxSets=size.descriptorCount;ci.poolSizeCount=1;ci.pPoolSizes=&size;
        VkDescriptorPool next{};
        check(vkCreateDescriptorPool(dev,&ci,nullptr,&next),"vkCreateDescriptorPool");
        vkDestroyDescriptorPool(dev,pool,nullptr);pool=next;capacity=ci.maxSets;
    }
    VkDescriptorSet bind(const gpu::Image& image) const {
        auto& d=gpu::device();
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool=pool;ai.descriptorSetCount=1;ai.pSetLayouts=&d.textures;
        VkDescriptorSet set{};
        check(vkAllocateDescriptorSets(d.handle,&ai,&set),"vkAllocateDescriptorSets");
        VkDescriptorImageInfo texture{d.sampler,image.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=set;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo=&texture;
        vkUpdateDescriptorSets(d.handle,1,&write,0,nullptr);
        return set;
    }
};
gpu::Constants constants(const Matrix4& matrix,Pixel tint) {
    gpu::Constants out{};
    std::memcpy(out.transform,matrix.m,sizeof(out.transform));
    out.tint[0]=((tint>>16)&255)/255.f;out.tint[1]=((tint>>8)&255)/255.f;
    out.tint[2]=(tint&255)/255.f;out.tint[3]=(tint>>24)/255.f;
    return out;
}
void validTexture(const GraphicTexture2D& tex) {
    if(tex.width<=0 || tex.height<=0 || tex.pixels.size()!=size_t(tex.width)*tex.height || tex.pixels.size()>32u*1024*1024)
        throw std::invalid_argument("invalid texture dimensions or storage");
}
Texture snapshot(const GraphicTexture2D& tex) {
    validTexture(tex);
    return std::make_shared<const GraphicTexture2D>(tex);
}
// The public pixel format uses straight alpha. Only explicit readback needs conversion.
Pixel straight(Pixel p) {
    const auto a=p>>24;
    if(a==255 || !a) return p;
    Pixel out=a<<24;
    for(int n:{0,8,16}) out|=std::min(255u,(((p>>n)&255)*255+a/2)/a)<<n;
    return out;
}
}
struct GraphicCanvas::State {
    VkExtent2D extent;
    std::shared_ptr<gpu::Image> color;
    gpu::Image depth;
    gpu::Buffer geometry,upload,readback;
    Descriptors descriptors;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Batch> batches;
    std::vector<Clip> clips;
    std::vector<Pixel> pixels;
    std::unordered_map<const GraphicTexture2D*,Resident> resident;
    Texture white=std::make_shared<const GraphicTexture2D>(GraphicTexture2D{1,1,{0xffffffff}});
    gpu::Constants ortho;
    Statistics stats;
    Pixel background=0xff000000;
    bool initialized=false,clear=true,readable=false;
    // Destroyed first, so submitted work finishes before any of its resources are released.
    gpu::Commands commands;

    State(int width,int height):extent{uint32_t(width),uint32_t(height)},
        color(std::make_shared<gpu::Image>(extent,gpu::ColorFormat,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT)),
        depth(extent,gpu::DepthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT),clips{{0,0,width,height}},
        ortho(constants(Matrix4(2.f/width,0,0,0, 0,-2.f/height,0,0, 0,0,1,0, -1,1,0,1),0xffffffff)) {}

    void discard() {vertices.clear();indices.clear();batches.clear();}
    void room(size_t v,size_t i) {
        if(v>UINT32_MAX-vertices.size() || i>UINT32_MAX-indices.size()) throw std::length_error("canvas vertex/index limit");
    }
    void quad(const Texture& tex,const std::array<Vector2,4>& positions,RectF uv,Pixel tint,bool rotated,BlendMode blend=BlendMode::Mix) {
        const auto clip=clips.back();
        if(clip.empty() || !(tint>>24)) return;
        for(auto p:positions) if(!std::isfinite(p.x+p.y)) return;
        room(4,6);
        const auto base=uint32_t(vertices.size());
        for(unsigned i=0;i<4;++i) {
            bool right=i==1 || i==2,bottom=i>=2;
            if(rotated) {std::swap(right,bottom);right=!right;}
            vertices.push_back({positions[i].x,positions[i].y,0,right?uv.r:uv.l,bottom?uv.b:uv.t,tint});
        }
        if(batches.empty() || batches.back().depth || batches.back().blend!=blend || batches.back().clip!=clip || batches.back().texture!=tex)
            batches.push_back({clip,tex,ortho,uint32_t(indices.size()),0,false,blend,DepthMode::Normal});
        indices.insert(indices.end(),{base,base+1,base+2,base,base+2,base+3});
        batches.back().count+=6;readable=false;
    }
    void prepareTextures(VkCommandBuffer cmd) {
        // A raw input has a fresh snapshot. A shared input is keyed by a live immutable owner.
        std::erase_if(resident,[](const auto& entry){return entry.second.owner.expired();});
        for(auto& [key,value]:resident) value.set={};
        descriptors.reset(uint32_t(batches.size()));
        std::vector<Resident*> pending;
        VkDeviceSize bytes=0;
        for(auto& draw:batches) {
            const auto& texture=draw.texture;
            auto& record=resident[texture.get()];
            if(record.set) continue;
            if(!record.image) {
                VkExtent2D size{uint32_t(texture->width),uint32_t(texture->height)};
                record.image=std::make_unique<gpu::Image>(size,gpu::ColorFormat,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT);
                record.owner=texture;
            }
            record.set=descriptors.bind(*record.image);
            if(!record.ready) {pending.push_back(&record);bytes+=texture->pixels.size()*sizeof(Pixel);}
        }
        upload.reserve(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        VkDeviceSize offset=0;
        for(auto* record:pending) {
            const auto texture=record->owner.lock();
            const auto& image=*record->image;
            const auto length=texture->pixels.size()*sizeof(Pixel);
            std::memcpy(upload.mapped+offset,texture->pixels.data(),length);
            gpu::barrier(cmd,image.handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_PIPELINE_STAGE_2_NONE,0,VK_PIPELINE_STAGE_2_COPY_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkBufferImageCopy region{};region.bufferOffset=offset;
            region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};region.imageExtent={image.size.width,image.size.height,1};
            vkCmdCopyBufferToImage(cmd,upload.handle,image.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
            gpu::barrier(cmd,image.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                         VK_PIPELINE_STAGE_2_COPY_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            offset+=length;
        }
    }
    void render(VkCommandBuffer cmd) {
        auto& d=gpu::device();
        const auto vertexBytes=vertices.size()*sizeof(Vertex),indexBytes=indices.size()*sizeof(uint32_t);
        if(!batches.empty()) {
            geometry.reserve(vertexBytes+indexBytes,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
            std::memcpy(geometry.mapped,vertices.data(),vertexBytes);
            std::memcpy(geometry.mapped+vertexBytes,indices.data(),indexBytes);
            prepareTextures(cmd);
        }
        const auto old=initialized?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED;
        constexpr auto depthStages=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        constexpr auto depthAccess=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
        gpu::barrier(cmd,color->handle,old,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        gpu::barrier(cmd,depth.handle,initialized?VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,depthStages,depthAccess,depthStages,depthAccess,VK_IMAGE_ASPECT_DEPTH_BIT);
        VkRenderingAttachmentInfo c{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        c.imageView=color->view;c.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        c.loadOp=clear?VK_ATTACHMENT_LOAD_OP_CLEAR:VK_ATTACHMENT_LOAD_OP_LOAD;c.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        const auto a=(background>>24)/255.f;
        c.clearValue.color={{((background>>16)&255)/255.f*a,((background>>8)&255)/255.f*a,(background&255)/255.f*a,a}};
        VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        z.imageView=depth.view;z.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        z.loadOp=c.loadOp;z.storeOp=VK_ATTACHMENT_STORE_OP_STORE;z.clearValue.depthStencil={1,0};
        VkRenderingInfo pass{VK_STRUCTURE_TYPE_RENDERING_INFO};pass.renderArea.extent=extent;pass.layerCount=1;
        pass.colorAttachmentCount=1;pass.pColorAttachments=&c;pass.pDepthAttachment=&z;
        vkCmdBeginRendering(cmd,&pass);
        if(!batches.empty()) {
            const VkViewport view{0,float(extent.height),float(extent.width),-float(extent.height),0,1};
            vkCmdSetViewport(cmd,0,1,&view);
            constexpr VkDeviceSize offset=0;
            vkCmdBindVertexBuffers(cmd,0,1,&geometry.handle,&offset);
            vkCmdBindIndexBuffer(cmd,geometry.handle,vertexBytes,VK_INDEX_TYPE_UINT32);
            VkPipeline pipeline{};VkDescriptorSet current{};Clip active{};
            for(auto& batch:batches) {
                const auto index=static_cast<size_t>(batch.depthMode);
                auto next=batch.depth?(batch.blend==BlendMode::Additive?d.meshAdditive[index]:batch.blend==BlendMode::Multiply?d.meshMultiply[index]:d.mesh[index]):
                                      (batch.blend==BlendMode::Additive?d.overlayAdditive:batch.blend==BlendMode::Multiply?d.overlayMultiply:d.overlay);
                if(next!=pipeline) {pipeline=next;vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);}
                if(batch.clip!=active) {
                    active=batch.clip;
                    VkRect2D scissor{{active.l,active.t},{uint32_t(active.r-active.l),uint32_t(active.b-active.t)}};
                    vkCmdSetScissor(cmd,0,1,&scissor);
                }
                auto set=resident.at(batch.texture.get()).set;
                if(current!=set) {
                    current=set;
                    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,d.layout,0,1,&current,0,nullptr);
                }
                vkCmdPushConstants(cmd,d.layout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(batch.constants),&batch.constants);
                vkCmdDrawIndexed(cmd,batch.count,1,batch.start,0,0);
            }
        }
        vkCmdEndRendering(cmd);
        gpu::barrier(cmd,color->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,VK_ACCESS_2_TRANSFER_READ_BIT);
    }
    void flush(bool download) {
        const bool pending=clear || !batches.empty();
        if(!pending && (!download || readable)) return;
        auto cmd=commands.begin();
        const size_t area=size_t(extent.width)*extent.height;
        if(download) {
            pixels.resize(area);
            readback.reserve(area*sizeof(Pixel),VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        }
        if(pending) render(cmd);
        if(download) {
            VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            copy.imageExtent={extent.width,extent.height,1};
            vkCmdCopyImageToBuffer(cmd,color->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.handle,1,&copy);
            VkMemoryBarrier2 host{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            host.srcStageMask=VK_PIPELINE_STAGE_2_COPY_BIT;host.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
            host.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;host.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT;
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&host;
            vkCmdPipelineBarrier2(cmd,&dep);
        }
        commands.submit();++stats.submissions;
        if(pending) {
            for(auto& [key,record]:resident) if(!record.ready && record.set) {record.ready=true;++stats.uploads;}
            stats.drawCalls+=batches.size();stats.triangles+=indices.size()/3;
            initialized=true;clear=false;discard();
        }
        if(download) {
            commands.wait();
            std::memcpy(pixels.data(),readback.mapped,area*sizeof(Pixel));
            std::ranges::transform(pixels,pixels.begin(),straight);
            readable=true;++stats.readbacks;
        }
    }
};
GraphicCanvas::GraphicCanvas(int width,int height):width_(width),height_(height) {
    if(width<=0 || height<=0 || width>16384 || height>16384 || int64_t(width)*height>32*1024*1024)
        throw std::invalid_argument("invalid canvas size");
    state_=std::make_unique<State>(width,height);
}
GraphicCanvas::~GraphicCanvas()=default;
GraphicCanvas::GraphicCanvas(GraphicCanvas&&) noexcept=default;
GraphicCanvas& GraphicCanvas::operator=(GraphicCanvas&&) noexcept=default;
GraphicCanvas::Statistics GraphicCanvas::Stats() const {return state_->stats;}
std::string_view GraphicCanvas::DeviceName() const {return gpu::device().name;}
uint32_t GraphicCanvas::VulkanVersion() const {return gpu::device().api;}
void GraphicCanvas::Flush() const {state_->flush(false);}
std::shared_ptr<gpu::Image> GraphicCanvas::RenderTarget() const {Flush();return state_->color;}
std::span<const Pixel> GraphicCanvas::Pixels() const {state_->flush(true);return state_->pixels;}
void GraphicCanvas::Clear(Pixel c) {
    state_->discard();state_->background=c;state_->clear=true;state_->readable=false;
}
void GraphicCanvas::PushClip(int l,int t,int r,int b) {
    auto prev=state_->clips.back();
    state_->clips.push_back({std::max(prev.l,l),std::max(prev.t,t),std::min(prev.r,r),std::min(prev.b,b)});
}
void GraphicCanvas::PopClip() {
    if(state_->clips.size()==1) throw std::logic_error("unbalanced canvas clip");
    state_->clips.pop_back();
}
void GraphicCanvas::DrawPoint(int x,int y,Pixel tint){FillRect(x,y,1,1,tint);}
void GraphicCanvas::FillRect(int x,int y,int w,int h,Pixel tint) {
    if(w<=0 || h<=0) return;
    const auto clip=state_->clips.back();
    float l=float(std::max(x,clip.l)),r=float(std::min<int64_t>(int64_t(x)+w,clip.r));
    float t=float(std::max(y,clip.t)),b=float(std::min<int64_t>(int64_t(y)+h,clip.b));
    if(l<r && t<b) state_->quad(state_->white,{{{l,t},{r,t},{r,b},{l,b}}},{0,0,1,1},tint,false);
}
void GraphicCanvas::DrawLine(Vector2 a,Vector2 b,Pixel tint) {
    auto d=b-a;
    float length=std::hypot(d.x,d.y);
    if(!std::isfinite(length)) return;
    Vector2 axis=length>0?d*(.5f/length):Vector2(.5f,0);
    Vector2 normal(-axis.y,axis.x);
    a+=Vector2(.5f,.5f)-axis;b+=Vector2(.5f,.5f)+axis;
    state_->quad(state_->white,{a-normal,b-normal,b+normal,a+normal},{0,0,1,1},tint,false);
}
void GraphicCanvas::DrawSprite(const GraphicTexture2D& tex,const Matrix3& world,Vector2 size,RectF uv,Pixel tint,bool rotated,BlendMode blend) {
    DrawSprite(snapshot(tex),world,size,uv,tint,rotated,blend);
}
void GraphicCanvas::DrawSprite(const Texture& tex,const Matrix3& world,Vector2 size,RectF uv,Pixel tint,bool rotated,BlendMode blend) {
    if(!tex || !(size.x>0 && size.y>0 && std::abs(world.Determinant())>1e-10f)) return;
    validTexture(*tex);
    auto half=size*.5f;
    state_->quad(tex,{Vector2(-half.x,-half.y)*world,Vector2(half.x,-half.y)*world,
                      Vector2(half.x,half.y)*world,Vector2(-half.x,half.y)*world},uv,tint,rotated,blend);
}
void GraphicCanvas::DrawMesh(const GeometryMeshChunk& mesh,const Matrix4& wvp,const GraphicTexture2D* tex,Pixel tint,BlendMode blend,DepthMode depth) {
    DrawMesh(mesh,wvp,tex?snapshot(*tex):Texture{},tint,blend,depth);
}
void GraphicCanvas::DrawMesh(const GeometryMeshChunk& mesh,const Matrix4& wvp,const Texture& tex,Pixel tint,BlendMode blend,DepthMode depth) {
    if(mesh.indices.size()%3) throw std::invalid_argument("expected triangle indices");
    if(mesh.indices.empty() || state_->clips.back().empty()) return;
    if(tex) validTexture(*tex);
    if(std::ranges::any_of(mesh.indices,[&](auto i){return i>=mesh.vertices.size();})) throw std::out_of_range("mesh vertex index");
    auto& s=*state_;s.room(mesh.vertices.size(),mesh.indices.size());
    auto base=uint32_t(s.vertices.size());
    s.batches.push_back({s.clips.back(),tex?tex:s.white,constants(wvp,tint),uint32_t(s.indices.size()),uint32_t(mesh.indices.size()),true,blend,depth});
    for(auto& v:mesh.vertices) s.vertices.push_back({v.x,v.y,v.z,v.u,v.v,v.color});
    for(auto i:mesh.indices) s.indices.push_back(base+i);
    s.readable=false;
}
}
