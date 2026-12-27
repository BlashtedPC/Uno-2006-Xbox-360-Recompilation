#include "guest.h"
#include <rex/kernel/export.h>
#include <string_view>
#if defined(__ELF__)
#include <dlfcn.h>
#include <string>
#endif
namespace rexglue_guide::guest {
#if defined(__ELF__)
namespace {
// A title's exported __imp__ wrapper may preempt a kernel export-table
// relocation on ELF. Resolve the original from the already loaded SDK
// module explicitly, never from RTLD_DEFAULT or the title itself.
struct KernelModule {
  void* handle = nullptr;
  void* base = nullptr;
  KernelModule() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(&rex::kernel::GetExports), &info) || !info.dli_fbase) return;
    base = info.dli_fbase;
    if (info.dli_fname) handle = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD);
    if (!handle) handle = dlopen("librexkernel.so", RTLD_NOW | RTLD_NOLOAD);
  }
};
Func KernelOriginal(std::string_view name, Func candidate) {
  static const KernelModule kernel;
  if (!kernel.base) return nullptr;
  Dl_info info{};
  if (candidate && dladdr(reinterpret_cast<const void*>(candidate), &info) && info.dli_fbase == kernel.base) return candidate;
  if (!kernel.handle) return nullptr;
  std::string export_name = "__imp__";
  export_name.append(name);
  void* address = dlsym(kernel.handle, export_name.c_str());
  // Even an explicit handle may search dependent DSOs. Reject every address
  // outside the module identified by the actual SDK GetExports function.
  if (!address || !dladdr(address, &info) || info.dli_fbase != kernel.base) return nullptr;
  return reinterpret_cast<Func>(address);
}
} // namespace
#endif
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
#if defined(__ELF__)
  return found ? KernelOriginal(symbol, found) : nullptr;
#else
  return found;
#endif
}
}
