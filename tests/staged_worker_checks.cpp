#include "staged_worker.hpp"
#include <future>
#include <iostream>
#include <memory>
#include <set>
#include <vector>

void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
using Input=std::unique_ptr<unsigned>;
using Buffer=std::unique_ptr<std::vector<unsigned>>;
struct Output {unsigned field;Buffer pixels;};
using Pipeline=sr::StagedWorker<Input,Input,Output,Buffer>;
std::optional<Input> next(unsigned n,unsigned count) {
    if(n<count)return std::make_unique<unsigned>(n);
    return std::nullopt;
}
int main(){try {
    const auto owner=std::this_thread::get_id();
    for(unsigned count:{1u,2u,257u}) {
        std::vector<unsigned> computed,prepared;std::thread::id core_id,prepare_id;
        Pipeline pipeline([&](Input value) {
            if(core_id==std::thread::id{})core_id=std::this_thread::get_id();
            require(core_id!=owner,"Core ran on output owner");
            computed.push_back(*value);return value;
        },[&](Input value,Buffer pixels) {
            prepare_id=std::this_thread::get_id();
            require(prepare_id!=owner && prepare_id!=core_id,"Preparation did not have a distinct owner");
            prepared.push_back(*value);
            if(!pixels)pixels=std::make_unique<std::vector<unsigned>>();
            pixels->assign(128,*value);return Output{*value,std::move(pixels)};
        });
        pipeline.start(std::make_unique<unsigned>(0),next(1,count));
        Buffer recycled;std::set<const void*> buffers;
        for(unsigned field=0;field<count;++field) {
            auto result=pipeline.finish();
            if(field+1<count)pipeline.submit(next(field+2,count),std::move(recycled));
            require(result.field==field,"Preparation result reordered");
            buffers.insert(result.pixels.get());
            for(auto pixel:*result.pixels)require(pixel==field,"Output storage changed before recycling");
            recycled=std::move(result.pixels);
        }
        pipeline.stop();require(buffers.size()<=2,"Output allocations were not bounded/recycled");
        require(computed.size()==count && prepared.size()==count,"A field was computed beyond the requested limit");
        for(unsigned n=0;n<count;++n)require(computed[n]==n && prepared[n]==n,"Field dropped, duplicated or reordered");
        bool rejected=false;try{pipeline.submit();}catch(const std::logic_error&){rejected=true;}
        require(rejected,"Stopped pipeline accepted another field");
    }
    for(bool fail_core:{false,true}) {
        Pipeline failed([&](Input value)->Input {
            if(fail_core)throw std::runtime_error("core failure");return value;
        },[](Input,Buffer)->Output{throw std::runtime_error("preparation failure");});
        failed.start(std::make_unique<unsigned>(0));bool rejected=false;
        try{failed.finish();}catch(const std::runtime_error& e) {
            rejected=std::string(e.what())==(fail_core?"core failure":"preparation failure");
        }
        require(rejected,"Stage exception did not propagate to output owner");
    }
    std::promise<void> core_entered,prepare_entered,core_release,prepare_release,stop_entered,stopped;
    auto core_gate=core_release.get_future(),prepare_gate=prepare_release.get_future();
    auto stopped_gate=stopped.get_future();
    Pipeline joined([&](Input value) {
        if(*value==1){core_entered.set_value();core_gate.wait();}return value;
    },[&](Input value,Buffer) {
        prepare_entered.set_value();prepare_gate.wait();return Output{*value,{}};
    });
    joined.start(std::make_unique<unsigned>(0),next(1,2));
    core_entered.get_future().wait();prepare_entered.get_future().wait();
    std::thread stopper([&]{stop_entered.set_value();joined.stop();stopped.set_value();});
    stop_entered.get_future().wait();
    const bool early_prepare=stopped_gate.wait_for(std::chrono::milliseconds(20))==std::future_status::ready;
    prepare_release.set_value();
    const bool early_core=stopped_gate.wait_for(std::chrono::milliseconds(20))==std::future_status::ready;
    core_release.set_value();stopper.join();
    require(!early_prepare && !early_core,"Shutdown released borrowed state before both stages joined");
    std::cout<<"PASS staged limits 1/2/257, ordered ownership, two recycled buffers, errors and active-stage joins\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
