#pragma once
#include "ordered_worker.hpp"

namespace sr {
// Two bounded workers feeding a caller-owned output stage. Preparation consumes
// one core result and starts the following core request before preparing the
// consumed copy. The caller may then submit preparation while presenting the
// preceding result. Only explicit future requests advance the core; there is
// no field replacement or unbounded queue. Recycled storage must no longer be
// borrowed by an output device. One owner calls start/submit/finish.
template<class Request,class Intermediate,class Result,class Recycle>
class StagedWorker {
    struct Preparation {std::optional<Request> next;Recycle recycled;};
    OrderedWorker<Request,Intermediate> core;
    OrderedWorker<Preparation,Result> preparation;
    bool started=false,more=false,stopping=false;
public:
    StagedWorker(std::function<Intermediate(Request)> compute,
                 std::function<Result(Intermediate,Recycle)> prepare)
        :core(std::move(compute)),preparation(
            [this,prepare=std::move(prepare)](Preparation request) {
                auto field=core.finish();
                if(request.next)core.submit(std::move(*request.next));
                return prepare(std::move(field),std::move(request.recycled));
            }) {}
    ~StagedWorker(){stop();}
    StagedWorker(const StagedWorker&)=delete;
    StagedWorker& operator=(const StagedWorker&)=delete;
    void start(Request first,std::optional<Request> next={},Recycle recycled={}) {
        if(started || stopping)throw std::logic_error("Staged worker already started or stopped");
        started=true;more=next.has_value();
        core.submit(std::move(first));
        preparation.submit({std::move(next),std::move(recycled)});
    }
    Result finish(){return preparation.finish();}
    void submit(std::optional<Request> next={},Recycle recycled={}) {
        if(!started || stopping || !more)throw std::logic_error("No following core field was scheduled");
        const bool following=next.has_value();
        preparation.submit({std::move(next),std::move(recycled)});more=following;
    }
    void stop() {
        stopping=true;
        // A preparation callback may still be waiting for its core result.
        // Join it before stopping core, and join both before borrowed state dies.
        preparation.stop();core.stop();
    }
};
} // namespace sr
