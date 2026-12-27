#pragma once

#include "uno_guide_profile.h"
#include "uno_android_resolution.h"
#include "thirdparty/rexglue_guide/third_party/nlohmann/json.hpp"
#include <rexglue_guide/guide.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace uno {

class GuideSettingsMenu {
 public:
  GuideSettingsMenu(std::filesystem::path manifest, std::filesystem::path config, bool launcher)
      : manifest_(std::move(manifest)), config_(std::move(config)), launcher_(launcher) {}

  void Draw(rexglue_guide::Menu& menu) {
    using Tone = rexglue_guide::Menu::Tone;
    if (definitions_.empty() && !LoadManifest()) {
      menu.Text("Open UNO through RecompLauncher or Start UNO.cmd to load its settings.", Tone::kError);
      return;
    }
    RefreshWhenClean();
    if (!snapshot_) {
      menu.Text("The settings file could not be read. No changes were made.", Tone::kError);
      if (menu.Button("Try Again")) Reload();
      return;
    }
    if (confirm_) {
      menu.Header("Restart required");
      menu.Text("These changes will take effect the next time you start UNO:");
      for (const auto& name : RestartChanges()) menu.Text(name, Tone::kDim);
      if (menu.Button("Save Anyway")) Save();
      if (menu.Button("Keep Editing")) confirm_ = false;
      return;
    }
#if defined(UNO_ANDROID_PORT)
    // On touch, use a visible menu row and full-size category choices rather
    // than the compact desktop tab strip.
    menu.Choice("Category", &category_, groups_);
#else
    menu.Tabs("Settings Categories", &category_, groups_);
#endif
    if (category_ >= 0 && size_t(category_) < groups_.size()) {
      for (const auto& d : definitions_) if (d.group == groups_[category_]) DrawDefinition(menu, d);
    }
    menu.Text("Changes marked restart required take effect after reopening UNO.", Tone::kDim);
    if (!status_.empty()) menu.Text(status_, failed_ ? Tone::kError : Tone::kDim);
    if (menu.Button("Save Settings", {.disabled = draft_ == base_})) {
      if (RestartChanges().empty()) Save();
      else confirm_ = true;
    }
    if (menu.Button("Discard Changes and Reload")) Reload();
    if (menu.Button("Restore Defaults")) {
      draft_ = defaults_;
      status_ = "Defaults selected. Save Settings to keep them.";
      failed_ = false;
    }
  }

 private:
  using Json = nlohmann::json;
  using Menu = rexglue_guide::Menu;
  struct Choice { std::string label; GuideSettingsValues values; };
  struct Binding { std::string label, key; };
  struct Definition {
    std::string id, label, group, help, slider, separator;
    bool restart = false;
    float min = 0, max = 0, step = 0;
    int slots = 0;
    GuideSettingsValues defaults, when;
    std::vector<Choice> choices;
    std::vector<Binding> bindings;
  };

  static bool ValidKey(std::string_view s) {
    return !s.empty() && s.size() <= 80 && s.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
  }

  static GuideSettingsValues Values(const Json& object) {
    if (!object.is_object()) throw std::runtime_error("Invalid settings values");
    GuideSettingsValues values;
    for (const auto& [key, value] : object.items()) {
      if (!ValidKey(key) || !value.is_string()) throw std::runtime_error("Invalid setting entry");
      values.emplace(key, value.get<std::string>());
    }
    return values;
  }

