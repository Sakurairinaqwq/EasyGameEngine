#include <EasyGameEngine.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#endif

namespace fs=std::filesystem;
using namespace EGE;
using namespace EGEFramework;
using namespace EGEGameKit;
namespace {
constexpr int W=960,H=540;
std::unique_ptr<GraphicFont> systemFont() {
#ifdef _WIN32
    wchar_t path[MAX_PATH]{};
    if(GetWindowsDirectoryW(path,MAX_PATH)) for (auto name:{L"segoeui.ttf",L"arial.ttf"}) {
        auto file=fs::path(path)/L"Fonts"/name;
        if(fs::exists(file)) return std::make_unique<GraphicFont>(std::make_shared<Bytes>(ReadFileBytes(file)));
    }
#endif
    return {};
}
class Preview {
public:
    Engine engine;
    GraphicCanvas canvas{W,H};
    explicit Preview(const fs::path& assets) {
        auto& res=framework.resources;
        res.storage.MountDirectory(assets);
        framework.Create2DSprite("spark.spr");
        framework.Create2DAnimation("orbit.ssae");
        framework.CreateGraphicParticlePlayer("glow.xml");
        framework.scene=F3DScene::Load(res,"preview.scene");
        framework.gui=FGUIApplication::Load(*res.XML("control.ui"));
        actor=FGKActorRes::Load(*res.XML("preview.actor"));
        sound=std::make_shared<Sound>(Sound::Decode(*res.storage.Read("arrival.wav")));
        engine.script.Load(res.Text("preview.lua"),"preview.lua");
        engine.modules.RegisterAppDelegate([this](Messages::MessageBase& m) {
            if (m.id!=1100) return;
            auto& obj=engine.gameKit->objects["crystal"];
            obj.position={0,.64f,0}; obj.PlayAction(actor,m.text);
            obj.onStart=[this](auto& b){
                if (b.name=="AnimationPlayer") framework.animations.at("orbit.ssae").PlayAction(b.resource);
                if (b.name=="SoundPlayer" && audio) engine.audio->Play(sound);
            };
            time=0;
        });
        framework.gui.onChange=[this](auto& w){
            if(w.name=="pause") togglePause();
            if(w.name=="reset") restart();
            if(w.name=="particles") {
                particles=!particles;
                framework.gui.Get(w.name).title=particles?"Particles: on":"Particles: off";
            }
            if(w.name=="sound") {
                audio=!audio && engine.audio->OpenDevice();
                if(audio) engine.audio->Play(sound);
                else engine.audio->PowerOff();
                framework.gui.Get(w.name).title=audio?"Sound: on":"Sound: off";
            }
        };
        if(!engine.modules.PowerOn()) throw std::runtime_error("PowerOn failed");
        restart();
    }
    void update(std::uint32_t ms) {
        if (engine.input->Pressed(' ')) togglePause();
        if (engine.input->Pressed('R')) restart();
        if (engine.input->Down(37)) angle-=ms*.003f;
        if (engine.input->Down(39)) angle+=ms*.003f;
        auto scale=.25f+1.5f*framework.gui.Get("speed").value;
        auto dt=paused?0u:std::min(100u,unsigned(std::round(ms*scale)));
        engine.modules.Advance(dt);
        time+=dt*.001;
    }
    void render() {
        canvas.Clear(0xff0b1622);
        for(int y=0;y<454;++y) {
            float light=std::exp(-std::pow((y-260)/146.f,2.f));
            canvas.FillRect(0,y,W,1,0xff0a1421u+Pixel(10*light)*0x010203u);
        }
        for(int y=90;y<450;y+=24) for(int x=24;x<W;x+=24) canvas.DrawPoint(x,y,0xff305060);
        Vector2 center{480,268};
        for(float radius:{160.f,179.f}) {
            Vector2 prev{center.x+radius,center.y};
            for(int i=1;i<=240;++i) {
                float a=i*Math::c2Pi/240;
                Vector2 p=center+Vector2(std::cos(a),std::sin(a))*radius;
                if(radius>170 || i%3) canvas.DrawLine(prev,p,0x66498492);
                prev=p;
            }
        }
        if(particles) framework.particles.at("glow.xml").RenderOverlay(canvas,center,framework.sprites);
        auto& obj=engine.gameKit->objects.at("crystal");
        Matrix4 rot,tilt,pos;
        rot.RotationY(float(engine.script.Call("heading",std::array{time}))+angle);
        tilt.RotationZ(.13f*std::sin(float(time)));
        pos.Translation(0,obj.position.y+.1f+.07f*std::sin(2*float(time)),0);
        auto view=Matrix4::CreateLookAtRH({0,1.35f,5},{0,0,0},{0,1,0});
        auto projection=Matrix4::CreatePerspectiveFovRH(.88f,float(W)/H,.1f,50);
        framework.scene.Render(canvas,rot*tilt*pos*view*projection);
        framework.animations.at("orbit.ssae").RenderOverlay(canvas,framework.sprites,Matrix3::CreateTranslation(center));
        canvas.FillRect(0,0,W,70,0xff0c1724);
        canvas.FillRect(0,69,W,1,0xff21394a);
        canvas.FillRect(0,454,W,86,0xff0c1724);
        canvas.FillRect(0,454,W,1,0xff21394a);
        for(int i=0;i<3;++i) canvas.FillRect(42,22+10*i,28-6*i,5,0xff68e8cf);
        if(font) {
            canvas.DrawTextRun(*font,U"EasyGameEngine",84,44,27,0xfff1f7fb);
            canvas.DrawTextRun(*font,U"/   Desktop preview",282,43,19,0xff95aabd);
            canvas.DrawTextRun(*font,paused?U"PAUSED":U"LIVE",851,41,17,0xff68e8cf);
            canvas.DrawTextRun(*font,U"01  /  Crystal",42,122,27,0xffe6f0f5);
            canvas.DrawTextRun(*font,U"48 triangles   /   144 vertices",42,150,17,0xff8daec3);
            canvas.DrawTextRun(*font,U"Space   Pause      R   Restart      Left / Right   Rotate",42,431,16,0xffa9bed0);
            canvas.DrawTextRun(*font,U"Vulkan   /   960 x 540",765,431,16,0xffa9bed0);
        }
        framework.gui.Render(canvas,font.get());
    }
private:
    FFrameworkModule& framework=*engine.framework;
    std::unique_ptr<GraphicFont> font=systemFont();
    FGKActorRes actor;
    std::shared_ptr<Sound> sound;
    double time=0;
    float angle=0;
    bool particles=true,audio=false,paused=false;
    void togglePause() {paused=!paused; framework.gui.Get("pause").title=paused?"Resume":"Pause";}
    void restart() {
        if(paused) togglePause();
        angle=0; framework.CreateGraphicParticlePlayer("glow.xml"); engine.script.Call("restart");
    }
};
#ifdef _WIN32
LRESULT CALLBACK windowProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_CLOSE) {PostQuitMessage(0);return 0;}
    if(msg==WM_DESTROY) {PostQuitMessage(0);return 0;}
    if(msg==WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void run(Preview& app,int frames) {
    WNDCLASSW window{};
    window.lpfnWndProc=windowProc; window.hInstance=GetModuleHandleW(nullptr);
    window.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); window.lpszClassName=L"EGEDesktopPreview";
    if(!RegisterClassW(&window)) throw std::runtime_error("register window");
    RECT bounds{0,0,W,H};
    AdjustWindowRect(&bounds,WS_OVERLAPPEDWINDOW,FALSE);
    HWND hwnd=CreateWindowW(window.lpszClassName,L"EasyGameEngine | Desktop preview",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,bounds.right-bounds.left,bounds.bottom-bounds.top,nullptr,nullptr,window.hInstance,nullptr);
    if(!hwnd) throw std::runtime_error("create window");
    const std::unique_ptr<HWND__,decltype(&DestroyWindow)> ownedWindow(hwnd,DestroyWindow);
    VulkanPresenter presenter(hwnd,W,H);
    ShowWindow(hwnd,SW_SHOW);
    using Clock=std::chrono::steady_clock;
    auto last=Clock::now();
    for(int frame=0;frames<=0 || frame<frames;++frame) {
        auto now=Clock::now();
        app.engine.input->BeginFrame();
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            using enum Events::Type;
            Events::EventBase e{Quit};
            switch(msg.message) {
            case WM_QUIT: app.engine.modules.ProcessEvent(e); return;
            case WM_KEYDOWN: case WM_KEYUP:
                e.type=msg.message==WM_KEYDOWN?KeyDown:KeyUp;e.code=int(msg.wParam);break;
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_MOUSEMOVE: {
                RECT rc{};GetClientRect(hwnd,&rc);
                e.type=msg.message==WM_LBUTTONDOWN?PointerDown:msg.message==WM_LBUTTONUP?PointerUp:PointerMove;
                e.x=float(GET_X_LPARAM(msg.lParam))*W/std::max(1L,rc.right);
                e.y=float(GET_Y_LPARAM(msg.lParam))*H/std::max(1L,rc.bottom);
                if(e.type==PointerDown) SetCapture(hwnd);
                if(e.type==PointerUp) ReleaseCapture();
                break;
            }
            case WM_SIZE:
                if(msg.wParam!=SIZE_MINIMIZED) {
                    const int width=LOWORD(msg.lParam),height=HIWORD(msg.lParam);
                    if(width>0 && height>0) presenter.Resize(width,height);
                }
                TranslateMessage(&msg);DispatchMessageW(&msg);continue;
            default:TranslateMessage(&msg); DispatchMessageW(&msg);continue;
            }
            app.engine.modules.ProcessEvent(e);
        }
        bool focused=GetFocus()==hwnd;
        if(focused!=app.engine.input->focused) {
            Events::EventBase e{focused?Events::Type::FocusGained:Events::Type::FocusLost};app.engine.modules.ProcessEvent(e);
        }
        if(app.engine.input->Pressed(VK_ESCAPE)) break;
        if(IsIconic(hwnd)) {WaitMessage();last=Clock::now();continue;}
        auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now-last);
        last+=ms;
        app.update(std::uint32_t(std::min<std::int64_t>(100,ms.count())));app.render();
        presenter.Present(app.canvas);
        std::this_thread::sleep_until(now+std::chrono::milliseconds(16));
    }
    std::cout<<"Vulkan presented="<<presenter.FramesPresented()<<" draw_calls="<<app.canvas.Stats().drawCalls
             <<" readbacks="<<app.canvas.Stats().readbacks<<'\n';
}
#endif
}
int main(int argc,char** argv) try {
    auto folder=fs::absolute(argv[0]).parent_path();
#ifdef _WIN32
    wchar_t executable[32768];
    if(GetModuleFileNameW(nullptr,executable,32768)) folder=fs::path(executable).parent_path();
#endif
    Preview app(folder/"assets");
    const auto version=app.canvas.VulkanVersion();
    std::cout<<"Vulkan "<<(version>>22)<<'.'<<((version>>12)&1023)<<'.'<<(version&4095)<<" | "<<app.canvas.DeviceName()<<'\n';
    if(argc>=2 && std::string_view(argv[1])=="--headless") {
        int count=argc>3?std::stoi(argv[3]):90;
        if(count<1 || count>36000) throw std::invalid_argument("frame count must be in [1, 36000]");
        for(int i=0;i<count;++i) app.update(16);
        app.render();
        app.canvas.SavePNG(argc>2?argv[2]:"frame.png");
        std::cout<<"Rendered after "<<count<<" ticks; "<<app.engine.framework->particles.at("glow.xml").Count()<<" live particles\n";
    } else {
#ifdef _WIN32
        run(app,argc==3 && std::string_view(argv[1])=="--window-frames"?std::max(1,std::stoi(argv[2])):0);
#else
        throw std::runtime_error("use --headless OUTPUT.png outside Windows");
#endif
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<"ege_demo: "<<e.what()<<'\n';return 1;}
