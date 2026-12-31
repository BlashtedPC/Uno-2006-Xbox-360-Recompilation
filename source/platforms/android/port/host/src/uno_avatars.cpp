#include "uno_avatars.h"
#include "thirdparty/rexglue_guide/src/net.h"
#include "uno_avatar_model.h"
#include "avatar_raster_worker.h"
#include "thirdparty/rexglue_guide/src/image.h"
#include "thirdparty/rexglue_guide/src/ui.h"

#include <rexglue_guide/guide.h>
#include <SDL3/SDL_misc.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cctype>
#include <fstream>
#include <vector>
#include <mutex>
#include <optional>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace uno::avatars {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using ItemPath = fs::path::string_type;
constexpr size_t kMaximumGlb = 32 * 1024 * 1024;
constexpr size_t kMaximumEntries = 128;
constexpr size_t kMaximumAvatars = 24;

std::string Utf8(const fs::path& path) {
  auto s = path.u8string();
  return {reinterpret_cast<const char*>(s.data()), s.size()};
}
bool RealLocalEntry(const fs::path& path, fs::file_type kind) {
  std::error_code ec;
  if (fs::symlink_status(path, ec).type() != kind || ec) return false;
#if defined(_WIN32)
  const auto attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
  return true;
}

struct Item {
  fs::path path;
  fs::file_time_type modified;
  uintmax_t bytes{};
};
struct Loaded {
  Item file;
  std::shared_ptr<const avatar::Model> model;
  avatar::Image still;
  int idle = -1;
  std::array<int, motion::kActions> reaction{};
  std::vector<int> fidgets;
};
struct RasterRequest {
  std::shared_ptr<const Loaded> avatar;
  int clip;
  float sample;
};
avatar::SingleRasterWorker<RasterRequest,avatar::Image> raster_worker(
    [](const RasterRequest& request){return request.avatar->model->Render(96,request.clip,request.sample);});
struct State {
  fs::path root;
  std::vector<Item> files;
  std::shared_ptr<const Loaded> selected;
  ItemPath pinned;
  std::string error;
  uint64_t request{};
  uint64_t reaction_scene{};
  Clock::time_point reaction_at{};
  Reaction reaction = Reaction::kPlayCard;
  bool scanning = true;
};
std::mutex mutex;
State state;
std::jthread worker;

