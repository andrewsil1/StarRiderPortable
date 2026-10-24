#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sr::cabinet {
// Six steering optos and four throttle optos feed the CPU as reflected binary
// (Gray) code. ROM $8BE4 decodes it; $7AC8 reads the throttle's four low bits
// and calls that routine. These are positions, not voltages or velocities.
constexpr unsigned gray(unsigned position) {return position^(position>>1);}
constexpr unsigned steering_bits(unsigned position) {return gray(position)&0x3f;}
constexpr unsigned throttle_bits(unsigned position) {return gray(std::min(position,15u))&0x0f;}
// Brake inputs are active-low binary switches, not a Gray encoder.
constexpr unsigned brake_bits(unsigned position) {return ((3u-std::min(position,3u))<<4);}

struct SteeringCalibration {
    int minimum=-32768,center=0,maximum=32767;
    float deadzone=0;
    bool invert=false;
    void validate() const {
        if(minimum<-32768 || maximum>32767 || minimum>=center || center>=maximum ||
           !std::isfinite(deadzone) || deadzone<0 || deadzone>=1)
            throw std::invalid_argument("Steering calibration requires -32768 <= MIN < CENTER < MAX <= 32767 and 0 <= deadzone < 1");
    }
    int position(int raw) const {
        double value=raw<center ? double(raw-center)/(center-minimum) : double(raw-center)/(maximum-center);
        value=std::clamp(value,-1.,1.);if(invert)value=-value;
        if(std::abs(value)<=deadzone)value=0;
        else value=std::copysign((std::abs(value)-deadzone)/(1-deadzone),value);
        // Preserve the ROM's accepted center position 32 in its 0..63 range.
        return std::clamp(int(std::floor(32+value*(value<0 ? 32 : 31)+.5)),0,63);
    }
};
struct ThrottleCalibration {
    int released=-32768,full=32767;
    void validate() const {
        if(released<-32768 || released>32767 || full<-32768 || full>32767 || released==full)
            throw std::invalid_argument("Throttle calibration requires distinct endpoints in -32768..32767");
    }
    int position(int raw) const {
        return std::clamp(int(std::floor(std::clamp(double(raw-released)/(full-released),0.,1.)*15+.5)),0,15);
    }
};
struct DriveCalibration {
    int forward=-32768,center=0,back=32767;
    float brake_threshold=.35f;
    void validate() const {
        if(forward<-32768 || forward>32767 || back<-32768 || back>32767 ||
           !((forward<center && center<back) || (back<center && center<forward)) ||
           !std::isfinite(brake_threshold) || brake_threshold<=0 || brake_threshold>1)
            throw std::invalid_argument("Drive calibration requires distinct FORWARD:CENTER:BACK endpoints with center between stops, and 0 < brake threshold <= 1");
    }
    double travel(int raw) const {
        const double delta=(double(raw)-center)*(back>forward ? 1 : -1);
        return std::clamp(delta/(delta<0 ? std::abs(forward-center) : std::abs(back-center)),-1.,1.);
    }
    // Reserve the last 10% for sticks that cannot reach their nominal stops.
    int throttle(int raw) const {return int(std::floor(std::clamp(-travel(raw)/.9,0.,1.)*15+.5));}
    int brake_position(int raw) const {
        const double value=travel(raw);
        if(value<brake_threshold)return 0;
        const double full=std::max(.9,double(brake_threshold));
        if(value>=full)return 3;
        return 1+int(std::floor(2*(value-brake_threshold)/(full-brake_threshold)));
    }
    bool brake(int raw) const {return brake_position(raw)>0;}
};
} // namespace sr::cabinet
