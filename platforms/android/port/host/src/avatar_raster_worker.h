#pragma once
#include <condition_variable>
#include <mutex>
#include <thread>
#include <optional>
#include <utility>
#include <atomic>
#include <functional>
#include <cstdint>
namespace uno::avatar {
template<class Request,class Result>
class SingleRasterWorker {
 public:
  using Renderer=std::function<Result(const Request&)>;
  explicit SingleRasterWorker(Renderer render):render_(std::move(render)){}
  ~SingleRasterWorker(){Stop();}
  SingleRasterWorker(const SingleRasterWorker&)=delete;
  SingleRasterWorker& operator=(const SingleRasterWorker&)=delete;
  bool Submit(Request request,uint64_t generation){
    std::unique_lock lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock()||busy_||ready_.load(std::memory_order_relaxed))return false;
    if(!thread_.joinable()){
      stopping_=false;
      try{thread_=std::thread([this]{Run();});}catch(const std::system_error&){return false;}
    }
    pending_.emplace(Job{std::move(request),generation});
    busy_=true;wake_.notify_one();return true;
  }
  struct Frame{Request request;uint64_t generation;Result result;};
  std::optional<Frame> Take(){
    if(!ready_.load(std::memory_order_acquire))return {};
    std::unique_lock lock(mutex_,std::try_to_lock);
    if(!lock.owns_lock())return {};
    auto frame=std::move(result_);result_.reset();
    ready_.store(false,std::memory_order_release);return frame;
  }
  void Stop(){
    if(!thread_.joinable())return;
    {std::lock_guard lock(mutex_);stopping_=true;pending_.reset();}
    wake_.notify_one();thread_.join();
    {std::lock_guard lock(mutex_);busy_=false;result_.reset();ready_.store(false,std::memory_order_release);}
  }
 private:
  struct Job{Request request;uint64_t generation;};
  void Run(){
    for(;;){
      std::optional<Job> job;
      {std::unique_lock lock(mutex_);wake_.wait(lock,[this]{return stopping_||pending_.has_value();});
       if(stopping_)return;job=std::move(pending_);pending_.reset();}
      std::optional<Result> out;
      try{out.emplace(render_(job->request));}catch(...){}
      {std::lock_guard lock(mutex_);if(stopping_)return;busy_=false;
       if(out){result_.emplace(Frame{std::move(job->request),job->generation,std::move(*out)});
         ready_.store(true,std::memory_order_release);}}
    }
  }
  Renderer render_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::optional<Job> pending_;
  std::optional<Frame> result_;
  std::atomic_bool ready_{false};
  bool stopping_=false,busy_=false;
  std::thread thread_;
};
}
