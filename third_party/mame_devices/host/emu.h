// Minimal standalone host for the unmodified MAME PIA/FIFO device sources.
// Implements callback binding, lifecycle, and registered snapshot storage; no chip logic.
#pragma once
#include "state_archive.hpp"
#include <cassert>
#include <cstdint>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <utility>
using u8=std::uint8_t;
using u32=std::uint32_t;
using offs_t=unsigned;
#define ATTR_COLD
#define BIT(value, bit) (((value) >> (bit)) & 1)
#define NAME(value) value
#define DECLARE_DEVICE_TYPE(symbol, type) extern int symbol;
#define DEFINE_DEVICE_TYPE(symbol, type, shortname, fullname) int symbol=0;
constexpr int CLEAR_LINE=0, ASSERT_LINE=1;
using emu_fatalerror=std::runtime_error;
struct machine_config {};
struct standalone_machine {
    bool suppress_side_effects=false;
    bool side_effects_disabled() const { return suppress_side_effects; }
};
class device_t {
public:
    device_t(machine_config const &,int,char const *,device_t *,u32) {}
    virtual ~device_t()=default;
    void checkpoint(sr::StateArchive& a) {for(auto [pointer,size]:saved)a.bytes(pointer,size);}
    standalone_machine &machine() { return host; }
    const standalone_machine &machine() const { return host; }
protected:
    virtual void device_resolve_objects() {}
    virtual void device_start() {}
    virtual void device_reset() {}
    template<class T> void save_item(T& value) {static_assert(std::is_trivially_copyable_v<T>);saved.emplace_back(&value,sizeof(value));}
    template<class... Args> void logerror(const char *,Args...) {}
private:
    standalone_machine host;
    std::vector<std::pair<void*,std::size_t>> saved;
};
template<class Callback> struct callback_binder {
    Callback *callback;
    template<class F> void set(F fn) { callback->set(std::move(fn)); }
};
struct devcb_write8 {
    std::function<void(offs_t,u8,u8)> fn;
    explicit devcb_write8(device_t &) {}
    auto bind() { return callback_binder<devcb_write8>{this}; }
    bool isunset() const { return !fn; }
    template<class F> void set(F f) {
        fn=[f=std::move(f)](offs_t offset,u8 data,u8 mask) {
            if constexpr(std::is_invocable_v<F,offs_t,u8,u8>) f(offset,data,mask);
            else if constexpr(std::is_invocable_v<F,offs_t,u8>) f(offset,data);
            else f(data);
        };
    }
    void operator()(offs_t offset,u8 data,u8 mask=255) { if(fn) fn(offset,data,mask); }
    void operator()(u8 data) { (*this)(0,data,255); }
};
struct devcb_write_line {
    std::function<void(int)> fn;
    explicit devcb_write_line(device_t &) {}
    auto bind() { return callback_binder<devcb_write_line>{this}; }
    bool isunset() const { return !fn; }
    template<class F> void set(F f) { fn=std::move(f); }
    void operator()(int value) { if(fn) fn(value); }
};
struct devcb_read8 {
    std::function<u8(offs_t)> fn;
    u8 fallback;
    devcb_read8(device_t &,u8 value):fallback(value) {}
    auto bind() { return callback_binder<devcb_read8>{this}; }
    bool isunset() const { return !fn; }
    template<class F> void set(F f) {
        fn=[f=std::move(f)](offs_t offset) {
            if constexpr(std::is_invocable_v<F,offs_t>) return u8(f(offset));
            else return u8(f());
        };
    }
    u8 operator()(offs_t offset=0) { return fn?fn(offset):fallback; }
};
struct devcb_read_line {
    std::function<int()> fn;
    int fallback;
    devcb_read_line(device_t &,int value):fallback(value) {}
    auto bind() { return callback_binder<devcb_read_line>{this}; }
    bool isunset() const { return !fn; }
    template<class F> void set(F f) { fn=std::move(f); }
    int operator()() { return fn?fn():fallback; }
};
