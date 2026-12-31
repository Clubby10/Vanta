#include "mouse.hpp"

#include <imgui.h>
#ifdef VANTA_LWJGL2
#include <jni.h>
#endif

namespace vanta {
namespace {

constexpr int glfwCursor = 0x33001, glfwNormal = 0x34001;

// Use the GLFW instance that owns this OpenGL window. A second instance
// would have its own window list and could not release the game's cursor.
int changeGlfwMode(HWND hwnd, int restore = 0) {
    auto module = GetModuleHandleW(L"glfw.dll");
    if (!module)
        module = GetModuleHandleW(L"glfw3.dll");
    if (!module)
        return 0;
    struct GLFWwindow;
    const auto current = reinterpret_cast<GLFWwindow*(*)()>(GetProcAddress(module, "glfwGetCurrentContext"));
    const auto native = reinterpret_cast<HWND(*)(GLFWwindow*)>(GetProcAddress(module, "glfwGetWin32Window"));
    const auto get = reinterpret_cast<int(*)(GLFWwindow*, int)>(GetProcAddress(module, "glfwGetInputMode"));
    const auto set = reinterpret_cast<void(*)(GLFWwindow*, int, int)>(GetProcAddress(module, "glfwSetInputMode"));
    if (!current || !native || !get || !set)
        return 0;
    auto* window = current();
    if (!window || native(window) != hwnd)
        return 0;
    const int mode = get(window, glfwCursor);
    const int desired = restore ? restore : glfwNormal;
    if (mode && mode != desired)
        set(window, glfwCursor, desired);
    return mode;
}

bool changeLegacyGrab(bool grab) {
#ifdef VANTA_LWJGL2
    // LWJGL 2 runs its own centering loop until Mouse.setGrabbed(false).
    // Only call it from an existing JVM thread, with no pending exception.
    auto jvm = GetModuleHandleW(L"jvm.dll");
    if (!jvm)
        return false;
    auto getVMs = reinterpret_cast<decltype(&JNI_GetCreatedJavaVMs)>(GetProcAddress(jvm, "JNI_GetCreatedJavaVMs"));
    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    jsize count = 0;
    if (!getVMs || getVMs(&vm, 1, &count) != JNI_OK || !count ||
        vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK || env->ExceptionCheck())
        return false;

    jclass mouse = env->FindClass("org/lwjgl/input/Mouse");
    bool changed = false;
    if (mouse) {
        const auto get = env->GetStaticMethodID(mouse, "isGrabbed", "()Z");
        const auto set = get ? env->GetStaticMethodID(mouse, "setGrabbed", "(Z)V") : nullptr;
        if (set) {
            const bool current = env->CallStaticBooleanMethod(mouse, get) == JNI_TRUE;
            if (!env->ExceptionCheck() && current != grab) {
                env->CallStaticVoidMethod(mouse, set, grab ? JNI_TRUE : JNI_FALSE);
                changed = !env->ExceptionCheck();
            }
        }
        env->DeleteLocalRef(mouse);
    }
    if (env->ExceptionCheck())
        env->ExceptionClear();
    return changed;
#else
    return false;
#endif
}

bool hidden() {
    CURSORINFO cursor{sizeof(CURSORINFO)};
    return GetCursorInfo(&cursor) && (!cursor.hCursor || !(cursor.flags & CURSOR_SHOWING));
}

} // namespace

void MenuMouse::begin(HWND window) {
    if (active || GetForegroundWindow() != window)
        return;
    active = true;
    previousCursor = GetCursor();
    restorePosition = hidden() && GetCursorPos(&position) && ScreenToClient(window, &position);
    glfwMode = changeGlfwMode(window);
    if (!glfwMode)
        legacyGrab = changeLegacyGrab(false);

    if (GetCapture() == window)
        ReleaseCapture();
    RECT bounds{};
    GetClientRect(window, &bounds);
    MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&bounds), 2);
    RECT intersection{};
    if (GetClipCursor(&clip) && IntersectRect(&intersection, &clip, &bounds) &&
        EqualRect(&intersection, &clip))
        unclipped = ClipCursor(nullptr) != FALSE;

    if (restorePosition || legacyGrab || (glfwMode && glfwMode != glfwNormal))
        SetCursorPos((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);

    POINT p{};
    if (GetCursorPos(&p) && ScreenToClient(window, &p))
        ImGui::GetIO().AddMousePosEvent(static_cast<float>(p.x), static_cast<float>(p.y));
}

void MenuMouse::update(HWND window) {
    if (!active || GetForegroundWindow() != window)
        return;
    POINT p{};
    if (GetCursorPos(&p) && WindowFromPoint(p) == window) {
        SetCursor(LoadCursorW(nullptr, ImGui::GetMouseCursor() == ImGuiMouseCursor_Hand ? IDC_HAND : IDC_ARROW));
        ImGui::GetIO().MouseDrawCursor = hidden();
    }
}

void MenuMouse::end(HWND window, bool lostFocus) {
    if (!active)
        return;
    if (!lostFocus && GetForegroundWindow() == window) {
        RECT bounds{};
        if (restorePosition && GetClientRect(window, &bounds) && PtInRect(&bounds, position) &&
            ClientToScreen(window, &position))
            SetCursorPos(position.x, position.y);
        if (unclipped)
            ClipCursor(&clip);
        SetCursor(previousCursor);
    }
    if (glfwMode)
        changeGlfwMode(window, glfwMode);
    if (legacyGrab)
        changeLegacyGrab(true);
    ImGui::GetIO().MouseDrawCursor = false;
    *this = {};
}

} // namespace vanta
