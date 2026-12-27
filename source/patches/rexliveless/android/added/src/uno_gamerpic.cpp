#include "live.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <map>
#include <mutex>
#include <span>

#include <rex/hook.h>
#include <rex/system/xtypes.h>

#include "assets.h"
#include "guest.h"
#include "image.h"
#include "uno_picture_owner.h"

namespace rexglue_guide {
namespace {

constexpr uint32_t kLegacyTileSize = 64;
constexpr uint32_t kLocalTileSize = 128;

struct Tile {
  std::vector<uint8_t> legacy;
  std::vector<uint8_t> large;
  std::vector<uint8_t> rgba;
};
struct OwnedTile { uint64_t owner; std::shared_ptr<const Tile> pixels; };
// Android libc++ lacks atomic<shared_ptr>; the shared_ptr atomic operations provide the same synchronization.
std::shared_ptr<const OwnedTile> g_guide_tile;
struct RowTile { int id; std::shared_ptr<const Tile> pixels; bool from_friend = false; };
std::mutex g_rows_lock;
std::map<uint64_t, RowTile> g_row_tiles;
uint64_t g_rows_viewer = 0;
thread_local uint64_t g_picture_owner = 0;
struct OwnerScope {
  uint64_t saved = g_picture_owner;
  explicit OwnerScope(uint64_t owner) { g_picture_owner = owner; }
  ~OwnerScope() { g_picture_owner = saved; }
};
thread_local bool g_local_tile_read = false;

struct LocalTileReadScope {
  explicit LocalTileReadScope(bool local) : previous(g_local_tile_read) {
    g_local_tile_read = local;
  }
  ~LocalTileReadScope() { g_local_tile_read = previous; }
  bool previous;
};

std::shared_ptr<const Tile> MakeTile(std::span<const uint8_t> png) {
  // Guide pictures are PNGs. Check the dimensions before decoding downloaded data.
  constexpr std::array<uint8_t, 8> kPng{137, 80, 78, 71, 13, 10, 26, 10};
  if (png.size() < 24 || !std::equal(kPng.begin(), kPng.end(), png.begin()) ||
      png.size() > 4 * 1024 * 1024 || guest::Load32(png.data() + 16) > 1024 ||
      guest::Load32(png.data() + 20) > 1024) {
    return {};
  }
  int width = 0;
  int height = 0;
  const auto rgba = image::Decode(png.data(), png.size(), &width, &height);
  if (rgba.empty()) return {};

  const int side = std::min(width, height);
  const int left = (width - side) / 2;
  const int top = (height - side) / 2;
  const auto make_pixels = [&](int size, bool guest_order = true) {
    auto pixels = image::ResizeBox(rgba.data() + (size_t(top) * width + left) * 4,
                                   width * 4, side, side, size, size);
    if (guest_order) for (size_t i = 0; i < pixels.size(); i += 4) {
      // UNO creates a linear A8R8G8B8 texture in big-endian guest memory.
      std::rotate(pixels.begin() + i, pixels.begin() + i + 3, pixels.begin() + i + 4);
    }
    return pixels;
  };
  return std::make_shared<Tile>(Tile{make_pixels(kLegacyTileSize), make_pixels(kLocalTileSize),
                                     make_pixels(kLegacyTileSize, false)});
}

}  // namespace

std::shared_ptr<const std::vector<uint8_t>> live::LocalUnoGamerpicRgba() {
  const auto picture = std::atomic_load(&g_guide_tile);
  std::lock_guard lock(g_rows_lock);
  if (!picture || !picture->owner || picture->owner != g_rows_viewer ||
      picture->pixels->rgba.size() != kLegacyTileSize * kLegacyTileSize * 4) return {};
  return {picture, &picture->pixels->rgba};
}

std::shared_ptr<const std::vector<uint8_t>> live::OtherUnoGamerpicRgba(const UnoPortraitSnapshot& profile,
                                                                       uint64_t owner) {
  const auto viewer = profile.viewer;
  if (!viewer || !owner || viewer == owner) return {};
  std::lock_guard lock(g_rows_lock);
  if (g_rows_viewer != viewer) return {};
  auto found = g_row_tiles.find(owner);
  if (found == g_row_tiles.end() || found->second.from_friend) {
    const auto account = std::find_if(profile.contacts.begin(), profile.contacts.end(),
        [&](const UnoPortraitSnapshot::Contact& f) { return f.xuid == owner; });
    const int pic = account == profile.contacts.end() ? -1 : account->gamerpic;
    if (pic < 0) return {};
    if (found == g_row_tiles.end() || found->second.id != pic) {
      if (found == g_row_tiles.end() && g_row_tiles.size() >= 256) g_row_tiles.erase(g_row_tiles.begin());
      found = g_row_tiles.insert_or_assign(owner, RowTile{pic, pic < assets::kGamerpicCount
          ? MakeTile(assets::GamerpicPng(pic)) : nullptr, true}).first;
    }
  }
  const auto& tile = found->second.pixels;
  if (!tile || tile->rgba.size() != kLegacyTileSize * kLegacyTileSize * 4) return {};
  return {tile, &tile->rgba};
}

void live::RecordUnoLeaderboardGamerpic(uint64_t viewer, uint64_t owner, int id) {
  if (!viewer || !owner) return;
  std::lock_guard lock(g_rows_lock);
  const auto profile = Snapshot();
  if (!profile.signed_in || profile.me.xuid != viewer) return;
  if (g_rows_viewer != viewer) {
    g_row_tiles.clear();
    g_rows_viewer = viewer;
  }
  if (id < 0) {
    g_row_tiles.erase(owner);
    return;
  }
  if (const auto i = g_row_tiles.find(owner); i != g_row_tiles.end() && i->second.id == id) {
    i->second.from_friend = false;
    return;
  }
  if (g_row_tiles.size() >= 256 && !g_row_tiles.contains(owner)) g_row_tiles.erase(g_row_tiles.begin());
  g_row_tiles[owner] = {id, id < assets::kGamerpicCount ? MakeTile(assets::GamerpicPng(id)) : nullptr};
}

void RefreshRowPictures(Backend& backend) {
  static auto retry = std::chrono::steady_clock::time_point{};
  const auto now = std::chrono::steady_clock::now();
  if (now < retry) return;
  retry = now + std::chrono::milliseconds(250);
  static uint64_t cursor = 0;
  std::vector<std::pair<uint64_t, int>> work;
  const auto viewer = backend.signed_in() ? backend.me().xuid : 0;
  {
    std::lock_guard lock(g_rows_lock);
    if (!viewer || g_rows_viewer != viewer) return;
    auto it = g_row_tiles.upper_bound(cursor);
    for (size_t seen = 0; seen < g_row_tiles.size() && work.size() < 8; ++seen, ++it) {
      if (it == g_row_tiles.end()) it = g_row_tiles.begin();
      cursor = it->first;
      if (!it->second.pixels && it->second.id >= assets::kGamerpicCount)
        work.emplace_back(it->first, it->second.id);
    }
  }
  for (auto [owner, id] : work) {
    const auto png = backend.ServerGamerpic(id);
    auto tile = MakeTile({reinterpret_cast<const uint8_t*>(png.data()), png.size()});
    if (!tile) continue;
    std::lock_guard lock(g_rows_lock);
    if (g_rows_viewer != viewer) return;
    if (const auto it = g_row_tiles.find(owner); it != g_row_tiles.end() && it->second.id == id)
      it->second.pixels = std::move(tile);
  }
}

void live::RefreshUnoGamerpic(Backend& backend) {
  {
    std::lock_guard lock(g_rows_lock);
    const uint64_t viewer = backend.signed_in() ? backend.me().xuid : 0;
    if (g_rows_viewer != viewer) {
      g_row_tiles.clear();
      g_rows_viewer = viewer;
    }
  }
  if (backend.signed_in()) RefreshRowPictures(backend);
  using Clock = std::chrono::steady_clock;
  static uint64_t owner = 0;
  static int requested = -1;
  static bool loaded = false;
  static Clock::time_point retry;
  const uint64_t next_owner = backend.signed_in() ? backend.me().xuid : 0;
  const int id = next_owner ? backend.me().gamerpic : 0;
  if (id != requested || next_owner != owner) {
    // A pending download for the same account should not replace a usable
    // tile. A different account should never inherit the previous one's tile.
    if (next_owner != owner) std::atomic_store(&g_guide_tile, std::shared_ptr<const OwnedTile>{});
    owner = next_owner;
    requested = id;
    loaded = false;
    retry = {};
  }
  if (loaded || Clock::now() < retry) return;
  std::shared_ptr<const Tile> picture;
  if (id < assets::kGamerpicCount) {
    const int index = id >= 0 && id < assets::kGamerpicCount ? id : 0;
    picture = MakeTile(assets::GamerpicPng(index));
  } else {
    const auto png = backend.ServerGamerpic(id);
    picture = MakeTile({reinterpret_cast<const uint8_t*>(png.data()), png.size()});
  }
  if (picture) {
    std::atomic_store(&g_guide_tile, std::make_shared<const OwnedTile>(OwnedTile{owner, std::move(picture)}));
    loaded = true;
  }
  retry = Clock::now() + std::chrono::seconds(1);
}

}  // namespace rexglue_guide

