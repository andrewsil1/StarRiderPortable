#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sr::cabinet {
inline constexpr int steering_max = 63;
inline constexpr int steering_center = 32;
inline constexpr int throttle_max = 15;
inline constexpr int brake_max = 3;
inline constexpr unsigned brake_shift = 4; // Two active-low switches occupy bits 4 and 5.
inline constexpr int host_axis_min = -32768, host_axis_max = 32767;
inline constexpr double reachable_stick_travel = .9;

// Six steering optos and four throttle optos feed the CPU as reflected binary
// (Gray) code. ROM $8BE4 decodes it; $7AC8 reads the throttle's four low bits
// and calls that routine. These are positions, not voltages or velocities.
constexpr unsigned gray(unsigned position) {return position^(position>>1);}
constexpr unsigned steering_bits(unsigned position) {return gray(position)&unsigned(steering_max);}
constexpr unsigned throttle_bits(unsigned position) {return gray(std::min(position,unsigned(throttle_max)))&unsigned(throttle_max);}
// Brake inputs are active-low binary switches, not a Gray encoder.
constexpr unsigned brake_bits(unsigned position) {return ((unsigned(brake_max)-std::min(position,unsigned(brake_max)))<<brake_shift);}

struct SteeringCalibration {
    int minimum=host_axis_min,center=0,maximum=host_axis_max;
    float deadzone=0;
    bool invert=false;
    void validate() const {
        if(minimum<host_axis_min || maximum>host_axis_max || minimum>=center || center>=maximum ||
           !std::isfinite(deadzone) || deadzone<0 || deadzone>=1)
            throw std::invalid_argument("Steering calibration requires -32768 <= MIN < CENTER < MAX <= 32767 and 0 <= deadzone < 1");
    }
    int position(int raw) const {
        double value=raw<center ? double(raw-center)/(center-minimum) : double(raw-center)/(maximum-center);
        value=std::clamp(value,-1.,1.);if(invert)value=-value;
        if(std::abs(value)<=deadzone)value=0;
        else value=std::copysign((std::abs(value)-deadzone)/(1-deadzone),value);
        // Preserve the ROM's accepted center position 32 in its 0..63 range.
        return std::clamp(int(std::floor(steering_center+value*(value<0 ? steering_center : steering_max-steering_center)+.5)),0,steering_max);
    }
};
struct ThrottleCalibration {
    int released=host_axis_min,full=host_axis_max;
    void validate() const {
        if(released<host_axis_min || released>host_axis_max || full<host_axis_min || full>host_axis_max || released==full)
            throw std::invalid_argument("Throttle calibration requires distinct endpoints in -32768..32767");
    }
    int position(int raw) const {
        return std::clamp(int(std::floor(std::clamp(double(raw-released)/(full-released),0.,1.)*throttle_max+.5)),0,throttle_max);
    }
};
struct DriveCalibration {
    int forward=host_axis_min,center=0,back=host_axis_max;
    float brake_threshold=.35f;
    void validate() const {
        if(forward<host_axis_min || forward>host_axis_max || back<host_axis_min || back>host_axis_max ||
           !((forward<center && center<back) || (back<center && center<forward)) ||
           !std::isfinite(brake_threshold) || brake_threshold<=0 || brake_threshold>1)
            throw std::invalid_argument("Drive calibration requires distinct FORWARD:CENTER:BACK endpoints with center between stops, and 0 < brake threshold <= 1");
    }
    double travel(int raw) const {
        const double delta=(double(raw)-center)*(back>forward ? 1 : -1);
        return std::clamp(delta/(delta<0 ? std::abs(forward-center) : std::abs(back-center)),-1.,1.);
    }
    // Reserve the last 10% for sticks that cannot reach their nominal stops.
    int throttle(int raw) const {return int(std::floor(std::clamp(-travel(raw)/reachable_stick_travel,0.,1.)*throttle_max+.5));}
    int brake_position(int raw) const {
        const double value=travel(raw);
        if(value<brake_threshold)return 0;
        const double full=std::max(reachable_stick_travel,double(brake_threshold));
        if(value>=full)return brake_max;
        return 1+int(std::floor((brake_max-1)*(value-brake_threshold)/(full-brake_threshold)));
    }
    bool brake(int raw) const {return brake_position(raw)>0;}
};
} // namespace sr::cabinet
