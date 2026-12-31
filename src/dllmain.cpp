#include "overlay.hpp"
#include <MinHook.h>
#include <atomic>

namespace {

using Swap = BOOL (WINAPI*)(HDC);
Swap swapBuffers = nullptr;
Swap wglSwapBuffers = nullptr;
vanta::Overlay overlay;
std::atomic_flag presenting = ATOMIC_FLAG_INIT;
HANDLE unload = nullptr;

BOOL present(HDC dc, Swap original) {
    // Some drivers route one swap entry point through the other.
    if (presenting.test_and_set())
        return original(dc);
    overlay.render(dc);
    const BOOL result = original(dc);
    if (overlay.panel().unloadRequested)
        SetEvent(unload);
    presenting.clear();
    return result;
}

BOOL WINAPI swap(HDC dc) {
    vanta::CallbackScope callback;
    return present(dc, swapBuffers);
}
BOOL WINAPI swapWgl(HDC dc) {
    vanta::CallbackScope callback;
    return present(dc, wglSwapBuffers);
}

DWORD WINAPI run(void* module) {
    if (MH_Initialize() != MH_OK)
        return 1;
    const auto gdi = MH_CreateHookApi(L"gdi32.dll", "SwapBuffers",
        reinterpret_cast<void*>(swap), reinterpret_cast<void**>(&swapBuffers));
    const auto wgl = MH_CreateHookApi(L"opengl32.dll", "wglSwapBuffers",
        reinterpret_cast<void*>(swapWgl), reinterpret_cast<void**>(&wglSwapBuffers));
    if (gdi != MH_OK && wgl != MH_OK) {
        MH_Uninitialize();
        return 1;
    }

    unload = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!unload || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        MH_Uninitialize();
        if (unload)
            CloseHandle(unload);
        return 1;
    }

    // X has already removed the window callback and released ImGui and GL
    // on their owning thread. Stop new entries before freeing the trampolines.
    if (WaitForSingleObject(unload, INFINITE) != WAIT_OBJECT_0 ||
        MH_DisableHook(MH_ALL_HOOKS) != MH_OK)
        return 1;
    while (vanta::CallbackScope::count.load() != 0)
        Sleep(1);
    CloseHandle(unload);
    if (MH_Uninitialize() != MH_OK)
        return 1;
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        // Keep library initialization and OpenGL work outside the loader lock.
        HANDLE thread = CreateThread(nullptr, 0, run, instance, 0, nullptr);
        if (!thread)
            return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}