// Only UNO's local gamerpic creation site changes size. The native allocator
// computes the texture footprint, pitch, and descriptor from these dimensions.
REX_HOOK_RAW(sub_920DBA88) {
  if (ctx.lr == 0x92096400 &&
      ctx.r4.u32 == rexglue_guide::kLegacyTileSize && ctx.r5.u32 == rexglue_guide::kLegacyTileSize) {
    ctx.r4.u64 = ctx.r5.u64 = rexglue_guide::kLocalTileSize;
  }
  return __imp__sub_920DBA88(ctx, base);
}

REX_HOOK_RAW(sub_920963A8) {
  using namespace rexglue_guide;
  // The TU5 texture queue stores the pending target XUID at +6176.
  // 92095DF8 calls this loader, then keeps the resulting texture under
  // that exact same XUID. The tile-key placeholders cannot identify it.
  constexpr uint32_t kPictureQueue = 0x923EE448;
  uint64_t owner = 0;
  if (ctx.lr == 0x92095F08 && ctx.r3.u32 == kPictureQueue &&
      REX_KERNEL_STATE()->title_id() == 0x584107F3) {
    if (const auto* id = guest::At(kPictureQueue + 6176)) owner = guest::Load64(id);
  }
  const OwnerScope scope(owner);
  return __imp__sub_920963A8(ctx, base);
}

