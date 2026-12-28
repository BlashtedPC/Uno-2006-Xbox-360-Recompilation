#include <filesystem>
#include <system_error>
#include "../lang/guide_lang.h"
#include "ui.h"

#include "image.h"
#include "key_icons.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>

#include <imgui_internal.h>
#include <cstring>

namespace rexglue_guide::ui {
namespace {

// The atlas can't be re-rasterised at draw time (no dynamic font textures),
// so each face is baked twice and drawn from the closer size.
constexpr float kPi = 3.14159265f;
// Frames a replaced texture is kept: more than a renderer keeps in flight.
constexpr int kRetireFrames = 4;
constexpr float kSmallBake = 28.0f;
constexpr float kLargeBake = 56.0f;

// (Not "small"/"large": windows.h defines small as a macro.)
struct Face {
  ImFont* low = nullptr;
  ImFont* high = nullptr;
};
Face g_faces[size_t(assets::Font::kCount)];
float g_scale = 1.0f;

// Marks which baked font a public ImFont* stands for, so drawing can swap in
// the other bake by size.
const Face* FaceOf(ImFont* font) {
  for (const Face& face : g_faces) {
    if (face.low == font || face.high == font) return &face;
  }
  return nullptr;
}

ImFont* Pick(ImFont* font, float size) {
  const Face* face = FaceOf(font);
  if (!face || !face->low || !face->high) return font;
  return size <= kSmallBake * 1.15f ? face->low : face->high;
}

// Keep clipping on scalar boundaries, including malformed byte sequences.
size_t Utf8ScalarBytes(std::string_view text,size_t i) {
  const auto b=static_cast<unsigned char>(text[i]);
  const size_t n=b<0x80?1:b>=0xC2&&b<=0xDF?2:b>=0xE0&&b<=0xEF?3:b>=0xF0&&b<=0xF4?4:0;
  if(!n || n>text.size()-i)return 1;
  for(size_t k=1;k<n;++k)if((static_cast<unsigned char>(text[i+k])&0xC0)!=0x80)return 1;
  if(n>=3){
    const auto c=static_cast<unsigned char>(text[i+1]);
    if((b==0xE0&&c<0xA0)||(b==0xED&&c>=0xA0)||(b==0xF0&&c<0x90)||(b==0xF4&&c>=0x90))return 1;
  }
  return n;
}
size_t Utf8ScalarCount(std::string_view text){
  size_t count=0;
  for(size_t i=0;i<text.size();i+=Utf8ScalarBytes(text,i))++count;
  return count;
}
// For a single line, glyph advances and non-negative spacing make the
// measured prefix monotonic. Search boundaries instead of measuring every
// successively shorter string on every draw. Multiline labels use the
// conservative reverse scan because the ellipsis can move to another line.
template<class MeasureWidth>
std::string ClipLabel(std::string_view text,float width,MeasureWidth measure){
  if(measure(text)<=width)return std::string(text);
  if(measure("...")>width)return {};
  std::vector<size_t> positions{0};
  for(size_t i=0;i<text.size();){i+=Utf8ScalarBytes(text,i);positions.push_back(i);}
  std::string candidate;candidate.reserve(text.size()+3);
  auto fits=[&](size_t idx){
    candidate.assign(text.substr(0,positions[idx]));
    candidate.append("...");
    return measure(candidate)<=width;
  };
  size_t best=0;
  if(text.find('\n')!=std::string_view::npos){
    for(size_t i=positions.size()-1;i>0;--i)if(fits(i)){best=i;break;}
  }else{
    size_t l=0,h=positions.size();
    while(l+1<h){const size_t mid=l+(h-l)/2;if(fits(mid))l=mid;else h=mid;}
    best=l;
  }
  candidate.assign(text.substr(0,positions[best]));candidate.append("...");
  return candidate;
}

}  // namespace

// Japanese and Korean need the system's CJK font merged in; without one the Guide stays English.
static std::string CjkFontPath() {
  const bool korean = guide_lang::Current() == guide_lang::kKorean;
  std::vector<std::string> paths{"/system/fonts/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"};
  if (korean) paths.insert(paths.begin(), "C:/Windows/Fonts/malgun.ttf");
  else paths.insert(paths.begin(), {"C:/Windows/Fonts/YuGothR.ttc", "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/msgothic.ttc"});
  std::error_code error;
  for (const std::string& path : paths)
    if (std::filesystem::exists(path, error)) return path;
  return {};
}

void ConfigureFonts(ImFontAtlas* atlas) {
  std::string cjk;
  static ImVector<ImWchar> cjk_ranges;
  if (guide_lang::Current() == guide_lang::kJapanese || guide_lang::Current() == guide_lang::kKorean) {
    cjk = CjkFontPath();
    if (cjk.empty()) guide_lang::SetLanguage("en");
    else {
      // Only the characters the translations use, to keep the atlas small.
      ImFontGlyphRangesBuilder builder;
      for (const guide_lang::Row& row : guide_lang::kRows) builder.AddText(row.text[guide_lang::Current()]);
      cjk_ranges.clear();
      builder.BuildRanges(&cjk_ranges);
    }
  }
  // Latin-1, OE/oe, S/s caron, Y diaeresis, Euro, dashes and ellipses.
  static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x0152, 0x0153, 0x0160, 0x0161, 0x0178, 0x0178,
                                    0x2013, 0x2026, 0x20AC, 0x20AC, 0};
  for (size_t i = 0; i < size_t(assets::Font::kCount); ++i) {
    const auto ttf = assets::FontTtf(assets::Font(i));
    for (float size : {kSmallBake, kLargeBake}) {
      ImFontConfig config;
      config.FontDataOwnedByAtlas = false;
      config.OversampleH = 2;
      config.OversampleV = 1;
      config.PixelSnapH = false;
      ImFont* font = atlas->AddFontFromMemoryTTF(const_cast<uint8_t*>(ttf.data()), int(ttf.size()),
                                                 size, &config, kRanges);
      if (!cjk.empty()) {
        ImFontConfig extra;
        extra.MergeMode = true;
        extra.FontNo = guide_lang::Current() == guide_lang::kKorean && cjk.ends_with("Regular.ttc") ? 1 : 0;
        atlas->AddFontFromFileTTF(cjk.c_str(), size, &extra, cjk_ranges.Data);
      }
      (size == kSmallBake ? g_faces[i].low : g_faces[i].high) = font;
    }
  }
}

