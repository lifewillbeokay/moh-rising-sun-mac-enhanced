// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 rev 0. Offset and extent specifications only. Never map these onto
// MEM1. Prefixes end at the existing bounds checks (see docs/PlayerLayout.md).
namespace enhanced::layout::player {
static_assert(sizeof(float) == 4);

constexpr std::uint32_t GameSettings = 0x802f80c8, Keymap = 0x802c2f2c, Scene = 0x803e6d90,
                        PlayerCount = 0x802c1b3c, Multiplayer = 0x802c1b30, Coop = 0x802c1b2c,
                        BulletFactoryPointer = 0x803e7568, AnimFactory = 0x803e6bb0;

constexpr std::uint32_t PauseScreen = 0x802f8040, GameFlow = 0x802f9ce0, Players = 0x803e7554,
                        StopSimulation = 0x802c51f0, LoopState = 0x802c5208, LogicalFrame = 0x802c526c;

struct PausePrefix {
    std::byte beforePaused[16];
    std::int32_t paused;
    std::byte gap[4];
    std::int32_t inMenu;
};
struct FlowPrefix {
    std::byte beforeShell[4];
    std::uint32_t levelIsShell; // game reads the entire word
    std::int32_t levelEnding;
    std::uint8_t startingMP;
    std::byte padding[3];
    std::int32_t reload; // GameFlowView::unknown_10, same-level load request
};
static_assert(PauseScreen + offsetof(PausePrefix, paused) == 0x802f8050);
static_assert(PauseScreen + offsetof(PausePrefix, inMenu) == 0x802f8058);
static_assert(GameFlow + offsetof(FlowPrefix, levelIsShell) == 0x802f9ce4);
static_assert(GameFlow + offsetof(FlowPrefix, levelEnding) == 0x802f9ce8);
static_assert(GameFlow + offsetof(FlowPrefix, startingMP) == 0x802f9cec);
static_assert(GameFlow + offsetof(FlowPrefix, reload) == 0x802f9cf0);

struct SettingsPrefix {
    std::uint32_t profile;
};
struct StatsPrefix {
    std::uint16_t shotsFired, hits;
    std::byte beforeTimer[0x1c - 4];
    std::int32_t levelTimer;
};
struct SavePrefix {
    std::uint8_t mission, level;
    std::uint16_t flags;
    // SSaveData::levelWon follows the six-bit save point ID.
    static constexpr std::uint16_t LevelWon = 0x0200;
    std::byte beforeStats[0xe0 - 4];
    StatsPrefix stats;
};
struct ProfilePrefix {
    std::byte beforeSave[0x31664];
    SavePrefix save;
};
// GR8E69 CInputManager, the first CGcDevice and active profile.
constexpr std::uint32_t InputManager = 0x803077c4;
struct ControllerProfile {
    std::byte nameAndOptions[0x20];
    float sensitivity, turnSpeed;
    std::byte tail[0xc598 - 0x28];
};
struct ControllerSettings {
    std::uint32_t language;
    ControllerProfile players[4];
    std::byte beforeIndex[0x321e0 - 0x31664];
    std::int8_t index[4];
};
struct InputEvent {
    std::uint8_t flags, deadZone;
    std::uint16_t reserved;
    std::int32_t previous, value;
};
struct InputManagerPrefix {
    std::byte beforeEvents[0x60];
    InputEvent events[181];
    std::byte beforeMap[0x23c0 - 0x60 - 181 * sizeof(InputEvent)];
    std::uint32_t keymap;
    std::byte beforeInvert[0x23f4 - 0x23c4];
    std::int32_t invert;
};
static_assert(sizeof(InputEvent) == 12 && offsetof(InputManagerPrefix, events[8]) == 0xc0);
static_assert(offsetof(InputManagerPrefix, keymap) == 0x23c0 && offsetof(InputManagerPrefix, invert) == 0x23f4);
static_assert(sizeof(ControllerProfile) == 0xc598 && offsetof(ControllerSettings, players[0].sensitivity) == 0x24);
static_assert(offsetof(ControllerSettings, index) == 0x321e0);
struct KeyBinding {
    std::uint16_t key, event;
};
static_assert(std::is_standard_layout_v<SettingsPrefix> && sizeof(SettingsPrefix) == 4);
static_assert(offsetof(SettingsPrefix, profile) == 0);
static_assert(std::is_standard_layout_v<StatsPrefix> && sizeof(StatsPrefix) == 0x20);
static_assert(offsetof(StatsPrefix, shotsFired) == 0 && offsetof(StatsPrefix, hits) == 2);
static_assert(offsetof(StatsPrefix, levelTimer) == 0x1c);
static_assert(std::is_standard_layout_v<SavePrefix> && sizeof(SavePrefix) == 0x100);
static_assert(offsetof(SavePrefix, mission) == 0 && offsetof(SavePrefix, level) == 1);
static_assert(offsetof(SavePrefix, stats) == 0xe0);
static_assert(std::is_standard_layout_v<ProfilePrefix> && sizeof(ProfilePrefix) == 0x31764);
static_assert(offsetof(ProfilePrefix, save.mission) == 0x31664);
static_assert(offsetof(ProfilePrefix, save.stats.shotsFired) == 0x31744);
static_assert(offsetof(ProfilePrefix, save.stats.levelTimer) == 0x31760);
static_assert(std::is_standard_layout_v<KeyBinding> && sizeof(KeyBinding) == 4);
static_assert(offsetof(KeyBinding, key) == 0 && offsetof(KeyBinding, event) == 2);

struct ScenePrefix {
    std::byte beforePlayers[8];
    std::uint32_t players[4];
};
struct HudPrefix {
    std::byte beforeHits[0x7b0];
    float hitStatus[4];
    std::byte beforeLetterbox[0x818 - 0x7c0];
    std::int32_t letterboxState;
    std::byte beforePlayer[0x840 - 0x81c];
    std::uint32_t player;
};
struct MatrixRow {
    float x, y, z, w;
};
struct Camera {
    std::byte beforeWorld[0x50];
    MatrixRow localToWorld[4];
    std::byte afterWorld[0x2c0 - 0x90];
};
static_assert(std::is_standard_layout_v<Camera> && sizeof(Camera) == 0x2c0);
static_assert(offsetof(Camera, localToWorld) == 0x50);
struct PlayerPrefix {
    std::byte beforeWorld[0x50];
    MatrixRow localToWorld[4];
    std::byte beforeFacing[0x274 - 0x90];
    float yaw, pitch;
    std::byte beforePathFlags[0xd44 - 0x27c];
    std::uint32_t pathFlags;
    std::byte beforeFlags[4];
    std::uint32_t flags;
    std::byte beforeDeathTimer[0xdc0 - 0xd50];
    float deathTimer;
    std::byte beforeWeapon[0xe70 - 0xdc4];
    std::uint32_t currentWeapon;
    std::byte beforeMount[0xe98 - 0xe74];
    std::uint32_t mountedWeapon;
    std::byte beforeCamera[0x1150 - 0xe9c];
    Camera camera;
    HudPrefix hud;
    std::byte beforeLookAtTime[0x1d20 - 0x1c54];
    float lookAtTime;
    std::int32_t lookAtActive;
    std::byte checkedTail[0x1e00 - 0x1d28];
};
struct WeaponObjectPrefix {
    std::byte beforeWeapon[0x2ec];
    std::uint32_t weapon;
};
struct WeaponPrefix {
    std::byte beforeProperties[0x300];
    std::uint32_t properties;
    std::byte beforeAmmo[8];
    std::int16_t reserveAmmo, loadedAmmo;
};
static_assert(std::is_standard_layout_v<ScenePrefix> && sizeof(ScenePrefix) == 0x18);
static_assert(offsetof(ScenePrefix, players) == 8);
static_assert(std::is_standard_layout_v<HudPrefix> && sizeof(HudPrefix) == 0x844);
static_assert(offsetof(HudPrefix, hitStatus) == 0x7b0 && offsetof(HudPrefix, player) == 0x840);
static_assert(offsetof(HudPrefix, letterboxState) == 0x818);
constexpr std::uint32_t WorldPosition = offsetof(PlayerPrefix, localToWorld[3]);
static_assert(std::is_standard_layout_v<MatrixRow> && sizeof(MatrixRow) == 16 && WorldPosition == 0x80);
static_assert(offsetof(MatrixRow, x) == 0 && offsetof(MatrixRow, y) == 4);
static_assert(offsetof(MatrixRow, z) == 8 && offsetof(MatrixRow, w) == 12);
static_assert(std::is_standard_layout_v<PlayerPrefix> && sizeof(PlayerPrefix) == 0x1e00);
static_assert(offsetof(PlayerPrefix, yaw) == 0x274 && offsetof(PlayerPrefix, pitch) == 0x278);
static_assert(offsetof(PlayerPrefix, pathFlags) == 0xd44 && offsetof(PlayerPrefix, flags) == 0xd4c);
static_assert(offsetof(PlayerPrefix, deathTimer) == 0xdc0);
static_assert(offsetof(PlayerPrefix, currentWeapon) == 0xe70);
static_assert(offsetof(PlayerPrefix, camera) == 0x1150 && offsetof(PlayerPrefix, hud) == 0x1410);
constexpr unsigned CameraForward = offsetof(PlayerPrefix, camera.localToWorld[1]);
constexpr unsigned CameraEye = offsetof(PlayerPrefix, camera.localToWorld[3]);
static_assert(CameraForward == 0x11b0 && CameraEye == 0x11d0);
static_assert(offsetof(PlayerPrefix, hud.letterboxState) == 0x1c28);
static_assert(offsetof(PlayerPrefix, lookAtTime) == 0x1d20);
static_assert(offsetof(PlayerPrefix, lookAtActive) == 0x1d24);
static_assert(std::is_standard_layout_v<WeaponObjectPrefix> && sizeof(WeaponObjectPrefix) == 0x2f0);
static_assert(offsetof(WeaponObjectPrefix, weapon) == 0x2ec);
static_assert(std::is_standard_layout_v<WeaponPrefix> && sizeof(WeaponPrefix) == 0x310);
// CWeapon::Update clears bit 30 each update. FireBullet sets it on success.
struct FiringWeaponPrefix {
    WeaponPrefix weapon;
    std::byte beforeStatus[0x350 - sizeof(WeaponPrefix)];
    std::uint32_t status;
};
static_assert(offsetof(PlayerPrefix, mountedWeapon) == 0xe98);
static_assert(offsetof(FiringWeaponPrefix, status) == 0x350 && sizeof(FiringWeaponPrefix) == 0x354);
struct HeldWeaponPrefix {
    WeaponPrefix weapon;
    std::byte beforeHolder[0x370 - sizeof(WeaponPrefix)];
    std::uint32_t holder;
};
struct WeaponPropertiesPrefix {
    std::byte beforeBullet[12];
    std::int16_t bulletIndex, projectile;
    std::byte beforeSound[0x60 - 0x10];
    std::int16_t soundType, other;
    float noise;
};
static_assert(sizeof(HeldWeaponPrefix) == 0x374 && offsetof(HeldWeaponPrefix, holder) == 0x370);
static_assert(offsetof(HeldWeaponPrefix, weapon.properties) == 0x300);
static_assert(sizeof(WeaponPropertiesPrefix) == 0x68 && offsetof(WeaponPropertiesPrefix, noise) == 0x64);
static_assert(offsetof(WeaponPropertiesPrefix, bulletIndex) == 12 && offsetof(WeaponPropertiesPrefix, projectile) == 14);
static_assert(offsetof(WeaponPropertiesPrefix, soundType) == 0x60);
static_assert(offsetof(WeaponPrefix, reserveAmmo) == 0x30c);
static_assert(offsetof(WeaponPrefix, loadedAmmo) == 0x30e);

// A pool record immediately precedes each object. The projectile's object
// pointer refers to its IGameObject subobject at the record back pointer.
struct PoolRecord {
    std::uint32_t factory, object, serial;
    std::byte tail[4];
};
struct Factory {
    std::int32_t count;
    std::byte beforeSize[8];
    std::int32_t objectSize;
    std::uint32_t pool;
    std::byte tail[0x20 - 0x14];
};
struct BulletFactoryPrefix {
    std::byte beforeProjectiles[0x20];
    Factory projectiles;
    std::byte ordinaryHelperTail[0x20];
    Factory mountedProjectiles; // CBulletFactory::CreateBullet, collision ID 3
};
struct AnimFactoryPrefix {
    std::byte beforeSoldiers[0x10];
    Factory soldiers;
};
struct Projectile {
    std::byte beforeRecord[0x38];
    std::uint32_t record;
    std::byte gap3c[4];
    std::int32_t collisionId, kind;
    std::byte gap48[8];
    MatrixRow position, previous, right, front, up, translation;
    std::byte beforeType[0xc4 - 0xb0];
    std::int32_t type;
    std::byte beforeOwner[0xe0 - 0xc8];
    std::uint32_t owner;
    std::byte beforeFiber[0x170 - 0xe4];
    MatrixRow fiberStart, fiberEnd;
    std::byte beforeTrail[0x1b0 - 0x190];
    std::uint32_t trail;
    // Enhanced uses the last twelve bytes of this pool allocation.
    std::uint32_t shot, targets[2];
};
struct HitPrefix {
    std::uint32_t sourceScript;
    float damage;
    std::byte beforeCount[0x14 - 8];
    std::int32_t hitCount;
};
// Checked span relative to r1 at the ordinary CreateBullet helper return.
// Includes the caller's linkage area beyond the eight-byte frame.
struct CreateBulletStack {
    std::byte beforeReturn[12];
    std::uint32_t savedLR;
};
static_assert(std::is_standard_layout_v<CreateBulletStack> && sizeof(CreateBulletStack) == 16);
static_assert(offsetof(CreateBulletStack, savedLR) == 12);
static_assert(std::is_standard_layout_v<PoolRecord> && sizeof(PoolRecord) == 0x10);
static_assert(offsetof(PoolRecord, factory) == 0 && offsetof(PoolRecord, object) == 4);
static_assert(offsetof(PoolRecord, serial) == 8);
static_assert(std::is_standard_layout_v<Factory> && sizeof(Factory) == 0x20);
static_assert(offsetof(Factory, count) == 0 && offsetof(Factory, objectSize) == 0xc);
static_assert(offsetof(Factory, pool) == 0x10);
static_assert(std::is_standard_layout_v<BulletFactoryPrefix> && sizeof(BulletFactoryPrefix) == 0x80);
static_assert(offsetof(BulletFactoryPrefix, projectiles) == 0x20);
static_assert(offsetof(BulletFactoryPrefix, mountedProjectiles) == 0x60);
static_assert(std::is_standard_layout_v<AnimFactoryPrefix> && sizeof(AnimFactoryPrefix) == 0x30);
static_assert(offsetof(AnimFactoryPrefix, soldiers) == 0x10);
static_assert(std::is_standard_layout_v<Projectile> && sizeof(Projectile) == 448);
static_assert(offsetof(Projectile, record) == 0x38 && offsetof(Projectile, kind) == 0x44);
static_assert(offsetof(Projectile, collisionId) == 0x40 && offsetof(Projectile, position) == 0x50);
static_assert(offsetof(Projectile, previous) == 0x60 && offsetof(Projectile, front) == 0x80);
static_assert(offsetof(Projectile, translation) == 0xa0 && offsetof(Projectile, fiberStart) == 0x170);
static_assert(offsetof(Projectile, fiberEnd) == 0x180);
static_assert(offsetof(Projectile, type) == 0xc4 && offsetof(Projectile, owner) == 0xe0);
static_assert(offsetof(Projectile, trail) == 0x1b0 && offsetof(Projectile, shot) == 0x1b4);
static_assert(offsetof(Projectile, targets) == 0x1b8);
static_assert(sizeof(PoolRecord) + sizeof(Projectile) == 464);
static_assert(std::is_standard_layout_v<HitPrefix> && sizeof(HitPrefix) == 0x18);
static_assert(offsetof(HitPrefix, sourceScript) == 0 && offsetof(HitPrefix, damage) == 4);
static_assert(offsetof(HitPrefix, hitCount) == 0x14);
} // namespace enhanced::layout::player
