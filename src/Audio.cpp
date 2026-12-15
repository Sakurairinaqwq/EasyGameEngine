#include <EGE/Services.h>
#include <miniaudio.h>
#include <algorithm>
#include <array>
#include <stdexcept>

namespace EGE {
Sound Sound::Decode(ByteView bytes) {
    auto config=ma_decoder_config_init(ma_format_f32,2,SampleRate);
    ma_decoder decoder{};
    if (bytes.empty() || ma_decoder_init_memory(bytes.data(),bytes.size(),&config,&decoder)!=MA_SUCCESS)
        throw std::runtime_error("unsupported sound");
    struct Cleanup { ma_decoder* d; ~Cleanup(){ ma_decoder_uninit(d); } } cleanup{&decoder};
    Sound out;
    std::array<float,8192> buf;
    for (;;) {
        ma_uint64 n=0;
        auto code=ma_decoder_read_pcm_frames(&decoder,buf.data(),buf.size()/2,&n);
        if (code!=MA_SUCCESS && code!=MA_AT_END) throw std::runtime_error("invalid sound data");
        if (out.stereo.size()+n*2>SampleRate*2*600) throw std::length_error("sound exceeds 10 minutes");
        out.stereo.insert(out.stereo.end(),buf.begin(),buf.begin()+n*2);
        if (code==MA_AT_END || !n) break;
    }
    if(out.stereo.empty()) throw std::runtime_error("empty audio");
    return out;
}
struct SoundModule::Impl {
    struct Source {
        std::shared_ptr<const Sound> sound;
        size_t cursor;
        float left,right;
        bool loop,paused;
    };
    std::mutex lock;
    std::map<Voice,Source> voices;
    Voice next=1;
    ma_device device{};
    bool opened=false;
};
SoundModule::SoundModule() : impl_(std::make_unique<Impl>()) {}
SoundModule::~SoundModule(){ PowerOff(); }
bool SoundModule::OpenDevice() {
    if (impl_->opened) return true;
    auto config=ma_device_config_init(ma_device_type_playback);
    config.playback.format=ma_format_f32; config.playback.channels=2;
    config.sampleRate=Sound::SampleRate; config.pUserData=this;
    config.dataCallback=[](ma_device* device,void* output,const void*,ma_uint32 n){
        static_cast<SoundModule*>(device->pUserData)->Mix({static_cast<float*>(output),size_t(n)*2});
    };
    if (ma_device_init(nullptr,&config,&impl_->device)!=MA_SUCCESS) return false;
    if (ma_device_start(&impl_->device)!=MA_SUCCESS) { ma_device_uninit(&impl_->device); return false; }
    return impl_->opened=true;
}
void SoundModule::PowerOff() noexcept {
    if (impl_->opened) { ma_device_uninit(&impl_->device); impl_->opened=false; }
    std::lock_guard guard(impl_->lock); impl_->voices.clear();
}
SoundModule::Voice SoundModule::Play(std::shared_ptr<const Sound> sound,float gain,bool loop,float pan) {
    if (!sound || sound->stereo.empty() || sound->stereo.size()%2 || !std::isfinite(gain+pan) || gain<0)
        throw std::invalid_argument("invalid sound source");
    std::lock_guard guard(impl_->lock);
    auto id=impl_->next++;
    impl_->voices.emplace(id,Impl::Source{std::move(sound),0,gain*std::clamp(1-pan,0.f,1.f),gain*std::clamp(1+pan,0.f,1.f),loop,false});
    return id;
}
void SoundModule::Stop(Voice voice) { std::lock_guard guard(impl_->lock); impl_->voices.erase(voice); }
void SoundModule::Pause(Voice voice,bool paused) {
    std::lock_guard guard(impl_->lock);
    if(auto it=impl_->voices.find(voice);it!=impl_->voices.end()) it->second.paused=paused;
}
void SoundModule::Mix(std::span<float> out) {
    std::fill(out.begin(),out.end(),0.f);
    std::lock_guard guard(impl_->lock);
    for (auto& [id,src]:impl_->voices) {
        if(src.paused) continue;
        const auto& samples=src.sound->stereo;
        for(size_t i=0;i+1<out.size();i+=2) {
            out[i]+=samples[src.cursor++]*src.left;
            out[i+1]+=samples[src.cursor++]*src.right;
            if(src.cursor==samples.size()) {
                if(!src.loop) break;
                src.cursor=0;
            }
        }
    }
    std::erase_if(impl_->voices,[](auto& entry){return entry.second.cursor==entry.second.sound->stereo.size();});
    for(auto& v:out) v=std::clamp(v,-1.f,1.f);
}
}
