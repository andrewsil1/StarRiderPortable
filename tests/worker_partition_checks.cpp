#include "worker_partition.hpp"
#include <future>
#include <iostream>
#include <stdexcept>

void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
int main(){try {
#if defined(__linux__)
    auto current=[] {
        cpu_set_t mask;
        require(!pthread_getaffinity_np(pthread_self(),sizeof(mask),&mask),"Read current affinity");
        return mask;
    };
    const auto original=current();
    {sr::WorkerPartition disabled(false);disabled.board_thread();const auto mask=current();
     require(disabled.board_cpu()<0 && CPU_EQUAL(&mask,&original),"Disabled policy changed affinity");}
    {
        sr::WorkerPartition policy(true);
        auto expected=original;
        if(CPU_COUNT(&original)>=4) {
            require(policy.board_cpu()>=0 && CPU_ISSET(policy.board_cpu(),&original),"Board CPU outside inherited set");
            CPU_CLR(policy.board_cpu(),&expected);
        } else require(policy.board_cpu()<0,"Small allowed CPU set must remain shared");
        const auto foreground=current();require(CPU_EQUAL(&foreground,&expected),"Foreground mask mismatch");
        require(std::async(std::launch::async,[&]{const auto mask=current();return CPU_EQUAL(&mask,&expected);}).get(),"Companion did not inherit foreground mask");
        require(std::async(std::launch::async,[&] {
            policy.board_thread();const auto mask=current();
            if(policy.board_cpu()<0)return bool(CPU_EQUAL(&mask,&original));
            return CPU_COUNT(&mask)==1 && CPU_ISSET(policy.board_cpu(),&mask);
        }).get(),"Board did not receive its own allowed CPU");
    }
    const auto restored=current();require(CPU_EQUAL(&restored,&original),"Original affinity was not restored");
    if(CPU_COUNT(&original)>=2) {
        struct Restore {cpu_set_t mask;~Restore(){pthread_setaffinity_np(pthread_self(),sizeof(mask),&mask);}} restore{original};
        cpu_set_t small;CPU_ZERO(&small);unsigned count=0;
        for(int cpu=0;cpu<CPU_SETSIZE && count<2;++cpu)if(CPU_ISSET(cpu,&original)){CPU_SET(cpu,&small);++count;}
        require(!pthread_setaffinity_np(pthread_self(),sizeof(small),&small),"Set test's restricted CPU set");
        sr::WorkerPartition policy(true);const auto mask=current();
        require(policy.board_cpu()<0 && CPU_EQUAL(&mask,&small),"Restricted two-CPU set was partitioned");
    }
    std::cout<<"PASS inherited CPU set, separate board/companions, disabled/restricted fallback and restoration\n";
    return 0;
#else
    return 77;
#endif
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
