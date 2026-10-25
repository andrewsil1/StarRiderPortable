#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sstream>
#include <span>

namespace sr {
// SHA-256 for content binding of prepared disc assets, independent of host APIs.
// An optional tag lets an optimized observation helper own its instantiation,
// rather than linking an unoptimized inline body from the Debug emulation core.
template<class ImplementationTag=void>
inline std::array<std::uint8_t, 32> sha256_stream(std::istream& input) {
    constexpr std::array<std::uint32_t, 64> k{
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    std::array<std::uint32_t,8> h{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                  0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const auto compress = [&](const std::array<std::uint8_t,64>& block) {
        std::array<std::uint32_t,64> w{};
        for (unsigned i=0;i<16;++i)
            for (unsigned j=0;j<4;++j) w[i]=(w[i]<<8)|block[i*4+j];
        for (unsigned i=16;i<64;++i) {
            const auto a=w[i-15], b=w[i-2];
            w[i]=w[i-16]+(std::rotr(a,7)^std::rotr(a,18)^(a>>3))+w[i-7]+
                 (std::rotr(b,17)^std::rotr(b,19)^(b>>10));
        }
        auto a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],v=h[7];
        for (unsigned i=0;i<64;++i) {
            const auto t1=v+(std::rotr(e,6)^std::rotr(e,11)^std::rotr(e,25))+
                          ((e&f)^(~e&g))+k[i]+w[i];
            const auto t2=(std::rotr(a,2)^std::rotr(a,13)^std::rotr(a,22))+
                          ((a&b)^(a&c)^(b&c));
            v=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=v;
    };
    std::array<char,65536> buffer{};
    std::array<std::uint8_t,64> block{};
    std::uint64_t bytes=0;
    unsigned used=0;
    while (input.read(buffer.data(),buffer.size()) || input.gcount()) {
        const auto size=input.gcount(); bytes+=size;
        for (std::streamsize i=0;i<size;++i) {
            block[used++]=std::uint8_t(buffer[i]);
            if (used==64) { compress(block); used=0; }
        }
    }
    if (!input.eof()) throw std::runtime_error("Cannot finish hashing stream");
    block[used++]=0x80;
    if (used>56) { while(used<64) block[used++]=0; compress(block); used=0; }
    while(used<56) block[used++]=0;
    for (unsigned i=0;i<8;++i) block[63-i]=std::uint8_t((bytes*8)>>(i*8));
    compress(block);
    std::array<std::uint8_t,32> result{};
    for (unsigned i=0;i<32;++i) result[i]=std::uint8_t(h[i/4]>>(24-(i%4)*8));
    return result;
}
inline std::array<std::uint8_t,32> sha256_file(const std::filesystem::path& file,std::uint64_t skip=0) {
    std::ifstream input(file,std::ios::binary);
    if(!input)throw std::runtime_error("Cannot hash "+file.string());
    input.seekg(std::streamoff(skip));return sha256_stream(input);
}
template<class ImplementationTag=void>
inline std::array<std::uint8_t,32> sha256_bytes(std::span<const unsigned char> bytes) {
    // The hashing stream is read-only. View caller-owned memory rather than
    // copying the entire payload through a string and an istringstream.
    struct View : std::streambuf {
        explicit View(std::span<const unsigned char> data) {
            if(!data.empty()) {
                auto* begin=const_cast<char*>(reinterpret_cast<const char*>(data.data()));
                setg(begin,begin,begin+data.size());
            }
        }
    } view(bytes);
    std::istream input(&view);
    return sha256_stream<ImplementationTag>(input);
}
} // namespace sr
