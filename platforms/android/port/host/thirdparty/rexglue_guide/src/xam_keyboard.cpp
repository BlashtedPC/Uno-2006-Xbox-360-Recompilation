// XamShowKeyboardUI: the title's text entry on the Guide's on-screen keyboard
// (keyboard.h), in place of the rexglue runtime's text box.

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <rex/logging/log_category.h>
#include <rex/ppc/context.h>
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/thread_registry.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/types/status.h>

#include "guest.h"
#include "keyboard.h"

namespace {

using namespace rexglue_guide::guest;
// The X_ERROR_* macros use it unqualified.
using rex::kernel::X_RESULT;
using namespace rex::kernel;

// VKBD_LATIN_PASSWORD: show * for each character.
constexpr uint32_t kPasswordFlag = 0x00000080;
// XN_SYS_UI: system UI is showing (1) or gone (0).
constexpr uint32_t kNotifySystemUi = 0x00000009;

// Guest strings are big-endian UTF-16, zero-terminated.
std::u16string ReadString(uint32_t address) {
  std::u16string s;
  auto* memory=REX_GUEST_MEMORY();if(!memory||!address)return s;
  const auto view=memory->GetView();
  for(uint32_t i=0;i<4096&&address<=UINT32_MAX-i*2;++i){
    auto ch=view.TryLoad<uint16_t>(address+i*2);if(!ch||!*ch)break;
    s.push_back(char16_t(*ch));
  }
  return s;
}

void WriteString(uint32_t address, uint32_t capacity, const std::u16string& s) {
  auto* memory=REX_GUEST_MEMORY();
  if(!memory||!address||!capacity||capacity>4096)return;
  const size_t n=std::min<size_t>(s.size(),capacity-1);
  auto range=memory->GetWritableSpan(address,uint32_t((n+1)*2));if(!range)return;
  auto* p=reinterpret_cast<uint8_t*>(range->data());
  for (size_t i = 0; i < n; ++i) Store16(p + i * 2, uint16_t(s[i]));
  Store16(p + n * 2, 0);
}

}  // namespace

// XamShowKeyboardUI(user, flags, default_text, title, description, buffer,
// buffer_length, overlapped). Done or cancelled, it succeeds; cancelled has
// the extended error ERROR_CANCELLED and leaves the buffer alone, as the
// runtime's does.
extern "C" REX_FUNC(__imp__XamShowKeyboardUI) {
  const uint32_t flags = ctx.r4.u32;
  const uint32_t buffer = ctx.r8.u32;
  const uint32_t buffer_length = ctx.r9.u32;
  const uint32_t overlapped = ctx.r10.u32;
  if (!buffer || !buffer_length || buffer_length>4096 || !REX_GUEST_MEMORY() || !REX_GUEST_MEMORY()->GetWritableSpan(buffer,buffer_length*2)) return Return(ctx, X_ERROR_INVALID_PARAMETER);
  auto* dispatcher=REX_INTERFACE(IOverlappedDispatcher);
  if(overlapped&&!dispatcher)return CallOriginal("__imp__XamShowKeyboardUI",ctx,base);

  auto answer = std::make_shared<std::promise<std::optional<std::string>>>();
  std::shared_future<std::optional<std::string>> result = answer->get_future().share();
  rexglue_guide::KeyboardRequest request;
  request.text = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r5.u32));
  request.title = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r6.u32));
  request.description = rexglue_guide::Utf16ToUtf8(ReadString(ctx.r7.u32));
  request.masked = (flags & kPasswordFlag) != 0;
  request.max_length = buffer_length - 1;
  request.done = [answer](std::optional<std::string> text) { answer->set_value(std::move(text)); };
  // Without the Guide (not installed), the runtime's own.
  if (!rexglue_guide::ShowTitleKeyboard(std::move(request))) {
    return CallOriginal("__imp__XamShowKeyboardUI", ctx, base);
  }
  REXSYS_INFO("Rexglue Guide: XamShowKeyboardUI (flags {:08X}, up to {} characters)", flags, buffer_length - 1);

  auto run = [buffer, buffer_length, result](uint32_t& extended_error, uint32_t& length) -> X_RESULT {
    const std::optional<std::string> text = result.get();
    length = 0;
    if (!text) {
      extended_error = X_ERROR_CANCELLED;
      return X_ERROR_SUCCESS;
    }
    WriteString(buffer, buffer_length, rexglue_guide::Utf8ToUtf16(*text));
    extended_error = X_ERROR_SUCCESS;
    return X_ERROR_SUCCESS;
  };
  // System UI up while it's shown; gone a little after, for titles that only
  // start listening once the overlapped completes.
  auto pre = [] { if(auto* runtime=REX_RUNTIME())runtime->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, 1); };
  auto post = [] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if(auto* runtime=REX_RUNTIME())runtime->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, 0);
  };
  if (overlapped) {
    dispatcher->CompleteDeferred(overlapped,[run]() mutable {uint32_t error=0,length=0;const auto status=run(error,length);return CompletionOptions{.result=status,.extended_error=error,.length=length};},pre,post);
    return Return(ctx, X_ERROR_IO_PENDING);
  }
  pre();
  uint32_t extended_error = 0, length = 0;
  const X_RESULT status = run(extended_error, length);
  post();
  Return(ctx, status);
}

