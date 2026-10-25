#include "startup_cache_comparison.hpp"
#include "field_pipeline.hpp"
#include "sha256.hpp"
#include "state_archive.hpp"

namespace sr::test {
namespace {struct ComparisonHash;}
std::array<std::uint8_t,32> field_digest(const PreparedField& field) {
    // Retain the large allocations between comparisons. Everything serialized
    // below is overwritten on each call; no state is shared between threads.
    thread_local std::vector<std::uint32_t> pixels;
    thread_local std::vector<unsigned char> storage;
    field.overlay.texture_pixels(pixels);
    StateArchive a(std::move(storage));
    // StateArchive's saving interface does not modify values.
    auto request=field.request;
    auto& effects=const_cast<std::vector<std::array<float,2>>&>(field.effects);
    a(request.frame,request.step,request.displacement,request.expanded,
      request.redraw,request.seek,request.transport_enabled,effects,pixels);
    storage=a.take();
    return sha256_bytes<ComparisonHash>(storage);
}
}
