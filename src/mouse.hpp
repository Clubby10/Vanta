#pragma once

#include <windows.h>

namespace vanta {

// A session spans one opening of the menu. Only undo grabs we changed.
class MenuMouse {
public:
    void begin(HWND window);
    void end(HWND window, bool lostFocus);
    void update(HWND window);

private:
    int glfwMode = 0;
    bool legacyGrab = false;
    bool unclipped = false;
    bool restorePosition = false;
    POINT position{};
    RECT clip{};
    HCURSOR previousCursor = nullptr;
    bool active = false;
};

} // namespace vanta
