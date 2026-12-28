// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Scenery.hpp"
#include "Scoring.hpp"
#include <array>

// Read-only GR8E69 observer. The renderer owns copies, never a guest reference.
// See docs/PersistentBodies.md for the destruction and streaming boundaries.
namespace enhanced::bodies {
using play::Memory;

struct Key {
    unsigned node = 0, slot = 0, serial = 0, area = 0, generation = 0;
    float x = 0, y = 0, z = 0;

    explicit operator bool() const { return generation != 0; }
    bool operator==(const Key &k) const {
        return node == k.node && slot == k.slot && serial == k.serial &&
               area == k.area && generation == k.generation;
    }
    bool operator!=(const Key &k) const { return !(*this == k); }
};
enum class State { Invalid, Pending, Frozen };

namespace detail {
namespace abi = layout::world;
using scenery::detail::Vec;
using scenery::detail::read;
using abi::VolumeLink;
using Soldier = layout::ai::SoldierObject;

// Kyle 0d49bf5c, Compartment.h, world_object.cpp, AnimObject.h and
// SoldierObject.h. Prefixes are guest byte offsets only, never host casts.
struct Loaded {
    std::byte pad[0x50];
    unsigned count;
    std::byte storage[12];
    VolumeLink head;
};
struct Compartment {
    std::byte pad[0x40];
    abi::SubVolumePrefix volume;
    std::byte gap6c[0xa0 - 0x6c];
    unsigned index, name, primers, database, detailDatabase, drawEnabled;
};
struct Node {
    std::byte pad[0x3c];
    unsigned record;
    std::byte gap40[0x100 - 0x40];
    abi::XYZ position;
    std::byte gap10c[0x124 - 0x10c];
    unsigned collision;
    std::byte gap128[0x23c - 0x128];
    unsigned attachedToLocation;
    std::byte gap240[0x2c0 - 0x240];
    unsigned short groundSound;
    std::byte gap2c2[0x10f0 - 0x2c2];
    unsigned mountedGun;
};
static_assert(offsetof(Loaded, head) == 0x60 && offsetof(Compartment, index) == 0xa0);
static_assert(offsetof(Compartment, drawEnabled) == 0xb4 && offsetof(Node, position) == 0x100);
static_assert(offsetof(Node, collision) == 0x124 && offsetof(Node, attachedToLocation) == 0x23c);
static_assert(offsetof(Node, groundSound) == 0x2c0);
static_assert(offsetof(Node, mountedGun) == 0x10f0 && sizeof(Node) <= sizeof(Soldier));
constexpr unsigned Status = offsetof(layout::ai::Object, statusFlags) + 12 * sizeof(unsigned);
static_assert(Status == 0x618); // CAIObject script variable 11

// Only run on the first actual draw of a settled corpse. AABB overlap alone
// cannot identify the owner. Test a short vertical segment against the primary
// CDB of every loaded compartment. Reject ambiguous or incomplete records.
struct Support {
    Memory m;
    Vec from, to;
    float radius;
    unsigned sound;
    unsigned budget = 16384;
    bool hit = false;

    static bool accepts(Vec n) { return n.z >= .642f; }

    bool triangle(unsigned p) {
        using namespace abi;
        if (hit)
            return true;
        Vec v[3];
        for (unsigned i = 0; i < 3; ++i) {
            const auto vertex = m.word(p + offsetof(Triangle, vertices) + i * sizeof(Address));
            if (!Memory::contains(vertex, sizeof(XYZ)) || !(v[i] = read(m, vertex)).valid())
                return false;
        }
        const float distance = scenery::detail::triangleDistance(from, to - from, v[0], v[1], v[2]);
        if (!std::isfinite(distance) || (v[1] - v[0]).cross(v[2] - v[0]).squared() < 1e-12f)
            return false;
        if (distance > radius * radius)
            return true;
        const auto material = m.word(p + offsetof(Triangle, flags));
        const auto db = m.word(material & NegativeFlags ? FirstDatabase : SecondDatabase);
        const auto index = material & 0xffff;
        if (!Memory::contains(db, sizeof(DatabasePrefix)) ||
            index >= m.word(db + offsetof(DatabasePrefix, surfaceCount)))
            return false;
        const auto table = m.word(db + offsetof(DatabasePrefix, surfaces));
        if (!Memory::contains(table, sizeof(Surface) * (index + 1)))
            return false;
        // CSurfaceType::GetSoundIndex (surfacetype.cpp) shares the flags
        // word. The last walkable contact must agree with this material.
        const auto attributes = m.word(table + index * sizeof(Surface) + offsetof(Surface, flags));
        if (!(attributes & PassThrough) && (attributes & 0xffff) == sound)
            hit = true;
        return true;
    }

