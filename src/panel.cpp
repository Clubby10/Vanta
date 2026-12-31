#include "panel.hpp"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vanta {

void Panel::keyPressed(ImGuiKey key) {
    if (key == ImGuiKey_None)
        return;
    if (key == ImGuiKey_RightCtrl) {
        visible = !visible;
        binding = nullptr;
    } else if (binding) {
        if (key != ImGuiKey_Escape) {
            if (key == ImGuiKey_Delete || key == ImGuiKey_Backspace)
                key = ImGuiKey_None;
            Clicker& other = binding == &left ? right : left;
            if (other.bind == key)
                other.bind = ImGuiKey_None;
            binding->bind = key;
        }
        binding = nullptr;
    } else if (key == ImGuiKey_Escape) {
        visible = false;
    } else if (key == left.bind) {
        left.enabled = !left.enabled;
    } else if (key == right.bind) {
        right.enabled = !right.enabled;
    }
}

void Panel::loadFonts(float scale) {
    auto* atlas = ImGui::GetIO().Fonts;
    atlas->Clear();
    char windows[MAX_PATH]{};
    GetWindowsDirectoryA(windows, MAX_PATH);
    auto load = [&](const char* file, float size) {
        ImFontConfig config;
        config.SizePixels = std::round(size * scale);
        config.OversampleH = 2;
        config.OversampleV = 2;
        char path[MAX_PATH];
        std::snprintf(path, sizeof(path), "%s\\Fonts\\%s.ttf", windows, file);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
            if (auto* font = atlas->AddFontFromFileTTF(path, config.SizePixels, &config))
                return font;
        return atlas->AddFontDefault(&config);
    };
    body = load("segoeui", 17);
    heading = load("seguisb", 20);
    small = load("seguisb", 15);
    title = load("segoeuib", 28);
}

namespace {

constexpr ImU32 white = IM_COL32(243, 241, 248, 255);
constexpr ImU32 accent = IM_COL32(162, 117, 248, 255);
constexpr ImU32 muted = IM_COL32(159, 155, 169, 255);
constexpr ImU32 line = IM_COL32(49, 47, 55, 255);

struct Canvas {
    ImDrawList* d;
    ImVec2 origin;
    float s;

    ImVec2 point(float x, float y) const {
        return {origin.x + x * s, origin.y + y * s};
    }

    void rect(float x, float y, float w, float h, float radius, ImU32 color, ImU32 border = 0) const {
        d->AddRectFilled(point(x, y), point(x + w, y + h), color, radius * s);
        if (border)
            d->AddRect(point(x, y), point(x + w, y + h), border, radius * s, 0, s);
    }

    void stroke(float x1, float y1, float x2, float y2, ImU32 color, float weight = 1) const {
        d->AddLine(point(x1, y1), point(x2, y2), color, weight * s);
    }

    float textWidth(ImFont* font, const char* str) const {
        const float size = font->FontSize * ImGui::GetIO().FontGlobalScale;
        return font->CalcTextSizeA(size, FLT_MAX, 0, str).x / s;
    }

    void text(ImFont* font, float x, float cy, ImU32 color, const char* str, float align = 0) const {
        ImVec2 at = point(x - align * textWidth(font, str), cy);
        at.x = std::round(at.x);
        const float size = font->FontSize * ImGui::GetIO().FontGlobalScale;
        at.y = std::round(at.y - size * 0.5f);
        d->AddText(font, size, at, color, str);
    }

    bool button(const char* id, float x, float y, float w, float h) const {
        ImGui::SetCursorScreenPos(point(x, y));
        const bool clicked = ImGui::InvisibleButton(id, {w * s, h * s});
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return clicked;
    }

    void check(float x, float cy, bool value, bool hover) const {
        rect(x, cy - 8, 16, 16, 3, value ? accent : IM_COL32(25, 24, 29, 255),
             hover ? white : value ? 0 : IM_COL32(85, 82, 94, 255));
        if (value) {
            stroke(x+3, cy, x+6, cy+3, white, 1.8f);
            stroke(x+6, cy+3, x+12, cy-3, white, 1.8f);
        }
    }

    void option(const char* label, float cy, bool& value) const {
        if (button(label, 18, cy - 13, 308, 26))
            value = !value;
        const bool hover = ImGui::IsItemHovered();
        check(20, cy, value, hover);
        text(ImGui::GetFont(), 46, cy, hover ? white : IM_COL32(211, 208, 220, 255), label);
    }