void ScanLoop(std::stop_token stop, fs::path root) {
  uint64_t observed = UINT64_MAX;
  Clock::time_point next_scan{};
  std::shared_ptr<const Loaded> cached;
  std::optional<Item> last_attempt;
  std::string last_error;
  while (!stop.stop_requested()) {
    ItemPath pinned;
    uint64_t request;
    {
      std::lock_guard lock(mutex);
      pinned = state.pinned;
      request = state.request;
    }
    const bool forced = request != observed;
    if (!forced && Clock::now() < next_scan) {
      std::this_thread::sleep_for(100ms);
      continue;
    }
    observed = request;
    next_scan = Clock::now() + 2s;
    std::vector<Item> files;
    std::string error;
    std::error_code ec;
    if (!RealLocalEntry(root, fs::file_type::directory)) {
      error = "The Avatars folder is unavailable.";
    } else {
      size_t processed = 0;
      for (fs::directory_iterator it(root, ec), end; !ec && it != end && !stop.stop_requested();
           it.increment(ec)) {
        if (++processed > kMaximumEntries) break;
        auto ext = Utf8(it->path().extension());
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".glb" || !RealLocalEntry(it->path(), fs::file_type::regular)) continue;
        std::error_code file_ec;
        auto size = it->file_size(file_ec);
        if (file_ec) continue;
        auto modified = it->last_write_time(file_ec);
        if (file_ec) continue;
        files.push_back({it->path(), modified, size});
      }
      if (ec) error = "UNO could not scan the Avatars folder.";
    }
    std::sort(files.begin(), files.end(), [](const Item& a, const Item& b) {
      return a.path.filename() < b.path.filename();
    });
    if (files.size() > kMaximumAvatars) files.resize(kMaximumAvatars);
    const auto selected = pinned.empty() ? files.begin() : std::find_if(
        files.begin(), files.end(), [&](const auto& o) { return o.path.filename().native() == pinned; });
    if (selected == files.end()) {
      cached.reset();
      last_attempt.reset();
      if (error.empty() && !pinned.empty()) error = "The selected avatar file is missing.";
    } else if (!last_attempt || last_attempt->path != selected->path ||
               last_attempt->modified != selected->modified || last_attempt->bytes != selected->bytes || forced) {
      last_attempt = *selected;
      auto load = std::make_shared<Loaded>();
      load->file = *selected;
      cached.reset();
      if (selected->bytes < 20 || selected->bytes > kMaximumGlb) {
        error = "This avatar is empty or exceeds UNO's 32 MB limit.";
      } else {
        try {
          std::ifstream stream(selected->path, std::ios::binary);
          std::vector<uint8_t> bytes(static_cast<size_t>(selected->bytes));
          if (stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) &&
              stream.peek() == std::ifstream::traits_type::eof()) {
            load->model = avatar::Model::Load(bytes, [](auto png) {
              int width = 0, height = 0;
              auto rgba = rexglue_guide::image::Decode(png.data(), png.size(), &width, &height);
              return avatar::Image{static_cast<unsigned>(width), static_cast<unsigned>(height), std::move(rgba)};
            });
          }
          if (load->model) {
            load->still = load->model->Render();
            load->reaction.fill(-1);
            int idle_score = 0;
            std::array<int, motion::kActions> scores{};
            for (size_t i = 0; i < load->model->ClipCount(); ++i) {
              const auto name = load->model->ClipName(i);
              if (!(load->model->ClipDuration(i) > 0)) continue;
              if (const auto score = motion::IdleScore(name); score > idle_score) {
                idle_score = score; load->idle = int(i);
              }
              if (motion::Fidget(name)) load->fidgets.push_back(int(i));
              for (size_t event = 0; event < scores.size(); ++event) {
                if (const auto score = motion::Score(Reaction(event), name); score > scores[event]) {
                  scores[event] = score; load->reaction[event] = int(i);
                }
              }
            }
            if (!load->still.rgba.empty()) cached = std::move(load);
          }
        } catch (const std::exception&) { /* An optional, unreadable avatar never stops UNO. */ }
        if (!cached) error = "UNO couldn't display this GLB. Export it again with Avatar Aura.";
      }
      last_error = error;
    } else if (!cached) {
      error = last_error;
    }
    {
      std::lock_guard lock(mutex);
      if (state.request == request) {
        state.files = std::move(files);
        state.error = std::move(error);
        state.selected = cached;
        state.scanning = false;
      }
    }
  }
}

void Pick(const ItemPath& filename) {
  std::lock_guard lock(mutex);
  state.pinned = filename;
  state.selected.reset();
  state.scanning = true;
  ++state.request;
#if defined(_WIN32)
  auto temp = state.root / (L".uno-avatar-selection-" + std::to_wstring(GetCurrentProcessId()) +
                            L"-" + std::to_wstring(GetTickCount64()) + L".tmp");
  auto dest = state.root / L".uno-avatar-selection";
  if (RealLocalEntry(state.root, fs::file_type::directory) && filename.size() <= 255) {
    const auto text = Utf8(fs::path(filename));
    const auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
      DWORD wrote = 0;
      const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr) &&
                      wrote == text.size();
      CloseHandle(file);
      if (!ok || !MoveFileExW(temp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(temp.c_str());
    }
  }
#else
  if (RealLocalEntry(state.root, fs::file_type::directory) && filename.size() <= 255) {
    const auto dest = state.root / ".uno-avatar-selection";
    const auto temp = state.root / (".uno-avatar-selection-" +
        std::to_string(Clock::now().time_since_epoch().count()) + ".tmp");
    const auto text = Utf8(fs::path(filename));
    std::error_code ec;
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (file) fs::rename(temp, dest, ec);
    if (!file || ec) fs::remove(temp, ec);
  }
#endif
}
}

