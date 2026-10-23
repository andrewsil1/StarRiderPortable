#include "timing.hpp"
#include <iostream>
#include <stdexcept>

void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
int main(){try {
    using namespace std::chrono;
    sr::FieldPacer pacer;
    const auto first=steady_clock::time_point{}+seconds(100);
    auto completion=pacer.schedule(first);
    require(completion.primed && !completion.rebased && completion.due==first,"Cold startup did not establish the epoch");
    for(std::uint64_t field=1;field<=60000;++field) {
        const auto due=first+nanoseconds(field*1001000000000ull/60000);
        require(pacer.due()==due,"Field deadlines drift from the exact rational cadence");
        completion=pacer.schedule(due+milliseconds(10));
        require(!completion.primed && !completion.rebased && completion.due==due,"Isolated late field rebased the timeline");
    }
    const auto late=pacer.due()+milliseconds(251);
    completion=pacer.schedule(late);
    require(!completion.primed && completion.rebased && completion.due==late,"Suspension recovery did not rebase host time");
    require(pacer.due()>late,"Recovery did not schedule a following field");
    // Windows retains its existing 100 ms recovery threshold. A producer-ready
    // boundary and a synchronous output-return boundary use the same policy.
    sr::FieldPacer windows(true,milliseconds(100));
    windows.schedule(first);
    auto due=windows.due();
    completion=windows.schedule(due+milliseconds(100));
    require(!completion.rebased && completion.due==due,"Recovery threshold must be strictly exceeded");
    due=windows.due();
    const auto resumed=due+milliseconds(100)+nanoseconds(1);
    completion=windows.schedule(resumed);
    require(completion.rebased && completion.due==resumed,"Configured Windows recovery threshold was ignored");
    sr::FieldPacer frames(false,milliseconds(100));
    frames.schedule(first);
    for(std::uint64_t frame=1;frame<=30000;++frame) {
        const auto frame_due=first+nanoseconds(frame*1001000000000ull/30000);
        require(frames.due()==frame_due,"Legacy frame deadlines drift from rational cadence");
        frames.schedule(frame_due);
    }
    std::cout<<"PASS first-output priming, 60000 exact field deadlines, isolated lateness and suspension recovery\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

