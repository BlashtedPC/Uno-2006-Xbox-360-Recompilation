// Based on ReXGlue SDK 0.10.0 Memory function-table lifecycle (BSD 3-Clause,
// Tom Clay and contributors). The stock runtime always chooses the 0x8 heap.
// UNO TU5's image and its codegen-addressed table belong to the 0x9 XEX heap.
// Keep these overrides confined to the pinned Linux SDK and the verified UNO image.
#include <limits>
#include <mutex>
#include <algorithm>
#include <rex/ppc.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/xmemory.h>
namespace rex::memory {
bool Memory::InitializeFunctionTable(uint32_t code_base, uint32_t code_size,
                                     uint32_t image_base, uint32_t image_size) {
  constexpr auto reserve = runtime::FunctionDispatcher::kThunkReserveSize;
  const uint64_t count = (uint64_t(code_size) + reserve) * 2;
  if (image_base != 0x92000000 || image_size != 0x4D0000 ||
      code_base != 0x9207F000 || !count || count > 0x1000000) return false;
  const uint32_t table = image_base + image_size;
  auto* heap = LookupHeap(table);
  if (!heap || !heap->AllocFixed(table, uint32_t(count), 0x10000,
        kMemoryAllocationReserve | kMemoryAllocationCommit,
        kMemoryProtectRead | kMemoryProtectWrite)) return false;
  Zero(table, uint32_t(count));
  std::lock_guard lock(function_tables_mutex_);
  function_tables_.push_back({.table_base=table,.code_base=code_base,.code_size=code_size,
                              .thunk_reserve=reserve});
  return true;
}
bool Memory::DestroyFunctionTable(uint32_t code_base) {
  uint32_t table{};
  {
    std::lock_guard lock(function_tables_mutex_);
    const auto it = std::find_if(function_tables_.begin(), function_tables_.end(),
                                 [=](const auto& item){ return item.code_base==code_base; });
    if (it==function_tables_.end()) return false;
    table=it->table_base;
    function_tables_.erase(it);
  }
  if (auto* heap=LookupHeap(table)) { heap->Release(table); return true; }
  return false;
}
}
