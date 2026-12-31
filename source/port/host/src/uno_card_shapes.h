#pragma once
// Card Shapes: a symbol of its own for each card colour, added to the faces in
// the table movie, so it goes wherever the card goes. Red is a circle, blue a
// square, green a triangle and yellow a star. Card backs and undecided wild
// cards get none. Works on an unpacked ("FWS") movie that exports "Deck".

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace uno::card_shapes {

// Card units (a card is 80 x 122). To the upper right of the top-left number,
// and, mirrored, to the lower left of the bottom-right one.
inline constexpr int kLeftX = 30, kLeftY = 13, kRightX = 80 - kLeftX, kRightY = 122 - kLeftY;
inline constexpr double kRadius = 5.0;

namespace detail {

struct Bits {
  std::string out;
  uint32_t acc = 0;
  int used = 0;
  void Put(uint32_t value, int count) {
    for (int i = count - 1; i >= 0; --i) {
      acc = (acc << 1) | ((value >> i) & 1u);
      if (++used == 8) out.push_back(char(acc)), acc = 0, used = 0;
    }
  }
  void Signed(int value, int count) { Put(uint32_t(value) & ((1u << count) - 1u), count); }
  std::string Done() {
    if (used) out.push_back(char(acc << (8 - used))), acc = 0, used = 0;
    return std::move(out);
  }
};

inline int Width(int value) {
  int n = 1;
  for (int v = value < 0 ? ~value : value; v; v >>= 1) ++n;
  return n;
}

inline std::string U16(unsigned v) { return {char(v & 0xFF), char((v >> 8) & 0xFF)}; }

inline std::string Tag(unsigned code, const std::string& body) {
  std::string out = U16((code << 6) | unsigned(std::min<size_t>(body.size(), 63)));
  if (body.size() >= 63) {
    for (int i = 0; i < 4; ++i) out.push_back(char((body.size() >> (8 * i)) & 0xFF));
  }
  return out + body;
}

struct Point { int x, y; };  // twips
struct Edge { Point control, end; bool curved; };

inline void Outline(int shape, Point& start, std::vector<Edge>& edges) {
  constexpr double kPi = 3.14159265358979323846;
  const double r = kRadius * 20;
  const auto at = [](double x, double y) { return Point{int(std::lround(x)), int(std::lround(y))}; };
  std::vector<Point> corners;
  if (shape == 0) {  // circle, as eight curves
    start = at(r, 0);
    for (int i = 1; i <= 8; ++i) {
      const double a = i * kPi / 4, mid = a - kPi / 8, far = r / std::cos(kPi / 8);
      edges.push_back({at(far * std::cos(mid), far * std::sin(mid)), at(r * std::cos(a), r * std::sin(a)), true});
    }
    return;
  }
  if (shape == 1) {  // square
    const double h = r * 0.85;
    corners = {at(-h, -h), at(h, -h), at(h, h), at(-h, h)};
  } else if (shape == 2) {  // triangle
    corners = {at(0, -r * 1.15), at(r * 1.1, r * 0.8), at(-r * 1.1, r * 0.8)};
  } else {  // five-pointed star
    for (int i = 0; i < 10; ++i) {
      const double a = -kPi / 2 + i * kPi / 5, length = i % 2 ? r * 0.55 : r * 1.3;
      corners.push_back(at(length * std::cos(a), length * std::sin(a)));
    }
  }
  start = corners.front();
  for (size_t i = 1; i <= corners.size(); ++i) edges.push_back({{}, corners[i % corners.size()], false});
}

// DefineShape: white with a black edge, centred on the origin.
inline std::string DefineShape(unsigned id, int shape) {
  Point start{};
  std::vector<Edge> edges;
  Outline(shape, start, edges);
  Bits bounds;
  const int extent = int(kRadius * 20 * 1.4) + 30;
  bounds.Put(uint32_t(Width(extent) > Width(-extent) ? Width(extent) : Width(-extent)), 5);
  const int nbits = std::max(Width(extent), Width(-extent));
  for (int v : {-extent, extent, -extent, extent}) bounds.Signed(v, nbits);
  std::string body = U16(id) + bounds.Done();
  body += {1, 0, char(0xFF), char(0xFF), char(0xFF)};  // one fill: solid white
  body += std::string{1} + U16(34) + std::string{0, 0, 0};  // one line: 1.7 px black
  Bits b;
  b.Put(1, 4), b.Put(1, 4);                    // one fill bit, one line bit
  b.Put(0, 1), b.Put(0b01101, 5);              // style change: line, fill 1, move
  b.Put(uint32_t(std::max(Width(start.x), Width(start.y))), 5);
  const int move = std::max(Width(start.x), Width(start.y));
  b.Signed(start.x, move), b.Signed(start.y, move);
  b.Put(1, 1), b.Put(1, 1);                    // fill 1 = white, line = black
  Point pen = start;
  for (const Edge& e : edges) {
    b.Put(1, 1), b.Put(e.curved ? 0 : 1, 1);
    if (e.curved) {
      const int d[4] = {e.control.x - pen.x, e.control.y - pen.y, e.end.x - e.control.x, e.end.y - e.control.y};
      int n = 2;
      for (int v : d) n = std::max(n, Width(v));
      b.Put(uint32_t(n - 2), 4);
      for (int v : d) b.Signed(v, n);
    } else {
      const int dx = e.end.x - pen.x, dy = e.end.y - pen.y;
      const int n = std::max({2, Width(dx), Width(dy)});
      b.Put(uint32_t(n - 2), 4), b.Put(1, 1);
      b.Signed(dx, n), b.Signed(dy, n);
    }
    pen = e.end;
  }
  b.Put(0, 6);
  return Tag(2, body + b.Done());
}

// A MATRIX placing at (x, y) card units, turned half round for the mirrored one.
inline std::string Matrix(int x, int y, bool turned) {
  Bits b;
  if (turned) {
    b.Put(1, 1), b.Put(18, 5), b.Signed(-65536, 18), b.Signed(-65536, 18);
  } else {
    b.Put(0, 1);
  }
  b.Put(0, 1);
  const int tx = x * 20, ty = y * 20, n = std::max(Width(tx), Width(ty));
  b.Put(uint32_t(n), 5), b.Signed(tx, n), b.Signed(ty, n);
  return b.Done();
}

// 0 red, 1 blue, 2 green, 3 yellow, -1 none, from a card frame's label.
inline int ColourOf(std::string_view label) {
  const auto colour = [](char c) { return c == 'R' ? 0 : c == 'B' ? 1 : c == 'G' ? 2 : c == 'Y' ? 3 : -1; };
  if (label.size() == 2 && std::string_view("0123456789DRS").find(label[1]) != std::string_view::npos)
    return colour(label[0]);
  if (label.size() == 3 && (label.substr(1) == "Wi" || label.substr(1) == "W4")) return colour(label[0]);
  return -1;
}

inline bool DefinesCharacter(unsigned code) {
  for (unsigned c : {2u, 6u, 7u, 10u, 11u, 14u, 20u, 21u, 22u, 32u, 33u, 34u, 35u, 36u, 37u, 39u, 46u, 48u, 60u, 75u,
                     83u, 84u, 87u, 90u, 91u}) {
    if (code == c) return true;
  }
  return false;
}

struct Found { unsigned code; size_t at, body, size; };

inline bool Next(const std::string& data, size_t& pos, size_t end, Found& tag) {
  if (pos + 2 > end) return false;
  tag.at = pos;
  const unsigned head = uint8_t(data[pos]) | uint8_t(data[pos + 1]) << 8;
  pos += 2;
  size_t size = head & 63;
  if (size == 63) {
    if (pos + 4 > end) return false;
    size = 0;
    for (int i = 0; i < 4; ++i) size |= size_t(uint8_t(data[pos + i])) << (8 * i);
    pos += 4;
  }
  if (size > end - pos) return false;
  tag.code = head >> 6, tag.body = pos, tag.size = size;
  pos += size;
  return true;
}

}  // namespace detail

// Adds the shapes to `movie`. False, and no change, when it isn't a card movie.
inline bool Add(std::string& movie) {
  using namespace detail;
  if (movie.size() < 16 || movie.compare(0, 3, "FWS") != 0) return false;
  const size_t rect = (5 + (uint8_t(movie[8]) >> 3) * 4 + 7) / 8;
  const size_t first = 8 + rect + 4;
  if (first >= movie.size()) return false;

  const auto word = [&](size_t at) { return unsigned(uint8_t(movie[at]) | uint8_t(movie[at + 1]) << 8); };
  unsigned highest = 0;
  std::vector<unsigned> decks;
  Found tag{};
  for (size_t pos = first; Next(movie, pos, movie.size(), tag);) {
    if (DefinesCharacter(tag.code) && tag.size >= 2) highest = std::max(highest, word(tag.body));
    if (tag.code != 56 || tag.size < 2) continue;  // ExportAssets
    size_t at = tag.body + 2;
    for (unsigned i = 0, n = word(tag.body); i < n && at + 2 < tag.body + tag.size; ++i) {
      const unsigned id = word(at);
      const size_t end = movie.find('\0', at + 2);
      if (end == std::string::npos || end >= tag.body + tag.size) break;
      // The movie exports it many times over, always as the same character.
      if (std::string_view(movie).substr(at + 2, end - at - 2) == "Deck" &&
          std::find(decks.begin(), decks.end(), id) == decks.end()) decks.push_back(id);
      at = end + 1;
    }
  }
  if (decks.size() != 1 || highest > 0xFFF0) return false;
  const unsigned id = highest + 1;
  constexpr unsigned kDepth = 400;

  for (size_t pos = first; Next(movie, pos, movie.size(), tag);) {
    if (tag.code != 39 || tag.size < 4 || word(tag.body) != decks[0]) continue;
    std::string sprite = movie.substr(tag.body, 4);
    int shown = -1, coloured = 0;
    Found inner{};
    for (size_t at = tag.body + 4; Next(movie, at, tag.body + tag.size, inner);) {
      sprite.append(movie, inner.at, inner.body + inner.size - inner.at);
      if (inner.code != 43) continue;  // FrameLabel
      const int want = ColourOf(std::string_view(movie.data() + inner.body, strnlen(movie.data() + inner.body, inner.size)));
      if (want == shown) continue;
      for (unsigned side = 0; side < 2; ++side) {
        if (want < 0) {
          sprite += Tag(28, U16(kDepth + side));  // RemoveObject2
        } else {
          const char flags = shown < 0 ? 0x06 : 0x07;  // place, or replace
          sprite += Tag(26, std::string(1, flags) + U16(kDepth + side) + U16(id + want) +
                                Matrix(side ? kRightX : kLeftX, side ? kRightY : kLeftY, side != 0));
        }
      }
      shown = want;
      if (want >= 0) ++coloured;
    }
    if (!coloured) return false;
    std::string out = movie.substr(0, tag.at);
    for (int shape = 0; shape < 4; ++shape) out += DefineShape(id + shape, shape);
    out += Tag(39, sprite);
    out.append(movie, tag.body + tag.size, std::string::npos);
    for (int i = 0; i < 4; ++i) out[4 + i] = char((out.size() >> (8 * i)) & 0xFF);
    movie = std::move(out);
    return true;
  }
  return false;
}

}  // namespace uno::card_shapes
