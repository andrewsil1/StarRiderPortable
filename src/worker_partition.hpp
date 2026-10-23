#pragma once
#include <system_error>
#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

namespace sr {
// Process-local placement for a board worker and its SDL/media companions.
// Preserve the caller's allowed CPU set and leave scheduling priorities alone.
// Construct before companion threads so they inherit the reduced mask. Only
// the board thread calls board_thread(); destroy after all workers have joined.
class WorkerPartition {
#if defined(__linux__)
    cpu_set_t original{},foreground{};
    pthread_t owner=pthread_self();
    int board=-1;
    bool active=false;
    static void check(int error,const char* operation) {
        if(error)throw std::system_error(error,std::generic_category(),operation);
    }
#endif
public:
    explicit WorkerPartition(bool enabled) {
#if defined(__linux__)
        if(!enabled)return;
        check(pthread_getaffinity_np(owner,sizeof(original),&original),"Read worker CPU set");
        unsigned count=0;
        for(int cpu=0;cpu<CPU_SETSIZE;++cpu)if(CPU_ISSET(cpu,&original)){board=cpu;++count;}
        if(count<4){board=-1;return;}
        foreground=original;CPU_CLR(board,&foreground);
        check(pthread_setaffinity_np(owner,sizeof(foreground),&foreground),"Set foreground CPU set");
        active=true;
#else
        (void)enabled;
#endif
    }
    ~WorkerPartition() {
#if defined(__linux__)
        if(active)pthread_setaffinity_np(owner,sizeof(original),&original);
#endif
    }
    WorkerPartition(const WorkerPartition&)=delete;
    WorkerPartition& operator=(const WorkerPartition&)=delete;
    int board_cpu() const {
#if defined(__linux__)
        return active?board:-1;
#else
        return -1;
#endif
    }
    void board_thread() const {
#if defined(__linux__)
        if(!active)return;
        cpu_set_t mask;CPU_ZERO(&mask);CPU_SET(board,&mask);
        check(pthread_setaffinity_np(pthread_self(),sizeof(mask),&mask),"Set board CPU set");
#endif
    }
};
} // namespace sr