    bool check(unsigned volume, unsigned db) {
        using namespace abi;
        hit = false;
        const auto low = read(m, volume + offsetof(SubVolumePrefix, low));
        const auto high = read(m, volume + offsetof(SubVolumePrefix, high));
        if (!low.valid() || !high.valid() || low.x > high.x || low.y > high.y || low.z > high.z)
            return false;
        if (from.x + radius < low.x || from.y + radius < low.y || from.x - radius > high.x ||
            from.y - radius > high.y || from.z + radius < low.z || to.z - radius > high.z)
            return true;
        if (!Memory::contains(db, sizeof(DatabasePrefix)) || m.word(db + offsetof(DatabasePrefix, tag)) != 14)
            return false;
        return scenery::detail::visitNode(*this, m.word(db + (m.word(db + offsetof(DatabasePrefix, branchCount))
            ? offsetof(DatabasePrefix, branchRoot) : offsetof(DatabasePrefix, leafRoot))), 32);
    }
};
} // namespace detail

class Tracker {
    using Vec = detail::Vec;
    using Soldier = detail::Soldier;
    using Node = detail::Node;
    using Compartment = detail::Compartment;
    struct Area {
        unsigned object = 0, index = 0, db = 0, generation = 0;
    };
    // Hold the pose for roughly 200 ms at both gameplay rates.
    static constexpr unsigned StillFields = 12;
    struct Track {
        unsigned node = 0, serial = 0, ai = 0, still = 0;
        Vec root{};
        bool dead = false, checked = false, marked = false, reject = false;
        Key key;
    };
    Memory m{};
    unsigned world = 0, tick = 0, generation = 0;
    unsigned first = 0, stride = 0, count = 0;
    std::array<Area, 4> areas{};
    std::array<Track, 64> tracks{};
    std::array<Key, 64> frozen{};

    bool refresh() {
        using detail::Loaded;
        using detail::VolumeLink;
        const auto count = m.word(world + offsetof(Loaded, count));
        if (count > areas.size())
            return false;
        const unsigned head = world + offsetof(Loaded, head);
        auto prior = head;
        std::array<Area, 4> next{};
        for (unsigned i = 0; i < count; ++i) {
            const auto link = m.word(prior + offsetof(VolumeLink, next));
            if (link == head || !Memory::contains(link, sizeof(VolumeLink)) ||
                m.word(link + offsetof(VolumeLink, previous)) != prior)
                return false;
            prior = link;
            const auto p = m.word(link + offsetof(VolumeLink, object));
            if (!Memory::contains(p, sizeof(Compartment)))
                return false;
            if (!m.word(p + offsetof(Compartment, drawEnabled)))
                continue;
            const auto db = m.word(p + offsetof(Compartment, database));
            if (!db || m.word(p + offsetof(Compartment, volume.database)) != db)
                return false;
            Area a{p, m.word(p + offsetof(Compartment, index)), db};
            for (const auto &old : areas)
                if (old.object == p && old.index == a.index && old.db == db)
                    a.generation = old.generation;
            if (!a.generation)
                a.generation = ++generation;
            next[i] = a;
        }
        if (m.word(prior + offsetof(VolumeLink, next)) != head ||
            m.word(head + offsetof(VolumeLink, previous)) != prior)
            return false;
        for (const auto &a : areas)
            if (a.object && std::none_of(next.begin(), next.end(), [&](const Area &b) {
                    return a.generation == b.generation;
                }))
                evict(a.object);
        areas = next;
        return true;
    }

