#pragma once
#include "state_archive.hpp"
#include <functional>
#include <memory>
namespace sr {
// Board adapter around the unmodified pinned MAME 6821 implementation.
// Ports B and CB2 are resolved using explicit board pull-ups (default high).
class Pia6821 {
public:
    std::function<void(int,unsigned)> port;
    std::function<void(int,unsigned,unsigned)> port_drive;
    std::function<void(int,bool)> c2_output;
    std::function<void(int,bool)> irq_output;
    Pia6821();
    ~Pia6821();
    Pia6821(const Pia6821 &)=delete;
    Pia6821 &operator=(const Pia6821 &)=delete;
    void checkpoint(StateArchive& archive);
    void reset();
    unsigned read(int reg);
    unsigned peek(int reg) const;
    void write(int reg,unsigned value);
    void set_input(int side,unsigned value);
    void set_b_pullups(unsigned value);
    void set_cb2_pullup(bool value);
    unsigned pins(int side) const;
    bool irq(int side) const { return irq_level[side == 0 ? 0 : 1]; }
    void c1(int side,bool level);
    void c2(int side,bool level);
    bool c2_pin(int side) const;
    bool c2_high_z(int side) const;
private:
    // Mirror MAME's published electrical outputs before notifying board
    // callbacks, including reset. Reads stay cheap and callbacks may read back
    // the new level without entering the device implementation again.
    bool irq_level[2]{};
    struct Impl;
    std::unique_ptr<Impl> impl;
};
// MAME's register-validity FIFO, with ready separate from total occupancy.
class Fifo2812 {
public:
    Fifo2812();
    ~Fifo2812();
    Fifo2812(const Fifo2812 &)=delete;
    Fifo2812 &operator=(const Fifo2812 &)=delete;
    void checkpoint(StateArchive& archive);
    void reset();
    unsigned count() const;
    unsigned output() const;
    bool valid() const;
    bool full() const;
    bool input_busy() const;
    bool flag() const;
    void load(unsigned value); // Board-safe write; throws if input is busy.
    void data_pin(unsigned value);
    void load_pin(bool level);
    void pop_pin(bool level);
    void reset_pin(bool high);
    void output_enable(bool high);
    void strobe(); // Board decoder toggles PD and restores its previous level.
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace sr