void SetRoot(const fs::path& root) {
  Stop();
  if (root.empty() || !root.is_absolute()) return;
  std::error_code ec;
  fs::create_directories(root, ec);
  {
    std::lock_guard lock(mutex);
    state = {};
    state.root = root;
    auto cfg = root / ".uno-avatar-selection";
    if (RealLocalEntry(root, fs::file_type::directory) && RealLocalEntry(cfg, fs::file_type::regular)) {
      std::ifstream file(cfg, std::ios::binary);
      std::array<char, 1024> bytes{};
      file.read(bytes.data(), bytes.size());
      const std::string value(bytes.data(), size_t(file.gcount()));
      if (file.eof() && !value.empty() && value.find_first_of("/\\:\r\n") == std::string::npos &&
          value.find('\0') == std::string::npos) {
        try {
          state.pinned = fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(value.data()),
                                                value.size())).native();
        } catch (const std::exception&) { /* Ignore malformed selection. */ }
      }
    }
  }
  worker = std::jthread(ScanLoop, root);
}

void Stop() {
  raster_worker.Stop();
  if (worker.joinable()) {
    worker.request_stop();
    worker.join();
  }
}

void DrawMenu(rexglue_guide::Menu& menu) {
  using Menu = rexglue_guide::Menu;
  State snapshot;
  {
    std::lock_guard lock(mutex);
    snapshot = state;
  }
  menu.Text("Drop an Avatar Aura GLB into your Avatars folder. Choosing Avatar in UNO's Player Settings shares its rendered portrait with compatible players in the current match. Choose Gamerpic to stop sharing.");
  if (menu.Button("Open Avatars Folder", {.disabled = snapshot.root.empty()})) {
    std::error_code ec;
    fs::create_directories(snapshot.root, ec);
#if defined(_WIN32)
    if (RealLocalEntry(snapshot.root, fs::file_type::directory))
      ShellExecuteW(nullptr, L"open", snapshot.root.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif !defined(__ANDROID__)
    if (RealLocalEntry(snapshot.root, fs::file_type::directory)) {
      std::string url = "file://";
      constexpr char hex[] = "0123456789ABCDEF";
      for (const unsigned char c : Utf8(snapshot.root)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '/' || c == '-' || c == '_' || c == '.' || c == '~') url += char(c);
        else { url += '%'; url += hex[c >> 4]; url += hex[c & 15]; }
      }
      SDL_OpenURL(url.c_str());
    }
#endif
  }
  if (menu.Button("How to Create an Avatar"))
    SDL_OpenURL("https://github.com/panedivitasei/AvatarEditorRecomp#companion-tool");
  if (menu.Button("Rescan Avatars")) {
    std::lock_guard lock(mutex);
    ++state.request;
    state.scanning = true;
  }
  if (snapshot.scanning) menu.Text("Checking for avatars...", Menu::Tone::kDim);
  if (!snapshot.error.empty()) menu.Text(snapshot.error + " Your gamerpic will be used instead.", Menu::Tone::kError);
  else if (snapshot.files.empty() && !snapshot.scanning)
    menu.Text("No compatible file found. UNO will use your gamerpic.", Menu::Tone::kDim);
  if (snapshot.selected) {
    auto avatar = snapshot.selected;
    menu.Button("Avatar Preview", {.detail = Utf8(avatar->file.path.stem()),
      .preview = [avatar](auto& textures, auto& draw, float x, float y, float width, bool) {
        const auto tex=textures.RgbaShared("uno-avatar-preview",avatar,avatar->still.rgba.data(),avatar->still.width,avatar->still.height);
        if (tex) {
          draw.AddRectFilled({x,y}, {x+width,y+width}, IM_COL32(25, 19, 37, 255), width * .08f);
          draw.AddImage(tex, {x,y}, {x+width,y+width});
        }
      }});
  }
  if (!snapshot.pinned.empty() && menu.Button("Use First Avatar Automatically")) Pick({});
  size_t i = 0;
  for (const auto& item : snapshot.files) {
    auto raw = Utf8(item.path.filename());
    for (auto& c : raw) if (c == '#' || static_cast<unsigned char>(c) < 32) c = '_';
    const bool chosen = snapshot.selected && snapshot.selected->file.path == item.path;
    if (menu.Button(raw + "###avatar" + std::to_string(i++), chosen ? "Selected" : "")) Pick(item.path.filename().native());
  }
}

