// SPDX-License-Identifier: GPL-3.0-only
// Windows GUI probe. The supplied VST3, not this host, paints the editor and handles its controls.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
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
constexpr ParamID bypass = 5; // Pinned SDK sample's BypassSNA control tag.
constexpr int referenceW = 380, referenceH = 420, targetX = 25, targetY = 318;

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
    bool begun = false, ended = false, performed = false;
    ParamValue last = -1.;
    tresult PLUGIN_API beginEdit(ParamID id) override {
        if (id == bypass) {
            begun = true;
            performed = ended = false;
            std::cout << "beginEdit id=" << id << '\n';
        }
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue value) override {
        if (id == bypass && begun && !ended) {
            performed = true;
            last = value;
            std::cout << "performEdit id=" << id << " normalized=" << value << '\n';
        }
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID id) override {
        if (id == bypass && begun && performed) {
            ended = true;
            std::cout << "endEdit id=" << id << '\n';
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
    bool ci = false, ei = false, attached = false;
    ~Session() {
        if (attached) view->removed();
        if (view) view->setFrame(nullptr);
        view = nullptr;
        if (frame->window && IsWindow(frame->window)) DestroyWindow(frame->window);
        if (ei) {
            controller->setComponentHandler(nullptr);
            controller->terminate();
        }
        if (ci) component->terminate();
    }
};
static LRESULT CALLBACK wndproc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE || msg == WM_DESTROY) {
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
struct Image {
    int w, h;
    std::vector<uint32_t> pixels;
    uint32_t color(int x, int y) const { return pixels.at(y*w+x) & 0xFFFFFFu; }
};
static Image screenshot(HWND window, const char* path) {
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
static void probeDesktop(bool manual) {
    HWND h = CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"STATIC",
        L"Ayaori GDI probe",WS_POPUP|SS_BLACKRECT,12,12,96,56,nullptr,
        nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!h) {
        std::cerr << "WIN32_FAILED CreateWindow error=" << GetLastError() << '\n';
        return;
    }
    ShowWindow(h,SW_SHOW);
    UpdateWindow(h);
    pump(150);
    HDC dc = GetDC(h);
    RECT client{};
    POINT xy{0,0};
    const auto left = RGB(0x15,0x82,0x49);
    const auto right = RGB(0xa6,0x31,0xc3);
    bool drew = dc && GetClientRect(h,&client) && ClientToScreen(h,&xy);
    if (drew) {
        RECT a{0,0,48,56}, b{48,0,96,56};
        HBRUSH la=CreateSolidBrush(left), rb=CreateSolidBrush(right);
        drew = la && rb && FillRect(dc,&a,la) && FillRect(dc,&b,rb);
        if(la) DeleteObject(la);
        if(rb) DeleteObject(rb);
        GdiFlush();
    }
    if (dc) ReleaseDC(h,dc);
    HDC desk = GetDC(nullptr);
    bool painted = drew && desk && GetPixel(desk,xy.x+24,xy.y+24)==left &&
        GetPixel(desk,xy.x+72,xy.y+24)==right;
    if(desk) ReleaseDC(nullptr,desk);
    if (painted) {
        std::cout << "WIN32_WINDOW_OK x=" << xy.x << " y=" << xy.y
                  << " left=158249 right=a631c3" << '\n';
        // Let the Android Activity independently see these two desktop
        // samples via the private X server, not from a Windows BMP file.
        if (manual) pump(7000);
    } else std::cerr << "WIN32_FAILED desktop readback" << '\n';
    DestroyWindow(h);
}

int main(int argc, char** argv) try {
    std::cout << std::unitbuf;
    check(argc == 2 || (argc == 3 && std::string(argv[2]) == "--manual"),
          "usage: editor note-expression-synth.vst3 [--manual]");
    const bool manual = argc == 3;
    SetProcessDPIAware();
    struct Apartment {
        HRESULT setup = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        ~Apartment() { if (SUCCEEDED(setup)) CoUninitialize(); }
    } apartment;
    check(SUCCEEDED(apartment.setup),"COM STA");
    probeDesktop(manual);
    std::cout << "VST_STAGE load" << '\n';
    auto context = owned(new HostApplication);
    std::string error;
    auto module = VST3::Hosting::Module::create(fs::absolute(argv[1]).u8string(),error);
    if (!module) throw std::runtime_error("VST3 module load: " + error);
    const auto& factory = module->getFactory();
    factory.setHostContext(context.get());
    // This bundle registers two processors. The headless class used for
    // audio deliberately has no editor. Select ProcessorWithUIController.
    const VST3::UID processorId(0x41466D9B,0xB0654576,0xB641098F,0x686371B3);
    std::cout << "UI processor: " << processorId.toString() << '\n';
    Session s;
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
    std::cout << "VST_STAGE createView" << '\n';
    s.view = owned(s.controller->createView(ViewType::kEditor));
    check(s.view != nullptr,"IEditController::createView returned null");
    check(s.view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue,
          "no VST3 HWND editor");
    ViewRect size{};
    check(s.view->getSize(&size) == kResultOk && size.getWidth() > 0 && size.getHeight() > 0,
          "initial editor size");
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"AyaoriVst3EditorProof";
    cls.lpfnWndProc = wndproc;
    cls.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    check(RegisterClassW(&cls) != 0,"RegisterClass");
    s.frame->window = CreateWindowExW(WS_EX_TOPMOST,cls.lpszClassName,
        L"Ayaori test | Note Expression Synth",style,20,20,410,460,nullptr,nullptr,cls.hInstance,nullptr);
    HWND window = s.frame->window;
    check(window != nullptr,"CreateWindow");
    check(s.view->setFrame(s.frame.get()) == kResultOk,"setFrame");
    RECT rect{0,0,size.getWidth(),size.getHeight()};
    AdjustWindowRect(&rect,style,FALSE);
    check(SetWindowPos(window,nullptr,0,0,rect.right-rect.left,rect.bottom-rect.top,
          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,"initial editor bounds");
    ShowWindow(window,SW_SHOW);
    SetForegroundWindow(window);
    std::cout << "VST_STAGE attach" << '\n';
    check(s.view->attached(window,kPlatformTypeHWND) == kResultOk,"IPlugView::attached");
    s.attached = true;
    std::cout << "VST_VIEW_ATTACHED width=" << size.getWidth() << " height=" << size.getHeight() << '\n';
    pump(850);
    const double before = s.controller->getParamNormalized(bypass);
    check(before == 0. || before == 1.,"checkbox initial value");
    auto image = screenshot(window,"editor-before.bmp");
    const POINT clickAt{MulDiv(targetX,image.w,referenceW),MulDiv(targetY,image.h,referenceH)};
    POINT desktop = clickAt;
    check(ClientToScreen(window,&desktop) != FALSE,"screen coordinates");
    std::cout << "EDITOR_READY name=Note Expression Synth width=" << image.w << " height=" << image.h
              << " clientX=" << clickAt.x << " clientY=" << clickAt.y << " desktopX="
              << desktop.x << " desktopY=" << desktop.y << " initial=" << before << '\n';
    if (!manual) click(window,clickAt);
    const auto deadline = GetTickCount64() + (manual ? 240000 : 5000);
    while (!s.handler->ended && GetTickCount64() < deadline) pump(40);
    const double after = s.controller->getParamNormalized(bypass);
    check(s.handler->ended && s.handler->last == after && after == 1. - before,
          "click did not complete the VST3 checkbox parameter gesture");
    POINT clear{MulDiv(185,image.w,referenceW),MulDiv(34,image.h,referenceH)};
    if (!manual && ClientToScreen(window,&clear)) SetCursorPos(clear.x,clear.y);
    pump(350);
    const auto changed = screenshot(window,"editor-after.bmp");
    check(changed.w == image.w && changed.h == image.h,"editor size changed on click");
    int changedPixels = 0;
    for (int y = MulDiv(309,image.h,referenceH); y < MulDiv(328,image.h,referenceH); ++y)
        for (int x = MulDiv(14,image.w,referenceW); x < MulDiv(34,image.w,referenceW); ++x)
            changedPixels += image.color(x,y) != changed.color(x,y);
    check(changedPixels >= 6,"checkbox pixels did not change");
    std::cout << "EDITOR_OK parameter=Bypass_Note_Expression id=" << bypass << " before=" << before
              << " after=" << after << " changedCheckboxPixels=" << changedPixels << '\n';
    if (manual) pump(60000); // Hold the real window for the second Android capture.
    return 0;
} catch (const std::exception& e) {
    std::cerr << "EDITOR_FAILED: " << e.what() << '\n';
    return 1;
}
