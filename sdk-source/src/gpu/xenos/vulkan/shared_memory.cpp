/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>
#if defined(__ANDROID__)
#include <array>
#include <cstdlib>
#include <new>
#endif

#include <rex/assert.h>
#include "gpu/xenos/vulkan/command_processor.h"
#include "gpu/xenos/vulkan/deferred_command_buffer.h"
#include "gpu/xenos/vulkan/shared_memory.h"
#include "xenos/physical_memory.h"
#include <rex/logging/log_category.h>
#include <rex/platform/perf.h>
#include <rex/math.h>
#include <rex/bit.h>
#include "gpu/xenos/host/vulkan/vulkan_objects.h"

namespace rex::gpu::vulkan {
#if defined(__ANDROID__)
namespace {
// Android exact upload reuse. Reuse only byte-identical content whose original GPU submission
// fence is already complete. Keep normal page watches and GPU write invalidation intact.
struct UnoUploadSkip {
  static constexpr u32 kSlots=4096, kMaxPage=16384, kMinPage=4096, kNoPage=UINT32_MAX, kMaxRegions=1024;
  static constexpr u64 kMaxBytes=4*1024*1024;
  struct Page {u32 key=kNoPage;u64 first_submission=0;};
  struct Batch {VkBuffer source=VK_NULL_HANDLE;u32 start=0,count=0;};
  const void* owner=nullptr;
  u32 page_size=0;
  bool enabled=false, all_completed_equal=false;
  std::unique_ptr<u8[]> bytes;
  std::unique_ptr<u8[]> scratch; // bounded cacheable snapshot, same source read and chunk length as stock
  std::array<Page,kSlots> pages{};
  std::array<VkBufferCopy,kMaxRegions> regions{};
  std::array<Batch,kMaxRegions> batches{};
  u32 region_count=0,batch_count=0;
  void ClearPages() { pages.fill({}); }
  void Init(const void* who,u32 size) {
    if(owner||size<kMinPage||size>kMaxPage||(size&(size-1)))return;
    // Optional process-level emergency fallback for Android driver regressions.
    const char* mode=std::getenv("UNO_ANDROID_EXACT_UPLOAD_REUSE");
    enabled=!(mode&&mode[0]=='0'&&mode[1]=='\0');  // on unless "0"
    if(!enabled)return;
    bytes.reset(new(std::nothrow) u8[u64(kSlots)*size]);
    scratch.reset(new(std::nothrow) u8[kMaxBytes]);
    if(!bytes||!scratch){bytes.reset();scratch.reset();enabled=false;return;}
    owner=who;page_size=size;ClearPages();
  }
  void Reset(const void* who) { if(owner==who)*this={}; }
  void Invalidate(const void* who,u32 start,u32 length) {
    if(owner!=who||!enabled)return;
    if(!length){ClearPages();return;}
    const u64 first=u64(start)/page_size,last=(u64(start)+length-1)/page_size;
    for(auto& p:pages)if(p.key!=kNoPage&&p.key>=first&&p.key<=last)p={};
  }
  bool Begin(const void* who,const std::vector<std::pair<u32,u32>>& list,u32 max_bytes) {
    if(owner!=who||!enabled||!bytes)return false;
    u64 total=0,end=0;const u64 max_pages=u64(max_bytes)/page_size;bool valid=true;
    for(const auto& range:list){const u64 first=range.first,count=range.second;
      if(!count||first<end||first+count>max_pages){valid=false;break;}
      end=first+count;total+=count;
      if(total>kMaxRegions||total*page_size>kMaxBytes){valid=false;break;}
    }
    if(!valid||!total){ClearPages();return false;}
    region_count=batch_count=0; all_completed_equal=true;return true;
  }
  void Observe(u32 first,const u8* staging,u64 length,u64 current,u64 completed) {
    if(!length||length%page_size||!current){all_completed_equal=false;ClearPages();return;}
    for(u64 off=0;off<length;off+=page_size){
      const u32 key=first+u32(off/page_size),slot=key%kSlots;auto& p=pages[slot];
      u8* dst=bytes.get()+u64(slot)*page_size; const u8* src=staging+off;
      const bool same=p.key==key&&p.first_submission&&p.first_submission<=current&&std::memcmp(dst,src,page_size)==0;
      if(!same){all_completed_equal=false;std::memcpy(dst,src,page_size);p={key,current};}
      else if(p.first_submission>completed){all_completed_equal=false;}
      // For a repeated identical but pending copy preserve earliest submission, never refresh its index.
    }
  }
  bool CopyAndObserve(u32 first,const u8* source,u8* staging,u64 length,u64 current,u64 completed) {
    if(!scratch||!length||length>kMaxBytes||length%page_size||!current){all_completed_equal=false;ClearPages();return false;}
    // MarkRangeValid and GetPhysicalForRead already happened in exactly stock order.
    // Read guest source exactly once, for the same whole chunk as the stock memcpy.
    // Both compared bytes and uploaded bytes come from this immutable local copy.
    std::memcpy(scratch.get(),source,length);
    std::memcpy(staging,scratch.get(),length);
    Observe(first,scratch.get(),length,current,completed);
    return true;
  }
  bool Append(VkBuffer source,const std::vector<VkBufferCopy>& input) {
    if(input.empty())return true;
    if(input.size()>kMaxRegions-region_count||batch_count==kMaxRegions)return false;
    batches[batch_count++]={source,region_count,u32(input.size())};
    std::copy(input.begin(),input.end(),regions.begin()+region_count);region_count+=u32(input.size());return true;
  }
  void Replay(DeferredCommandBuffer& cmd,VkBuffer destination) {
    for(u32 i=0;i<batch_count;++i){const auto& b=batches[i];cmd.CmdVkCopyBuffer(b.source,destination,b.count,regions.data()+b.start);}
    batch_count=region_count=0;
  }
  void Skip() {
    batch_count=region_count=0;
  }
  void End(bool success) {if(!success)ClearPages();}
};
thread_local UnoUploadSkip uno_upload_skip;
}
#endif

VulkanSharedMemory::VulkanSharedMemory(VulkanCommandProcessor& command_processor,
                                       IPhysicalMemory& memory, IPhysicalWriteWatch& watch,
                                       VkPipelineStageFlags guest_shader_pipeline_stages)
    : SharedMemory(memory, watch),
      command_processor_(command_processor),
      guest_shader_pipeline_stages_(guest_shader_pipeline_stages) {}

VulkanSharedMemory::~VulkanSharedMemory() {
  Shutdown(true);
}

bool VulkanSharedMemory::Initialize() {
  SetExactWriteInvalidation(command_processor_.GetXenosSettings().exact_write_invalidation.Get());
  InitializeCommon();

  const gpu::vulkan::VulkanDevice* const vulkan_device = command_processor_.GetVulkanDevice();
  const gpu::vulkan::VulkanDevice::Functions& dfn = vulkan_device->GetFunctions();
  const VkDevice device = vulkan_device->GetDevice();

  const VkBufferCreateFlags sparse_flags =
      VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;

  VkBufferCreateInfo buffer_create_info;
  buffer_create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_create_info.pNext = nullptr;
  buffer_create_info.flags = sparse_flags;
  buffer_create_info.size = kBufferSize;
  buffer_create_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                             VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
  buffer_create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  buffer_create_info.queueFamilyIndexCount = 0;
  buffer_create_info.pQueueFamilyIndices = nullptr;
  if (command_processor_.GetVulkanSettings().sparse_shared_memory.Get() &&
      vulkan_device->GetProperties().sparseResidencyBuffer) {
    if (dfn.vkCreateBuffer(device, &buffer_create_info, nullptr, &buffer_) == VK_SUCCESS) {
      VkMemoryRequirements buffer_memory_requirements;
      dfn.vkGetBufferMemoryRequirements(device, buffer_, &buffer_memory_requirements);
      if (rex::bit_scan_forward(buffer_memory_requirements.memoryTypeBits &
                                    vulkan_device->GetMemoryTypes().device_local,
                                &buffer_memory_type_)) {
        u32 allocation_size_log2;
        rex::bit_scan_forward(
            std::max(static_cast<u64>(buffer_memory_requirements.alignment), static_cast<u64>(1)),
            &allocation_size_log2);
        if (allocation_size_log2 < kBufferSizeLog2) {
          // Windows drivers cap allocations at 4096 in total, so use at most 1024 here.
          InitializeSparseHostGPUMemory(
              std::max(allocation_size_log2, std::max(kHostGPUMemoryOptimalSparseAllocationLog2,
                                                      kBufferSizeLog2 - static_cast<u32>(10))));
        } else {
          dfn.vkDestroyBuffer(device, buffer_, nullptr);
          buffer_ = VK_NULL_HANDLE;
        }
      } else {
        REXGPU_ERROR(
            "Shared memory: Failed to get a device-local Vulkan memory type "
            "for the sparse buffer");
        dfn.vkDestroyBuffer(device, buffer_, nullptr);
        buffer_ = VK_NULL_HANDLE;
      }
    } else {
      REXGPU_ERROR("Shared memory: Failed to create the {} MB Vulkan sparse buffer",
                   kBufferSize >> 20);
    }
  }

  if (buffer_ == VK_NULL_HANDLE) {
    REXGPU_INFO(
        "Vulkan sparse binding is not used for shared memory emulation. Video "
        "memory usage may increase significantly because a full {} MB buffer "
        "will be created",
        kBufferSize >> 20);
    buffer_create_info.flags &= ~sparse_flags;
    if (dfn.vkCreateBuffer(device, &buffer_create_info, nullptr, &buffer_) != VK_SUCCESS) {
      REXGPU_ERROR("Shared memory: Failed to create the {} MB Vulkan buffer", kBufferSize >> 20);
      Shutdown();
      return false;
    }
    VkMemoryRequirements buffer_memory_requirements;
    dfn.vkGetBufferMemoryRequirements(device, buffer_, &buffer_memory_requirements);
    if (!rex::bit_scan_forward(buffer_memory_requirements.memoryTypeBits &
                                   vulkan_device->GetMemoryTypes().device_local,
                               &buffer_memory_type_)) {
      REXGPU_ERROR(
          "Shared memory: Failed to get a device-local Vulkan memory type for "
          "the buffer");
      Shutdown();
      return false;
    }
    VkMemoryAllocateInfo buffer_memory_allocate_info;
    VkMemoryAllocateInfo* buffer_memory_allocate_info_last = &buffer_memory_allocate_info;
    buffer_memory_allocate_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    buffer_memory_allocate_info.pNext = nullptr;
    buffer_memory_allocate_info.allocationSize = buffer_memory_requirements.size;
    buffer_memory_allocate_info.memoryTypeIndex = buffer_memory_type_;
    VkMemoryDedicatedAllocateInfo buffer_memory_dedicated_allocate_info;
    if (vulkan_device->GetExtensions().ext_1_1_KHR_dedicated_allocation) {
      buffer_memory_allocate_info_last->pNext = &buffer_memory_dedicated_allocate_info;
      buffer_memory_allocate_info_last =
          reinterpret_cast<VkMemoryAllocateInfo*>(&buffer_memory_dedicated_allocate_info);
      buffer_memory_dedicated_allocate_info.sType =
          VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
      buffer_memory_dedicated_allocate_info.pNext = nullptr;
      buffer_memory_dedicated_allocate_info.image = VK_NULL_HANDLE;
      buffer_memory_dedicated_allocate_info.buffer = buffer_;
    }
    VkDeviceMemory buffer_memory;
    if (dfn.vkAllocateMemory(device, &buffer_memory_allocate_info, nullptr, &buffer_memory) !=
        VK_SUCCESS) {
      REXGPU_ERROR(
          "Shared memory: Failed to allocate {} MB of memory for the Vulkan "
          "buffer",
          kBufferSize >> 20);
      Shutdown();
      return false;
    }
    buffer_memory_.push_back(buffer_memory);
    if (dfn.vkBindBufferMemory(device, buffer_, buffer_memory, 0) != VK_SUCCESS) {
      REXGPU_ERROR("Shared memory: Failed to bind memory to the Vulkan buffer");
      Shutdown();
      return false;
    }
  }

  last_usage_ = Usage::kTransferDestination;
  last_written_range_ = std::make_pair<u32, u32>(0, 0);

  #if defined(__ANDROID__)
  uno_upload_skip.Init(this,u32(1)<<GetPageSizeLog2());
  #endif
  upload_buffer_pool_ = std::make_unique<gpu::vulkan::VulkanUploadBufferPool>(
      vulkan_device, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      rex::RoundUpPow2(gpu::vulkan::VulkanUploadBufferPool::kDefaultPageSize,
                       static_cast<size_t>(1) << GetPageSizeLog2()));

  return true;
}

void VulkanSharedMemory::Shutdown(bool from_destructor) {
#if defined(__ANDROID__)
  uno_upload_skip.Reset(this);
#endif
  upload_buffer_pool_.reset();

  const gpu::vulkan::VulkanDevice* const vulkan_device = command_processor_.GetVulkanDevice();
  const gpu::vulkan::VulkanDevice::Functions& dfn = vulkan_device->GetFunctions();
  const VkDevice device = vulkan_device->GetDevice();

  gpu::vulkan::objects::DestroyAndNullHandle(dfn.vkDestroyBuffer, device, buffer_);
  for (VkDeviceMemory memory : buffer_memory_) {
    dfn.vkFreeMemory(device, memory, nullptr);
  }
  buffer_memory_.clear();

  if (!from_destructor) {
    ShutdownCommon();
  }
}

void VulkanSharedMemory::CompletedSubmissionUpdated() {
  upload_buffer_pool_->Reclaim(command_processor_.GetCompletedSubmission());
}

void VulkanSharedMemory::EndSubmission() {
  upload_buffer_pool_->FlushWrites();
}

void VulkanSharedMemory::Use(Usage usage, std::pair<u32, u32> written_range) {
  written_range.first = std::min(written_range.first, kBufferSize);
  written_range.second = std::min(written_range.second, kBufferSize - written_range.first);
  REX_ASSERT(usage != Usage::kRead || !written_range.second);
#if defined(__ANDROID__)
  if(usage==Usage::kGuestDrawReadWrite||usage==Usage::kComputeWrite)
    uno_upload_skip.Invalidate(this,written_range.first,written_range.second);
#endif
  SharedMemoryUsageBarrier barrier = GetSharedMemoryUsageBarrier(
      last_usage_, last_written_range_.second, usage, written_range.second);
  if (barrier != SharedMemoryUsageBarrier::kNone) {
    SharedMemoryUsageMasks src =
        GetSharedMemoryUsageMasks(last_usage_, guest_shader_pipeline_stages_);
    SharedMemoryUsageMasks dst = GetSharedMemoryUsageMasks(usage, guest_shader_pipeline_stages_);
    VkDeviceSize offset, size;
    switch (barrier) {
      case SharedMemoryUsageBarrier::kLastWrittenRange:
        offset = static_cast<VkDeviceSize>(last_written_range_.first);
        size = static_cast<VkDeviceSize>(last_written_range_.second);
        break;
      case SharedMemoryUsageBarrier::kWrittenRange:
        offset = static_cast<VkDeviceSize>(written_range.first);
        size = static_cast<VkDeviceSize>(written_range.second);
        break;
      default:
        offset = 0;
        size = VK_WHOLE_SIZE;
        last_usage_ = usage;
        break;
    }
    command_processor_.PushBufferMemoryBarrier(
        buffer_, offset, size, src.stage_mask, dst.stage_mask, src.access_mask, dst.access_mask,
        VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, false);
  }
  last_written_range_ = written_range;
}

bool VulkanSharedMemory::AllocateSparseHostGPUMemoryRange(u32 offset_allocations,
                                                          u32 length_allocations) {
  if (!length_allocations) {
    return true;
  }

  const gpu::vulkan::VulkanDevice* const vulkan_device = command_processor_.GetVulkanDevice();
  const gpu::vulkan::VulkanDevice::Functions& dfn = vulkan_device->GetFunctions();
  const VkDevice device = vulkan_device->GetDevice();

  VkMemoryAllocateInfo memory_allocate_info;
  memory_allocate_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  memory_allocate_info.pNext = nullptr;
  memory_allocate_info.allocationSize = length_allocations
                                        << GetHostGPUMemorySparseGranularityLog2();
  memory_allocate_info.memoryTypeIndex = buffer_memory_type_;
  VkDeviceMemory memory;
  if (dfn.vkAllocateMemory(device, &memory_allocate_info, nullptr, &memory) != VK_SUCCESS) {
    REXGPU_FAIL(false, "Shared memory failed to allocate sparse buffer memory");
  }
  buffer_memory_.push_back(memory);

  VkSparseMemoryBind bind;
  bind.resourceOffset = offset_allocations << GetHostGPUMemorySparseGranularityLog2();
  bind.size = memory_allocate_info.allocationSize;
  bind.memory = memory;
  bind.memoryOffset = 0;
  bind.flags = 0;
  VkPipelineStageFlags bind_wait_stage_mask =
      VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
      VK_PIPELINE_STAGE_TRANSFER_BIT;
  if (vulkan_device->GetProperties().tessellationShader) {
    bind_wait_stage_mask |= VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT;
  }
  command_processor_.SparseBindBuffer(buffer_, 1, &bind, bind_wait_stage_mask);

  return true;
}

bool VulkanSharedMemory::UploadRanges(const std::vector<std::pair<u32, u32>>& upload_page_ranges) {
  if (upload_page_ranges.empty()) {
    return true;
  }
#if defined(__ANDROID__)
  const bool uno_defer=uno_upload_skip.Begin(this,upload_page_ranges,kBufferSize);
  bool uno_transfer_started=false;
  const auto uno_begin_transfer=[&]{
    if(uno_transfer_started)return;
    uno_transfer_started=true;
  // The ranges are sorted, so front and back bound the barrier.
  Use(Usage::kTransferDestination,
      std::make_pair(upload_page_ranges.front().first << GetPageSizeLog2(),
                     (upload_page_ranges.back().first + upload_page_ranges.back().second -
                      upload_page_ranges.front().first)
                         << GetPageSizeLog2()));
  command_processor_.SubmitBarriers(true);
  };
  if(!uno_defer)uno_begin_transfer();
  DeferredCommandBuffer& command_buffer = command_processor_.GetDeferredCommandBuffer();
  const auto uno_emit=[&](VkBuffer source){
    if(uno_defer&&!uno_transfer_started&&uno_upload_skip.Append(source,upload_regions_))return;
    uno_begin_transfer();
    if(uno_defer){uno_upload_skip.Replay(command_buffer,buffer_);uno_upload_skip.ClearPages();}
    command_buffer.CmdVkCopyBuffer(source,buffer_,static_cast<u32>(upload_regions_.size()),upload_regions_.data());
  };
#else
  // The ranges are sorted, so front and back bound the barrier.
  Use(Usage::kTransferDestination,
      std::make_pair(upload_page_ranges.front().first << GetPageSizeLog2(),
                     (upload_page_ranges.back().first + upload_page_ranges.back().second -
                      upload_page_ranges.front().first)
                         << GetPageSizeLog2()));
  command_processor_.SubmitBarriers(true);
  DeferredCommandBuffer& command_buffer = command_processor_.GetDeferredCommandBuffer();
#endif
  REX_PROFILE_SCOPE("Shared memory upload");
  REX_PROFILE_GPU_SCOPE(command_buffer.GetProfileZones(), "Shared memory upload");
  u64 submission_current = command_processor_.GetCurrentSubmission();
  bool successful = true;
  upload_regions_.clear();
  VkBuffer upload_buffer_previous = VK_NULL_HANDLE;
  for (auto upload_range : upload_page_ranges) {
    u32 upload_range_start = upload_range.first;
    u32 upload_range_length = upload_range.second;
    while (upload_range_length) {
      VkBuffer upload_buffer;
      VkDeviceSize upload_buffer_offset, upload_buffer_size;
      u8* upload_buffer_mapping = upload_buffer_pool_->RequestPartial(
          submission_current, upload_range_length << GetPageSizeLog2(),
          static_cast<size_t>(1) << GetPageSizeLog2(), upload_buffer, upload_buffer_offset,
          upload_buffer_size);
      if (upload_buffer_mapping == nullptr) {
        REXGPU_ERROR("Shared memory: Failed to get a Vulkan upload buffer");
        successful = false;
        break;
      }
      MarkRangeValid(upload_range_start << GetPageSizeLog2(), static_cast<u32>(upload_buffer_size),
                     false);
      const u8* upload_source =
          GetPhysicalForRead(GetMemory(), upload_range_start << GetPageSizeLog2(),
                             static_cast<u32>(upload_buffer_size));
      if (!upload_source) {
        successful = false;
        break;
      }
#if defined(__ANDROID__)
      if(!(uno_defer&&!uno_transfer_started&&uno_upload_skip.CopyAndObserve(upload_range_start,upload_source,upload_buffer_mapping,upload_buffer_size,submission_current,command_processor_.GetCompletedSubmission()))) {
        std::memcpy(upload_buffer_mapping,upload_source,upload_buffer_size);
      }
#else
      std::memcpy(upload_buffer_mapping, upload_source, upload_buffer_size);
#endif
      if (upload_buffer_previous != upload_buffer && !upload_regions_.empty()) {
        REX_ASSERT(upload_buffer_previous != VK_NULL_HANDLE);
#if defined(__ANDROID__)
        uno_emit(upload_buffer_previous);
#else
        command_buffer.CmdVkCopyBuffer(upload_buffer_previous, buffer_,
                                       static_cast<u32>(upload_regions_.size()),
                                       upload_regions_.data());
#endif
        upload_regions_.clear();
      }
      upload_buffer_previous = upload_buffer;
      VkBufferCopy& upload_region = upload_regions_.emplace_back();
      upload_region.srcOffset = upload_buffer_offset;
      upload_region.dstOffset = static_cast<VkDeviceSize>(upload_range_start) << GetPageSizeLog2();
      upload_region.size = upload_buffer_size;
      u32 upload_buffer_pages = static_cast<u32>(upload_buffer_size >> GetPageSizeLog2());
      upload_range_start += upload_buffer_pages;
      upload_range_length -= upload_buffer_pages;
    }
    if (!successful) {
      break;
    }
  }
  if (!upload_regions_.empty()) {
    REX_ASSERT(upload_buffer_previous != VK_NULL_HANDLE);
#if defined(__ANDROID__)
    uno_emit(upload_buffer_previous);
#else
    command_buffer.CmdVkCopyBuffer(upload_buffer_previous, buffer_,
                                   static_cast<u32>(upload_regions_.size()),
                                   upload_regions_.data());
#endif
    upload_regions_.clear();
  }
#if defined(__ANDROID__)
  if(uno_defer){
    if(!uno_transfer_started){
      if(successful&&uno_upload_skip.all_completed_equal&&uno_upload_skip.region_count){uno_upload_skip.Skip();}
      else {uno_begin_transfer();uno_upload_skip.Replay(command_buffer,buffer_);}
    }
    uno_upload_skip.End(successful);
  }
#endif
  return successful;
}

}  // namespace rex::gpu::vulkan
