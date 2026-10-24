#pragma once
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

namespace sr {
// One submitted job and one explicitly consumed result. The caller may process
// the previous result while this worker computes the next, but cannot queue,
// replace or drop a field. Only compute() may access the live emulation state
// between construction and stop(). stop() joins before that state is released.
template<class Request,class Result>
class OrderedWorker {
    std::function<Result(Request)> compute;
    std::mutex mutex;
    std::condition_variable changed;
    std::optional<Request> job;
    std::optional<Result> completed;
    std::exception_ptr error;
    bool busy=false,stopping=false;
    std::thread worker;
    void run() noexcept {
        std::unique_lock lock(mutex);
        for(;;) {
            changed.wait(lock,[&]{return stopping || job.has_value();});
            if(stopping)return;
            auto request=std::move(*job);job.reset();
            lock.unlock();
            std::optional<Result> output;
            std::exception_ptr failure;
            try { output.emplace(compute(std::move(request))); }
            catch(...) { failure=std::current_exception(); }
            lock.lock();
            completed=std::move(output);error=failure;busy=false;
            changed.notify_all();
        }
    }
public:
    explicit OrderedWorker(std::function<Result(Request)> fn)
        :compute(std::move(fn)),worker([this]{run();}) {}
    ~OrderedWorker(){stop();}
    OrderedWorker(const OrderedWorker&)=delete;
    OrderedWorker& operator=(const OrderedWorker&)=delete;
    void submit(Request request) {
        std::lock_guard lock(mutex);
        if(stopping)throw std::logic_error("Field worker is stopped");
        if(busy || completed || error)throw std::logic_error("Previous field has not been consumed");
        job.emplace(std::move(request));busy=true;changed.notify_all();
    }
    Result finish() {
        std::unique_lock lock(mutex);
        if(!busy && !completed && !error)throw std::logic_error("No submitted field");
        changed.wait(lock,[&]{return completed || error || stopping;});
        if(error)std::rethrow_exception(error);
        if(!completed)throw std::runtime_error("Field worker stopped before completion");
        auto result=std::move(*completed);completed.reset();return result;
    }
    void stop() {
        {std::lock_guard lock(mutex);stopping=true;changed.notify_all();}
        if(worker.joinable())worker.join();
    }
};
} // namespace sr