  bool LoadManifest() {
    if (!manifest_.is_absolute()) return false;
    std::error_code error;
    const auto size = std::filesystem::file_size(manifest_, error);
    if (error || !size || size > 1024 * 1024) return false;
    std::ifstream file(manifest_, std::ios::binary);
    std::string text(size, '\0');
    if (!file.read(text.data(), text.size())) return false;
    try {
      const auto manifest = Json::parse(text);
      const auto& settings = manifest.at("settings");
      if (!settings.is_array() || settings.empty() || settings.size() > 80) return false;
      std::vector<Definition> definitions;
      std::vector<std::string> groups;
      GuideSettingsValues defaults;
      std::set<std::string> seen;
      for (const auto& row : settings) {
        Definition d;
        d.id = row.at("id").get<std::string>();
        d.label = row.at("label").get<std::string>();
        d.group = row.at("group").get<std::string>();
        if (!ValidKey(d.id) || !seen.insert(d.id).second || d.label.empty() || d.group.empty()) return false;
        d.restart = d.label.ends_with(" (restart required)");
        d.help = row.value("help", "");
        d.defaults = Values(row.at("defaults"));
        if (row.contains("when")) d.when = Values(row.at("when"));
        if (row.contains("bindings")) {
          const auto& binding = row.at("bindings");
          d.separator = binding.value("separator", ",");
          d.slots = binding.at("max").get<int>();
          if (d.separator != "," || d.slots < 1 || d.slots > 3) return false;
          for (const auto& action : binding.at("actions")) {
            Binding b{action.at("label").get<std::string>(), action.at("key").get<std::string>()};
            if (!d.defaults.contains(b.key)) return false;
            d.bindings.push_back(std::move(b));
          }
          for (auto& [key, value] : d.defaults) value = Json(value).dump();
        } else if (row.contains("slider")) {
          const auto& slider = row.at("slider");
          d.slider = slider.at("key").get<std::string>();
          d.min = slider.at("min").get<float>();
          d.max = slider.at("max").get<float>();
          d.step = slider.at("step").get<float>();
          if (!d.defaults.contains(d.slider) || !std::isfinite(d.min) || !std::isfinite(d.max) ||
              !std::isfinite(d.step) || d.min >= d.max || d.step <= 0) return false;
        } else if (row.contains("choices")) {
          for (const auto& choice : row.at("choices")) {
            Choice c{choice.at("label").get<std::string>(), Values(choice.at("set"))};
            for (const auto& [key, value] : c.values) if (!d.defaults.contains(key)) return false;
            d.choices.push_back(std::move(c));
          }
          if (d.choices.size() < 2 || d.choices.size() > 32) return false;
#if defined(UNO_ANDROID_PORT)
          if (d.id == "render_resolution") {
            const auto display = android_resolution::Display();
            const auto default_mode = android_resolution::Choose(display, "", false);
            d.defaults.at("resolution") = Json(std::string(default_mode.name)).dump();
            std::erase_if(d.choices, [&](const Choice& c) {
              const auto requested = Json::parse(c.values.at("resolution")).get<std::string>();
              return requested != default_mode.name &&
                  std::none_of(android_resolution::kModes.begin(), android_resolution::kModes.end(),
                      [&](const auto& mode) { return mode.name == requested && android_resolution::Fits(mode,display); });
            });
          }
#endif
        } else return false;
        for (const auto& [key, v] : d.defaults) if (!defaults.emplace(key, v).second) return false;
        if (std::find(groups.begin(), groups.end(), d.group) == groups.end()) groups.push_back(d.group);
        definitions.push_back(std::move(d));
      }
      for (const auto& d : definitions)
        for (const auto& [key, value] : d.when) if (!defaults.contains(key)) return false;
      definitions_ = std::move(definitions);
      groups_ = std::move(groups);
      defaults_ = std::move(defaults);
      return true;
    } catch (const std::exception&) {
      return false;
    }
  }

  void ReadBase(GuideProfileSnapshot fresh) {
    base_ = defaults_;
    for (const auto& [key, value] : fresh.values)
      if (base_.contains(key)) base_[key] = value;
    draft_ = base_;
    snapshot_ = std::move(fresh);
    failed_ = false;
  }

  void Reload() {
    status_.clear();
    confirm_ = false;
    if (auto fresh = ReadGuideProfile(config_)) ReadBase(std::move(*fresh));
    else { snapshot_.reset(); failed_ = true; }
  }

