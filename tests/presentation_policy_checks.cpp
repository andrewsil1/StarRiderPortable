#include "presentation_mailbox.hpp"
#include <iostream>
#include <stdexcept>

void require(bool value) { if (!value) throw std::runtime_error("presentation policy check failed"); }
int main() {
    using namespace std::chrono;
    const auto start = PresentationMailbox::Clock::time_point{} + seconds(10);
    std::vector<std::uint32_t> source(640 * 480, 42);
    PresentationMailbox queue;
    PresentationMailbox::Frame active;
    queue.push(source, start, 1);
    source[0] = 99; // Snapshot must remain independent of caller mutations.
    require(!queue.take_due(start - nanoseconds(1), active));
    require(queue.size() == 1);
    require(queue.take_due(start, active) && active.field == 1 && active.pixels[0] == 42);
    require(!queue.take_due(start, active));
    queue.push(source, start + milliseconds(17), 2);
    queue.push(source, start + milliseconds(34), 3);
    queue.push(source, start + milliseconds(51), 4); // Hard queue bound.
    require(queue.size() == 2 && queue.high_water == 2 && queue.replaced == 1);
    require(queue.take_due(start + milliseconds(60), active) && active.field == 4);
    require(queue.replaced == 2 && queue.size() == 0); // Newest due wins.
    queue.push(source, start + milliseconds(68), 5);
    require(!queue.take_due(start + milliseconds(119), active));
    require(queue.expired == 1 && active.field == 4); // Stale frame never presented.
    queue.push(source, start + milliseconds(120), 6);
    queue.push(source, start + milliseconds(140), 7);
    require(queue.take_due(start + milliseconds(130), active) && active.field == 6);
    require(queue.size() == 1 && queue.next_due() == start + milliseconds(140));
    bool rejected = false;
    try { queue.push(source, start, 8); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected && queue.size() == 1);
    rejected = false;
    try { queue.push({}, start + seconds(1), 9); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected && queue.size() == 1);
    // A saturated producer cannot grow the queue or force stale burst playback.
    for (unsigned field = 10; field < 10010; ++field)
        queue.push(source, start + seconds(1) + milliseconds(field), field);
    require(queue.size() == 2 && queue.high_water == 2 && queue.submitted == 10007);
    require(queue.take_due(start + seconds(1) + milliseconds(10009), active) && active.field == 10009);
    PresentationMailbox boundary;
    boundary.push(source, start, 1);
    require(boundary.take_due(start + milliseconds(50), active) && active.field == 1);
    boundary.push(source, start + milliseconds(100), 2);
    require(!boundary.take_due(start + milliseconds(150) + nanoseconds(1), active));
    require(boundary.expired == 1);
    auto layered=std::make_shared<sr::DisplayLayers>();
    layered->background.assign(640*480,0xff123456u);
    boundary.push({},start+seconds(1),3,std::make_shared<const sr::DisplayLayers>(*layered));
    layered->background[0]=0xffffffffu;
    require(boundary.take_due(start+seconds(1),active) && active.layers && active.layers->background[0]==0xff123456u);
    boundary.push(source,start+seconds(2),4);
    require(boundary.take_due(start+seconds(2),active) && !active.layers && active.pixels[0]==99);
    std::cout << "presentation mailbox policy checks passed\n";
}
