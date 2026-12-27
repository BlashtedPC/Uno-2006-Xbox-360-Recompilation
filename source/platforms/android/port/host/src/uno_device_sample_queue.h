#pragma once
#include "avatar_raster_worker.h"
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
namespace uno::perf {
// One device sample at most. The 30-second render-thread window never reads
// procfs, loads a driver library or invokes the Android thermal service itself.
// The generic worker owns the request, does no work while idle, and joins
// only when destroyed (never in the render loop).
template<class State>
class DeviceSampleQueue {
 public:
 using Clock=std::chrono::steady_clock;
 using Reader=std::function<State()>;
 struct Request {uint64_t window; Clock::time_point queued;};
 struct Sample {State state{};bool successful=false;double queue_ms=0,read_ms=0;};
 struct Completed {uint64_t window;Sample sample;};
 explicit DeviceSampleQueue(Reader reader):worker_([reader=std::move(reader)](const Request& r){
   Sample result;
   const auto start=Clock::now();
   result.queue_ms=std::chrono::duration<double,std::milli>(start-r.queued).count();
   try{result.state=reader();result.successful=true;}catch(...){}
   result.read_ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
   return result;
 }){}
 bool Submit(uint64_t window){return worker_.Submit(Request{window,Clock::now()},window);}
 std::optional<Completed> Take(){
   auto frame=worker_.Take();
   if(!frame)return {};
   return Completed{frame->request.window,std::move(frame->result)};
 }
 private:
 avatar::SingleRasterWorker<Request,Sample> worker_;
};
}
