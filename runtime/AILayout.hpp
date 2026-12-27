// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. Offset descriptions only. Use play::Memory for big-endian
// loads and stores. Sizes can be prefixes, never inferred allocation sizes.
// See docs/AILayout.md for sources, observed ranges and unresolved fields.
namespace enhanced::layout::ai {
using Address = std::uint32_t;
constexpr Address FirstActor = 0x802c344c;
static_assert(sizeof(float) == 4);

struct XYZ {
    float x, y, z;
};
struct Physics {
    std::byte gap[0x10];
    XYZ position;
};
struct Locomotion {
    std::byte gap00[0x10];
    XYZ objective;
    std::byte gap1c[0x30 - 0x1c];
    std::int32_t movePointType;
    float arrivalDistance;
    Address scriptPosition;
    std::int32_t walkType;
    float updateTime;
};
struct AreaWalk {
    std::byte gap00[8];
    Address startNode;
    std::byte gap0c[8];
    Address currentNode;
    std::byte gap18[4];
    Address physics, locomotion, scriptObject;
    std::int32_t onNetwork;
    std::byte gap2c[0x70 - 0x2c];
    XYZ destination;
    std::byte gap7c[4];
    Address goalNode;
    std::byte gap84[0x94 - 0x84];
    float commitTime;
    std::int32_t pathFinished;
    float bestDistanceSquared;
    std::int32_t stalledChecks, followLink;
    Address linkStart, linkEnd, lastArea;
    std::int32_t walkPhase, destinationInfo;
};
static_assert(std::is_standard_layout_v<XYZ> && sizeof(XYZ) == 12);
static_assert(offsetof(XYZ, x) == 0 && offsetof(XYZ, y) == 4 && offsetof(XYZ, z) == 8);
static_assert(std::is_standard_layout_v<Physics> && sizeof(Physics) == 0x1c);
static_assert(std::is_standard_layout_v<Locomotion> && sizeof(Locomotion) == 0x44);
static_assert(offsetof(Locomotion, objective) == 0x10 && offsetof(Locomotion, arrivalDistance) == 0x34);
static_assert(std::is_standard_layout_v<AreaWalk> && sizeof(AreaWalk) == 0xbc);
static_assert(offsetof(AreaWalk, startNode) == 8 && offsetof(AreaWalk, currentNode) == 0x14);
static_assert(offsetof(AreaWalk, physics) == 0x1c && offsetof(AreaWalk, locomotion) == 0x20);
static_assert(offsetof(AreaWalk, onNetwork) == 0x28 && offsetof(AreaWalk, destination) == 0x70);
static_assert(offsetof(AreaWalk, goalNode) == 0x80 && offsetof(AreaWalk, commitTime) == 0x94);
static_assert(offsetof(AreaWalk, pathFinished) == 0x98 && offsetof(AreaWalk, bestDistanceSquared) == 0x9c);
static_assert(offsetof(AreaWalk, stalledChecks) == 0xa0 && offsetof(AreaWalk, followLink) == 0xa4);
static_assert(offsetof(AreaWalk, linkStart) == 0xa8 && offsetof(AreaWalk, linkEnd) == 0xac);
static_assert(offsetof(AreaWalk, walkPhase) == 0xb4);

// The common AI base ends before the health field. A scene node and a
// script object live at different guest addresses from this object.
struct Object {
    Address nextGlobal, filter, sceneNode, scriptObject;
    std::int32_t state;
    std::byte gap14[0x20 - 0x14];
    Physics physics;
    std::byte gap3c[0xb0 - 0x3c];
    std::int32_t nonAI;
    Address targetAI, targetScript;
    std::byte gapbc[4];
    XYZ lastSeenPosition;
    std::byte gapcc[8];
    std::int32_t lastSeenSet, visible;
    std::byte gapdc[4];
    XYZ targetMotion;
    std::byte gapec[0x110 - 0xec];
    XYZ modifiedPosition;
    std::byte gap11c[0x1b0 - 0x11c];
    Locomotion move;
    std::byte gap1f4[0x230 - 0x1f4];
    AreaWalk path;
    std::byte gap2ec[0x344 - 0x2ec];
    std::int32_t zoneMode;
    std::byte gap348[0x360 - 0x348];
    Address zoneNode;
    float zoneRadius;
    std::byte gap368[0x378 - 0x368];
    Address currentBehavior, nextBehavior;
    std::byte gap380[0x594 - 0x380];
    std::int32_t cookie;
    std::uint8_t team, kind;
    std::int16_t id;
    std::byte gap59c[0x5e8 - 0x59c];
    std::uint32_t statusFlags;
    std::byte gap5ec[0x698 - 0x5ec];
    float fieldOfViewListRange;
    std::byte gap69c[0x730 - 0x69c];
};
struct Actor {
    Object base;
    float health;
};
// Short checks used by list walkers and the scoring hook. Read the aligned
// team/kind/id word once and extract bytes in guest order.
constexpr Address IdentityEnd = offsetof(Object, id) + sizeof(Object::id);
constexpr Address Position = offsetof(Object, physics.position);
constexpr Address Team = offsetof(Object, team);
constexpr Address CurrentBehavior = offsetof(Object, currentBehavior);
constexpr Address NextBehavior = offsetof(Object, nextBehavior);
constexpr Address NextGlobal = offsetof(Object, nextGlobal);
constexpr Address State = offsetof(Object, state);
constexpr Address Cookie = offsetof(Object, cookie);
constexpr Address WalkType = offsetof(Object, move.walkType);
constexpr Address OnNetwork = offsetof(Object, path.onNetwork);
constexpr Address SceneNode = offsetof(Object, sceneNode);
constexpr Address ScriptObject = offsetof(Object, scriptObject);
constexpr Address SceneNodeEnd = SceneNode + sizeof(Address);
constexpr Address ScriptObjectEnd = ScriptObject + sizeof(Address);
static_assert(SceneNodeEnd == 12 && ScriptObjectEnd == 16);
static_assert(std::is_standard_layout_v<Object> && sizeof(Object) == 0x730);
static_assert(offsetof(Object, nextGlobal) == 0 && SceneNode == 8 && ScriptObject == 12);
static_assert(State == 0x10 && Position == 0x30 && offsetof(Physics, position) == 0x10);
static_assert(offsetof(Object, nonAI) == 0xb0 && offsetof(Object, targetAI) == 0xb4);
static_assert(offsetof(Object, targetScript) == 0xb8 && offsetof(Object, lastSeenPosition) == 0xc0);
static_assert(offsetof(Object, lastSeenSet) == 0xd4 && offsetof(Object, visible) == 0xd8);
static_assert(offsetof(Object, targetMotion) == 0xe0 && offsetof(Object, modifiedPosition) == 0x110);
static_assert(offsetof(Object, move) == 0x1b0 && WalkType == 0x1ec);
static_assert(offsetof(Object, move.movePointType) == 0x1e0 && offsetof(Object, move.scriptPosition) == 0x1e8);
static_assert(offsetof(Object, path) == 0x230 && OnNetwork == 0x258);
static_assert(offsetof(Object, path.currentNode) == 0x244);
static_assert(offsetof(Object, zoneMode) == 0x344 && offsetof(Object, zoneNode) == 0x360);
static_assert(offsetof(Object, zoneRadius) == 0x364 && CurrentBehavior == 0x378 && NextBehavior == 0x37c);
static_assert(Cookie == 0x594 && Team == 0x598 && offsetof(Object, kind) == 0x599);
static_assert(IdentityEnd == 0x59c && offsetof(Object, statusFlags) == 0x5e8);
static_assert(offsetof(Object, fieldOfViewListRange) == 0x698);
static_assert(std::is_standard_layout_v<Actor> && sizeof(Actor) == 0x734 && offsetof(Actor, health) == 0x730);

struct Behavior {
    Address owner;
    std::int32_t frames, enabled;
    Address table;
};
struct BuddyFollow {
    Behavior base;
    float score, stopDistance, moveThreshold, breakOffAttackDistance, stopAttackDistance;
    std::int32_t stopped, cantReachTarget;
    std::byte gap2c[0x38 - 0x2c];
    std::int32_t teleportArea, teleportAreaCount, movingAway;
    float movingAwayExpireTime;
};
struct Scripted {
    Behavior base;
    Address script, pendingScript;
    std::int32_t active;
};
struct Cover {
    Behavior base;
    std::byte gap10[8];
    Address coverScript;
    std::byte gap1c[0x50 - 0x1c];
    std::int32_t forced;
};
static_assert(std::is_standard_layout_v<Behavior> && sizeof(Behavior) == 0x10);
constexpr Address Owner = offsetof(Behavior, owner);
constexpr Address Enabled = offsetof(Behavior, enabled);
constexpr Address Table = offsetof(Behavior, table);
constexpr Address MovingAway = offsetof(BuddyFollow, movingAway);
constexpr Address MoveExpiry = offsetof(BuddyFollow, movingAwayExpireTime);
constexpr Address CantReach = offsetof(BuddyFollow, cantReachTarget);
static_assert(Owner == 0 && Enabled == 8 && Table == 12);
static_assert(std::is_standard_layout_v<BuddyFollow> && sizeof(BuddyFollow) == 0x48);
static_assert(offsetof(BuddyFollow, stopDistance) == 0x14 && offsetof(BuddyFollow, moveThreshold) == 0x18);
static_assert(offsetof(BuddyFollow, breakOffAttackDistance) == 0x1c && offsetof(BuddyFollow, stopped) == 0x24);
static_assert(offsetof(BuddyFollow, cantReachTarget) == 0x28 && offsetof(BuddyFollow, teleportArea) == 0x38);
static_assert(offsetof(BuddyFollow, teleportAreaCount) == 0x3c && offsetof(BuddyFollow, movingAway) == 0x40);
static_assert(offsetof(BuddyFollow, movingAwayExpireTime) == 0x44);
static_assert(std::is_standard_layout_v<Scripted> && sizeof(Scripted) == 0x1c);
static_assert(offsetof(Scripted, pendingScript) == 0x14 && offsetof(Scripted, active) == 0x18);
static_assert(std::is_standard_layout_v<Cover> && sizeof(Cover) == 0x54);
static_assert(offsetof(Cover, coverScript) == 0x18 && offsetof(Cover, forced) == 0x50);

struct Threat {
    XYZ position;
    std::byte gap0c[4];
    std::int32_t type;
    Address source;
    std::uint32_t directed;
    std::byte tail[4];
};
struct ThreatSlot {
    std::int32_t used;
    std::byte gap04[0x10 - 4];
    Threat threat;
    std::int32_t rank, reacted;
    float initialTime, score;
};
struct ThreatEvaluation {
    std::byte gap00[4];
    Address owner, physics, script;
    ThreatSlot slots[15];
    std::int32_t count;
    Address mostImportant;
};
struct SoldierAI {
    Actor actor;
    std::byte gap734[0x7b0 - 0x734];
    ThreatEvaluation threats;
    std::byte gapb88[0xc10 - 0xb88];
    Behavior rifle;
    std::byte gapc20[0xc68 - 0xc20];
    BuddyFollow follow;
    Scripted scripted;
    std::byte gapccc[0xd10 - 0xccc];
    Cover cover;
};
static_assert(std::is_standard_layout_v<Threat> && sizeof(Threat) == 0x20);
static_assert(offsetof(Threat, source) == 0x14 && offsetof(Threat, tail) == 0x1c);
static_assert(std::is_standard_layout_v<ThreatSlot> && sizeof(ThreatSlot) == 0x40);
static_assert(offsetof(ThreatSlot, threat.position) == 0x10 && offsetof(ThreatSlot, threat.source) == 0x24);
static_assert(offsetof(ThreatSlot, threat.type) == 0x20 && offsetof(ThreatSlot, threat.directed) == 0x28);
static_assert(offsetof(ThreatSlot, reacted) == 0x34 && offsetof(ThreatSlot, score) == 0x3c);
static_assert(std::is_standard_layout_v<ThreatEvaluation> && sizeof(ThreatEvaluation) == 0x3d8);
static_assert(std::is_standard_layout_v<SoldierAI> && sizeof(SoldierAI) == 0xd64);
constexpr Address ThreatPhysicsEnd = offsetof(SoldierAI, threats.physics) + sizeof(Address);
static_assert(offsetof(SoldierAI, threats) == 0x7b0 && ThreatPhysicsEnd == 0x7bc);
static_assert(offsetof(SoldierAI, threats.slots) == 0x7c0);
static_assert(offsetof(SoldierAI, threats.mostImportant) == 0xb84);
static_assert(offsetof(SoldierAI, rifle) == 0xc10 && offsetof(SoldierAI, follow) == 0xc68);
static_assert(offsetof(SoldierAI, scripted) == 0xcb0 && offsetof(SoldierAI, cover) == 0xd10);

// The two world spheres are separated by a local sphere.
struct Sphere {
    std::byte gap00[0xc];
    float radius;
    XYZ center;
    std::byte gap1c[4];
};
struct SoldierObject {
    std::byte gap00[0x4c];
    float scale;
    std::byte gap50[0x120 - 0x50];
    Address script;
    std::byte gap124[0x130 - 0x124];
    XYZ moveTarget;
    std::byte gap13c[0x158 - 0x13c];
    float yaw;
    std::int32_t animCallback, pendingCallback;
    std::byte gap164[0x188 - 0x164];
    std::int32_t locomotionType;
    Address stateName;
    std::byte gap190[0x220 - 0x190];
    std::int32_t onGround;
    std::byte gap224[4];
    std::int32_t hurtling;
    std::byte gap22c[0x238 - 0x22c];
    std::int32_t attached;
    std::byte gap23c[0x290 - 0x23c];
    std::int32_t moveTargetPending;
    std::int32_t gravity, groundCheck;
    std::byte gap29c[4];
    std::int32_t hurtlingBlocked;
    std::byte gap2a4[0x2dc - 0x2a4];
    std::int32_t stateDone;
    std::byte gap2e0[0xff0 - 0x2e0];
    Sphere world1;
    std::byte gap1010[0x20];
    Sphere world2;
    std::byte gap1050[0x157c - 0x1050];
    std::int32_t turnAnglePending;
    std::byte gap1580[0x15a8 - 0x1580];
    Address aiObject;
};
constexpr Address ScaleEnd = offsetof(SoldierObject, scale) + sizeof(float);
constexpr Address RadiusEnd = offsetof(SoldierObject, world1.radius) + sizeof(float);
constexpr Address SphereEnd = offsetof(SoldierObject, world2) + sizeof(Sphere);
static_assert(std::is_standard_layout_v<Sphere> && sizeof(Sphere) == 0x20);
static_assert(offsetof(Sphere, radius) == 0xc && offsetof(Sphere, center) == 0x10);
static_assert(ScaleEnd == 0x50 && RadiusEnd == 0x1000 && SphereEnd == 0x1050);

struct TankAI {
    Actor actor;
    std::byte gap734[0x7a0 - 0x734];
    Address tankNode;
};
struct TankObject {
    std::byte gap00[0xe0];
    Address path;
    std::byte gape4[0x100 - 0xe4];
    float pathSpeed;
    std::byte gap104[0x12c - 0x104];
    std::uint32_t pathState;
    std::byte gap130[0x220 - 0x130];
    XYZ pathDest;
    std::byte gap22c[0xb4c - 0x22c];
    Address aiObject;
    std::byte gapb50[0xbe0 - 0xb50];
    XYZ altAimTarget;
};
static_assert(std::is_standard_layout_v<SoldierObject> && sizeof(SoldierObject) == 0x15ac);
static_assert(offsetof(SoldierObject, script) == 0x120 && offsetof(SoldierObject, moveTarget) == 0x130);
static_assert(offsetof(SoldierObject, yaw) == 0x158 && offsetof(SoldierObject, animCallback) == 0x15c);
static_assert(offsetof(SoldierObject, pendingCallback) == 0x160 && offsetof(SoldierObject, stateName) == 0x18c);
static_assert(offsetof(SoldierObject, locomotionType) == 0x188 && offsetof(SoldierObject, stateDone) == 0x2dc);
static_assert(offsetof(SoldierObject, onGround) == 0x220 && offsetof(SoldierObject, gravity) == 0x294);
static_assert(offsetof(SoldierObject, groundCheck) == 0x298 && offsetof(SoldierObject, hurtlingBlocked) == 0x2a0);
static_assert(offsetof(SoldierObject, hurtling) == 0x228 && offsetof(SoldierObject, attached) == 0x238);
static_assert(offsetof(SoldierObject, moveTargetPending) == 0x290 && offsetof(SoldierObject, turnAnglePending) == 0x157c);
static_assert(offsetof(SoldierObject, scale) == 0x4c && offsetof(SoldierObject, world1.radius) == 0xffc);
static_assert(offsetof(SoldierObject, world2.center) == 0x1040 && offsetof(SoldierObject, aiObject) == 0x15a8);
static_assert(std::is_standard_layout_v<TankAI> && sizeof(TankAI) == 0x7a4);
static_assert(offsetof(TankAI, tankNode) == 0x7a0);
static_assert(std::is_standard_layout_v<TankObject> && sizeof(TankObject) == 0xbec);
static_assert(offsetof(TankObject, path) == 0xe0 && offsetof(TankObject, pathSpeed) == 0x100);
static_assert(offsetof(TankObject, pathState) == 0x12c && offsetof(TankObject, pathDest) == 0x220);
static_assert(offsetof(TankObject, aiObject) == 0xb4c && offsetof(TankObject, altAimTarget) == 0xbe0);

// Area mesh records have independent strides. Links can be halfword-aligned.
struct AreaNode {
    Address searchNode;
    std::uint8_t borderCount, linkCount, inArea, network;
    Address indices, links;
};
struct Link {
    std::uint16_t nodeAndType;
    std::uint8_t vertices[2];
};
struct Tree {
    Address branches;
    std::int32_t count;
    std::uint8_t network;
    std::byte gap09[3];
};
struct Branch {
    XYZ normal;
    float distance;
    std::int32_t front, back;
};
static_assert(std::is_standard_layout_v<AreaNode> && sizeof(AreaNode) == 16);
constexpr Address AreaFlags = offsetof(AreaNode, borderCount);
static_assert(AreaFlags == 4 && offsetof(AreaNode, network) == 7);
static_assert(offsetof(AreaNode, linkCount) == 5 && offsetof(AreaNode, inArea) == 6);
static_assert(offsetof(AreaNode, indices) == 8 && offsetof(AreaNode, links) == 12);
static_assert(std::is_standard_layout_v<Link> && sizeof(Link) == 4);
static_assert(std::is_standard_layout_v<Tree> && sizeof(Tree) == 12);
static_assert(offsetof(Tree, branches) == 0 && offsetof(Tree, count) == 4 && offsetof(Tree, network) == 8);
static_assert(std::is_standard_layout_v<Branch> && sizeof(Branch) == 24);
static_assert(offsetof(Branch, distance) == 12 && offsetof(Branch, front) == 16 && offsetof(Branch, back) == 20);

struct Collision {
    Address first, second;
    float time;
    float depth;
};
// The escort hook follows the first contact. Depth-only readers keep their shorter guard.
struct CollisionContacts {
    Collision base;
    std::byte gap10[12];
    Address contacts;
};
struct Contact {
    std::byte normal[16];
    XYZ position;
    std::byte gap1c[16];
    Address next;
};
static_assert(std::is_standard_layout_v<CollisionContacts> && sizeof(CollisionContacts) == 32);
static_assert(offsetof(Collision, first) == 0 && offsetof(Collision, second) == 4);
static_assert(offsetof(Contact, position) == 16);
static_assert(offsetof(CollisionContacts, contacts) == 28);
static_assert(std::is_standard_layout_v<Contact> && sizeof(Contact) == 48);
static_assert(offsetof(Contact, next) == 44);
struct CollisionChecker {
    Address table;
    std::byte gap04[0x68 - 4];
    float distance, nearest;
};
static_assert(std::is_standard_layout_v<Collision> && sizeof(Collision) == 16);
static_assert(offsetof(Collision, depth) == 12);
static_assert(std::is_standard_layout_v<CollisionChecker> && sizeof(CollisionChecker) == 0x70);
static_assert(offsetof(CollisionChecker, distance) == 0x68 && offsetof(CollisionChecker, nearest) == 0x6c);
} // namespace enhanced::layout::ai