  void RefreshWhenClean() {
    if (draft_ != base_ || confirm_) return;
    const auto now = std::chrono::steady_clock::now();
    if (now < refresh_at_) return;
    refresh_at_ = now + std::chrono::seconds(1);
    if (auto fresh = ReadGuideProfile(config_);
        fresh && (!snapshot_ || fresh->exists != snapshot_->exists || fresh->text != snapshot_->text)) {
      status_.clear();
      ReadBase(std::move(*fresh));
    }
  }

  std::vector<std::string> RestartChanges() const {
    std::vector<std::string> names;
    for (const auto& d : definitions_) {
      if (!d.restart) continue;
      for (const auto& [key, value] : d.defaults) {
        if (draft_.at(key) == base_.at(key)) continue;
        names.push_back(d.label.substr(0, d.label.size() - std::string_view(" (restart required)").size()));
        break;
      }
    }
    return names;
  }

  void Save() {
    const bool needs_restart = !RestartChanges().empty();
    confirm_ = false;
    GuideSettingsValues edits;
    for (const auto& [key, value] : draft_)
      if (value != base_.at(key)) edits.emplace(key, value);
    if (edits.empty() || !snapshot_) return;
    if (!SaveGuideProfile(config_, *snapshot_, edits)) {
      failed_ = true;
      status_ = "Could not safely save. If another settings window changed the file, reload and try again.";
      return;
    }
    Reload();
    status_ = needs_restart ? "Saved. Restart UNO to apply the marked settings." : "Saved.";
    if (launcher_) status_ += " Reopen the game's settings in RecompLauncher to see the saved values.";
  }

  static std::vector<std::string> KeyNames() {
    std::vector<std::string> names{
        "Unassigned", "Space","Return","Tab","Escape","Backspace","Left","Right","Up","Down","Shift","Control","Alt",
        "Delete","Insert","Home","End","PageUp","PageDown","PrintScreen","Pause","CapsLock","NumLock","ScrollLock",
        "LMB","RMB","MMB","Backtick","Minus","Plus","Comma","Period","Semicolon","Slash","Backslash","LBracket","RBracket","Quote",
        "NumpadEnter","NumpadPlus","NumpadMinus","NumpadStar","NumpadSlash"};
    for (char key = 'A'; key <= 'Z'; ++key) names.emplace_back(1, key);
    for (int n = 0; n <= 9; ++n) { names.push_back(std::to_string(n)); names.push_back("Numpad" + std::to_string(n)); }
    for (int n = 1; n <= 24; ++n) names.push_back("F" + std::to_string(n));
    return names;
  }

  static bool ValidChord(std::string_view value) {
    if (value.empty()) return true;
    if (value.size() > 36) return false;
    const auto plus = value.rfind('+');
    const auto key = plus == value.npos ? value : value.substr(plus + 1);
    auto prefix = plus == value.npos ? std::string_view{} : value.substr(0, plus + 1);
    std::set<std::string_view> mods;
    while (!prefix.empty()) {
      const auto i = prefix.find('+');
      const auto mod = prefix.substr(0, i);
      if ((mod != "Ctrl" && mod != "Shift" && mod != "Alt") || !mods.insert(mod).second) return false;
      prefix.remove_prefix(i + 1);
    }
    static const auto options = KeyNames();
    return key != "Unassigned" && std::find(options.begin(), options.end(), key) != options.end();
  }

