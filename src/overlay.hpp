#pragma once

#include <windows.h>
#include <atomic>
#include "mouse.hpp"
#include "panel.hpp"

namespace vanta {

// Count nested callbacks as well, including calls into the host that have
// to return through this module before it can be unloaded.
struct CallbackScope {
    inline static std::atomic<unsigned> count{0};
    CallbackScope() { ++count; }
    ~CallbackScope() { --count; }
};

class Overlay {
public:
    // Called on the window's render thread before presenting the back buffer.
    void render(HDC dc);
    const Panel& panel() const { return ui; }

private:
    Panel ui;
    MenuMouse mouse;
    HWND window = nullptr;
    HGLRC context = nullptr;
    float fontScale = 0;
    bool dragging = false;
    unsigned hostButtons = 0;

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    bool attach(HWND hwnd);
    void draw(HDC dc, float scale);
    void close(bool lostFocus = false);
    void detach(bool destroying = false);
};

} // namespace vanta