    Area support(unsigned node, Vec root) const {
        // A foot sphere may still rest on the edge of a ledge when a ray
        // through the root misses. Bound the sweep to the soldier's radius.
        const auto radius = m.number(node + offsetof(Soldier, world1.radius));
        const auto sound = m.word(node + offsetof(Node, groundSound)) >> 16;
        if (!(radius > 0 && radius <= .4f) || sound == 40) // no ground contact
            return {};
        detail::Support test{m, root + Vec{0, 0, .1f}, root, radius, sound};
        Area found{};
        for (const auto &area : areas) {
            if (!area.object)
                continue;
            if (!test.check(area.object + offsetof(Compartment, volume), area.db))
                return {};
            if (test.hit) {
                if (found.object)
                    return {};
                found = area;
            }
        }
        return found;
    }

    // The factory extent is validated once per update. Mesh owners also
    // include non-soldiers, so reject them without any additional guest reads.
    unsigned slotOf(unsigned node) const {
        if (!world || node < first || node - first >= stride * count)
            return tracks.size();
        const auto slot = (node - first) / stride;
        return tracks[slot].node == node ? slot : tracks.size();
    }

    static unsigned serial(Memory mem, unsigned node) {
        return mem.word(node - scoring::Header + offsetof(scoring::PoolRecord, serial));
    }

    bool identity(const Track &t) const {
        const auto node = t.node, ai = t.ai, record = node - scoring::Header;
        const auto script = m.word(node + offsetof(Soldier, script));
        return Memory::contains(ai, sizeof(layout::ai::Actor)) &&
               m.word(record + offsetof(scoring::PoolRecord, factory)) == scoring::Soldiers &&
               m.word(record + offsetof(scoring::PoolRecord, object)) == node + offsetof(Node, record) &&
               m.word(node + offsetof(Node, record)) == record &&
               m.word(node + offsetof(Soldier, aiObject)) == ai &&
               m.word(ai + layout::ai::SceneNode) == node && Memory::contains(script, 4) &&
               m.word(ai + layout::ai::ScriptObject) == script &&
               (m.word(ai + layout::ai::Team) >> 16) == 0x0204 &&
               !m.word(ai + offsetof(layout::ai::Object, nonAI));
    }

    bool eligible(const Track &t) const {
        const auto hp = m.number(t.ai + offsetof(layout::ai::Actor, health));
        const auto collision = m.word(t.node + offsetof(Node, collision));
        return std::isfinite(hp) && hp <= 0 && (collision == 25 || collision == ~0u) &&
               !m.word(t.node + offsetof(Soldier, hurtling)) &&
               !m.word(t.node + offsetof(Soldier, attached)) &&
               !m.word(t.node + offsetof(Node, attachedToLocation)) &&
               !m.word(t.node + offsetof(Node, mountedGun));
    }

    void sample(Track &t, unsigned node, bool initial, unsigned fields) {
        const auto id = serial(m, node);
        if (!id) {
            if (t.node && !t.marked)
                t = {};
            return;
        }
        const auto ai = m.word(node + offsetof(Soldier, aiObject));
        const bool fresh = t.node != node || t.serial != id;
        if (fresh) {
            t = {};
            t.node = node;
            t.serial = id;
            t.ai = ai;
        }
        if (t.reject) {
            // A script can re-activate the same allocation. A new serial,
            // in contrast, must not retire the old visual copy.
            if (t.marked && identity(t) && m.word(t.ai + detail::Status) != 15) {
                for (auto &k : frozen)
                    if (k.node == node && k.serial == id)
                        k = {};
                t = {};
            }
            return;
        }
        if (t.ai != ai || !identity(t)) {
            t = {};
            return;
        }
        if (m.word(ai + detail::Status) != 15) {
            if (t.dead)
                t = {};
            return;
        }
        const auto root = detail::read(m, node + offsetof(Node, position));
        if (!root.valid() || (fresh && !initial)) {
            t.key = {};
            t.reject = true;
            return;
        }
        if (!t.dead) {
            // Also covers a state load with a visible, already fallen soldier.
            // It must still settle, draw, be marked and unlink in this epoch.
            ++stats.deaths;
            t.dead = true;
            t.root = root;
            return;
        }
        const float distance = (root - t.root).squared();
        if (distance > 4.f) {
            t.reject = true;
            t.key = {};
        } else if (distance > .02f * .02f || !eligible(t)) {
            t.still = 0;
            t.checked = t.marked = false;
            t.key = {};
            t.root = root;
        } else if (t.still < StillFields) {
            t.still = std::min(StillFields, t.still + fields);
            if (t.still == StillFields)
                ++stats.settled;
        }
    }

public:
    struct Counters {
        unsigned deaths = 0, settled = 0, missedArea = 0, captures = 0, marks = 0, handoffs = 0;
    } stats;

