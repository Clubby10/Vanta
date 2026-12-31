#include "overlay.hpp"

#include <commctrl.h>
#include <imgui_impl_opengl2.h>
#include <imgui_impl_win32.h>
#include <algorithm>
#include <cmath>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
extern IMGUI_IMPL_API ImGuiKey ImGui_ImplWin32_KeyEventToImGuiKey(WPARAM, LPARAM);

namespace vanta {
namespace {

// A separate compatibility context keeps both the old LWJGL fixed pipeline
// and modern core-profile Minecraft state entirely out of ImGui's renderer.
class ContextScope {
    HDC previousDC = wglGetCurrentDC();
    HGLRC previous = wglGetCurrentContext();
public:
    ~ContextScope() { wglMakeCurrent(previousDC, previous); }
};

ImGuiKey translateKey(WPARAM vk, LPARAM flags) {
    if (vk == VK_CONTROL)
        return HIWORD(flags) & KF_EXTENDED ? ImGuiKey_RightCtrl : ImGuiKey_LeftCtrl;
    if (vk == VK_SHIFT)
        vk = MapVirtualKeyW(LOBYTE(HIWORD(flags)), MAPVK_VSC_TO_VK_EX);
    if (vk == VK_MENU)
        vk = HIWORD(flags) & KF_EXTENDED ? VK_RMENU : VK_LMENU;
    return ImGui_ImplWin32_KeyEventToImGuiKey(vk, flags);
}

} // namespace

bool Overlay::attach(HWND hwnd) {
    if (!hwnd || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId())
        return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    if (!ImGui_ImplWin32_InitForOpenGL(hwnd)) {
        ImGui::DestroyContext();
        return false;
    }
    if (!SetWindowSubclass(hwnd, windowProc, 1, reinterpret_cast<DWORD_PTR>(this))) {
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        return false;
    }
    window = hwnd;
    hostButtons = 0;
    return true;
}

void Overlay::render(HDC dc) {
    if (ui.unloadRequested || !dc || wglGetCurrentDC() != dc || !wglGetCurrentContext())
        return;
    const HWND hwnd = WindowFromDC(dc);
    if ((!window && !attach(hwnd)) || window != hwnd || !ui.visible)
        return;

    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right < 64 || client.bottom < 64)
        return;
    mouse.begin(window);
    const float scale = std::min({GetDpiForWindow(hwnd) / 96.f,
        (client.right - 16) / float(Panel::width), (client.bottom - 16) / float(Panel::height)});
    draw(dc, scale);
    // Restore the host GL context before calling the game's window APIs.
    if (ui.unloadRequested)
        detach();
    else if (!ui.visible)
        close();
    else
        mouse.update(window);
}

void Overlay::draw(HDC dc, float scale) {
    ContextScope restore;
    if (!context) {
        context = wglCreateContext(dc);
        if (!context) {
            ui.visible = false;
            return;
        }
        ImGui_ImplOpenGL2_Init();
    }
    if (!wglMakeCurrent(dc, context)) {
        ui.visible = false;
        return;
    }
    const float rasterScale = std::max(.5f, std::round(scale * 16) / 16);
    if (rasterScale != fontScale) {
        ImGui_ImplOpenGL2_DestroyFontsTexture();
        ui.loadFonts(rasterScale);
        fontScale = rasterScale;
    }
    auto& io = ImGui::GetIO();
    io.FontGlobalScale = scale / rasterScale;
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ui.draw(scale);
    ImGui::Render();
    if (ui.visible)
        ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
}

void Overlay::close(bool lostFocus) {
    ui.visible = false;
    ui.binding = nullptr;
    if (dragging) {
        // Balance ImGui's button and capture state if closed mid-drag.
        dragging = false;
        ImGui_ImplWin32_WndProcHandler(window, WM_LBUTTONUP, 0, 0);
    }
    mouse.end(window, lostFocus);
    auto& io = ImGui::GetIO();
    io.ClearEventsQueue();
    io.ClearInputKeys();
    io.ClearInputMouse();
}

void Overlay::detach(bool destroying) {
    close(destroying);
    if (!RemoveWindowSubclass(window, windowProc, 1) && !destroying) {
        // Never unload code still referenced by the window.
        ui.unloadRequested = false;
        return;
    }
    if (context) {
        HDC dc = GetDC(window);
        {
            ContextScope restore;
            if (!dc || !wglMakeCurrent(dc, context))
                wglMakeCurrent(nullptr, nullptr);
            ImGui_ImplOpenGL2_Shutdown();
        }
        if (dc)
            ReleaseDC(window, dc);
        wglDeleteContext(context);
        context = nullptr;
    }
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    window = nullptr;
    fontScale = 0;
}

LRESULT CALLBACK Overlay::windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    CallbackScope callback;
    auto& overlay = *reinterpret_cast<Overlay*>(data);
    auto& panel = overlay.ui;
    if (msg == WM_DESTROY) {
        overlay.detach(true);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_KILLFOCUS) {
        overlay.hostButtons = 0;
        if (panel.visible)
            overlay.close(true);
    }

    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const ImGuiKey key = translateKey(wp, lp);
        const bool wasVisible = panel.visible;
        if (!(HIWORD(lp) & KF_REPEAT))
            panel.keyPressed(key);
        if (wasVisible && !panel.visible)
            overlay.close();
        if (key == ImGuiKey_RightCtrl || (wasVisible && msg == WM_KEYDOWN))
            return 0;
    }
    if ((msg == WM_KEYUP || msg == WM_SYSKEYUP) && translateKey(wp, lp) == ImGuiKey_RightCtrl)
        return 0;

    // Only forward releases for presses the game received before opening.
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
        const unsigned down = LOWORD(wp) & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2);
        if (!panel.visible) {
            overlay.hostButtons = down;
        } else {
            const bool release = msg == WM_LBUTTONUP || msg == WM_RBUTTONUP ||
                                 msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
            if (release && (overlay.hostButtons & ~down)) {
                overlay.hostButtons &= down;
                return DefSubclassProc(hwnd, msg, wp, lp);
            }
        }
    }
    if (panel.visible) {
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
            overlay.mouse.update(hwnd);
            return TRUE;
        }
        // Do not feed raw camera movement to the game while using the panel.
        if (msg == WM_INPUT)
            return DefWindowProcW(hwnd, msg, wp, lp);
        if (msg == WM_CHAR || msg == WM_DEADCHAR || msg == WM_CONTEXTMENU)
            return 0;
        if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_MOUSELEAVE) {
            if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
                overlay.dragging = true;
            if (msg == WM_LBUTTONUP)
                overlay.dragging = false;
            if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE || msg == WM_LBUTTONDOWN ||
                msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP)
                ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
            return 0;
        }
    }
    // Preserve key releases, focus changes and system shortcuts for the host.
    return DefSubclassProc(hwnd, msg, wp, lp);
}

} // namespace vanta
