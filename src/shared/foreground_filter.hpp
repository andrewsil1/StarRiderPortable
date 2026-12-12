#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sr {
struct ForegroundFilter {
    bool enabled=true;
    float sigma_x=.32f, sigma_y=.16f;
    bool active() const { return enabled && (sigma_x>0 || sigma_y>0); }
    bool operator==(const ForegroundFilter&) const = default;
};

namespace detail {
// The two rows describe horizontal and vertical sampling. Each entry covers
// four cells around the nearest cell boundary. Pairing adjacent cells lets
// the GPU evaluate the separable 4x4 kernel with four bilinear reads.
class ForegroundKernel {
    unsigned width_=0,height_=0;
    ForegroundFilter filter_;
    std::vector<std::uint32_t> table_;

    static void axis(std::uint32_t* row,double footprint,double sigma) {
        // Integrate the Gaussian over a destination pixel and then over
        // each native cell. At zero sigma this reduces to box coverage.
        auto integral=[sigma](double x) {
            if(sigma==0)return std::max(x,0.);
            const double z=x/sigma;
            return .5*x*std::erfc(-z/std::sqrt(2.))+
                sigma*std::exp(-.5*z*z)/std::sqrt(2.*std::acos(-1.));
        };
        auto cumulative=[&](double x) {
            return (integral(x+footprint/2)-integral(x-footprint/2))/footprint;
        };
        // Truncate symmetrically so changing the four-cell window at a
        // cell center never drops a nonzero end tap.
        const double tail=cumulative(-1.5);
        auto encode=[](double value) {return std::uint32_t(std::lround(std::clamp(value,0.,1.)*255));};
        for(unsigned i=0;i<phases;++i) {
            const double offset=(i+.5)/phases-.5;
            const double left=cumulative(-offset)-tail, right=1-2*tail-left;
            const double outer_left=cumulative(-1-offset)-tail;
            const double outer_right=cumulative(offset-1)-tail;
            const auto a=left>0 ? encode(1-outer_left/left) : 255u;
            const auto b=right>0 ? encode(outer_right/right) : 0u;
            row[i]=0xff000000u | (a<<16) | (b<<8) | encode(right/(1-2*tail));
        }
    }
public:
    static constexpr unsigned phases=512;
    bool prepare(unsigned width,unsigned height,ForegroundFilter filter) {
        if(width==width_ && height==height_ && filter==filter_)return false;
        table_.resize(phases*2);
        axis(table_.data(),312./width,filter.sigma_x);
        axis(table_.data()+phases,240./height,filter.sigma_y);
        width_=width;height_=height;filter_=filter;
        return true;
    }
    const auto& pixels() const {return table_;}

    struct Taps {int first;std::array<float,4> weights;};
    Taps taps(float p,bool vertical) const {
        const float edge=std::floor(p+.5f);
        const auto phase=std::min(phases-1,unsigned((p+.5f-edge)*phases));
        const auto v=table_[(vertical?phases:0)+phase];
        const float a=((v>>16)&255)/255.f,b=((v>>8)&255)/255.f,t=(v&255)/255.f;
        return {int(edge)-2,{(1-t)*(1-a),(1-t)*a,t*(1-b),t*b}};
    }
};
} // namespace detail
} // namespace sr
