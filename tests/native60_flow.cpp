// SPDX-License-Identifier: GPL-3.0-or-later
#include "../runtime/Native60Flow.hpp"
#include <cassert>
#include <vector>

using namespace enhanced;
using namespace enhanced::native60::flow;

int main() {
    assert(!object({nullptr}, 0) && rescued({nullptr}, 5) == Missing);
    assert(!enabled("sweep") && !enabled("") && !enabled("flow-test"));
    assert(enabled("flow-carrier") && controls("flow-carrier", 60).x > 0);
    assert(controls("flow-carrier", 178).x < 0 && controls("flow-carrier", 286).y > 0);
    assert(enabled("flow-death") && enabled("flow-bridge") && enabled("flow-rescue"));
    for (auto step : {1u, 2u}) {
        unsigned walked = 0, approached = 0, returned = 0, strafed = 0;
        for (unsigned field = 0; field < limit("flow-death"); field += step) {
            assert(!controls("flow-death", field).buttons[A] && !controls("flow-sampan", field).y);
            walked += step * (controls("flow-walk", field).y > 0);
            const auto rescue = controls("flow-rescue", field);
            assert(!rescue.buttons[A] && !rescue.buttons[RightTrigger]);
            approached += step * (rescue.y > 0);
            returned += step * (rescue.y < 0);
            strafed += step * (controls("flow-bridge", field).x > 0);
        }
        assert(walked == 640 && approached == 130 && returned == 104 && strafed == 186);
    }

    std::vector<unsigned char> ram(0x01800000);
    Memory m{ram.data()};
    constexpr auto obj = 0x80500000u, thread = 0x80510000u, vars = 0x80520000u;
    constexpr auto props = 0x80530000u, name = 0x80540000u;
    constexpr unsigned item = progression::Triggers + sizeof(tr::Record) * 471;
    m.putWord(progression::TriggerCount, 1688);
    m.putWord(item + tr::Flags, tr::Flex);
    m.putWord(item + tr::Properties, props);
    m.putWord(props, name);
    const char id[] = "SB_ObjectiveCounter_POW";
    std::memcpy(m.ram + (name - 0x80000000), id, sizeof(id));
    m.putWord(item + tr::Script, obj);
    m.putWord(obj + vm::Trigger, item);
    m.putWord(obj + vm::Threads, thread);
    m.putWord(thread + vm::State, 2u << 16);
    m.putWord(thread + offsetof(vm::Thread, context), vars);
    m.putWord(vars, 1);
    assert(rescued(m, 5) == 1 && rescued(m, 3) == Missing);
    assert(!object(m, 4096) && !object(m, 1688));
    Session s;
    s.single = true;
    s.testField = 1;
    s.fieldReplay = "flow-sampan";
    const auto before = ram;
    record(s, m); // Profiling is off.
    s.profiling = true;
    s.fieldReplay = "action";
    record(s, m); // No extra work on a timing benchmark.
    s.fieldReplay = "flow-sampan";
    record(s, m);
    ++s.testField;
    record(s, m); // Unchanged trigger state.
    assert(ram == before);
    ++s.testField;
    m.putWord(thread + vm::State, 4u << 16);
    record(s, m);
    for (const unsigned address : {item + tr::Flags, props, obj + vm::Trigger, obj + vm::Threads,
                                    unsigned(thread + offsetof(vm::Thread, context)), item + tr::Script}) {
        const auto valid = m.word(address);
        m.putWord(address, 0);
        assert(rescued(m, 5) == Missing);
        m.putWord(address, valid);
    }
    m.putWord(progression::TriggerCount, 4097);
    assert(!object(m, 471) && rescued(m, 5) == Missing);
    m.putWord(progression::TriggerCount, 471);
    assert(rescued(m, 5) == Missing);
    record(s, {nullptr});
}
