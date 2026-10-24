#pragma once
#include "host.hpp"
#include <chrono>
#include <stdexcept>
#include <windows.h>

// A private one-shot timer avoids the system sleep quantum without spinning or
// changing the system-wide timer resolution. The timer handle stays on the UI
// thread; no callback can outlive it. Older systems use a regular waitable timer.
class FrameWaiter : public sr::host::Waiter {
    HANDLE timer = nullptr;

  public:
    bool high_resolution = false;
    FrameWaiter() {
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_MODIFY_STATE | SYNCHRONIZE);
        high_resolution = timer != nullptr;
        if (!timer)
            timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_MODIFY_STATE | SYNCHRONIZE);
        if (!timer)
            throw std::runtime_error("Cannot create frame wait timer");
    }
    FrameWaiter(const FrameWaiter &) = delete;
    FrameWaiter &operator=(const FrameWaiter &) = delete;
    ~FrameWaiter() override {
        CloseHandle(timer);
    }
    void until(std::chrono::steady_clock::time_point deadline) override {
        for (;;) {
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline -
                                                                           std::chrono::steady_clock::now())
                          .count();
            if (ns <= 0)
                return;
            LARGE_INTEGER due;
            due.QuadPart = -((ns + 99) / 100); // Relative due time, rounded upward to 100 ns.
            if (!SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0) ||
                WaitForSingleObject(timer, INFINITE) != WAIT_OBJECT_0)
                throw std::runtime_error("Frame wait timer failed");
        }
    }
};
