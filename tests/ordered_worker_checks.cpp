#include "ordered_worker.hpp"
#include <future>
#include <atomic>
#include <iostream>
#include <memory>
#include <vector>

void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
int main(){try {
    const auto caller=std::this_thread::get_id();
    std::promise<void> entered,release;
    auto gate=release.get_future();
    std::vector<int> seen;
    sr::OrderedWorker<std::unique_ptr<int>,std::unique_ptr<int>> worker([&](std::unique_ptr<int> n) {
        require(std::this_thread::get_id()!=caller,"Job ran on the caller");
        if(*n==0){entered.set_value();gate.wait();}
        seen.push_back(*n);return n;
    });
    bool rejected=false;
    try{worker.finish();}catch(const std::logic_error&){rejected=true;}
    require(rejected,"Read without a submitted job accepted");
    worker.submit(std::make_unique<int>(0));entered.get_future().wait();
    rejected=false;
    try{worker.submit(std::make_unique<int>(99));}catch(const std::logic_error&){rejected=true;}
    release.set_value();
    require(rejected,"In-flight field could be replaced");
    require(*worker.finish()==0,"In-flight field ownership changed");
    for(int n=1;n<200;++n){worker.submit(std::make_unique<int>(n));require(*worker.finish()==n,"Field order changed");}
    worker.stop();
    require(seen.size()==200,"Field was dropped or duplicated");
    for(int n=0;n<200;++n)require(seen[n]==n,"Execution order changed");
    rejected=false;
    try{worker.submit(std::make_unique<int>(0));}catch(const std::logic_error&){rejected=true;}
    require(rejected,"Stopped worker accepted a field");
    sr::OrderedWorker<int,int> failed([](int)->int{throw std::runtime_error("device failure");});
    failed.submit(0);rejected=false;
    try{failed.finish();}catch(const std::runtime_error& e){rejected=std::string(e.what())=="device failure";}
    require(rejected,"Worker exception did not reach owner");
    // A callback remains blocked while another owner explicitly stops the
    // worker. Stop must not return and release borrowed board state early.
    std::promise<void> active,unblock,stop_entered,stopped;
    auto unblock_gate=unblock.get_future(),stopped_gate=stopped.get_future();
    std::atomic<bool> completed=false;
    sr::OrderedWorker<int,int> joined([&](int){active.set_value();unblock_gate.wait();completed=true;return 0;});
    joined.submit(0);active.get_future().wait();
    std::thread stopper([&]{stop_entered.set_value();joined.stop();stopped.set_value();});
    stop_entered.get_future().wait();
    const bool premature=stopped_gate.wait_for(std::chrono::milliseconds(20))==std::future_status::ready;
    unblock.set_value();stopper.join();
    require(!premature && completed,"Stop returned before the borrowed-state callback finished");
    std::cout<<"PASS ordered move-only fields, bounded submission, thread ownership, join and exception propagation\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