void React(uint64_t scene, Reaction action) {
  if (!scene || size_t(action) >= motion::kActions) return;
  std::lock_guard lock(mutex);
  const auto now = Clock::now();
  if (state.reaction_scene == scene && state.reaction == action && now - state.reaction_at < 120ms) return;
  state.reaction_scene = scene;
  state.reaction = action;
  state.reaction_at = now;
}

bool DrawPortrait(rexglue_guide::ui::Textures& textures, ImDrawList& draw,
                  float x, float y, float size, Mode mode, bool camera_active, uint64_t scene) {
  // Menu properties and native camera mode are observed on the guest thread.
  // Upload stays on the UI thread; model rasterization and asset reads run separately.
  if (mode != Mode::kAvatar || camera_active) return false;
  std::shared_ptr<const Loaded> avatar;
  Clock::time_point reaction_at{};
  Reaction action = Reaction::kPlayCard;
  {
    std::lock_guard lock(mutex);
    avatar = state.selected;
    if (state.reaction_scene == scene) {
      reaction_at = state.reaction_at;
      action = state.reaction;
    }
  }
  if (!ShowAvatar(mode, bool(avatar), camera_active)) return false;
  const auto now = Clock::now();
  static Clock::time_point last_frame{}, idle_at{};
  static std::weak_ptr<const Loaded> last_avatar, idle_avatar;
  static uint64_t idle_scene = 0;
  auto texture=textures.Existing("uno-avatar-match");
  static int last_clip = -2;
  static float last_sample = -1.f;
  static uint64_t raster_scene=0,raster_generation=0;
  static avatar::Image shared_source;
  static Clock::time_point last_shared{};
  static uint64_t last_shared_epoch=0;
  if (idle_avatar.lock() != avatar || idle_scene != scene || idle_at == Clock::time_point{}) {
    idle_avatar = avatar; idle_scene = scene; idle_at = now;
  }
  const float elapsed = std::chrono::duration<float>(now - idle_at).count();
  const float rt = reaction_at == Clock::time_point{} ? -1.f :
      std::chrono::duration<float>(now - reaction_at).count();
  auto duration = [&](int clip) { return clip < 0 ? 0.f : avatar->model->ClipDuration(size_t(clip)); };
  const int direct = avatar->reaction[size_t(action)];
  const auto elapsed_reaction = motion::OneShot(action, rt, direct, duration(direct));
  int clip = avatar->idle;
  float seconds = motion::Loop(elapsed, duration(clip));
  motion::Pose visual{};
  if (elapsed_reaction.active) {
    if (elapsed_reaction.clip >= 0) {
      clip = elapsed_reaction.clip; seconds = elapsed_reaction.sample;
    } else {
      visual = motion::EventPose(action, rt / elapsed_reaction.duration);
    }
  } else {
    if (clip < 0) visual = motion::IdlePose(elapsed);
    const float phase = motion::Loop(elapsed, 13.f);
    if (phase >= 10.f) {
      const float dt = phase - 10.f;
      if (!avatar->fidgets.empty()) {
        const auto i = size_t(elapsed / 13.f) % avatar->fidgets.size();
        const int candidate = avatar->fidgets[i];
        const float d = std::min(3.f, duration(candidate));
        if (d > 0 && dt < d) { clip = candidate; seconds = duration(candidate) * dt / d; }
      } else if (dt < 1.f) {
        auto f = motion::FidgetPose(dt);
        visual.x += f.x; visual.y += f.y; visual.angle += f.angle;
      }
    }
  }
  const bool new_owner=last_avatar.lock()!=avatar || raster_scene!=scene;
  const bool changed_clip=last_clip!=clip;
  if(new_owner||changed_clip){
    ++raster_generation;
    last_avatar=avatar;raster_scene=scene;last_clip=clip;last_sample=-1.f;last_frame={};
    // Never show or share a texture left over from another selected avatar or
    // match. The already-rendered still is immediate while the worker begins.
    if(new_owner||clip<0||shared_source.rgba.empty()){
      shared_source=avatar->still;
      texture=textures.Rgba("uno-avatar-match",shared_source.rgba.data(),shared_source.width,shared_source.height);
      last_shared_epoch=0;
    }
  }
  if(auto frame=raster_worker.Take();frame && frame->generation==raster_generation &&
       frame->request.avatar==avatar && frame->request.clip==clip && !frame->result.rgba.empty()){
    shared_source=std::move(frame->result);
    texture=textures.Rgba("uno-avatar-match",shared_source.rgba.data(),shared_source.width,shared_source.height);
  }
  if(!texture&&!shared_source.rgba.empty())
    texture=textures.Rgba("uno-avatar-match",shared_source.rgba.data(),shared_source.width,shared_source.height);
  // One in-flight immutable CPU render. An earlier model/scene/clip completion
  // is discarded above; there is no backlog, no UI wait, and no GPU access
  // from the worker. Preserve the old <=12Hz rasterization cadence.
  if(clip>=0 && seconds!=last_sample && now-last_frame>=84ms &&
       raster_worker.Submit(RasterRequest{avatar,clip,seconds},raster_generation)){
    last_frame=now;last_sample=seconds;
  }
  if (!texture) return false;
  const ImVec2 min{x, y}, max{x + size, y + size};
  draw.AddRectFilled(min, max, IM_COL32(25, 19, 37, 255), size * .07f);
  draw.PushClipRect(min, max, true);
  const ImVec2 center{x + size * (.5f + visual.x), y + size * (.5f + visual.y)};
  const float radius = size * visual.scale * .5f;
  const float co = std::cos(visual.angle), si = std::sin(visual.angle);
  const auto demand=rexglue_guide::net::UnoAvatarDemandEpoch();
  if (demand && (demand!=last_shared_epoch || now-last_shared>=120ms) &&
      shared_source.width && shared_source.height && !shared_source.rgba.empty()) {
    constexpr unsigned side = rexglue_guide::net::UnoAvatarFrame::kSide;
    std::array<uint8_t, side*side*4> sample{};
    for (unsigned row=0; row<side; ++row) for (unsigned col=0; col<side; ++col) {
      const float x = (col + .5f)/side - .5f - visual.x;
      const float y = (row + .5f)/side - .5f - visual.y;
      const float u = .5f + (x*co+y*si)/visual.scale;
      const float v = .5f + (y*co-x*si)/visual.scale;
      if (u < 0 || u >= 1 || v < 0 || v >= 1) continue;
      const auto sx=std::min(unsigned(shared_source.width*u),shared_source.width-1);
      const auto sy=std::min(unsigned(shared_source.height*v),shared_source.height-1);
      const size_t base = 4ull*(sy*shared_source.width + sx);
      std::copy_n(shared_source.rgba.begin()+base,4,sample.begin()+4ull*(row*side+col));
    }
    if(rexglue_guide::net::PublishUnoAvatar(demand,sample,side,side)) {
      last_shared=now;last_shared_epoch=demand;
    }
  }
  const auto corner = [&](float i,float j) {
    return ImVec2{center.x + radius * (i*co-j*si), center.y + radius * (i*si+j*co)};
  };
  draw.AddImageQuad(texture, corner(-1,-1), corner(1,-1), corner(1,1), corner(-1,1));
  if (visual.mark > 0.f) {
    constexpr std::array<unsigned, motion::kActions> colors{
      0x63bbff,0xf5c747,0x5cccff,0xbb82ff,0xff734c,0x62ded0,0xffd864,0xfa67af,0x9cf367,0x86aaff};
    const unsigned rgb=colors[size_t(action)];
    const int alpha=int(visual.mark*210);
    draw.AddRect(min, max, IM_COL32((rgb>>16)&255,(rgb>>8)&255,rgb&255,alpha), size*.075f,0,2.0f);
  }
  draw.PopClipRect();
  return true;
}
}