  void DrawBindings(Menu& menu, const Definition& d, const Binding& action) {
    menu.Page(action.label + "##" + action.key, [this, slots = d.slots, key = action.key](Menu& sub) {
      const auto raw = Json::parse(draft_.at(key), nullptr, false);
      std::vector<std::string> keys(size_t(slots), std::string{});
      if (raw.is_string()) {
        const auto binding = raw.get<std::string>();
        size_t start = 0;
        for (auto& entry : keys) {
          const auto end = binding.find(',', start);
          entry = binding.substr(start, end - start);
          if (end == std::string::npos) break;
          start = end + 1;
        }
      }
      bool changed = false;
      static const auto names = KeyNames();
      for (int i = 0; i < slots; ++i) {
        auto options = names;
        if (!keys[i].empty() && std::find(options.begin(), options.end(), keys[i]) == options.end())
          options.push_back(keys[i]);
        int selection = keys[i].empty() ? 0 : int(std::find(options.begin(), options.end(), keys[i]) - options.begin());
        const auto label = "Key " + std::to_string(i + 1);
        if (sub.Choice(label, &selection, options)) {
          keys[i] = selection ? options.at(selection) : "";
          changed = true;
        }
        if (auto custom = keys[i]; sub.TextField("Custom shortcut " + std::to_string(i + 1), &custom, 36)) {
          if (ValidChord(custom)) { keys[i] = std::move(custom); changed = true; }
          else { status_ = "Use a supported key, optionally with Ctrl+, Shift+ or Alt+."; failed_ = true; }
        }
      }
      if (changed) {
        std::set<std::string> used;
        std::string joined;
        for (const auto& k : keys) if (!k.empty() && used.insert(k).second) {
          if (!joined.empty()) joined += ',';
          joined += k;
        }
        draft_[key] = Json(joined).dump();
      }
      sub.Text("Keybind changes take effect after restarting UNO.", Menu::Tone::kDim);
      if (failed_ && !status_.empty()) sub.Text(status_, Menu::Tone::kError);
    }, draft_.at(action.key).size() < 3 ? "Unassigned" : "");
  }

  void DrawDefinition(Menu& menu, const Definition& d) {
    for (const auto& [key, value] : d.when) if (draft_.at(key) != value) {
      menu.Button(d.label, {.disabled = true, .hint = d.help});
      return;
    }
    if (!d.bindings.empty()) {
      menu.Header(d.label);
      for (const auto& b : d.bindings) DrawBindings(menu, d, b);
    } else if (!d.slider.empty()) {
      const auto& saved = draft_.at(d.slider);
      float value = d.min;
      const auto result = std::from_chars(saved.data(), saved.data() + saved.size(), value);
      if (result.ec != std::errc{} || result.ptr != saved.data() + saved.size() || !std::isfinite(value)) value = d.min;
      value = std::clamp(value, d.min, d.max);
      if (menu.Slider(d.label, &value, d.min, d.max, d.step, "%.0f")) draft_[d.slider] = Json(value).dump();
    } else {
      const auto& options = d.choices;
      if (options.size() == 2 && options[0].values.size() == 1 && options[1].values.size() == 1) {
        const auto& key = options[0].values.begin()->first;
        const auto& a = options[0].values.begin()->second;
        const auto& b = options[1].values.begin()->second;
        if (options[1].values.begin()->first == key && ((a == "true" && b == "false") || (a == "false" && b == "true"))) {
          bool value = draft_.at(key) == "true";
          if (menu.Toggle(d.label, &value)) draft_[key] = value ? "true" : "false";
          return;
        }
      }
      std::vector<std::string> labels;
      int selected = 0;
      for (const auto& c : options) {
        if (std::all_of(c.values.begin(), c.values.end(), [this](const auto& kv) { return draft_.at(kv.first) == kv.second; }))
          selected = int(labels.size());
        labels.push_back(c.label);
      }
      if (menu.Choice(d.label, &selected, labels))
        for (const auto& [key, value] : options.at(selected).values) draft_[key] = value;
    }
  }

  std::filesystem::path manifest_, config_;
  bool launcher_;
  std::vector<Definition> definitions_;
  std::vector<std::string> groups_;
  int category_ = 0;
  bool confirm_ = false, failed_ = false;
  GuideSettingsValues defaults_, base_, draft_;
  std::optional<GuideProfileSnapshot> snapshot_;
  std::chrono::steady_clock::time_point refresh_at_{};
  std::string status_;
};

}  // namespace uno