ImFont* Regular() {
  return g_faces[size_t(assets::Font::kRegular)].high;
}
ImFont* Semibold() {
  return g_faces[size_t(assets::Font::kSemibold)].high;
}
ImFont* Light() {
  return g_faces[size_t(assets::Font::kLight)].high;
}

float S() {
  return g_scale;
}

void SetScale(float scale) {
  g_scale = scale;
}

ImU32 WithAlpha(ImU32 col, float alpha) {
  const float a = float((col >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
  return (col & ~IM_COL32_A_MASK) | (ImU32(a + 0.5f) << IM_COL32_A_SHIFT);
}

ImVec2 Measure(ImFont* font, float size, std::string_view text) {
  text = guide_lang::Tr(text);
  // Never ImGui::GetFont(): that is the host's default (e.g. a recomp's own UI font).
  font = Pick(font ? font : Regular(), size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

void Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, std::string_view text) {
  text = guide_lang::Tr(text);
  font = Pick(font ? font : Regular(), size);
  dl->AddText(font, size, ImVec2(std::floor(pos.x), std::floor(pos.y)), col, text.data(),
              text.data() + text.size());
}

void TextFit(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col,
             std::string_view text, float max_width) {
  text = guide_lang::Tr(text);
  if (Measure(font, size, text).x <= max_width) {
    Text(dl, font, size, pos, col, text);
    return;
  }
  const std::string clipped=ClipLabel(text,max_width,[&](std::string_view v){return Measure(font,size,v).x;});
  if(!clipped.empty())Text(dl,font,size,pos,col,clipped);
}

void TextVertical(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 col,
                  std::string_view text) {
  const ImVec2 extent = Measure(font, size, text);
  const int first = dl->VtxBuffer.Size;
  Text(dl, font, size, ImVec2(center.x - extent.x * 0.5f, center.y - extent.y * 0.5f), col, text);
  // Turn 90 degrees clockwise about the centre: (x, y) -> (-y, x).
  for (int i = first; i < dl->VtxBuffer.Size; ++i) {
    ImVec2& p = dl->VtxBuffer[i].pos;
    const float dx = p.x - center.x;
    const float dy = p.y - center.y;
    p = ImVec2(center.x - dy, center.y + dx);
  }
}

std::string Upper(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (static_cast<unsigned char>(c) < 0x80) c = char(std::toupper(static_cast<unsigned char>(c)));
  }
  // Accented Latin-1 lowercase letters (UTF-8 C3 A0..BE, except the division sign).
  for (size_t i = 0; i + 1 < out.size(); ++i) {
    const auto next = static_cast<unsigned char>(out[i + 1]);
    if (static_cast<unsigned char>(out[i]) == 0xC3 && next >= 0xA0 && next <= 0xBE && next != 0xB7) out[i + 1] = char(next - 0x20);
  }
  return out;
}

float CapsWidth(ImFont* font, float size, std::string_view text, float spacing) {
  const std::string upper = Upper(guide_lang::Tr(text));
  return Measure(font, size, upper).x + spacing * float(std::max<size_t>(Utf8ScalarCount(upper), 1) - 1);
}

std::string FitCapsLabel(ImFont* font,float size,std::string_view text,float spacing,float max_width){
  text=guide_lang::Tr(text);
  return ClipLabel(text,max_width,[&](std::string_view v){return CapsWidth(font,size,v,spacing);});
}

void Caps(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, std::string_view text,
          float spacing) {
  const std::string upper = Upper(guide_lang::Tr(text));
  float x = pos.x;
  size_t i = 0;
  while (i < upper.size()) {
    // Step one UTF-8 character at a time.
    const size_t len=Utf8ScalarBytes(upper,i);
    const std::string_view ch(upper.data()+i,len);
    Text(dl, font, size, ImVec2(x, pos.y), col, ch);
    x += Measure(font, size, ch).x + spacing;
    i += len;
  }
}

void Shadow(ImDrawList* dl, ImVec2 min, ImVec2 max, float rounding, float spread, float alpha) {
  constexpr int kSteps = 8;
  for (int i = kSteps; i >= 1; --i) {
    const float t = float(i) / kSteps;
    const float grow = spread * t;
    const float a = alpha * (1.0f - t) * (1.0f - t) * 0.35f;
    dl->AddRectFilled(ImVec2(min.x - grow, min.y - grow * 0.6f), ImVec2(max.x + grow, max.y + grow),
                      IM_COL32(0, 0, 0, int(a * 255)), rounding + grow);
  }
}

void FaceButton(ImDrawList* dl, ImVec2 center, float radius, char letter) {
  ImU32 col = color::kButtonA;
  switch (letter) {
    case 'B': col = color::kButtonB; break;
    case 'X': col = color::kButtonX; break;
    case 'Y': col = color::kButtonY; break;
    default: break;
  }
  dl->AddCircleFilled(center, radius, col, 32);
  // A soft highlight across the top, as on the 360 buttons.
  dl->AddCircleFilled(ImVec2(center.x, center.y - radius * 0.28f), radius * 0.62f,
                      IM_COL32(255, 255, 255, 34), 32);
  dl->AddCircle(center, radius, IM_COL32(0, 0, 0, 70), 32, std::max(1.0f, radius * 0.08f));
  const char text[2] = {letter, 0};
  const float size = radius * 1.35f;
  const ImVec2 extent = Measure(Semibold(), size, text);
  Text(dl, Semibold(), size, ImVec2(center.x - extent.x * 0.5f, center.y - extent.y * 0.52f),
       color::kWhite, text);
}

void DrawGlyph(ImDrawList* dl, Glyph glyph, ImVec2 c, float s, ImU32 col) {
  const float t = std::max(1.5f, s * 0.08f);  // stroke
  switch (glyph) {
    case Glyph::kBell: {
      const float w = s * 0.62f;
      dl->PathArcTo(ImVec2(c.x, c.y - s * 0.08f), w * 0.5f, kPi, 2 * kPi, 16);
      dl->PathLineTo(ImVec2(c.x + w * 0.5f, c.y + s * 0.22f));
      dl->PathLineTo(ImVec2(c.x + w * 0.62f, c.y + s * 0.3f));
      dl->PathLineTo(ImVec2(c.x - w * 0.62f, c.y + s * 0.3f));
      dl->PathLineTo(ImVec2(c.x - w * 0.5f, c.y + s * 0.22f));
      dl->PathStroke(col, ImDrawFlags_Closed, t);
      dl->AddCircleFilled(ImVec2(c.x, c.y + s * 0.4f), s * 0.07f, col);
      dl->AddCircleFilled(ImVec2(c.x, c.y - s * 0.42f), s * 0.05f, col);
      break;
    }
    case Glyph::kPeople: {
      for (float dx : {-0.18f, 0.2f}) {
        const ImVec2 head(c.x + dx * s, c.y - s * 0.16f);
        dl->AddCircleFilled(head, s * 0.15f, col, 20);
        dl->PathArcTo(ImVec2(head.x, c.y + s * 0.38f), s * 0.24f, kPi, 2 * kPi, 16);
        dl->PathFillConvex(col);
      }
      break;
    }
    case Glyph::kAddPerson: {
      const ImVec2 head(c.x - s * 0.1f, c.y - s * 0.16f);
      dl->AddCircleFilled(head, s * 0.16f, col, 20);
      dl->PathArcTo(ImVec2(head.x, c.y + s * 0.4f), s * 0.27f, kPi, 2 * kPi, 16);
      dl->PathFillConvex(col);
      const ImVec2 p(c.x + s * 0.3f, c.y - s * 0.05f);
      dl->AddLine(ImVec2(p.x - s * 0.13f, p.y), ImVec2(p.x + s * 0.13f, p.y), col, t * 1.3f);
      dl->AddLine(ImVec2(p.x, p.y - s * 0.13f), ImVec2(p.x, p.y + s * 0.13f), col, t * 1.3f);
      break;
    }
    case Glyph::kTrophy: {
      const float w = s * 0.46f;
      dl->PathLineTo(ImVec2(c.x - w * 0.5f, c.y - s * 0.36f));
      dl->PathLineTo(ImVec2(c.x + w * 0.5f, c.y - s * 0.36f));
      dl->PathArcTo(ImVec2(c.x, c.y - s * 0.12f), w * 0.5f, 0.0f, kPi, 16);
      dl->PathFillConvex(col);
      dl->AddCircle(ImVec2(c.x - w * 0.55f, c.y - s * 0.2f), s * 0.11f, col, 16, t);
      dl->AddCircle(ImVec2(c.x + w * 0.55f, c.y - s * 0.2f), s * 0.11f, col, 16, t);
      dl->AddRectFilled(ImVec2(c.x - s * 0.05f, c.y + s * 0.1f), ImVec2(c.x + s * 0.05f, c.y + s * 0.28f),
                        col);
      dl->AddRectFilled(ImVec2(c.x - s * 0.2f, c.y + s * 0.28f), ImVec2(c.x + s * 0.2f, c.y + s * 0.38f),
                        col, s * 0.03f);
      break;
    }
    case Glyph::kCrate: {
      const ImVec2 a(c.x - s * 0.36f, c.y - s * 0.32f), b(c.x + s * 0.36f, c.y + s * 0.36f);
      dl->AddRect(a, b, col, s * 0.04f, 0, t);
      dl->AddLine(ImVec2(a.x, a.y + s * 0.2f), ImVec2(b.x, a.y + s * 0.2f), col, t);
      dl->AddLine(ImVec2(a.x, b.y - s * 0.2f), ImVec2(b.x, b.y - s * 0.2f), col, t);
      dl->AddLine(ImVec2(a.x, a.y + s * 0.2f), ImVec2(b.x, b.y - s * 0.2f), col, t);
      break;
    }
    case Glyph::kInvite: {
      const ImVec2 a(c.x - s * 0.4f, c.y - s * 0.26f), b(c.x + s * 0.4f, c.y + s * 0.3f);
      dl->AddRect(a, b, col, s * 0.04f, 0, t);
      dl->AddLine(a, ImVec2(c.x, c.y + s * 0.04f), col, t);
      dl->AddLine(ImVec2(b.x, a.y), ImVec2(c.x, c.y + s * 0.04f), col, t);
      break;
    }
    case Glyph::kInfo: {
      dl->AddCircle(c, s * 0.4f, col, 32, t);
      dl->AddCircleFilled(ImVec2(c.x, c.y - s * 0.18f), s * 0.05f, col);
      dl->AddLine(ImVec2(c.x, c.y - s * 0.04f), ImVec2(c.x, c.y + s * 0.22f), col, t * 1.2f);
      break;
    }
    case Glyph::kCheck: {
      dl->AddPolyline(std::array<ImVec2, 3>{ImVec2(c.x - s * 0.3f, c.y), ImVec2(c.x - s * 0.08f, c.y + s * 0.22f),
                                            ImVec2(c.x + s * 0.32f, c.y - s * 0.24f)}
                          .data(),
                      3, col, 0, t * 1.4f);
      break;
    }
  }
}

void Spinner(ImDrawList* dl, ImVec2 center, float radius, float time, ImU32 col) {
  constexpr int kDots = 8;
  for (int i = 0; i < kDots; ++i) {
    const float a = float(i) / kDots * 2.0f * kPi;
    const float phase = std::fmod(time * 1.4f - float(i) / kDots + 1.0f, 1.0f);
    dl->AddCircleFilled(ImVec2(center.x + std::cos(a) * radius, center.y + std::sin(a) * radius),
                        radius * 0.16f, WithAlpha(col, 0.25f + 0.75f * (1.0f - phase)), 12);
  }
}

// On a 24-unit grid, all white: the systems' logos (assets/icons), Windows'
// panes drawn, and iOS by name.
void PlatformBadge(ImDrawList* dl, Textures& textures, std::string_view platform, ImVec2 min, float size,
                   float alpha) {
  const float u = size / 24.0f;
  auto at = [&](float x, float y) { return ImVec2(min.x + x * u, min.y + y * u); };
  // White marks on a dark see-through tile, readable on any theme.
  const ImU32 tile = WithAlpha(IM_COL32(0, 0, 0, 110), alpha);
  const ImU32 white = WithAlpha(IM_COL32(255, 255, 255, 255), alpha);
  auto background = [&] { dl->AddRectFilled(min, at(24, 24), tile, size * 0.22f); };
  auto logo = [&](assets::Icon icon) {
    background();
    Image(dl, textures.Icon(icon), at(4.5f, 4.5f), at(19.5f, 19.5f), white);
  };
  if (platform == "windows") {
    background();
    dl->AddRectFilled(at(5, 5), at(11.3f, 11.3f), white);
    dl->AddRectFilled(at(12.7f, 5), at(19, 11.3f), white);
    dl->AddRectFilled(at(5, 12.7f), at(11.3f, 19), white);
    dl->AddRectFilled(at(12.7f, 12.7f), at(19, 19), white);
  } else if (platform == "linux") {
    logo(assets::Icon::kLinux);
  } else if (platform == "macos") {
    logo(assets::Icon::kApple);
  } else if (platform == "android") {
    logo(assets::Icon::kAndroid);
  } else if (platform == "ios") {
    // Its name: half the tile tall, narrowed if it would be wider than 20 units.
    background();
    float text_size = size * 0.5f;
    if (const float w = Measure(Semibold(), text_size, "iOS").x; w > 20 * u) text_size *= 20 * u / w;
    const ImVec2 ts = Measure(Semibold(), text_size, "iOS");
    Text(dl, Semibold(), text_size, ImVec2(min.x + (size - ts.x) * 0.5f, min.y + (size - ts.y) * 0.5f), white, "iOS");
  } else if (platform == "switch") {
    logo(assets::Icon::kSwitch);
  } else if (platform == "playstation") {
    logo(assets::Icon::kPlayStation);
  }
}

void UserTextureDeleter::operator()(ImTextureData* texture) const {
  if (ImGui::GetCurrentContext()) ImGui::UnregisterUserTexture(texture);
  delete texture;
}
static UserTexture CreateGuideTexture(const uint8_t* rgba, int width, int height) {
  if (!rgba || !ImGui::GetCurrentContext() || width <= 0 || height <= 0 || width > 4096 || height > 4096) return {};
  UserTexture t(new ImTextureData());
  t->Create(ImTextureFormat_RGBA32,width,height);
  std::memcpy(t->GetPixels(),rgba,size_t(width)*size_t(height)*4);
  t->UseColors = true;
  ImGui::RegisterUserTexture(t.get());
  return t;
}
static TextureRef Ref(const UserTexture& t) { return t ? TextureRef(t->GetTexRef()) : TextureRef{}; }
Textures::Textures() = default;
Textures::~Textures() = default;

namespace {

// The look of the 360's gamer tiles: a dark rounded border, a thin light rim
// inside it, and a gloss over the top that ends in a shallow curve.
void ApplyTileStyle(std::vector<uint8_t>& rgba, int w, int h) {
  const float size = float(std::min(w, h));
  const float border = std::max(2.0f, size * 0.03f);
  const float radius = size * 0.09f;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      uint8_t* p = &rgba[(size_t(y) * w + x) * 4];
      // Distance inside the rounded square (negative outside its corners).
      const float px = std::min(x + 0.5f, w - x - 0.5f), py = std::min(y + 0.5f, h - y - 0.5f);
      float inside = std::min(px, py);
      if (px < radius && py < radius) inside = radius - std::hypot(radius - px, radius - py);
      // Gloss: inside an ellipse above the picture, strongest at the top.
      const float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
      const float e = std::pow((u - 0.5f) / 1.05f, 2.0f) + std::pow(v + 0.55f, 2.0f);
      const float gloss_edge = std::clamp((1.0f - e) * size * 0.5f, 0.0f, 1.0f);
      const float gloss = gloss_edge * (0.20f - 0.08f * std::clamp(v / 0.45f, 0.0f, 1.0f));
      const float rim = std::clamp(1.0f - std::abs(inside - border - 0.75f), 0.0f, 1.0f) * 0.35f;
      const float dark = std::clamp(border - inside + 0.5f, 0.0f, 1.0f);
      for (int c = 0; c < 3; ++c) {
        float col = p[c];
        col += (255.0f - col) * (gloss + rim);
        col *= 1.0f - dark * 0.7f;
        p[c] = uint8_t(std::clamp(col, 0.0f, 255.0f));
      }
      p[3] = 255;
    }
  }
}

// A picture's size in pixels for drawing it at up to `drawn` (unscaled) pixels:
// near the size it's drawn at, as linear filtering of a much bigger one
// shimmers. Steps of 32, so a resized window doesn't make one per pixel.
int FitFor(float drawn) {
  return std::clamp(int(std::ceil(Px(drawn) / 32.0f)) * 32, 64, 1024);
}

}  // namespace

