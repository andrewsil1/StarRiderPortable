#include "startup_cache_comparison.hpp"
#include "field_pipeline.hpp"
#include "sha256.hpp"
#include "state_archive.hpp"
#include <iostream>
#include <chrono>

// Independent original implementation, including its serialized layout and
// stream-copy SHA input. This guards against optimizing away observed content.
static auto reference(sr::PreparedField f) {
    sr::StateArchive a;
    std::vector<std::uint32_t> pixels;f.overlay.texture_pixels(pixels);
    a(f.request.frame,f.request.step,f.request.displacement,f.request.expanded,
      f.request.redraw,f.request.seek,f.request.transport_enabled,f.effects,pixels);
    const auto bytes=a.take();
    std::istringstream input(std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
    return sr::sha256_stream(input);
}
int main() {try {
    sr::PreparedField field{};
    std::array<std::uint8_t,40960> vram{};
    std::array<std::uint32_t,16> palette{};
    for(unsigned n=0;n<palette.size();++n)palette[n]=n*0x0e1723u;
    const auto check=[&] {
        const auto expected=reference(field);
        if(sr::test::field_digest(field)!=expected || sr::test::field_digest(field)!=expected)
            throw std::runtime_error("Optimized digest differs from original or reused stale storage");
        return expected;
    };
    check();
    // Each request member must independently affect the digest.
    const auto changed=[&](auto edit) {
        const auto old=check();edit();
        if(check()==old)throw std::runtime_error("Digest omitted a changed semantic value");
    };
    changed([&]{field.request.frame=17;});
    changed([&]{field.request.step=-1;});
    changed([&]{field.request.displacement=9;});
    changed([&]{field.request.expanded=true;});
    changed([&]{field.request.redraw=true;});
    changed([&]{field.request.seek=true;});
    changed([&]{field.request.transport_enabled=true;});
    changed([&]{field.effects={{{0.25f,-0.5f}},{{1.f,0.f}}};});
    changed([&]{field.effects[1][1]=-0.f;}); // Bitwise PCM distinction retained.
    sr::detail::OverlayScanout scan;
    for(unsigned row=0;row<256;++row) {
        for(unsigned x=0;x<160;++x)vram[x*256+row]=static_cast<std::uint8_t>(row+x);
        scan.advance(row,vram.data(),palette.data(),row%2==0);
    }
    changed([&]{field.overlay=scan.snapshot();});
    changed([&]{field.effects.clear();}); // Reused capacity must not retain PCM.
    const auto expected=check();
    const auto begin=std::chrono::steady_clock::now();
    for(unsigned n=0;n<32;++n)if(reference(field)!=expected)
        throw std::runtime_error("Repeated digest differs");
    const auto middle=std::chrono::steady_clock::now();
    for(unsigned n=0;n<32;++n)if(sr::test::field_digest(field)!=expected)
        throw std::runtime_error("Repeated optimized digest differs");
    const auto end=std::chrono::steady_clock::now();
    std::cout<<"comparison_probe reference_seconds="<<std::chrono::duration<double>(middle-begin).count()
             <<" optimized_seconds="<<std::chrono::duration<double>(end-middle).count()<<'\n';
    std::cout<<"Original/optimized request, PCM and scanned overlay digests match\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
