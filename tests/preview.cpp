#include "overlay.hpp"
#include <GL/gl.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr int width = 560, height = 640;
constexpr LPARAM rightCtrl = 1 | (0x1d << 16) | (1 << 24);
int ctrlEvents = 0;
int charEvents = 0;
int mouseEvents = 0;
HWND window;
HDC dc;
HGLRC host;
vanta::Overlay overlay;

void require(bool ok, const char* description) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s (Win32 error %lu)\n", description, GetLastError());
        std::exit(1);
    }
}

LRESULT CALLBACK hostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN && wp == VK_CONTROL)
        ++ctrlEvents;
    if (msg == WM_CHAR)
        ++charEvents;
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
        ++mouseEvents;
    if (msg == WM_CLOSE) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void setup() {
    WNDCLASSW cls{};
    cls.style = CS_OWNDC;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = hostProc;
    cls.lpszClassName = L"VantaPreview";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    require(RegisterClassW(&cls) != 0, "register class");
    RECT r{0, 0, width, height};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    window = CreateWindowW(cls.lpszClassName, L"Vanta   /   Right Ctrl", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, cls.hInstance, nullptr);
    require(window != nullptr, "create host window");
    dc = GetDC(window);
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    const int index = ChoosePixelFormat(dc, &format);
    require(index && SetPixelFormat(dc, index, &format), "set pixel format");
    host = wglCreateContext(dc);
    require(host && wglMakeCurrent(dc, host), "set host context");
    std::printf("OpenGL: %s\n", glGetString(GL_RENDERER));
}

void frame() {
    glClearColor(.145f, .137f, .187f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    overlay.render(dc);
    require(wglGetCurrentContext() == host && wglGetCurrentDC() == dc, "restore host context");
}

void key(WPARAM code, LPARAM flags = 1) {
    SendMessageW(window, WM_KEYDOWN, code, flags);
    SendMessageW(window, WM_KEYUP, code, flags | 0xc0000000);
}

void present() {
    require(SwapBuffers(dc) && wglGetCurrentContext() == host, "DLL host context");
}

void click(int x, int y, void (*draw)() = frame) {
    const auto pos = MAKELPARAM(x + (width - vanta::Panel::width) / 2, y + (height - vanta::Panel::height) / 2);
    SendMessageW(window, WM_MOUSEMOVE, 0, pos);
    draw();
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, pos);
    draw();
    SendMessageW(window, WM_LBUTTONUP, 0, pos);
    draw();
}

void snapshot(const char* path) {
    RECT r{};
    GetClientRect(window, &r);
    const int stride = (r.right * 3 + 3) & ~3;
    std::vector<unsigned char> pixels(stride * r.bottom);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, r.right, r.bottom, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    require(glGetError() == GL_NO_ERROR, "read preview pixels");
    for (int y = 0; y < r.bottom; ++y)
        for (int i = y * stride; i < y * stride + r.right * 3; i += 3)
            std::swap(pixels[i], pixels[i+2]);
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = r.right;
    info.biHeight = r.bottom;
    info.biPlanes = 1;
    info.biBitCount = 24;
    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(info) + sizeof(header);
    header.bfSize = header.bfOffBits + static_cast<DWORD>(pixels.size());
    auto* file = std::fopen(path, "wb");
    require(file != nullptr, "open preview image");
    std::fwrite(&header, sizeof(header), 1, file);
    std::fwrite(&info, sizeof(info), 1, file);
    std::fwrite(pixels.data(), 1, pixels.size(), file);
    require(std::fclose(file) == 0, "save preview image");
}

