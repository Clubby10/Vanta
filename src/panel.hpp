#pragma once

#include <imgui.h>

namespace vanta {

struct Clicker {
    bool enabled = false;
    int cps = 10;
    ImGuiKey bind = ImGuiKey_None;
};

struct Panel {
    Clicker left, right;
    bool breakBlocks = false, inventory = false;
    bool blocks = false, buckets = false, throwables = false;
    bool visible = false;
    bool unloadRequested = false;
    Clicker* binding = nullptr;

    void keyPressed(ImGuiKey key);
    void loadFonts(float scale);
    void draw(float scale);

    static constexpr int width = 344, height = 392;

private:
    ImFont *body = nullptr, *heading = nullptr, *small = nullptr, *title = nullptr;
    ImVec2 offset{};
};

} // namespace vanta
