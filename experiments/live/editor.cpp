// SPDX-License-Identifier: GPL-3.0-only
// Windows GUI probe. The supplied VST3, not this host, paints the editor and handles its controls.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/connectionproxy.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include "reply_pipe.h"
#include "state_buffer.h"
#include <cstdlib>
#include <memory>
#include <thread>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
constexpr ParamID bypass = ayaori::probe::bypassSNA; // Pinned SDK sample's BypassSNA control tag.
// These are instrument-specific acceptance tests, not generic coordinates.
// The control belongs entirely to the unmodified VST3.
struct Fixture {
    const wchar_t* caption;
    const char* name;
    const char* parameter;
    int width, height, x, y;
};
constexpr Fixture synthFixture{L"Ayaori test | Note Expression Synth",
    "Note Expression Synth", "Bypass_Note_Expression", 380,420,25,318};
// Dexed 1.1.1: PluginEditor.cpp places GlobalEditor at (2,436).
// GlobalEditor.cpp places the 48x26 Mono Mode switch at (249,65).
constexpr Fixture dexedFixture{L"Ayaori test | Dexed", "Dexed", "Mono_Mode",866,674,275,514};

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template <typename I> struct Interface : I {
    uint32 count = 1;
    tresult PLUGIN_API queryInterface(const TUID id, void** out) override {
        if (!out) return kInvalidArgument;
        *out = nullptr;
        if (!FUnknownPrivate::iidEqual(id,I::iid) && !FUnknownPrivate::iidEqual(id,FUnknown::iid))
            return kNoInterface;
        *out = static_cast<I*>(this);
        addRef();
        return kResultOk;
    }
    uint32 PLUGIN_API addRef() override { return ++count; }
    uint32 PLUGIN_API release() override {
        auto after = --count;
        if (!after) delete this;
        return after;
    }
    virtual ~Interface() = default;
};
struct Handler : Interface<IComponentHandler> {
    ParamID target = bypass;
    bool begun = false, ended = false, performed = false;
    ParamValue last = -1.;
    ayaori::probe::Transport transport;
    tresult PLUGIN_API beginEdit(ParamID id) override {
        if (id == target) {
            begun = true;
            performed = ended = false;
            std::cerr << "beginEdit id=" << id << '\n';
        }
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue value) override {
        if (id == target && begun && !ended) {
            performed = true;
            last = value;
            std::cerr << "performEdit id=" << id << " normalized=" << value << '\n';
        }
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID id) override {
        if (id == target && begun && performed) {
            ended = true;
            if (last == 0. || last == 1.) transport.value.store(int(last));
            std::cerr << "endEdit id=" << id << '\n';
        }
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};
constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
struct Frame : Interface<IPlugFrame> {
    HWND window = nullptr;
    bool resizing = false;
    tresult PLUGIN_API resizeView(IPlugView* view, ViewRect* size) override {
        if (!window || !view || !size || resizing ||
            size->getWidth() <= 0 || size->getHeight() <= 0 || size->getWidth() > 8192 ||
            size->getHeight() > 8192)
            return kInvalidArgument;
        RECT rect{0,0,size->getWidth(),size->getHeight()};
        AdjustWindowRect(&rect,style,FALSE);
        resizing = true;
        const auto resized = SetWindowPos(window,nullptr,0,0,rect.right-rect.left,
            rect.bottom-rect.top,SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        const auto result = resized ? view->onSize(size) : kResultFalse;
        resizing = false;
        return result;
    }
};
struct Session {
    IPtr<IComponent> component;
    IPtr<IEditController> controller;
    IPtr<Handler> handler = owned(new Handler);
    IPtr<Frame> frame = owned(new Frame);
    IPtr<IPlugView> view;
    IPtr<ConnectionProxy> componentLink, controllerLink;
    // JUCE exposes its UI through a separate controller, which must
    // connect to the processor before it can create its own editor.
    void link() {
        FUnknownPtr<IConnectionPoint> processor(component.get()), ui(controller.get());
        check(processor && ui,"missing VST3 controller connection");
        componentLink=owned(new ConnectionProxy(processor.get()));
        controllerLink=owned(new ConnectionProxy(ui.get()));
        check(componentLink->connect(ui.get())==kResultOk &&
              controllerLink->connect(processor.get())==kResultOk,
              "connecting VST3 controller");
    }
    bool ci = false, ei = false, attached = false;
    bool detach() {
        bool ok = !attached || view->removed()==kResultOk;
        attached = false;
        if (view) view->setFrame(nullptr);
        view = nullptr;
        if (frame->window && IsWindow(frame->window))
            ok = DestroyWindow(frame->window) && !IsWindow(frame->window) && ok;
        frame->window = nullptr;
        return ok;
    }
    bool terminate() {
        bool ok=detach();
        if (componentLink) componentLink->disconnect();
        if (controllerLink) controllerLink->disconnect();
        componentLink=nullptr;
        controllerLink=nullptr;
        if(ei) {
            controller->setComponentHandler(nullptr);
            ok=controller->terminate()==kResultOk && ok;
            ei=false;
        }
        controller=nullptr;
        if(ci) {
            ok=component->terminate()==kResultOk && ok;
            ci=false;
        }
        component=nullptr;
        return ok;
    }
    ~Session() { terminate(); }
};
static LRESULT CALLBACK wndproc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}
static void pump(unsigned duration) {
    const auto end = GetTickCount64() + duration;
    do {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            check(msg.message != WM_QUIT,"host window closed");
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    } while (GetTickCount64() < end);
}
// Keep the window's thread pumping while the SAME component processes
// events. Blocking pipe reads/writes happen only on this private worker.
// The separate Android process or Python driver owns the wall-clock timeout.
struct Playback {
    ayaori::probe::LiveBus bus;
    std::atomic<bool> done{false};
    std::exception_ptr failure;
    std::thread worker;

