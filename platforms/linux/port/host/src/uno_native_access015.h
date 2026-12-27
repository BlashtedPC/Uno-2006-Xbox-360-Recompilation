#pragma once
// UNO TU5 host-to-guest menu access, pinned to entire ReXGlue 0.15 title lifecycle.
#include <cstdint>
#include <cstddef>
#include <limits>
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/guest_memory.h>
#include <rex/kernel/memory_view.h>
#include <rex/kernel/thread_state.h>
#include <rex/kernel/heap.h>
#include <rex/ppc/call.h>

namespace uno::native015 {
using Runtime = rex::kernel::TitleRuntime;
using ThreadState = rex::kernel::ThreadState;
class Memory {
 public:
  explicit Memory(Runtime& title): title_(&title) {}
  explicit Memory(Runtime* title): title_(title) {}
  bool Valid() const {return title_ && title_==REX_RUNTIME();}
  Memory* operator->(){return this;}
  const Memory* operator->() const {return this;}
  bool Readable(uint32_t addr, size_t len) const {
    return Valid() && addr && len && len <= UINT32_MAX && len-1 <= UINT32_MAX-addr &&
      bool(title_->GetGuestMemory().GetReadOnlySpan(addr,uint32_t(len)));
  }
  bool Writable(uint32_t addr, size_t len) const {
    return Valid() && addr && len && len <= UINT32_MAX && len-1 <= UINT32_MAX-addr &&
      bool(title_->GetGuestMemory().GetWritableSpan(addr,uint32_t(len)));
  }
  // Call sites must validate a full span when using guest-populated handles.
  template<class P=uint8_t*> P TranslateVirtual(uint32_t addr) const {
    return title_->GetGuestMemory().GetView().TranslateVirtual<P>(addr);
  }
  uint32_t SystemHeapAlloc(uint32_t len,uint32_t align=32) const {
    return Valid() && len ? title_->GetGuestHeap().SystemHeapAlloc(len,align) : 0;
  }
  void SystemHeapFree(uint32_t addr) const {
    if(Valid() && addr) title_->GetGuestHeap().SystemHeapFree(addr);
  }
 private:
  Runtime* title_;
};
class Dispatcher {
 public:
  explicit Dispatcher(Runtime& title) : title_(&title) {}
  explicit Dispatcher(Runtime* title) : title_(title) {}
  Dispatcher* operator->(){return this;}
  const Dispatcher* operator->() const {return this;}
  PPCFunc* GetFunction(uint32_t address) const {
    if(!title_ || title_!=REX_RUNTIME() || !address)return nullptr;
    auto result=title_->FindFunction(address);
    return result ? result.value() : nullptr;
  }
  uint64_t ExecuteTrap(ThreadState* state,uint32_t addr,const uint64_t* a,size_t count) const {
    // Never execute native functions on arbitrary host/UI threads or a stale runtime.
    constexpr uint64_t fail=0xDEADBABE;
    if(!state || state!=ThreadState::Get() || state->GetRuntime()!=title_ ||
       state->IsStopRequested() || count>8 || (count && !a)) return fail;
    auto fn=GetFunction(addr); if(!fn)return fail;
    const auto bound=rex::ppc::GetBoundThread();
    if(!bound.ctx || !bound.base || bound.ctx!=state->GetContext())return fail;
    const uint32_t sp=bound.ctx->r1.u32;
    Memory checked(title_);
    if(sp<256 || !checked.Writable(sp-256,256))return fail;
    struct Restore {PPCContext& ctx; PPCContext saved; ~Restore(){ctx=saved;ctx.fpscr.RestoreGuestBits(saved.fpscr.csr);}} restore{*bound.ctx,*bound.ctx};
    switch(count){
    case 0:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn);
    case 1:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0]);
    case 2:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1]);
    case 3:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2]);
    case 4:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2],a[3]);
    case 5:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2],a[3],a[4]);
    case 6:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2],a[3],a[4],a[5]);
    case 7:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2],a[3],a[4],a[5],a[6]);
    case 8:return rex::ppc::Call<uint64_t>(*bound.ctx,bound.base,*fn,a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7]);
    default:return fail;
    }
  }
 private: Runtime* title_;
};
}