void test(const char* path, const char* smallPath) {
    frame();
    glReadBuffer(GL_BACK);
    unsigned char background[4]{};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, background);
    const auto& panel = overlay.panel();
    key(VK_CONTROL, rightCtrl & ~(1 << 24));
    require(!panel.visible && ctrlEvents == 1, "left Ctrl passes through");
    SendMessageW(window, WM_RBUTTONDOWN, MK_RBUTTON, 0);
    key(VK_CONTROL, rightCtrl);
    SendMessageW(window, WM_KEYDOWN, VK_CONTROL, rightCtrl | (1 << 30));
    frame();
    require(panel.visible && ctrlEvents == 1, "right Ctrl toggles once per press");
    SendMessageW(window, WM_RBUTTONUP, 0, 0);
    require(mouseEvents == 2, "release a game button held before opening");
    unsigned char pixel[4]{};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    require(pixel[0] < background[0] && pixel[2] > pixel[0] &&
            pixel[2] - pixel[0] < background[2] - background[0], "translucent gray backdrop");
    const int crossX = (width - vanta::Panel::width) / 2 + 313;
    const int crossY = (height - vanta::Panel::height) / 2 + 26;
    glReadPixels(crossX, height - 1 - crossY, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    require(pixel[0] > 200 && pixel[1] < 100 && pixel[2] < 100, "red X at rest");
    glReadPixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    require(pixel[0] == 15 && pixel[1] == 14 && pixel[2] == 18, "panel rendered in host back buffer");
    const int before = mouseEvents;
    click(92, 79);
    SendMessageW(window, WM_RBUTTONDOWN, MK_RBUTTON, 0);
    SendMessageW(window, WM_RBUTTONUP, 0, 0);
    SendMessageW(window, WM_MBUTTONDOWN, MK_MBUTTON, 0);
    SendMessageW(window, WM_MBUTTONUP, 0, 0);
    SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
    require(mouseEvents == before, "panel owns movement, click, and scroll");
    click(33, 157);
    click(80, 313);
    click(145, 367);
    require(panel.left.enabled && panel.breakBlocks && panel.blocks && panel.throwables, "enable options");
    click(86, 184);
    click(33, 340);
    click(105, 235);
    require(panel.inventory && panel.buckets && panel.right.enabled, "other options");
    click(86, 184);
    click(33, 340);
    click(105, 235);
    click(20, 111);
    click(324, 267);
    require(panel.left.cps == 0 && panel.right.cps == 20, "slider endpoints");
    click(202, 111);
    click(142, 267);
    require(panel.left.cps == 12 && panel.right.cps == 8, "independent sliders");
    click(298, 79);
    key('R');
    require(panel.left.bind == ImGuiKey_R, "bind key");
    click(298, 235);
    key(VK_ESCAPE);
    require(panel.visible && !panel.binding && !panel.right.bind, "cancel binding");
    SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(15, 15));
    frame();
    if (path)
        snapshot(path);
    key(VK_CONTROL, rightCtrl);
    key('R');
    require(!panel.visible && !panel.left.enabled, "hidden toggle key");
    frame();
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    require(std::memcmp(pixel, background, 3) == 0, "hiding restores the game background");
    key(VK_CONTROL, rightCtrl);
    frame();
    click(298, 235);
    key('R');
    require(!panel.left.bind && panel.right.bind == ImGuiKey_R, "move binding");
    click(298, 235);
    key(VK_DELETE);
    require(!panel.right.bind, "clear binding");
    require(!panel.unloadRequested, "Right Ctrl keeps Vanta loaded");
    SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(190, 235));
    SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(190, 235));
    frame();
    key(VK_CONTROL, rightCtrl);
    require(!panel.visible && GetCapture() != window, "close during drag releases mouse");
    key(VK_CONTROL, rightCtrl);
    frame();
    click(202, 111);
    require(panel.left.cps == 12, "slider works after interrupted drag");
    SendMessageW(window, WM_KILLFOCUS, 0, 0);
    require(!panel.visible, "focus loss");
    key(VK_CONTROL, rightCtrl);
    RECT initial{};
    GetWindowRect(window, &initial);
    SetWindowPos(window, nullptr, 0, 0, 440, 380, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
    frame();
    if (smallPath)
        snapshot(smallPath);
    key(VK_ESCAPE);
    require(!panel.visible && !panel.unloadRequested && panel.right.cps == 8, "resize and escape");
    SetWindowPos(window, nullptr, 0, 0, initial.right-initial.left, initial.bottom-initial.top,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
    key(VK_CONTROL, rightCtrl);
    frame();
    click(313, 26);
    require(!panel.visible && panel.unloadRequested, "X requests unload");
    frame();
    key(VK_CONTROL, rightCtrl);
    require(!panel.visible && ctrlEvents == 2, "X detaches and stays detached");
}

void testLibrary() {
    // Exercise a modern core-profile host where the driver supports one.
    using CreateContext = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
    auto create = reinterpret_cast<CreateContext>(wglGetProcAddress("wglCreateContextAttribsARB"));
    if (create) {
        constexpr int major = 0x2091, minor = 0x2092, profile = 0x9126, core = 1;
        const int attributes[] = {major, 3, minor, 3, profile, core, 0};
        if (const auto modern = create(dc, nullptr, attributes)) {
            require(wglMakeCurrent(dc, modern), "switch to core profile");
            wglDeleteContext(host);
            host = modern;
        }
    }
    std::printf("Host: %s\n", glGetString(GL_VERSION));
    // Exercise the release DLL inside this test program only.
    require(LoadLibraryW(L"vanta.dll") != nullptr, "load local vanta.dll");
    for (int i = 0; i < 200; ++i) {
        Sleep(10);
        SwapBuffers(dc);
        const int before = ctrlEvents;
        key(VK_CONTROL, rightCtrl);
        if (ctrlEvents == before) {
            require(SwapBuffers(dc) && wglGetCurrentContext() == host, "DLL frame");
            SendMessageW(window, WM_CHAR, 'A', 1);
            require(charEvents == 0, "DLL panel active");
            key(VK_CONTROL, rightCtrl);
            require(SwapBuffers(dc) && wglGetCurrentContext() == host, "DLL hidden frame");
            SendMessageW(window, WM_CHAR, 'A', 1);
            require(charEvents == 1, "DLL returns input to host");
            key(VK_CONTROL, rightCtrl);
            present();
            const int mouseBefore = mouseEvents;
            click(313, 26, present);
            require(mouseEvents == mouseBefore, "X click stays in overlay");
            for (int j = 0; j < 200 && GetModuleHandleW(L"vanta.dll"); ++j)
                Sleep(10);
            require(!GetModuleHandleW(L"vanta.dll"), "X unloads the DLL");
            present();
            key(VK_CONTROL, rightCtrl);
            SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(15, 15));
            require(ctrlEvents == before + 1 && mouseEvents == mouseBefore + 1, "host owns input after unload");
            return;
        }
    }
    require(false, "DLL presentation callback");
}

void preview() {
    ShowWindow(window, SW_SHOW);
    frame();
    key(VK_CONTROL, rightCtrl);
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        frame();
        if (overlay.panel().unloadRequested)
            return;
        SwapBuffers(dc);
        Sleep(10);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 1)
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setup();
    if (argc > 1 && std::strcmp(argv[1], "--test") == 0)
        test(argc > 2 ? argv[2] : nullptr, argc > 3 ? argv[3] : nullptr);
    else if (argc > 1 && std::strcmp(argv[1], "--test-dll") == 0) {
        for (int i = 0; i < 3; ++i) {
            charEvents = 0;
            testLibrary();
        }
    } else {
        preview();
    }
    DestroyWindow(window);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(host);
    std::puts("OK");
}
