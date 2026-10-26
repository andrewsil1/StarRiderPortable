#pragma once
#include "display_layers.hpp"
#include "disc_sampling.hpp"
#include <memory>
namespace sr::linux_host {
// Uses the SDL renderer's current GL context; all calls stay on its owner.
class GpuCoverage {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    explicit GpuCoverage(bool desktop,VideoFilter filter=VideoFilter::automatic);
    ~GpuCoverage();
    void draw(const DisplayLayers& layers,DisplayViewport area,unsigned output_height);
    std::uint64_t bezel_revision() const;
};
}
