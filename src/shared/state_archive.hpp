#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace sr {
// Native, same-executable checkpoints only. Callbacks and owning pointers are
// deliberately excluded; device-specific methods preserve/rebind them.
class StateArchive {
    std::vector<unsigned char> output;
    std::span<const unsigned char> input;
    std::size_t cursor=0;
public:
    const bool loading;
    StateArchive():loading(false) {}
    // Reuse a saving buffer's capacity without retaining its old contents.
    explicit StateArchive(std::vector<unsigned char>&& buffer):output(std::move(buffer)),loading(false) {output.clear();}
    explicit StateArchive(std::span<const unsigned char> bytes):input(bytes),loading(true) {}
    void bytes(void* data,std::size_t size) {
        if(loading) {
            if(size>input.size()-cursor)throw std::runtime_error("Truncated checkpoint");
            std::memcpy(data,input.data()+cursor,size);cursor+=size;
        } else {
            const auto* p=static_cast<const unsigned char*>(data);output.insert(output.end(),p,p+size);
        }
    }
    template<class T> void value(T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        bytes(&v,sizeof(v));
    }
    template<class T> void value(std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        std::uint64_t size=v.size();value(size);
        if(size>8*1024*1024/sizeof(T))throw std::runtime_error("Oversized checkpoint vector");
        if(loading)v.resize(std::size_t(size));
        if(size)bytes(v.data(),v.size()*sizeof(T));
    }
    template<class... T> void operator()(T&... v) {(value(v),...);}
    void finish() const {if(loading && cursor!=input.size())throw std::runtime_error("Checkpoint trailing data");}
    std::vector<unsigned char> take() {return std::move(output);}
};
}