    void reset() {
        if (!world)
            return;
        m = {};
        world = 0;
        areas = {};
        tracks = {};
        frozen = {};
    }

    void evict(unsigned area) {
        if (!area || !world)
            return;
        for (auto &a : areas)
            if (a.object == area)
                a = {};
        for (auto &t : tracks)
            if (t.key.area == area)
                t = {};
        for (auto &k : frozen)
            if (k.area == area)
                k = {};
    }
    void insert(unsigned area) { evict(area); }

    void begin(Memory memory, unsigned update, bool native60 = false) {
        const auto w = memory.ram ? memory.word(layout::world::WorldSlot) : 0;
        if (world != w || update < tick || memory.ram != m.ram)
            reset();
        if (!Memory::contains(w, sizeof(detail::Loaded)) || (world && tick == update))
            return;
        const auto slots = memory.word(scoring::Soldiers + offsetof(scoring::Factory, count));
        const auto size = memory.word(scoring::Soldiers + offsetof(scoring::Factory, objectSize));
        const auto base = memory.word(scoring::Soldiers + offsetof(scoring::Factory, pool));
        if (first != base + scoring::Header || stride != scoring::Header + size || count != slots)
            reset();
        const bool initial = !world;
        m = memory;
        world = w;
        tick = update;
        first = base + scoring::Header;
        stride = scoring::Header + size;
        count = slots;
        if (!count || count > tracks.size() || size < sizeof(Soldier) || size > 0x10000 ||
            !Memory::contains(base, count * stride) || !refresh()) {
            reset();
            return;
        }
        for (unsigned i = 0; i < count; ++i)
            sample(tracks[i], first + i * stride, initial, native60 ? 1 : 2);
    }

    Key capture(unsigned node) {
        const auto slot = slotOf(node);
        if (slot >= tracks.size())
            return {};
        auto &t = tracks[slot];
        if (t.still != StillFields || t.reject || t.serial != serial(m, node))
            return {};
        if (!t.checked) {
            t.checked = true;
            const auto area = support(node, t.root);
            if (!area.object) {
                ++stats.missedArea;
                return {};
            }
            t.key = {node, slot, t.serial, area.object, area.generation, t.root.x, t.root.y, t.root.z};
            ++stats.captures;
        }
        return t.key;
    }

    void mark(unsigned node) {
        const auto slot = slotOf(node);
        if (slot >= tracks.size())
            return;
        auto &t = tracks[slot];
        if (t.key && !t.marked && t.serial == serial(m, node) &&
            identity(t) && m.word(t.ai + detail::Status) == 15 && eligible(t)) {
            t.marked = true;
            ++stats.marks;
        }
    }

    void unlink(unsigned node) {
        const auto slot = slotOf(node);
        if (slot >= tracks.size())
            return;
        auto &t = tracks[slot];
        if (!t.key)
            return;
        // A deferred unlink may arrive after the slot has been released.
        // A different serial can never complete the earlier destruction.
        const auto id = serial(m, node);
        if (t.marked && (!id || (id == t.serial && m.word(t.ai + detail::Status) == 15))) {
            for (auto &k : frozen)
                if (!k) {
                    k = t.key;
                    ++stats.handoffs;
                    break;
                }
        }
        t.key = {};
        t.reject = true;
    }

    // A pose that missed admission or failed the final stability
    // check must never consume a retained entry.
    void abandon(const Key &k) {
        if (!k || k.slot >= tracks.size())
            return;
        if (auto &t = tracks[k.slot]; t.key == k) {
            t.key = {};
            t.reject = true;
            return;
        }
        for (auto &entry : frozen)
            if (entry == k)
                entry = {};
    }

    State state(const Key &k) const {
        if (!k || !world || k.slot >= tracks.size())
            return State::Invalid;
        if (tracks[k.slot].key == k)
            return State::Pending;
        for (const auto &entry : frozen)
            if (entry == k)
                return State::Frozen;
        return State::Invalid;
    }
};
} // namespace enhanced::bodies