    Playback(Session& s,bool dexed,bool recalled=false)
        : bus(*s.component.get(),dexed?ayaori::probe::Instrument::Dexed:
              ayaori::probe::Instrument::NoteExpressionSynth,s.handler->target,recalled) {
        bus.configure();
    }
    void start(Session& s,std::FILE* replies) {
        check(!worker.joinable() && !done.load(),"duplicate processing start");
        worker=std::thread([this,&s,replies]{
            try { bus.serve(&s.handler->transport,replies); }
            catch (...) { failure=std::current_exception(); }
            done.store(true);
        });
    }
    void poll() {
        if (done.load() && failure) std::rethrow_exception(failure);
    }
    void finish(ULONGLONG deadline) {
        while (!done.load() && GetTickCount64()<deadline) pump(25);
        check(done.load(),"live worker timeout");
        worker.join();
        poll();
    }
    ~Playback() {
        if (!worker.joinable()) return;
        // A broken UI cannot safely tear down while process() or a pipe
        // read is outstanding. Fail this isolated test worker, not the DAW.
        if (!done.load()) {
            std::cerr << "DUPLEX_ABORT editor failed with an active worker" << std::endl;
            std::_Exit(2);
        }
        worker.join();
    }
};
struct Image {
    int w, h;
    std::vector<uint32_t> pixels;
    uint32_t color(int x, int y) const { return pixels.at(y*w+x) & 0xFFFFFFu; }
};
static Image desktopPixels(HWND window) {
    POINT start{};
    RECT rect{};
    check(ClientToScreen(window,&start) && GetClientRect(window,&rect),"client bounds");
    const int w = rect.right, h = rect.bottom;
    check(w >= 100 && h >= 100 && w <= 8192 && h <= 8192,"unexpected client area");
    HDC screen = GetDC(nullptr);
    check(screen != nullptr,"GetDC(desktop)");
    HDC copy = CreateCompatibleDC(screen);
    if (!copy) { ReleaseDC(nullptr,screen); throw std::runtime_error("CreateCompatibleDC"); }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    Image image{w,h,std::vector<uint32_t>(static_cast<size_t>(w)*h)};
    bool copied = false;
    if (bitmap && bits) {
        const auto old = SelectObject(copy,bitmap);
        copied = BitBlt(copy,0,0,w,h,screen,start.x,start.y,SRCCOPY | CAPTUREBLT) != FALSE;
        if (copied) {
            GdiFlush();
            std::copy_n(static_cast<const uint32_t*>(bits),image.pixels.size(),image.pixels.begin());
        }
        SelectObject(copy,old);
    }
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(copy);
    ReleaseDC(nullptr,screen);
    check(copied,"desktop BitBlt");
    return image;
}
static Image screenshot(HWND window, const fs::path& path) {
    auto image = desktopPixels(window);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = image.w;
    info.bmiHeader.biHeight = -image.h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    std::set<uint32_t> colors;
    for (auto v : image.pixels) {
        colors.insert(v & 0xFFFFFFu);
        if(colors.size() >= 32) break;
    }
    check(colors.size() >= 32,"uniform/blank editor capture");
    BITMAPFILEHEADER header{};
    header.bfType=0x4D42;
    header.bfOffBits=sizeof(header) + sizeof(info.bmiHeader);
    header.bfSize=header.bfOffBits+static_cast<DWORD>(image.pixels.size()*4);
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.write(reinterpret_cast<const char*>(&header),sizeof(header));
    out.write(reinterpret_cast<const char*>(&info.bmiHeader),sizeof(info.bmiHeader));
    out.write(reinterpret_cast<const char*>(image.pixels.data()),4*image.pixels.size());
    out.close();
    return image;
}
static void click(HWND window, POINT at) {
    check(ClientToScreen(window,&at) && SetCursorPos(at.x,at.y),"position cursor");
    pump(80);
    HWND hit = WindowFromPoint(at);
    check(hit == window || IsChild(window,hit),"editor click is obscured");
    INPUT mouse[2]{};
    mouse[0].type = mouse[1].type = INPUT_MOUSE;
    mouse[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    mouse[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    check(SendInput(2,mouse,sizeof(INPUT)) == 2,"SendInput(mouse)");
}
// Distinguish translator/desktop failures from VST failures. This small
// probe is destroyed before LoadLibraryW. It is not a plug-in screenshot.
static LRESULT CALLBACK probeProc(HWND h,UINT message,WPARAM wp,LPARAM lp) {
    if (message != WM_PAINT) return DefWindowProcW(h,message,wp,lp);
    PAINTSTRUCT paint{};
    HDC dc=BeginPaint(h,&paint);
    RECT a{0,0,48,100}, b{48,0,100,100};
    HBRUSH left=CreateSolidBrush(RGB(0x15,0x82,0x49));
    HBRUSH right=CreateSolidBrush(RGB(0xa6,0x31,0xc3));
    if(dc && left && right) {
        FillRect(dc,&a,left);
        FillRect(dc,&b,right);
    }
    if(left) DeleteObject(left);
    if(right) DeleteObject(right);
    EndPaint(h,&paint);
    return 0;
}
static void probeDesktop(bool manual) {
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=probeProc;
    cls.lpszClassName=L"AyaoriDesktopProbe";
    if(!RegisterClassW(&cls)) {
        std::cerr << "WIN32_FAILED RegisterClass error=" << GetLastError() << '\n';
        return;
    }
    HWND h = CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,cls.lpszClassName,
        L"Ayaori GDI probe",WS_POPUP,12,12,100,100,nullptr,nullptr,cls.hInstance,nullptr);
    if (!h) {
        std::cerr << "WIN32_FAILED CreateWindow error=" << GetLastError() << '\n';
        return;
    }
    ShowWindow(h,SW_SHOW);
    UpdateWindow(h);
    POINT xy{0,0};
    bool painted=false;
    uint32_t left=0,right=0;
    for(int attempt=0;attempt<15 && !painted;++attempt) {
        // Wine may still be presenting an earlier X11 frame. Use a
        // normal WM_PAINT and the same desktop BitBlt as the real editor.
        pump(100);
        try {
            auto image=desktopPixels(h);
            left=image.color(24,24);
            right=image.color(72,24);
            xy={0,0};
            painted=left==0x158249 && right==0xa631c3 && ClientToScreen(h,&xy);
        } catch(const std::exception& error) {
            std::cerr << "WIN32_READBACK " << error.what() << '\n';
            break;
        }
    }
    if (painted) {
        std::cerr << "WIN32_WINDOW_OK x=" << xy.x << " y=" << xy.y
                  << " left=158249 right=a631c3" << '\n';
        // Let the Android Activity independently see these two desktop
        // samples via the private X server, not from a Windows BMP file.
        if (manual) pump(7000);
    } else std::cerr << "WIN32_FAILED desktop readback left=" << std::hex << left
                     << " right=" << right << std::dec << '\n';
    DestroyWindow(h);
    UnregisterClassW(cls.lpszClassName,cls.hInstance);
}

// Read the actual normalized boolean parameter, never silently assume a
// numeric ID from another plug-in or a specific JUCE parameter list order.
static ParamID monoMode(IEditController& controller,bool announce) {
    const auto count=controller.getParameterCount();
    check(count>0 && count<=65536,"Dexed parameter count");
    constexpr char16_t name[]=u"Mono Mode";
    ParamID requested=kNoParamId;
    for(int32 i=0;i<count;++i) {
        ParameterInfo info{};
        check(controller.getParameterInfo(i,info)==kResultOk,"getParameterInfo");
        if (!std::equal(std::begin(name),std::end(name),info.title)) continue;
        check(requested==kNoParamId && info.stepCount==1,"unexpected Mono Mode parameter");
        requested=info.id;
    }
    check(requested!=kNoParamId,"Mono Mode parameter not found");
    if (announce) std::cerr << "DEXED_CONTROLLER params=" << count << " mono_id=" << requested << '\n';
    return requested;
}
static HWND attach(Session& s,const WNDCLASSW& cls,const Fixture& fixture) {
    std::cerr << "VST_STAGE createView" << '\n';
    s.view = owned(s.controller->createView(ViewType::kEditor));
    check(s.view != nullptr,"IEditController::createView returned null");
    check(s.view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue,
          "no VST3 HWND editor");
    ViewRect size{};
    check(s.view->getSize(&size) == kResultOk && size.getWidth() > 0 && size.getHeight() > 0,
          "initial editor size");
    s.frame->window = CreateWindowExW(WS_EX_TOPMOST,cls.lpszClassName,
        fixture.caption,style,8,8,410,460,nullptr,nullptr,cls.hInstance,nullptr);
    HWND window = s.frame->window;
    check(window != nullptr,"CreateWindow");
    check(s.view->setFrame(s.frame.get()) == kResultOk,"setFrame");
    RECT rect{0,0,size.getWidth(),size.getHeight()};
    AdjustWindowRect(&rect,style,FALSE);
    check(SetWindowPos(window,nullptr,0,0,rect.right-rect.left,rect.bottom-rect.top,
          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,"initial editor bounds");
    ShowWindow(window,SW_SHOW);
    SetForegroundWindow(window);
    std::cerr << "VST_STAGE attach" << '\n';
    check(s.view->attached(window,kPlatformTypeHWND) == kResultOk,"IPlugView::attached");
    s.attached = true;
    std::cerr << "VST_VIEW_ATTACHED width=" << size.getWidth() << " height=" << size.getHeight() << '\n';
    pump(850);
    return window;
}
static int checkboxDelta(const Image& a,const Image& b,const Fixture& f) {
    check(a.w == b.w && a.h == b.h,"editor size changed");
    int changed = 0;
    for (int y = MulDiv(f.y-9,a.h,f.height); y < MulDiv(f.y+10,a.h,f.height); ++y)
        for (int x = MulDiv(f.x-11,a.w,f.width); x < MulDiv(f.x+9,a.w,f.width); ++x)
            changed += a.color(x,y) != b.color(x,y);
    return changed;
}

// Hold one ordinary Wine client while Explorer creates the desktop. This
// is an app-private, single-run handshake. Do not initialize COM or touch
// USER32 until the shell has seen the desktop message loop.
static void markClient(const wchar_t* path) {
    HANDLE joined=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(joined!=INVALID_HANDLE_VALUE,"could not mark the editor ready");
    CloseHandle(joined);
}
static void awaitDesktop() {
    std::cerr << "WIN32_AWAIT_DESKTOP pid=" << GetCurrentProcessId() << '\n';
    markClient(L"W:\\editor.waiting");
    const auto until=GetTickCount64()+900000;
    while(GetFileAttributesW(L"W:\\desktop.ready")==INVALID_FILE_ATTRIBUTES) {
        check(GetTickCount64()<until,"desktop handshake timed out");
        Sleep(500);
    }
    std::cerr << "WIN32_OPEN_DESKTOP" << '\n';
    const HWND desktop=GetDesktopWindow();
    DWORD owner=0;
    const DWORD thread=GetWindowThreadProcessId(desktop,&owner);
    std::cerr << "WIN32_DESKTOP hwnd=" << desktop << " owner=" << owner
              << " thread=" << thread << " client=" << GetCurrentProcessId() << '\n';
    check(desktop && owner && thread,"no desktop owner");
    markClient(L"W:\\desktop.joined");
}

int main(int argc, char** argv) try {
    std::cerr << std::unitbuf;
    const std::string mode = argc==3 ? argv[2] : "";
    const bool dexedLive = mode=="--dexed-live" || mode=="--android-dexed-live" || mode=="--dexed-control";
    const bool dexed = dexedLive || mode=="--dexed-window" || mode=="--android-dexed-window";
    const auto& fixture = dexed ? dexedFixture : synthFixture;
    const bool android = mode=="--android-dexed-live" || mode=="--android" || mode=="--android-live" || mode=="--android-dexed-window";
    const bool manual = android || mode=="--manual";
    const bool control = mode=="--live-control" || mode=="--dexed-control";
    const bool live = dexedLive || control || mode=="--live" || mode=="--android-live";
    check(argc==2 || (argc==3 && (manual || live || dexed)),
          "usage: editor plugin.vst3 [--manual|--android|--live|--android-live|--live-control|--dexed-window|--android-dexed-window|--dexed-live|--android-dexed-live|--dexed-control]");
    if (live) ayaori::probe::binaryPipes();
    ayaori::probe::ReplyFile replies(dexedLive?ayaori::probe::reserveReplies():nullptr);
    if (android) awaitDesktop();
    // Windows CI captures into its requested working directory. The Android
    // Activity verifies the private worker's screen readback on its work drive.
    const auto pluginPath = fs::absolute(argv[1]);
    if (manual) fs::current_path(pluginPath.parent_path());
    // A module may set the process working directory (Dexed does so in
    // DXLookNFeel). Its data directory must never become our evidence sink.
    const auto evidence=fs::current_path();
    SetProcessDPIAware();
    struct Apartment {
        HRESULT setup = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        void close() {
            if(SUCCEEDED(setup)) CoUninitialize();
            setup=E_FAIL;
        }
        ~Apartment() { close(); }
    } apartment;
    check(SUCCEEDED(apartment.setup),"COM STA");
    probeDesktop(manual);
    std::cerr << "VST_STAGE load" << '\n';
    auto context = owned(new HostApplication);
    std::string error;
    auto module = VST3::Hosting::Module::create(pluginPath.u8string(),error);
    if (!module) throw std::runtime_error("VST3 module load: " + error);
    const auto& factory = module->getFactory();
    factory.setHostContext(context.get());
    // This bundle registers two processors. The headless class used for
    // audio deliberately has no editor. Select ProcessorWithUIController.
    const VST3::UID expressionId(0x41466D9B,0xB0654576,0xB641098F,0x686371B3);
    const VST3::UID dexedId(0xABCDEF01,0x9182FAEB,0x44475342,0x44657864);
    const auto& processorId=dexed ? dexedId : expressionId;
    if (dexed) {
        bool ok=false;
        for(const auto& cls:factory.classInfos())
            if(cls.category()==kVstAudioEffectClass && cls.ID()==processorId &&
               cls.name()=="Dexed" && cls.version()=="1.1.1") ok=true;
        check(ok && factory.info().vendor()=="Digital Suburban","unexpected Dexed module");
    }
    auto openSession=[&](bool announce) {
        auto instance=std::make_unique<Session>();
        Session& s=*instance;
        s.component = factory.createInstance<IComponent>(processorId);
        check(s.component != nullptr,"reference VST3 component not found");
        check(s.component->initialize(context.get()) == kResultOk,"component initialize");
        s.ci = true;
        TUID id{};
        check(s.component->getControllerClassId(id) == kResultOk,"controller class ID");
        s.controller = factory.createInstance<IEditController>(VST3::UID(id));
        check(s.controller != nullptr,"controller factory");
        check(s.controller->initialize(context.get()) == kResultOk,"controller initialize");
        s.ei = true;
        check(s.controller->setComponentHandler(s.handler.get()) == kResultOk,"setComponentHandler");
        if (dexed) {
            s.link();
            s.handler->target=monoMode(*s.controller.get(),announce);
        }
        return instance;
    };
    auto original=openSession(true);
    Session& s=*original;
    std::cerr << "UI processor: " << processorId.toString() << '\n';
    const ParamID target=s.handler->target;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"AyaoriVst3EditorProof";
    cls.lpfnWndProc = wndproc;
    cls.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    check(RegisterClassW(&cls) != 0,"RegisterClass");
    // Keep the module and STA alive through pending view destruction.
    // A successful removed() alone is not evidence the process can exit.
    auto finishSession=[](std::unique_ptr<Session>& instance,const char* name) {
        pump(150);
        check(instance->terminate(),"VST3 terminate failed");
        instance.reset();
        std::cerr << "VST_SESSION_CLOSED " << name << '\n';
    };
    auto finishHost=[&] {
        check(UnregisterClassW(cls.lpszClassName,cls.hInstance)!=FALSE,"active host windows");
        // Finish dispatching deferred work while the DLL is still loaded.
        pump(150);
        module.reset();
        std::cerr << "VST_MODULE_RELEASED" << '\n';
        context=nullptr;
        apartment.close();
        std::cerr << "VST_HOST_CLOSED" << '\n';
        return 0;
    };
    HWND window = attach(s,cls,fixture);
    const double before = s.controller->getParamNormalized(target);
    check(before == 0. || before == 1.,"checkbox initial value");
    auto image = screenshot(window,evidence/"editor-before.bmp");
    check(!dexed || (before==0. && image.w==fixture.width && image.h==fixture.height),
          "unexpected initial Dexed profile");
    const POINT clickAt{MulDiv(fixture.x,image.w,fixture.width),MulDiv(fixture.y,image.h,fixture.height)};
    POINT desktop = clickAt;
    check(ClientToScreen(window,&desktop) != FALSE,"screen coordinates");
    std::cerr << "EDITOR_READY name=" << fixture.name << " width=" << image.w << " height=" << image.h
              << " clientX=" << clickAt.x << " clientY=" << clickAt.y << " desktopX="
              << desktop.x << " desktopY=" << desktop.y << " initial=" << before << '\n';
    std::unique_ptr<Playback> playback;
    const auto deadline = GetTickCount64() + (manual ? 300000 : live ? 45000 : 5000);
    if (live) {
        check(before==0.,"expected initially inactive switch");
        playback=std::make_unique<Playback>(s,dexed);
        playback->start(s,dexedLive?replies.get():stdout);
        while (s.handler->transport.completed.load()<14 && GetTickCount64()<deadline) {
            playback->poll();
            check(!playback->done.load(),"early audio worker exit");
            pump(25);
        }
        check(s.handler->transport.completed.load()>=14,"audio did not start");
        std::cerr << "DUPLEX_ARMED batches=" << s.handler->transport.completed.load() << '\n';
        if (control) {
            playback->finish(deadline);
            playback.reset();
            check(!s.handler->begun && s.controller->getParamNormalized(target)==0.,
                  "negative control received a gesture");
            check(s.detach(),"control did not detach");
            std::cerr << "DUPLEX_CONTROL_OK unchanged=0" << '\n';
            finishSession(original,"original");
            return finishHost();
        }
    }
    if (!manual) click(window,clickAt);
    while (!s.handler->ended && GetTickCount64()<deadline) {
        if (playback) {
            playback->poll();
            check(!playback->done.load(),"audio finished before the gesture");
        }
        pump(40);
    }
    const double after = s.controller->getParamNormalized(target);
    check(s.handler->ended && s.handler->last == after && after == 1. - before,
          "click did not complete the VST3 checkbox parameter gesture");
    POINT clear{MulDiv(185,image.w,fixture.width),MulDiv(34,image.h,fixture.height)};
    if (ClientToScreen(window,&clear)) SetCursorPos(clear.x,clear.y);
    pump(350);
    auto changed = screenshot(window,evidence/"editor-after.bmp");
    int changedPixels = checkboxDelta(image,changed,fixture);
    if (dexed && changedPixels<6) {
        // A virtual X screen can have no functioning DXGI vblank. The
        // JUCE GDI peer defers invalidation until a vblank. Invalidate
        // the actual child HWNDs *after* the real gesture completed.
        // This performs no drawing and never writes a parameter.
        check(RedrawWindow(window,nullptr,nullptr,
                RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN)!=FALSE,"request child repaint");
        pump(350);
        changed=screenshot(window,evidence/"editor-after.bmp");
        changedPixels=checkboxDelta(image,changed,fixture);
        std::cerr << "DEXED_WM_PAINT changed=" << changedPixels << '\n';
    }
    check(changedPixels >= 6,"checkbox pixels did not change");
    std::cerr << "EDITOR_OK parameter=" << fixture.parameter << " id=" << target << " before=" << before
              << " after=" << after << " changedCheckboxPixels=" << changedPixels << '\n';
    if (playback) {
        playback->finish(deadline);
        playback.reset();
        std::cerr << "DUPLEX_END batches=" << s.handler->transport.completed.load() << '\n';
    }
    if (manual) pump(60000); // Hold the real window for the second Android capture.
    check(s.detach(),"first editor did not detach");
    std::cerr << "VST_VIEW_REMOVED cycle=1" << '\n';
    pump(150);
    HWND replacement=attach(s,cls,fixture);
    check(s.controller->getParamNormalized(target)==after,"lost parameter when reopening");
    const auto reopened=screenshot(replacement,evidence/"editor-reopened.bmp");
    const int stillChanged=checkboxDelta(image,reopened,fixture);
    const int drift=checkboxDelta(changed,reopened,fixture);
    check(stillChanged>=6 && drift<stillChanged,"checkbox did not persist across reopen");
    std::cerr << "REOPEN_OK normalized=" << after << " changed=" << stillChanged
              << " drift=" << drift << '\n';
    check(s.detach(),"second editor did not detach");
    std::cerr << "VST_VIEW_REMOVED cycle=2" << '\n';
    if(live) {
        // Reopening a view above only tested HWND lifetime. For state
        // recall, destroy the complete session after processing stopped.
        // No parameter or gesture is sent to the replacement.
        ayaori::probe::SavedState saved;
        saved.capture(*s.component.get(),*s.controller.get());
        std::cerr << "STATE_CAPTURED processor_bytes=" << saved.processor->size()
                  << " controller_bytes=" << saved.ui->size() << '\n';
        const bool verifyAudio=s.handler->transport.recallRequested.load();
        finishSession(original,"original");
        auto fresh=openSession(false);
        check(fresh->handler->target==target && fresh->controller->getParamNormalized(target)==before,
              "fresh instance must start with the unchanged switch");
        // VST3 allows setState in Activated on the UI thread. Dexed
        // clears its internal command queue in prepareToPlay. Loading
        // before activation left the box checked but the sound polyphonic.
        auto restoredBus=std::make_unique<Playback>(*fresh,dexed,true);
        saved.restore(*fresh->component.get(),*fresh->controller.get());
        check(fresh->controller->getParamNormalized(target)==after,"lost restored switch");
        HWND restored=attach(*fresh,cls,fixture);
        const auto pixels=screenshot(restored,evidence/"editor-restored.bmp");
        const int difference=checkboxDelta(image,pixels,fixture);
        const int offset=checkboxDelta(changed,pixels,fixture);
        check(difference>=6 && offset<difference && !fresh->handler->begun &&
              fresh->controller->getParamNormalized(target)==after,"missing restored checkbox");
        check(fresh->detach(),"restored view did not detach");
        std::cerr << "STATE_RECALLED id=" << target << " before=" << before << " after=" << after
                  << " changed=" << difference << " drift=" << offset << '\n';
        if(verifyAudio) {
            restoredBus->start(*fresh,dexedLive?replies.get():stdout);
            restoredBus->finish(GetTickCount64()+(manual?180000:30000));
            check(!fresh->handler->begun && fresh->controller->getParamNormalized(target)==after,
                  "gesture or parameter change during recall");
        }
        restoredBus.reset();
        finishSession(fresh,"restored");
    } else {
        finishSession(original,"original");
    }
    return finishHost();
} catch (const std::exception& e) {
    std::cerr << "EDITOR_FAILED: " << e.what() << '\n';
    return 1;
}
