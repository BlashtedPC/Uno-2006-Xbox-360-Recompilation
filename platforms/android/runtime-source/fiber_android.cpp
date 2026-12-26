// UNO Android backend for the public ReXGlue Fiber interface.
#include <rex/platform.h>
#if REX_PLATFORM_ANDROID && REX_ARCH_ARM64
#include <rex/thread/fiber.h>
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <new>
#include <sys/mman.h>
#include <unistd.h>

namespace rex::thread {
thread_local Fiber* Fiber::tls_current_=nullptr;
namespace { thread_local unsigned fiber_owner_token; }

Fiber* Fiber::ConvertCurrentThread() {
  if (tls_current_) return nullptr;
  auto* f=new (std::nothrow) Fiber;
  if (!f) return nullptr;
  f->owner_=&fiber_owner_token;
  tls_current_=f;
  return f;
}

Fiber* Fiber::Create(size_t size,void (*entry)(void*),void* arg) {
  if (!entry) return nullptr;
  const auto page_result=sysconf(_SC_PAGESIZE);
  if (page_result<=0) return nullptr;
  const auto page=static_cast<size_t>(page_result);
  if (page%16 || page>65536) return nullptr;
  size=std::max<size_t>(size,65536);
  if (size>std::numeric_limits<size_t>::max()-3*page) return nullptr;
  size=((size+page-1)/page)*page;
  auto* f=new (std::nothrow) Fiber;
  if (!f) return nullptr;
  const size_t mapped=size+2*page;
  auto* stack=mmap(nullptr,mapped,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  if (stack==MAP_FAILED) {
    delete f;
    return nullptr;
  }
  auto* writable=static_cast<unsigned char*>(stack)+page;
  if (mprotect(writable,size,PROT_READ|PROT_WRITE)!=0) {
    munmap(stack,mapped);
    delete f;
    return nullptr;
  }
  f->owner_=&fiber_owner_token;
  f->stack_mapping_=stack;
  f->stack_mapping_size_=mapped;
  f->context_.stack_top=reinterpret_cast<std::uintptr_t>(writable+size);
  f->context_.x19_to_x30[11]=reinterpret_cast<std::uintptr_t>(&Fiber::Trampoline);
  asm volatile("mrs %0, fpcr" : "=r"(f->context_.fpcr));
  f->entry_=entry;
  f->arg_=arg;
  return f;
}

void Fiber::SwitchTo(Fiber* target) {
  auto* self=tls_current_;
  if (!self || !target || target->owner_!=&fiber_owner_token) std::abort();
  if (self==target) return;
  tls_current_=target;
  uno_android_fiber_switch(&self->context_,&target->context_);
}

void Fiber::Trampoline() {
  auto* f=tls_current_;
  if (!f || !f->entry_) std::abort();
  f->entry_(f->arg_);
  // The guest must explicitly return to its owning fiber before destruction.
  // There is no caller above a fresh stack.
  std::abort();
}

void Fiber::Destroy() {
  // The kernel also destroys dormant fibers after their owner thread exits.
  // As on POSIX, the caller must ensure the context is not in use.
  if (stack_mapping_) {
    if (tls_current_==this) std::abort();
    munmap(stack_mapping_,stack_mapping_size_);
  } else if (tls_current_==this) {
    tls_current_=nullptr;
  }
  delete this;
}
}
#endif

