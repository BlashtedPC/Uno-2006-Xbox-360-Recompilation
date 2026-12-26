#include "uno_hdr_tone_pass.h"
#include "uno_hdr_surface.h"
namespace rex::ui::vulkan {
namespace shaders {
#include "../shaders/vulkan_spirv/uno_hdr_compose.h"
#include "../shaders/vulkan_spirv/guest_output_triangle_strip_rect_vs.h"
}

std::unique_ptr<UnoHdrTonePass> UnoHdrTonePass::Create(const VulkanDevice& device,
    VkExtent2D extent,std::span<const Input> inputs,std::span<const VkImageView> outputs) {
  auto pass=std::unique_ptr<UnoHdrTonePass>(new UnoHdrTonePass(device,extent));
  if (!pass->Initialize(inputs,outputs)) return {};
  return pass;
}

UnoHdrTonePass::~UnoHdrTonePass() {
  const auto& fn=device_.functions();
  const auto dev=device_.device();
  // The owner waits its paint fences before destruction. No per-frame wait.
  for(auto fb:targets_) if(fb) fn.vkDestroyFramebuffer(dev,fb,nullptr);
  if (pipeline_) fn.vkDestroyPipeline(dev,pipeline_,nullptr);
  if (layout_) fn.vkDestroyPipelineLayout(dev,layout_,nullptr);
  if (pass_) fn.vkDestroyRenderPass(dev,pass_,nullptr);
  if (pool_) fn.vkDestroyDescriptorPool(dev,pool_,nullptr);
  if (set_layout_) fn.vkDestroyDescriptorSetLayout(dev,set_layout_,nullptr);
  if (sampler_) fn.vkDestroySampler(dev,sampler_,nullptr);
}

bool UnoHdrTonePass::Initialize(std::span<const Input> inputs,
                               std::span<const VkImageView> outputs) {
  if(!extent_.width||!extent_.height||inputs.empty()||outputs.empty()||
     inputs.size()>32||outputs.size()>32) return false;
  for(auto input:inputs) if(!input.image||!input.view) return false;
  for(auto view:outputs) if(!view) return false;
  inputs_.assign(inputs.begin(),inputs.end());
  auto& f=device_.functions();const auto d=device_.device();
  VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.minFilter=sci.magFilter=VK_FILTER_NEAREST;
  sci.addressModeU=sci.addressModeV=sci.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  if(f.vkCreateSampler(d,&sci,nullptr,&sampler_)!=VK_SUCCESS) return false;
  const VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,
                                            VK_SHADER_STAGE_FRAGMENT_BIT,&sampler_};
  VkDescriptorSetLayoutCreateInfo slci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  slci.bindingCount=1;slci.pBindings=&binding;
  if(f.vkCreateDescriptorSetLayout(d,&slci,nullptr,&set_layout_)!=VK_SUCCESS) return false;
  VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,uint32_t(inputs.size())};
  VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets=pool_size.descriptorCount;dpi.poolSizeCount=1;dpi.pPoolSizes=&pool_size;
  if(f.vkCreateDescriptorPool(d,&dpi,nullptr,&pool_)!=VK_SUCCESS) return false;
  std::vector<VkDescriptorSetLayout> layouts(inputs.size(),set_layout_);
  VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dsai.descriptorPool=pool_;dsai.descriptorSetCount=pool_size.descriptorCount;dsai.pSetLayouts=layouts.data();
  sets_.resize(inputs.size());
  if(f.vkAllocateDescriptorSets(d,&dsai,sets_.data())!=VK_SUCCESS) return false;
  for(size_t i=0;i<inputs.size();++i) {
    const VkDescriptorImageInfo ii{VK_NULL_HANDLE,inputs[i].view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets_[i],0,0,1,
                                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&ii,nullptr,nullptr};
    f.vkUpdateDescriptorSets(d,1,&w,0,nullptr);
  }
  constexpr VkPushConstantRange push_ranges[]={{VK_SHADER_STAGE_VERTEX_BIT,0,16},
                                              {VK_SHADER_STAGE_FRAGMENT_BIT,16,4}};
  VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount=1;pli.pSetLayouts=&set_layout_;
  pli.pushConstantRangeCount=2;pli.pPushConstantRanges=push_ranges;
  if(f.vkCreatePipelineLayout(d,&pli,nullptr,&layout_)!=VK_SUCCESS) return false;

  VkAttachmentDescription color{};
  color.format=VK_FORMAT_R16G16B16A16_SFLOAT;color.samples=VK_SAMPLE_COUNT_1_BIT;
  color.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
  color.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;color.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;color.finalLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  const VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub{};
  sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;sub.colorAttachmentCount=1;sub.pColorAttachments=&ref;
  const VkSubpassDependency acquire{VK_SUBPASS_EXTERNAL,0,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,0};
  VkRenderPassCreateInfo rpci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rpci.attachmentCount=1;rpci.pAttachments=&color;rpci.subpassCount=1;rpci.pSubpasses=&sub;
  rpci.dependencyCount=1;rpci.pDependencies=&acquire;
  if(f.vkCreateRenderPass(d,&rpci,nullptr,&pass_)!=VK_SUCCESS) return false;
  for(const auto& view:outputs) {
    VkFramebufferCreateInfo fc{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fc.renderPass=pass_;fc.attachmentCount=1;fc.pAttachments=&view;
    fc.width=extent_.width;fc.height=extent_.height;fc.layers=1;
    VkFramebuffer fb=VK_NULL_HANDLE;
    if(f.vkCreateFramebuffer(d,&fc,nullptr,&fb)!=VK_SUCCESS) return false;
    targets_.push_back(fb);
  }
  struct Modules {
    const VulkanDevice& device;
    VkShaderModule vs{VK_NULL_HANDLE},fs{VK_NULL_HANDLE};
    ~Modules(){for(auto m:{vs,fs})if(m)device.functions().vkDestroyShaderModule(device.device(),m,nullptr);}
  } compiled{device_};
  VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  smci.pCode=shaders::guest_output_triangle_strip_rect_vs;
  smci.codeSize=sizeof(shaders::guest_output_triangle_strip_rect_vs);
  if(f.vkCreateShaderModule(d,&smci,nullptr,&compiled.vs)!=VK_SUCCESS) return false;
  smci.pCode=shaders::uno_hdr_compose_ps;smci.codeSize=sizeof(shaders::uno_hdr_compose_ps);
  if(f.vkCreateShaderModule(d,&smci,nullptr,&compiled.fs)!=VK_SUCCESS) return false;
  const VkPipelineShaderStageCreateInfo stages[]={
    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,compiled.vs,"main",nullptr},
    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,compiled.fs,"main",nullptr}};
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
  const VkViewport vp{0,0,float(extent_.width),float(extent_.height),0,1};
  const VkRect2D sc{{0,0},extent_};
  VkPipelineViewportStateCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vs.viewportCount=1;vs.pViewports=&vp;vs.scissorCount=1;vs.pScissors=&sc;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode=VK_POLYGON_MODE_FILL;rs.lineWidth=1;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState blend{};blend.colorWriteMask=0xf;
  VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  bs.attachmentCount=1;bs.pAttachments=&blend;
  VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pi.stageCount=2;pi.pStages=stages;pi.pVertexInputState=&vi;pi.pInputAssemblyState=&ia;pi.pViewportState=&vs;
  pi.pRasterizationState=&rs;pi.pMultisampleState=&ms;pi.pColorBlendState=&bs;pi.layout=layout_;pi.renderPass=pass_;
  return f.vkCreateGraphicsPipelines(d,VK_NULL_HANDLE,1,&pi,nullptr,&pipeline_)==VK_SUCCESS;
}

bool UnoHdrTonePass::Draw(VkCommandBuffer cmd,size_t in,size_t out,float nits) const {
  if (!cmd || !pipeline_ || in>=sets_.size() || out>=targets_.size()) return false;
  const auto& f=device_.functions();
  VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  barrier.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
  barrier.oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  barrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
  barrier.image=inputs_[in].image;barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
  f.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0,0,nullptr,0,nullptr,1,&barrier);
  VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  bi.renderPass=pass_;bi.framebuffer=targets_[out];bi.renderArea={{0,0},extent_};
  f.vkCmdBeginRenderPass(cmd,&bi,VK_SUBPASS_CONTENTS_INLINE);
  f.vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline_);
  f.vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout_,0,1,&sets_[in],0,nullptr);
  constexpr float rect[]={-1,-1,2,2};
  const float scale=::uno::hdr::PaperWhiteScale(nits);
  f.vkCmdPushConstants(cmd,layout_,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(rect),rect);
  f.vkCmdPushConstants(cmd,layout_,VK_SHADER_STAGE_FRAGMENT_BIT,16,sizeof(scale),&scale);
  f.vkCmdDraw(cmd,4,1,0,0);
  f.vkCmdEndRenderPass(cmd);
  return true;
}
}
