#pragma once
#include "uno_xp_sync.h"
#include <atomic>
#include <memory>
#include <thread>
#include <optional>
namespace uno::xp_sync {
// This mailbox belongs to one progression controller. The background worker
// owns its arguments and mailbox; it never reads mutable profile globals.
class AsyncMerge {
 public:
  struct Result {uint64_t generation; Merged merged; bool success;};
  bool Busy() const noexcept {return bool(job_);}
  bool Start(fs::path root,uint64_t owner,Rules rules,uint64_t generation,std::string local_device={}) {
    if(job_||!owner)return false;
    auto job=std::make_shared<Job>();job->result.generation=generation;
    try {
      std::thread([job,root=std::move(root),owner,rules,local_device=std::move(local_device)]{
        try{job->result.merged=Merge(root,owner,rules,local_device);job->result.success=true;}
        catch(...){job->result.success=false;}
        job->done.store(true,std::memory_order_release);
      }).detach();
      job_=std::move(job);
      return true;
    }catch(...){return false;}
  }
  std::optional<Result> Take() {
    if(!job_||!job_->done.load(std::memory_order_acquire))return {};
    auto result=job_->result;job_.reset();return result;
  }
 private:
  struct Job {std::atomic<bool> done{false};Result result{};};
  std::shared_ptr<Job> job_;
};
} // namespace uno::xp_sync