    void slider(float cy, int& value, ImFont* small) const {
        constexpr float length = Panel::width - 40;
        button("CPS", 14, cy - 12, length + 12, 24);
        if (ImGui::IsItemActive()) {
            const float pos = (ImGui::GetIO().MousePos.x - point(20, 0).x) / (length * s);
            value = std::clamp(int(std::round(pos * 20)), 0, 20);
        }
        const float fill = length * value / 20;
        rect(20, cy - 2, length, 4, 2, IM_COL32(57, 55, 64, 255));
        if (value)
            rect(20, cy - 2, fill, 4, 2, accent);
        const bool hover = ImGui::IsItemHovered() || ImGui::IsItemActive();
        d->AddCircleFilled(point(20 + fill, cy), (hover ? 7 : 6) * s, hover ? white : accent);
        char rate[12];
        std::snprintf(rate, sizeof(rate), "%d CPS", value);
        text(small, 20, cy + 18, muted, "0");
        text(small, 324, cy + 18, muted, "20", 1);
        text(small, 172, cy + 18, white, rate, .5f);
    }
};

} // namespace

void Panel::draw(float scale) {
    const auto& io = ImGui::GetIO();
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, io.DisplaySize, IM_COL32(26, 26, 26, 150));
    const ImVec2 size(width * scale, height * scale);
    const ImVec2 center((io.DisplaySize.x - size.x) / 2, (io.DisplaySize.y - size.y) / 2);
    offset.x = std::clamp(offset.x, -center.x, center.x);
    offset.y = std::clamp(offset.y, -center.y, center.y);
    ImGui::SetNextWindowPos({std::round(center.x + offset.x), std::round(center.y + offset.y)});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("Vanta", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(2);
    const Canvas c{ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), scale};
    c.rect(0, 0, width, height, 6, IM_COL32(15, 14, 18, 255), IM_COL32(70, 66, 80, 255));
    c.text(title, 19, 25, white, "Vanta");
    c.stroke(20, 52, 324, 52, line);
    ImGui::SetCursorScreenPos(c.point(1, 1));
    ImGui::InvisibleButton("drag", {289 * scale, 50 * scale});
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) {
        offset.x += io.MouseDelta.x;
        offset.y += io.MouseDelta.y;
    }
    if (c.button("unload", 296, 9, 34, 34)) {
        unloadRequested = true;
        visible = false;
    }
    const bool hot = ImGui::IsItemHovered();
    const ImU32 cross = hot ? IM_COL32(255, 105, 105, 255) : IM_COL32(239, 65, 65, 255);
    c.stroke(307, 20, 319, 32, cross, 2.f);
    c.stroke(319, 20, 307, 32, cross, 2.f);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("Unload Vanta");

    auto section = [&](Clicker& item, const char* label, float cy) {
        ImGui::PushID(label);
        c.text(heading, 20, cy, white, label);
        const float x = std::round(20 + c.textWidth(heading, label) + 11);
        if (c.button("enabled", 18, cy - 14, x + 4, 28))
            item.enabled = !item.enabled;
        c.check(x, cy, item.enabled, ImGui::IsItemHovered());

        const bool listening = binding == &item;
        const char* name = listening ? "Press key" : item.bind ? ImGui::GetKeyName(item.bind) : "Bind";
        const float w = std::max(52.f, std::ceil(c.textWidth(small, name)) + 18);
        if (c.button("bind", 324 - w, cy - 12, w, 24))
            binding = listening ? nullptr : &item;
        const bool highlight = listening || ImGui::IsItemHovered();
        c.rect(324 - w, cy - 12, w, 24, 3, 0, highlight ? accent : line);
        c.text(small, 324 - w / 2, cy, highlight || item.bind ? accent : muted, name, .5f);
        c.slider(cy + 32, item.cps, small);
        ImGui::PopID();
    };

    ImGui::PushFont(body);
    section(left, "Left clicker", 79);
    c.option("Break blocks", 157, breakBlocks);
    c.option("Inventory", 184, inventory);
    c.stroke(20, 208, 324, 208, line);
    section(right, "Right clicker", 235);
    c.option("Blocks", 313, blocks);
    c.option("Buckets", 340, buckets);
    c.option("Throwables", 367, throwables);
    ImGui::PopFont();
    ImGui::End();
}

} // namespace vanta
