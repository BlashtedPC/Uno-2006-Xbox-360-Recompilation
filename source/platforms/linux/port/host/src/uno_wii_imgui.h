#pragma once
#include "uno_wii_pointer.h"
#include <imgui.h>
#include <cfloat>

namespace uno::wii {
inline ImVec2 ScreenPosition(const ImGuiViewport& viewport, Point normalized) {
    return {viewport.Pos.x + normalized.x * std::max(0.0f, viewport.Size.x - 1),
            viewport.Pos.y + normalized.y * std::max(0.0f, viewport.Size.y - 1)};
}

// Invoke before NewFrame on the existing host UI thread. Do not drive OS-global
// cursor/pointer input. Host uses Tick::captured_a to consume the same pad's A.
inline void QueuePointer(ImGuiIO& io, const ImGuiViewport& viewport, const Tick& tick) {
    if (tick.aim) {
        const auto p = ScreenPosition(viewport, tick.aim->position);
        io.AddMouseSourceEvent(ImGuiMouseSource_Mouse);
        io.AddMousePosEvent(p.x,p.y);
    }
    if (tick.mouse_pressed) io.AddMouseButtonEvent(ImGuiMouseButton_Left,true);
    if (tick.mouse_released) { if(!tick.aim)io.AddMousePosEvent(-FLT_MAX,-FLT_MAX); io.AddMouseButtonEvent(ImGuiMouseButton_Left,false); }
}
inline void DrawGlove(ImDrawList& draw, ImVec2 tip, float scale, float roll) {
    const float a=std::clamp(roll,-1.4f,1.4f), c=std::cos(a), s=std::sin(a);
    const auto point=[&](float x,float y) {
        return ImVec2(tip.x+(c*x-s*y)*scale,tip.y+(s*x+c*y)*scale);
    };
    const auto fill = IM_COL32(253,252,253,255), edge = IM_COL32(46,51,63,255);
    // Original geometry. The fingertip is the mouse hotspot.
    const std::array<Point,19> outline{{{0,0},{3,1},{4,3},{4,11},{7,9},{10,10},
        {12,11},{14,10},{17,12},{19,14},{18,21},{15,26},{15,29},{3,29},
        {3,26},{-1,22},{-6,16},{-5,13},{0,17}}};
    std::array<ImVec2,outline.size()> poly{};
    for(std::size_t i=0;i<poly.size();++i) poly[i]=point(outline[i].x,outline[i].y);
    // Fill via simple overlapping convex shapes for pinned ImGui versions
    // that do not implement concave fill.
    const auto quad=[&](Point a,Point b,Point c,Point d) {
        draw.AddQuadFilled(point(a.x,a.y),point(b.x,b.y),point(c.x,c.y),point(d.x,d.y),fill);
    };
    quad({0,1},{3,1},{4,18},{0,18});
    quad({2,13},{7,9},{18,13},{17,22});
    quad({0,16},{17,15},{16,26},{3,26});
    quad({3,24},{15,24},{15,29},{3,29});
    quad({-6,16},{-5,13},{4,20},{2,24});
    quad({11,14},{14,10},{19,14},{17,22});
    draw.AddPolyline(poly.data(),static_cast<int>(poly.size()),edge,ImDrawFlags_Closed,1.6f*scale);
    draw.AddLine(point(4,26),point(14,26),edge,0.8f*scale);
}
}

