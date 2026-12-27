#pragma once
#include "uno_xr_sdk_bridge.h"
#include "gpu/xenos/host/vulkan/vulkan_objects.h"
#include <array>
#include <chrono>
namespace uno::xrhost {

class Readback {
public:
    explicit Readback(const rex::gpu::vulkan::VulkanDevice* device):device_(device){}
    ~Readback(){for(auto& slot:slots_) Free(slot);}
    static bool Compatible(VkFormat f) {
        return f==VK_FORMAT_R8G8B8A8_UNORM || f==VK_FORMAT_R8G8B8A8_SRGB ||
               f==VK_FORMAT_B8G8R8A8_UNORM || f==VK_FORMAT_B8G8R8A8_SRGB;
    }
    // Invoked only from the presenter thread after this tracker's real paint
    // completion update. No call waits for a fence.
    void Complete(uint64_t done) {
        Slot* newest=nullptr;
        for(auto& s:slots_) {
            if(s.pending && s.sequence<=done) {
                s.pending=false;
                if(!newest || newest->sequence<s.sequence)newest=&s;
            }
        }
        auto& m=Get();
        if(!newest || !m.ready() || !m.active())return;
        const auto& f=device_->GetFunctions();
        VkMappedMemoryRange memory{};memory.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        memory.memory=newest->memory;memory.offset=0;memory.size=VK_WHOLE_SIZE;
        if(f.vkInvalidateMappedMemoryRanges(device_->GetDevice(),1,&memory)==VK_SUCCESS)
            m.frame(newest->w,newest->h,newest->bgra,static_cast<const uint8_t*>(newest->bytes),
                    size_t(newest->w)*newest->h*4);
    }
    bool Record(VkCommandBuffer cmd,VkImage image,VkExtent2D extent,VkFormat format) {
        using namespace std::chrono_literals;
        if(recording_ || !Compatible(format) || extent.width<2 || extent.height<2 || extent.width>3840 || extent.height>2160)return false;
        auto& m=Get();
        if(!m.ready())return false;
        m.StartOnce();
        if(!m.active())return false;
        const auto now=std::chrono::steady_clock::now();
        if(now<next_)return false;
        Slot* slot=nullptr;
        for(auto& s:slots_) if(!s.pending) {slot=&s;break;}
        if(!slot)return false;
        const size_t size=size_t(extent.width)*extent.height*4;
        if(slot->capacity!=size) {
            Free(*slot);
            using namespace rex::gpu::vulkan;
            if(!objects::CreateDedicatedAllocationBuffer(device_,size,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                objects::MemoryPurpose::kReadback,slot->buffer,slot->memory))return false;
            if(device_->GetFunctions().vkMapMemory(device_->GetDevice(),slot->memory,0,VK_WHOLE_SIZE,0,&slot->bytes)!=VK_SUCCESS){
                Free(*slot);return false;
            }
            slot->capacity=size;
        }
        slot->w=extent.width;slot->h=extent.height;
        slot->bgra=format==VK_FORMAT_B8G8R8A8_UNORM || format==VK_FORMAT_B8G8R8A8_SRGB;
        const auto& f=device_->GetFunctions();
        VkImageMemoryBarrier b{};b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        b.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        b.oldLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=image;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        f.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,
                             0,nullptr,0,nullptr,1,&b);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={extent.width,extent.height,1};
        f.vkCmdCopyImageToBuffer(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,slot->buffer,1,&copy);
        std::swap(b.oldLayout,b.newLayout);
        b.srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;b.dstAccessMask=0;
        VkBufferMemoryBarrier buffer{};buffer.sType=VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        buffer.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;buffer.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        buffer.srcQueueFamilyIndex=buffer.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        buffer.buffer=slot->buffer;buffer.offset=0;buffer.size=VK_WHOLE_SIZE;
        f.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,
                             0,nullptr,1,&buffer,1,&b);
        recording_=slot;
        next_=now+33ms;
        return true;
    }
    void Submitted(uint64_t submission,bool success) {
        if(recording_ && success){recording_->sequence=submission;recording_->pending=true;}
        recording_=nullptr;
    }
private:
    struct Slot{
        VkBuffer buffer{};VkDeviceMemory memory{};void* bytes{};
        size_t capacity{};uint64_t sequence{};uint32_t w{},h{},bgra{};bool pending{};
    };
    void Free(Slot& s) {
        const auto& f=device_->GetFunctions();const auto d=device_->GetDevice();
        if(s.bytes) f.vkUnmapMemory(d,s.memory);
        if(s.buffer) f.vkDestroyBuffer(d,s.buffer,nullptr);
        if(s.memory) f.vkFreeMemory(d,s.memory,nullptr);
        s={};
    }
    const rex::gpu::vulkan::VulkanDevice* device_;
    // On teardown the presenter already awaits all of its paint submissions.
    std::array<Slot,2> slots_;
    Slot* recording_{};
    std::chrono::steady_clock::time_point next_{};
};
}