TextureRef Textures::Load(const std::string& key, std::span<const uint8_t> png, bool tile, int fit) {
  auto it = textures_.find(key);
  if (it != textures_.end()) return Ref(it->second);
  auto& slot = textures_[key];
  int w = 0, h = 0;
  auto pixels = image::Decode(png.data(), png.size(), &w, &h);
  if (fit > 0 && !pixels.empty() && std::max(w, h) > fit) {
    const int out_w = std::max(1, w * fit / std::max(w, h)), out_h = std::max(1, h * fit / std::max(w, h));
    pixels = image::ResizeBox(pixels.data(), w * 4, w, h, out_w, out_h);
    w = out_w;
    h = out_h;
  }
  if (tile && !pixels.empty()) ApplyTileStyle(pixels, w, h);
  if (!pixels.empty()) slot = CreateGuideTexture(pixels.data(), w, h);
  return Ref(slot);
}

TextureRef Textures::Rgba(const std::string& key, const uint8_t* rgba, int width, int height) {
  Drop(key);
  if (!rgba || width <= 0 || height <= 0) return {};
  auto& slot = textures_[key];
  slot = CreateGuideTexture(rgba, width, height);
  return Ref(slot);
}

TextureRef Textures::Existing(const std::string& key) const {
  const auto it=textures_.find(key);
  return it==textures_.end()?TextureRef{}:Ref(it->second);
}
TextureRef Textures::RgbaShared(const std::string& key, std::shared_ptr<const void> identity,
                               const uint8_t* rgba, int width, int height, uint64_t owner) {
  const auto it=rgba_sources_.find(key);
  if(identity&&it!=rgba_sources_.end()&&it->second.width==width&&it->second.height==height&&it->second.owner==owner&&it->second.bytes==rgba) {
    if(auto prior=it->second.identity.lock(); prior&&!prior.owner_before(identity)&&!identity.owner_before(prior))
      if(auto current=Existing(key);current)return current;
  }
  auto texture=Rgba(key,rgba,width,height);
  if(texture&&identity)rgba_sources_.insert_or_assign(key,RgbaSource{identity,width,height,owner,rgba});
  return texture;
}
void Textures::Drop(const std::string& key) {
  server_pictures_.Erase(key);
  rgba_sources_.erase(key);
  auto it = textures_.find(key);
  if (it == textures_.end()) return;
  if (it->second) retired_.push_back({kRetireFrames, std::move(it->second)});
  textures_.erase(it);
}

