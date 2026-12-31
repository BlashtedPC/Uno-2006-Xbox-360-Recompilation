#pragma once
// UNO's cosmetic art: frames, medals and nameplate trim, drawn as shapes so they stay sharp at any resolution.
// Sizes are in the table's 960x540 units, times `s`. Circles take few segments: four frames can be up at once.
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace uno::art {

inline ImU32 Mix(ImU32 a, ImU32 b, float t) {
  const auto part = [&](int shift) {
    const float x = float((a >> shift) & 255), y = float((b >> shift) & 255);
    return ImU32(std::clamp(x + (y - x) * t, 0.f, 255.f)) << shift;
  };
  return part(IM_COL32_R_SHIFT) | part(IM_COL32_G_SHIFT) | part(IM_COL32_B_SHIFT) | part(IM_COL32_A_SHIFT);
}
inline ImU32 Lighten(ImU32 c, float t) { return Mix(c, IM_COL32_WHITE, t); }
inline ImU32 Darken(ImU32 c, float t) { return Mix(c, IM_COL32(14, 8, 20, 255), t); }
inline ImU32 Alpha(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | (ImU32(a) << IM_COL32_A_SHIFT); }

enum class Motif {
  kRivet, kFlame, kCoin, kGem, kStar, kLaurel, kRope, kCard, kChevron, kArrow, kRing, kQuad, kDiamond, kFan,
  kSun, kCrown, kMoon, kHeart, kClover, kEgg, kFirework, kBat, kLeaf, kCandy, kSnow, kChain, kVine,
  kConfetti, kWave, kScale, kBolt, kDrawTwo
};

inline void Star(ImDrawList& d, ImVec2 c, float r, ImU32 color, int points = 5, float inner = .45f, float turn = -1.5708f) {
  for (int i = 0; i < points; ++i) {
    const float a = turn + 6.28318f * i / points, b = 3.14159f / points;
    const ImVec2 tip{c.x + std::cos(a) * r, c.y + std::sin(a) * r};
    const ImVec2 left{c.x + std::cos(a - b) * r * inner, c.y + std::sin(a - b) * r * inner};
    const ImVec2 right{c.x + std::cos(a + b) * r * inner, c.y + std::sin(a + b) * r * inner};
    d.AddTriangleFilled(c, left, tip, color);
    d.AddTriangleFilled(c, tip, right, color);
  }
}

inline void Glint(ImDrawList& d, ImVec2 c, float r, float strength) {
  if (strength <= .02f) return;
  const int a = int(255 * std::min(strength, 1.f));
  Star(d, c, r * strength, IM_COL32(255, 255, 255, a), 4, .13f);
  d.AddCircleFilled(c, r * .17f * strength, IM_COL32(255, 255, 255, a), 8);
}

// A cut stone: a dark girdle, four facets catching the light differently and a bright table.
inline void Gem(ImDrawList& d, ImVec2 c, float r, ImU32 color) {
  const ImVec2 n{c.x, c.y - r}, e{c.x + r, c.y}, s{c.x, c.y + r}, w{c.x - r, c.y};
  d.AddQuadFilled({n.x, n.y - r * .22f}, {e.x + r * .22f, e.y}, {s.x, s.y + r * .22f}, {w.x - r * .22f, w.y},
                  IM_COL32(20, 10, 26, 235));
  d.AddTriangleFilled(c, w, n, Lighten(color, .55f));
  d.AddTriangleFilled(c, n, e, Lighten(color, .2f));
  d.AddTriangleFilled(c, e, s, Darken(color, .45f));
  d.AddTriangleFilled(c, s, w, Darken(color, .2f));
  d.AddQuadFilled({c.x, c.y - r * .42f}, {c.x + r * .42f, c.y}, {c.x, c.y + r * .42f}, {c.x - r * .42f, c.y}, color);
  d.AddTriangleFilled({c.x - r * .42f, c.y}, {c.x, c.y - r * .42f}, c, Lighten(color, .75f));
}

// One piece of a frame's pattern, about `r` across. `along` is the way its edge runs and `i` counts the pieces.
inline void Piece(ImDrawList& d, Motif motif, ImVec2 c, float r, int i, ImVec2 along, ImU32 main, ImU32 light) {
  const ImVec2 across{-along.y, along.x};
  const auto at = [&](float u, float v) {
    return ImVec2{c.x + along.x * u * r + across.x * v * r, c.y + along.y * u * r + across.y * v * r};
  };
  const ImU32 ink = IM_COL32(24, 10, 28, 230);
  const float line = std::max(1.f, r * .24f);
  const std::array<ImU32, 4> uno{IM_COL32(230, 52, 48, 255), IM_COL32(248, 199, 30, 255),
                                 IM_COL32(48, 168, 74, 255), IM_COL32(32, 110, 214, 255)};
  switch (motif) {
    case Motif::kRivet:
      d.AddCircleFilled(c, r * .72f, Darken(main, .35f), 10);
      d.AddCircleFilled(at(-.12f, -.12f), r * .45f, main, 10);
      d.AddCircleFilled(at(-.22f, -.22f), r * .18f, light, 8);
      break;
    case Motif::kFlame: {
      const float sway = float(std::sin(ImGui::GetTime() * 5 + i * 1.3)) * .22f;
      d.AddTriangleFilled(at(-.75f, .7f), at(.75f, .7f), at(sway, -1.25f), IM_COL32(236, 74, 34, 255));
      d.AddCircleFilled(at(0, .45f), r * .72f, IM_COL32(236, 74, 34, 255), 10);
      d.AddTriangleFilled(at(-.42f, .65f), at(.42f, .65f), at(-sway * .6f, -.6f), IM_COL32(255, 190, 46, 255));
      d.AddCircleFilled(at(0, .55f), r * .34f, IM_COL32(255, 244, 170, 255), 8);
      break;
    }
    case Motif::kCoin:
      d.AddCircleFilled(c, r * .92f, Darken(main, .4f), 14);
      d.AddCircleFilled(c, r * .72f, main, 14);
      Star(d, c, r * .52f, light);
      break;
    case Motif::kGem: Gem(d, c, r * .95f, main); break;
    case Motif::kStar:
      Star(d, c, r * 1.2f, ink, 5, .5f);
      Star(d, c, r * .95f, i & 1 ? light : main);
      break;
    case Motif::kLaurel:
      d.AddLine(at(-1.1f, 0), at(1.1f, 0), Darken(main, .3f), line * .6f);
      for (int side = -1; side <= 1; side += 2)
        d.AddEllipseFilled(at(.1f, side * .45f), {r * .72f, r * .3f}, side < 0 ? light : main,
                           std::atan2(along.y, along.x) - side * .6f, 10);
      break;
    case Motif::kRope:
      d.AddLine(at(-.85f, .72f), at(.85f, -.72f), main, r * .66f);
      d.AddLine(at(-.62f, .82f), at(1.02f, -.62f), light, r * .2f);
      break;
    case Motif::kCard: {  // a little UNO card, tilted
      const float lean = i & 1 ? .22f : -.22f;
      d.AddQuadFilled(at(-.72f, -1.0f + lean), at(.72f, -1.0f - lean), at(.72f, 1.0f - lean), at(-.72f, 1.0f + lean),
                      IM_COL32(250, 248, 240, 255));
      d.AddQuadFilled(at(-.5f, -.76f + lean), at(.5f, -.76f - lean), at(.5f, .76f - lean), at(-.5f, .76f + lean),
                      uno[size_t(i) % 4]);
      d.AddEllipseFilled(c, {r * .3f, r * .52f}, IM_COL32(250, 248, 240, 255), .55f, 10);
      break;
    }
    case Motif::kChevron:
      d.AddLine(at(-.55f, -.85f), at(.4f, 0), ink, line * 2.3f);
      d.AddLine(at(.4f, 0), at(-.55f, .85f), ink, line * 2.3f);
      d.AddLine(at(-.55f, -.85f), at(.4f, 0), i & 1 ? light : main, line * 1.3f);
      d.AddLine(at(.4f, 0), at(-.55f, .85f), i & 1 ? light : main, line * 1.3f);
      break;
    case Motif::kArrow: {  // the reverse arrows
      const float way = i & 1 ? 1.f : -1.f;
      const ImU32 color = i & 1 ? light : main;
      d.AddLine(at(-.9f * way, 0), at(.2f * way, 0), color, line * 1.4f);
      d.AddTriangleFilled(at(.1f * way, -.72f), at(1.05f * way, 0), at(.1f * way, .72f), color);
      break;
    }
    case Motif::kRing:
      d.AddCircle(c, r * .7f, ink, 14, line * 2.1f);
      d.AddCircle(c, r * .7f, i & 1 ? light : main, 14, line * 1.1f);
      d.AddCircleFilled(c, r * .2f, light, 8);
      break;
    case Motif::kQuad:  // the wild card's four colours
      d.AddCircleFilled(c, r * 1.02f, IM_COL32(250, 248, 240, 255), 14);
      for (int q = 0; q < 4; ++q) {
        const float a = q * 1.5708f + .7854f + float(ImGui::GetTime()) * .5f;
        d.PathLineTo(c);
        d.PathArcTo(c, r * .8f, a - .78f, a + .78f, 4);
        d.PathFillConvex(uno[size_t(q)]);
      }
      break;
    case Motif::kDiamond: Gem(d, c, r * (i & 1 ? .7f : 1.0f), i & 1 ? light : main); break;
    case Motif::kFan:
      for (int card = 0; card < 3; ++card) {
        const float u = (card - 1) * .55f, drop = card == 1 ? -.2f : .05f;
        d.AddQuadFilled(at(u - .42f, -.75f + drop), at(u + .42f, -.75f + drop), at(u + .42f, .75f + drop),
                        at(u - .42f, .75f + drop), IM_COL32(250, 248, 240, 255));
        d.AddQuadFilled(at(u - .28f, -.58f + drop), at(u + .28f, -.58f + drop), at(u + .28f, .58f + drop),
                        at(u - .28f, .58f + drop), uno[size_t(i + card) % 4]);
      }
      break;
    case Motif::kSun:
      Star(d, c, r * 1.15f, main, 10, .55f, float(ImGui::GetTime()) * .8f);
      d.AddCircleFilled(c, r * .48f, light, 10);
      break;
    case Motif::kCrown:
      d.AddTriangleFilled(at(-.9f, .5f), at(-.9f, -.7f), at(-.2f, .5f), main);
      d.AddTriangleFilled(at(-.55f, .5f), at(0, -.95f), at(.55f, .5f), light);
      d.AddTriangleFilled(at(.2f, .5f), at(.9f, -.7f), at(.9f, .5f), main);
      d.AddQuadFilled(at(-.9f, .3f), at(.9f, .3f), at(.9f, .8f), at(-.9f, .8f), main);
      break;
    case Motif::kMoon:
      if (i & 1) {
        Star(d, c, r * .8f, light, 4, .28f);
      } else {
        d.AddCircleFilled(c, r * .85f, light, 14);
        d.AddCircleFilled(at(.38f, -.22f), r * .68f, IM_COL32(26, 24, 66, 255), 14);
      }
      break;
    case Motif::kHeart: {
      const ImU32 heart = i & 1 ? light : main;
      d.AddCircleFilled(at(-.33f, -.2f), r * .44f, heart, 10);
      d.AddCircleFilled(at(.33f, -.2f), r * .44f, heart, 10);
      d.AddTriangleFilled(at(-.75f, -.06f), at(.75f, -.06f), at(0, .85f), heart);
      d.AddCircleFilled(at(-.4f, -.34f), r * .13f, IM_COL32(255, 255, 255, 200), 6);
      break;
    }
    case Motif::kClover:
      for (int leaf = 0; leaf < 4; ++leaf) {
        const float a = leaf * 1.5708f + .7854f;
        d.AddCircleFilled({c.x + std::cos(a) * r * .46f, c.y + std::sin(a) * r * .46f}, r * .43f,
                          i & 1 ? IM_COL32(72, 190, 96, 255) : IM_COL32(34, 138, 66, 255), 10);
      }
      d.AddCircleFilled(c, r * .16f, light, 6);
      break;
    case Motif::kEgg: {
      const std::array<ImU32, 3> shell{IM_COL32(255, 170, 196, 255), IM_COL32(160, 214, 255, 255),
                                       IM_COL32(255, 232, 140, 255)};
      d.AddEllipseFilled(c, {r * .68f, r * .92f}, shell[size_t(i) % 3], 0, 14);
      d.AddLine(at(-.6f, .05f), at(-.2f, -.2f), ink, line * .7f);
      d.AddLine(at(-.2f, -.2f), at(.2f, .15f), ink, line * .7f);
      d.AddLine(at(.2f, .15f), at(.6f, -.1f), ink, line * .7f);
      break;
    }
    case Motif::kFirework: {
      const std::array<ImU32, 3> spark{IM_COL32(255, 96, 96, 255), IM_COL32_WHITE, IM_COL32(110, 160, 255, 255)};
      const float burst = .65f + .35f * float(std::sin(ImGui::GetTime() * 3 + i * 2.1));
      for (int ray = 0; ray < 8; ++ray) {
        const float a = ray * .7854f + i;
        d.AddLine({c.x + std::cos(a) * r * .28f, c.y + std::sin(a) * r * .28f},
                  {c.x + std::cos(a) * r * 1.15f * burst, c.y + std::sin(a) * r * 1.15f * burst},
                  spark[size_t(i) % 3], line * .75f);
      }
      d.AddCircleFilled(c, r * .18f, IM_COL32_WHITE, 6);
      break;
    }
    case Motif::kBat:
      if (i % 3 == 2) {
        d.AddEllipseFilled(c, {r * .9f, r * .72f}, IM_COL32(255, 134, 24, 255), 0, 14);
        d.AddLine(at(0, -.7f), at(.12f, -1.05f), IM_COL32(80, 140, 50, 255), line);
        d.AddTriangleFilled(at(-.45f, -.15f), at(-.1f, -.15f), at(-.27f, .14f), ink);
        d.AddTriangleFilled(at(.45f, -.15f), at(.1f, -.15f), at(.27f, .14f), ink);
        d.AddLine(at(-.42f, .32f), at(.42f, .32f), ink, line);
      } else {
        const float flap = float(std::sin(ImGui::GetTime() * 6 + i)) * .2f;
        d.AddTriangleFilled(at(0, .15f), at(-1.2f, -.45f + flap), at(-.55f, .42f), ink);
        d.AddTriangleFilled(at(0, .15f), at(1.2f, -.45f + flap), at(.55f, .42f), ink);
        d.AddCircleFilled(at(0, .05f), r * .34f, ink, 10);
        d.AddCircleFilled(at(-.12f, -.02f), r * .08f, IM_COL32(255, 170, 40, 255), 6);
        d.AddCircleFilled(at(.12f, -.02f), r * .08f, IM_COL32(255, 170, 40, 255), 6);
      }
      break;
    case Motif::kLeaf: {
      const std::array<ImU32, 3> leaf{IM_COL32(196, 66, 40, 255), IM_COL32(232, 138, 36, 255),
                                      IM_COL32(236, 190, 66, 255)};
      const float a = std::atan2(along.y, along.x) + (i & 1 ? .7f : -.7f);
      d.AddEllipseFilled(c, {r * 1.1f, r * .55f}, leaf[size_t(i) % 3], a, 12);
      d.AddLine({c.x - std::cos(a) * r, c.y - std::sin(a) * r}, {c.x + std::cos(a) * r, c.y + std::sin(a) * r},
                IM_COL32(94, 46, 24, 255), line * .6f);
      break;
    }
    case Motif::kCandy:
      d.AddQuadFilled(at(-1.05f, .92f), at(-.2f, -.92f), at(.8f, -.92f), at(-.05f, .92f),
                      i & 1 ? IM_COL32(214, 37, 43, 255) : IM_COL32(250, 250, 250, 255));
      break;
    case Motif::kSnow:
      for (int arm = 0; arm < 3; ++arm) {
        const float a = arm * 1.0472f;
        d.AddLine({c.x - std::cos(a) * r, c.y - std::sin(a) * r}, {c.x + std::cos(a) * r, c.y + std::sin(a) * r},
                  i & 1 ? light : IM_COL32_WHITE, line * .75f);
      }
      d.AddCircleFilled(c, r * .22f, IM_COL32_WHITE, 6);
      break;
    case Motif::kChain: {
      const float wide = i & 1 ? .34f : .58f;
      d.AddQuad(at(-1.05f, -wide), at(1.05f, -wide), at(1.05f, wide), at(-1.05f, wide), ink, line * 2.0f);
      d.AddQuad(at(-1.05f, -wide), at(1.05f, -wide), at(1.05f, wide), at(-1.05f, wide), i & 1 ? main : light,
                line * 1.0f);
      break;
    }
    case Motif::kVine:
      d.AddBezierCubic(at(-1.15f, 0), at(-.4f, -.75f), at(.4f, .75f), at(1.15f, 0), IM_COL32(52, 122, 62, 255),
                       line);
      d.AddEllipseFilled(at(0, i & 1 ? .45f : -.45f), {r * .6f, r * .32f}, IM_COL32(86, 196, 108, 255),
                         std::atan2(along.y, along.x) + (i & 1 ? .6f : -.6f), 10);
      if (i % 3 == 1) d.AddCircleFilled(at(.5f, 0), r * .3f, main, 8);
      break;
    case Motif::kConfetti: {
      const ImU32 color = uno[size_t(i) % 4];
      d.AddQuadFilled(at(-.55f, -.7f + (i % 3) * .35f), at(.05f, -.45f), at(-.15f, .15f), at(-.75f, -.1f), color);
      d.AddQuadFilled(at(.2f, .1f), at(.8f, .25f), at(.65f, .75f), at(.05f, .6f), uno[size_t(i + 2) % 4]);
      break;
    }
    case Motif::kWave:
      for (int row = -1; row <= 1; row += 2)
        d.AddBezierCubic(at(-1.15f, row * .38f), at(-.5f, row * .38f - .8f), at(.5f, row * .38f + .8f),
                         at(1.15f, row * .38f), row < 0 ? light : main, line);
      break;
    case Motif::kScale:
      for (int row = -1; row <= 1; row += 2) {
        const float u = row < 0 ? -.45f : .45f;
        d.PathArcTo(at(u, row * .25f), r * .62f, 0.f, 3.14159f, 8);
        d.PathFillConvex(row < 0 ? main : light);
      }
      break;
    case Motif::kBolt:
      d.AddTriangleFilled(at(-.15f, -1.1f), at(.6f, -1.1f), at(-.45f, .2f), light);
      d.AddTriangleFilled(at(.45f, -.2f), at(-.6f, -.05f + .1f), at(-.2f, 1.1f), main);
      d.AddTriangleFilled(at(-.45f, .2f), at(.45f, -.2f), at(.05f, .1f), light);
      break;
    case Motif::kDrawTwo:
      for (int card = 0; card < 2; ++card) {
        const float u = card ? .28f : -.28f, v = card ? .16f : -.16f;
        d.AddQuadFilled(at(u - .48f, v - .78f), at(u + .48f, v - .78f), at(u + .48f, v + .78f), at(u - .48f, v + .78f),
                        IM_COL32(250, 248, 240, 255));
        d.AddQuadFilled(at(u - .34f, v - .62f), at(u + .34f, v - .62f), at(u + .34f, v + .62f), at(u - .34f, v + .62f),
                        card ? main : Darken(main, .3f));
      }
      break;
  }
}

struct FrameStyle {
  ImU32 metal, accent, light;
  Motif motif;       // the one emblem this frame wears
  int tier = 1;      // 2 adds the emblem and a slow sheen, 3 a soft glow
  bool crest = true; // false when the caller draws its own emblem
};

// Recolours what was drawn since `first` from `top` through `mid` to `bottom` down the height a..b.
inline void Shine(ImDrawList& d, int first, float a, float b, ImU32 top, ImU32 mid, ImU32 bottom, float split = .45f) {
  for (int i = first; i < d.VtxBuffer.Size; ++i) {
    auto& v = d.VtxBuffer[i];
    const float y = std::clamp((v.pos.y - a) / std::max(1.f, b - a), 0.f, 1.f);
    const ImU32 color = y < split ? Mix(top, mid, y / split) : Mix(mid, bottom, (y - split) / (1 - split));
    v.col = Alpha(color, int(v.col >> IM_COL32_A_SHIFT));
  }
}

// A round setting with the frame's emblem in it.
inline void Medallion(ImDrawList& d, ImVec2 c, float r, const FrameStyle& style) {
  d.AddCircleFilled({c.x, c.y + r * .14f}, r * 1.08f, IM_COL32(0, 0, 0, 100), 24);
  d.AddCircleFilled(c, r * 1.06f, IM_COL32(18, 10, 22, 255), 24);
  d.AddCircleFilled(c, r * .93f, style.accent, 24);
  d.AddCircleFilled({c.x, c.y - r * .06f}, r * .84f, Lighten(style.accent, .45f), 24);
  d.AddCircleFilled({c.x, c.y + r * .04f}, r * .78f, Darken(style.metal, .55f), 24);
  Piece(d, style.motif, c, r * .5f, 0, {1, 0}, style.accent, style.light);
}

// Two polished rails round an enamel channel, a stone set in each corner and the frame's emblem at the top.
inline void Frame(ImDrawList& d, ImVec2 start, ImVec2 end, float s, const FrameStyle& style) {
  // One overlay layer holds 65,536 points (16-bit indices); a screen that already has that much gets no more frames.
  if (d.VtxBuffer.Size > 55000) return;
  const float time = float(ImGui::GetTime());
  const ImVec2 a{start.x - 2.0f * s, start.y - 2.0f * s}, b{end.x + 2.0f * s, end.y + 2.0f * s};
  const float round = 8.0f * s;
  const ImU32 ink = IM_COL32(16, 10, 20, 255);
  if (style.tier >= 3) {
    const float pulse = .7f + .3f * float(std::sin(time * 1.8f));
    for (int ring = 3; ring >= 1; --ring)
      d.AddRect({a.x - ring * 1.7f * s, a.y - ring * 1.7f * s}, {b.x + ring * 1.7f * s, b.y + ring * 1.7f * s},
                Alpha(style.accent, int((72 - ring * 18) * pulse)), round + ring * 1.7f * s, 0, 2.4f * s);
  }
  d.AddRect({a.x, a.y + 2 * s}, {b.x, b.y + 2 * s}, IM_COL32(0, 0, 0, 85), round, 0, 8.4f * s);
  d.AddRect(a, b, ink, round, 0, 8.4f * s);
  const ImU32 top = Lighten(style.accent, .7f), bottom = Darken(style.metal, .15f);
  int first = d.VtxBuffer.Size;
  d.AddRect(a, b, IM_COL32_WHITE, round, 0, 6.4f * s);
  Shine(d, first, a.y, b.y, top, style.accent, bottom);
  if (style.tier >= 2) {  // a slow sheen crossing the metal
    const float sweep = float(std::fmod(time * .28f, 2.4f)) - .7f;
    for (int i = first; i < d.VtxBuffer.Size; ++i) {
      auto& v = d.VtxBuffer[i];
      const float across = (v.pos.x - a.x + v.pos.y - a.y) / std::max(1.f, b.x - a.x + b.y - a.y);
      v.col = Mix(v.col, Alpha(IM_COL32_WHITE, int(v.col >> IM_COL32_A_SHIFT)),
                  std::max(0.f, 1.f - std::abs(across - sweep) * 7.f) * .75f);
    }
  }
  // The enamel channel, shaded the other way up so it reads as sunk into the metal.
  d.AddRect(a, b, ink, round, 0, 3.2f * s);
  first = d.VtxBuffer.Size;
  d.AddRect(a, b, IM_COL32_WHITE, round, 0, 2.2f * s);
  Shine(d, first, a.y, b.y, Darken(style.metal, .35f), style.metal, Lighten(style.metal, .25f), .55f);
  d.AddRect({a.x - 2.5f * s, a.y - 2.5f * s}, {b.x + 2.5f * s, b.y + 2.5f * s}, Alpha(style.light, 120),
            round + 2.5f * s, 0, .7f * s);
  d.AddRect({a.x + 4.2f * s, a.y + 4.2f * s}, {b.x - 4.2f * s, b.y - 4.2f * s}, ink, round - 4.2f * s, 0, s);

  const float in = round * .29f;  // the middle of the band at a rounded corner
  const std::array<ImVec2, 4> corner{ImVec2{a.x + in, a.y + in}, ImVec2{b.x - in, a.y + in},
                                     ImVec2{b.x - in, b.y - in}, ImVec2{a.x + in, b.y - in}};
  for (const auto& at : corner) {
    if (style.tier >= 2) {
      Gem(d, at, 5.0f * s, style.accent);
    } else {
      d.AddCircleFilled(at, 3.6f * s, ink, 14);
      d.AddCircleFilled(at, 2.7f * s, style.accent, 14);
      d.AddCircleFilled({at.x - .8f * s, at.y - .8f * s}, 1.1f * s, style.light, 8);
    }
  }
  if (style.tier >= 3) {  // the rarest frames also carry a stone half way down each side
    Gem(d, {a.x, (a.y + b.y) / 2}, 3.6f * s, style.light);
    Gem(d, {b.x, (a.y + b.y) / 2}, 3.6f * s, style.light);
  }
  if (style.tier >= 2) {
    if (style.crest) Medallion(d, {(a.x + b.x) / 2, a.y - .5f * s}, 8.4f * s, style);
    Glint(d, {corner[0].x - 1.5f * s, corner[0].y - 1.5f * s}, 8 * s,
          std::max(0.f, float(std::sin(time * 1.7f)) - .6f) * 2.5f);
  }
}

// The base of a badge: a shadow, a metal rim lit from above, a dished face and a glint. `shape` runs round the
// badge in units from its centre.
template <size_t N>
void Medal(ImDrawList& d, ImVec2 c, float s, const std::array<ImVec2, N>& shape, ImU32 face, ImU32 rim,
           float phase = 0) {
  std::array<ImVec2, N> p{};
  const auto ring = [&](float grow, float dy) {
    for (size_t i = 0; i < N; ++i) p[i] = {c.x + shape[i].x * s * grow, c.y + (shape[i].y * grow + dy) * s};
    return p.data();
  };
  d.AddConvexPolyFilled(ring(1.17f, 1.8f), int(N), IM_COL32(0, 0, 0, 105));
  d.AddConvexPolyFilled(ring(1.17f, 0), int(N), IM_COL32(16, 10, 20, 255));
  int first = d.VtxBuffer.Size;
  d.AddConvexPolyFilled(ring(1.07f, 0), int(N), IM_COL32_WHITE);
  Shine(d, first, c.y - 17 * s, c.y + 17 * s, Lighten(rim, .75f), rim, Darken(rim, .55f));
  first = d.VtxBuffer.Size;
  d.AddConvexPolyFilled(ring(.89f, 0), int(N), IM_COL32_WHITE);
  Shine(d, first, c.y - 14 * s, c.y + 14 * s, Darken(rim, .6f), Darken(rim, .3f), Lighten(rim, .35f));
  first = d.VtxBuffer.Size;
  d.AddConvexPolyFilled(ring(.80f, 0), int(N), IM_COL32_WHITE);
  Shine(d, first, c.y - 13 * s, c.y + 13 * s, Lighten(face, .3f), face, Darken(face, .45f));
  d.AddEllipseFilled({c.x, c.y - 6.5f * s}, {8.5f * s, 4.2f * s}, IM_COL32(255, 255, 255, 34), 0, 18);
  Glint(d, {c.x - 7.5f * s, c.y - 9 * s}, 6 * s,
        std::max(0.f, float(std::sin(ImGui::GetTime() * 1.9 + phase)) - .55f) * 2.2f);
}

// Nameplate ground: a soft top-to-bottom shade, a bevel and a piece of pattern at each end.
inline void Plate(ImDrawList& d, ImVec2 start, ImVec2 end, float s, ImU32 ground, Motif motif, ImU32 accent) {
  d.AddRectFilled({start.x - 1.4f * s, start.y - 1.4f * s}, {end.x + 1.4f * s, end.y + 1.4f * s},
                  IM_COL32(18, 8, 22, 255), 2.4f * s);
  d.AddRectFilledMultiColor(start, end, Lighten(ground, .55f), Lighten(ground, .55f), Darken(ground, .08f),
                            Darken(ground, .08f));
  d.AddRect(start, end, accent, 0, 0, 1.3f * s);
  d.AddLine({start.x + 2 * s, start.y + 1.6f * s}, {end.x - 2 * s, start.y + 1.6f * s}, IM_COL32(255, 255, 255, 150),
            .8f * s);
  const float mid = (start.y + end.y) / 2;
  (void)motif;
  Gem(d, {start.x + s, mid}, 3.4f * s, accent);
  Gem(d, {end.x - s, mid}, 3.4f * s, accent);
}

}  // namespace uno::art