REX_HOOK_RAW(sub_9215D6D0) {
  const bool local_tile = ctx.lr == 0x92096480;
  const rexglue_guide::LocalTileReadScope local_read(local_tile);
  if (local_tile && ctx.r7.u32 == rexglue_guide::kLegacyTileSize &&
      ctx.r6.u32 >= rexglue_guide::kLocalTileSize * 4) {
    ctx.r7.u64 = rexglue_guide::kLocalTileSize;
  }
  return __imp__sub_9215D6D0(ctx, base);
}

extern "C" REX_FUNC(__imp__XamReadTileToTexture) {
  using namespace rexglue_guide;
  using rex::X_RESULT;
  auto* kernel = REX_KERNEL_STATE();
  // Peers can share the placeholder key. Only inject the signed-in
  // account's picture during the known local tile creation call.
  if (!g_local_tile_read || kernel->title_id() != 0x584107F3 || ctx.r3.u32 != 9 ||
      ctx.r4.u32 != 0xC0DE0001 || ctx.r5.u64 != 0xC0DE0002 || ctx.r6.u32 != 0xFE) {
    return guest::CallOriginal("__imp__XamReadTileToTexture", ctx, base);
  }

  const uint32_t address = ctx.r7.u32;
  const uint32_t pitch = ctx.r8.u32;
  const uint32_t height = ctx.r9.u32;
  const uint32_t overlapped = ctx.r10.u32;
  if (height != kLegacyTileSize && height != kLocalTileSize) {
    return guest::Return(ctx, X_ERROR_INVALID_PARAMETER);
  }
  const uint32_t row_bytes = height * 4;
  const uint64_t size = uint64_t(height - 1) * pitch + row_bytes;
  auto* heap = kernel->memory()->LookupHeap(address);
  rex::memory::HeapAllocationInfo region{};
  if (!address || pitch < row_bytes || !heap ||
      !heap->QueryRegionInfo(address, &region) || !(region.protect & rex::memory::kMemoryProtectWrite) ||
      !(region.state & rex::memory::kMemoryAllocationCommit) ||
      uint64_t(address % heap->page_size()) + size > region.region_size) {
    return guest::Return(ctx, X_ERROR_INVALID_PARAMETER);
  }

  std::shared_ptr<const Tile> tile;
  const auto self = live::Snapshot();
  const uint64_t owner = g_picture_owner;
  const auto route = uno_picture::ForOwner(owner, self.signed_in ? self.me.xuid : 0);
  if (route == uno_picture::Route::kSelf) {
    if (const auto local = std::atomic_load(&g_guide_tile); local && local->owner == owner)
      tile = local->pixels;
  } else if (route == uno_picture::Route::kRemote && self.signed_in) {
    std::lock_guard lock(g_rows_lock);
    if (const auto it = g_row_tiles.find(owner); g_rows_viewer == self.me.xuid && it != g_row_tiles.end())
      tile = it->second.pixels;
  }
  if (!tile) {
    // Transparent stock-sized tile, never the local sign-in picture.
    static const auto missing = std::make_shared<const Tile>(Tile{
        std::vector<uint8_t>(kLegacyTileSize * kLegacyTileSize * 4),
        std::vector<uint8_t>(kLocalTileSize * kLocalTileSize * 4)});
    tile = missing;
  }
  if (!tile) return guest::Return(ctx, X_ERROR_FUNCTION_FAILED);
  const auto& pixels = height == kLocalTileSize ? tile->large : tile->legacy;
  auto* buffer = guest::At(address);
  for (uint32_t y = 0; y < height; ++y) {
    std::memcpy(buffer + size_t(y) * pitch, pixels.data() + y * row_bytes, row_bytes);
  }
  if (overlapped) {
    kernel->CompleteOverlappedImmediate(overlapped, X_ERROR_SUCCESS);
    return guest::Return(ctx, X_ERROR_IO_PENDING);
  }
  guest::Return(ctx, X_ERROR_SUCCESS);
}