void Textures::EndFrame() {
  for (auto& r : retired_) --r.first;
  std::erase_if(retired_, [](const auto& r) { return r.first <= 0; });
#if defined(UNO_ANDROID_PORT)
  constexpr size_t kServerPictureLimit=64;
#else
  constexpr size_t kServerPictureLimit=192;
#endif
  // Retire only pictures not referenced by the completed frame. Drop keeps
  // the graphics allocation alive for the existing retirement window.
  for(const auto& key:server_pictures_.EndFrame(kServerPictureLimit))Drop(key);
}

TextureRef Textures::KeyIcon(std::string_view name) {
  return Load("key:" + std::string(name), assets::KeyIconPng(name));
}

// Icons are drawn at up to 52 px (scaled), gamerpics up to 112 (a gamer card).
TextureRef Textures::Icon(assets::Icon icon) {
  const int fit = FitFor(56.0f);
  return Load("icon" + std::to_string(int(icon)) + "_" + std::to_string(fit), assets::IconPng(icon), false, fit);
}

TextureRef Textures::Gamerpic(int index) {
  if(auto texture=ExactGamerpic(index);texture)return texture;
  return ExactGamerpic(0);
}
TextureRef Textures::ExactGamerpic(int index) {
  if(index<0)return {};
  const int fit = FitFor(112.0f);
  if (index >= assets::kGamerpicCount) {
    const std::string key = "pic" + std::to_string(index) + "_" + std::to_string(fit);
    if (const auto current=Existing(key);current) {
      server_pictures_.Touch(key);
      return current;
    }
    const std::string png = server_gamerpic ? server_gamerpic(index) : std::string();
    if (!png.empty()) {
      if(const auto current=Load(key, std::span(reinterpret_cast<const uint8_t*>(png.data()), png.size()), true, fit);current){
        server_pictures_.Touch(key);
        return current;
      }
    }
    // Missing and unusable remote pictures fall back to a stock picture.
    // Never retain failed/empty slots without an LRU entry.
    Drop(key);
    return {};
  }
  return Load("pic" + std::to_string(index) + "_" + std::to_string(fit), assets::GamerpicPng(index), false, fit);
}

void Image(ImDrawList* dl, TextureRef tex, ImVec2 min, ImVec2 max, ImU32 tint, float rounding) {
  if (!tex) return;
  if (rounding > 0.0f) {
    dl->AddImageRounded(tex, min, max, ImVec2(0, 0), ImVec2(1, 1), tint, rounding);
  } else {
    dl->AddImage(tex, min, max, ImVec2(0, 0), ImVec2(1, 1), tint);
  }
}

}  // namespace rexglue_guide::ui
