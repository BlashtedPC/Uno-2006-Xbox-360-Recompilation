#include "guest.h"
#include <rex/kernel/export.h>
#include <string_view>
namespace rexglue_guide::guest {
Func Original(const char* name) {
  if (!name) return nullptr;
  std::string_view symbol(name);
  if (symbol.starts_with("__imp__")) symbol.remove_prefix(7);
  if (symbol.empty()) return nullptr;
  Func found = nullptr;
  for (auto module : {rex::kernel::ExportModule::kXAM, rex::kernel::ExportModule::kXboxkrnl, rex::kernel::ExportModule::kXBDM}) {
    for (const auto& e : rex::kernel::GetExports(module)) {
      if (e.type != rex::kernel::ExportType::kFunction || e.name != symbol || !e.fn) continue;
      if (found && found != e.fn) return nullptr; // symbol is ambiguous; never guess.
      found = e.fn;
    }
  }
  return found;
}
}
