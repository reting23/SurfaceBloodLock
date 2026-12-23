// Surface, Wetness & Blood Lock - Kerosene addon for GTA VI (Xbox Series build 1.0.2.1, ViceHook).
//
// Keeps the player ped soaked and bloody, and keeps the sweat and dirt you applied, by calling ViceHook
// natives from the Kerosene addon tick. Apply Sweat and Apply Dirt put sweat and dirt on the ped on
// demand. Lock Wetness also makes the ped drip water for a set time (Drip Time slider, Water Dripping
// toggle) with the game's ped_water_drips particle effect from the always-loaded core asset.
// All settings are saved in SurfaceBloodLock.ini next to the .asi.
//
// Build: see CMakeLists.txt (MSVC x64, links ViceHook.lib, outputs SurfaceBloodLock.asi).

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "kerosene_addon.h"
#include "natives.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

// ---- Addon identity ---------------------------------------------------------------------------------------------------

// Addon id, shared by the addon manifest (which needs a string literal to fill its char array) and
// kerosene_addon_info.
#define SBL_ADDON_ID "surfacebloodlock"
constexpr const char* kIniFile = "SurfaceBloodLock.ini";
constexpr const char* kIniSection = "SurfaceBloodLock";
constexpr int32_t kAddonAbiMinor = 1;  // needs addon API 1.1 (add_header, subscribe)

// ---- Settings ---------------------------------------------------------------------------------------------------------

constexpr float kMinWetnessHeight = 0.0f;
constexpr float kMaxWetnessHeight = 2.0f;
constexpr float kDefaultWetnessHeight = 1.0f;

// Drip Time slider: 0 = no dripping, the middle = a short drip like the game after a pool, the top of
// the slider (kMaxDripTime) = the ped drips forever while Lock Wetness is on.
constexpr float kMinDripTime = 0.0f;
constexpr float kMaxDripTime = 30.0f;
constexpr float kDefaultDripTime = 15.0f;

struct Settings {
    bool lockWetness = false;
    float wetnessHeight = kDefaultWetnessHeight;
    bool dripEnabled = true;
    float dripTime = kDefaultDripTime;
    bool lockSweatDirt = false;
    bool wetSandClumping = false;
    bool lockBlood = false;
};

// ---- Native ids -------------------------------------------------------------------------------------------------------

// Names verified or corroborated for build 1.0.2.1 live behind natives.h wrappers (PED::, ENTITY::, MISC::).
// These natives have no wrapper in natives.h, so they are called by id and only when nativeExists()
// confirms the build binds them.
constexpr uint64_t kNativeSetPedWetnessAmount = 0x8F175D3406300A44ull;      // PED::_SET_PED_WETNESS_AMOUNT (Ped, float)
constexpr uint64_t kNativeSetPedDamageCleanliness = 0xFE57F85A8AD78DFEull;  // PED::_SET_PED_DAMAGE_CLEANLINESS (Ped, int)
constexpr uint64_t kNativeGetGroundZAndMaterial = 0x004F7197441A49C1ull;    // MISC::_GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD
constexpr uint64_t kNativeSetOutfitDirtLevel = 0x93CA7214A2F6FBF2ull;       // PED::_SET_OUTFIT_DIRT_LEVEL (Ped, float 0..1)
constexpr uint64_t kNativeClearPedSweat = 0xEBD9415696ACCF5Cull;            // PED::_CLEAR_PED_SWEAT (Ped)

// Ground-dirt (persistent character) natives, called the same way the game's own scripts call them:
// ped -> perschar handle (16-byte Entity) -> perschar info hash (32-bit Hash). Rinse All Clean uses
// them to reset the character's ground dirt.
constexpr uint64_t kNativeGetPerscharFromPed = 0xC2AFEF69CD5E1C47ull;   // PERSCHAR::_GET_PERSCHAR_INDEX_FROM_PED_INDEX (Ped) -> Entity handle
constexpr uint64_t kNativeIsPerscharValid = 0x6ECCAA0C7FF20C03ull;      // PERSCHAR::_IS_PERSISTENT_CHARACTER_VALID (Entity handle) -> BOOL
constexpr uint64_t kNativeGetPerscharInfoHash = 0xE14D40F7F7B2B95Dull; // PERSCHAR::_GET_PERSCHAR_INFO_HASH (Entity handle) -> Hash
constexpr uint64_t kNativeResetPerscharDirt = 0xB97DFBC724BFCF47ull;    // PERSCHAR::_RESET_PERSCHAR_DIRT (Hash)

// Water dripping particle effect: `core` is the particle asset the game always keeps loaded, and
// `ped_water_drips` is the looped ped water-drip effect in it (the game plays it on wet peds). The
// particle-start native has no name in natives.h, so it is called through its generated wrapper
// _UNNAMED::_0x5841BD5608DDAE5F (START_PARTICLE_FX_LOOPED_ON_ENTITY).
constexpr uint32_t kPtfxAssetCore = 0xC27BFEA1u;      // joaat("core")
constexpr uint32_t kPtfxPedWaterDrips = 0xB5E4E859u;  // core: ped_water_drips

// Ped damage packs (PED::APPLY_PED_DAMAGE_PACK(ped, pack hash, damage, mult)). The pack hashes are the
// 32-bit constants the game's own 1.0.2.1 scripts pass to the native:
//   - 0x4FD8E7BF: the clean pack; the game applies it after clearing blood, dirt and wetness.
//   - 0xBD2F3424: the dirt/mud pack; the Thrillbilly Mud Club (dirt track races) script applies it to the player.
//   - 0xFA2CAD42, 0xECDB5427, 0x8974AC5B, 0x34299488: the injury packs; the Billionaire Pickup script
//     applies them to a ped by injury type (fresh wounds and blood).
// damage 0.0f and mult 1.0f apply the pack's look without taking health off the ped.
constexpr Hash kDamagePackClean = 0x4FD8E7BFu;
constexpr Hash kDamagePackDirt = 0xBD2F3424u;
constexpr Hash kDamagePacksBlood[] = {0xFA2CAD42u, 0xECDB5427u, 0x8974AC5Bu, 0x34299488u};

// ---- Runtime state ----------------------------------------------------------------------------------------------------

const KeroseneApiV1* g_api = nullptr;
Settings g_settings;
std::string g_iniPath;

KeroItem g_itemLockWetness = 0;
KeroItem g_itemDripEnabled = 0;
KeroItem g_itemDripTime = 0;
KeroItem g_itemLockSweatDirt = 0;
KeroItem g_itemWetSandClumping = 0;
KeroItem g_itemLockBlood = 0;

bool g_hasWetnessAmount = false;
bool g_hasCleanliness = false;
bool g_hasGroundMaterial = false;
bool g_hasOutfitDirt = false;
bool g_hasClearSweat = false;
bool g_hasPerscharLookup = false;
bool g_hasPerscharValid = false;
bool g_hasResetPerscharDirt = false;

// What Apply Sweat and Apply Dirt put on the ped. Lock Sweat / Dirt only keeps these on; it does not
// apply anything by itself. Rinse All Clean and Turn Everything Off clear them.
bool g_dirtApplied = false;
bool g_sweatApplied = false;

// Water dripping state (Lock Wetness on, Water Dripping on, Drip Time above 0).
bool g_dripping = false;
bool g_dripStartWarned = false;
int g_dripHandle = 0;
double g_dripElapsed = 0.0;

// Ground sampling state for Wet-to-Sand Clumping.
double g_sandTimer = 0.0;
bool g_onSand = false;
uint32_t g_lastMaterial = 0;

void logLine(int32_t level, const char* text) {
    if (!g_api) return;
    g_api->log(g_api->context, level, text);
}

// ---- Helpers ----------------------------------------------------------------------------------------------------------

uint32_t joaat(const char* text) {
    uint32_t h = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
        h += *p;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

// Resolves "<folder of this .asi>\SurfaceBloodLock.ini" from the module that holds this function.
std::string resolveIniPath() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(&resolveIniPath), &module) ||
        !module) {
        return std::string();
    }
    char path[4096] = {};
    const DWORD length = GetModuleFileNameA(module, path, static_cast<DWORD>(sizeof path));
    if (length == 0 || length >= sizeof path) return std::string();
    std::string full(path, length);
    const size_t slash = full.find_last_of("\\/");
    if (slash == std::string::npos) return std::string();
    full.resize(slash + 1);
    full += kIniFile;
    return full;
}

float clampHeight(float value) {
    if (!(value == value)) return kDefaultWetnessHeight;  // NaN
    if (value < kMinWetnessHeight) return kMinWetnessHeight;
    if (value > kMaxWetnessHeight) return kMaxWetnessHeight;
    return value;
}

float clampDripTime(float value) {
    if (!(value == value)) return kDefaultDripTime;  // NaN
    if (value < kMinDripTime) return kMinDripTime;
    if (value > kMaxDripTime) return kMaxDripTime;
    return value;
}

int readIniInt(const char* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntA(kIniSection, key, fallback, g_iniPath.c_str()));
}

float readIniFloat(const char* key, float fallback) {
    char text[64] = {};
    GetPrivateProfileStringA(kIniSection, key, "", text, static_cast<DWORD>(sizeof text), g_iniPath.c_str());
    if (text[0] == '\0') return fallback;
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    if (end == text || !std::isfinite(value)) return fallback;
    return static_cast<float>(value);
}

void loadConfig() {
    g_settings = Settings{};
    if (g_iniPath.empty()) return;
    g_settings.lockWetness = readIniInt("LockWetness", 0) != 0;
    g_settings.wetnessHeight = clampHeight(readIniFloat("WetnessHeight", kDefaultWetnessHeight));
    g_settings.dripEnabled = readIniInt("DripEnabled", 1) != 0;
    g_settings.dripTime = clampDripTime(readIniFloat("DripTime", kDefaultDripTime));
    // The .ini key keeps the old name LockSandDirt so existing files keep working.
    g_settings.lockSweatDirt = readIniInt("LockSandDirt", 0) != 0;
    g_settings.wetSandClumping = readIniInt("WetSandClumping", 0) != 0;
    g_settings.lockBlood = readIniInt("LockBlood", 0) != 0;
}

bool saveConfig() {
    if (g_iniPath.empty()) return false;
    const char* path = g_iniPath.c_str();
    char height[32] = {};
    char dripTime[32] = {};
    std::snprintf(height, sizeof height, "%.2f", g_settings.wetnessHeight);
    std::snprintf(dripTime, sizeof dripTime, "%.2f", g_settings.dripTime);
    static const char* const kKeys[] = {"LockWetness", "WetnessHeight", "DripEnabled", "DripTime",
                                        "LockSandDirt", "WetSandClumping", "LockBlood"};
    const char* const values[] = {g_settings.lockWetness ? "1" : "0",     height,
                                  g_settings.dripEnabled ? "1" : "0",     dripTime,
                                  g_settings.lockSweatDirt ? "1" : "0",   g_settings.wetSandClumping ? "1" : "0",
                                  g_settings.lockBlood ? "1" : "0"};
    bool ok = true;
    for (size_t i = 0; i < sizeof kKeys / sizeof kKeys[0]; ++i) {
        ok = WritePrivateProfileStringA(kIniSection, kKeys[i], values[i], path) && ok;
    }
    WritePrivateProfileStringA(nullptr, nullptr, nullptr, path);  // flush the profile cache to disk
    return ok;
}

void autoSave() {
    if (saveConfig()) return;
    static bool warned = false;
    if (warned) return;
    warned = true;
    logLine(KEROSENE_LOG_WARNING, "Could not write SurfaceBloodLock.ini next to the .asi");
}

bool getPlayerPed(Entity& ped) {
    ped = PLAYER::PLAYER_PED_ID();
    if (!ped.valid()) return false;
    return ENTITY::DOES_ENTITY_EXIST(ped) != 0;
}

// ---- Ped look effects -------------------------------------------------------------------------------------------------

// Sets the outfit dirt level (0 = spotless, 1 = maximum) through PED::_SET_OUTFIT_DIRT_LEVEL when the build
// binds it. VISE uses this native as the ped dirt setter; the game scripts also call it to reset the dirt
// before a wardrobe change.
void applyOutfitDirtLevel(Entity ped, float level) {
    if (!g_hasOutfitDirt) return;
    vh::invoke<void>(kNativeSetOutfitDirtLevel, ped, level);
}

// Applies the game's dirt/mud damage pack (the one the Thrillbilly Mud Club script applies to the player).
void applyDirtPack(Entity ped) {
    PED::APPLY_PED_DAMAGE_PACK(ped, kDamagePackDirt, 0.0f, 1.0f);
}

// Applies every fresh-blood injury pack the game's scripts use to a wounded ped.
void applyBloodPacks(Entity ped) {
    for (const Hash pack : kDamagePacksBlood) {
        PED::APPLY_PED_DAMAGE_PACK(ped, pack, 0.0f, 1.0f);
    }
}

// Resolves the persistent character (Jason or Lucia) info hash that owns the ped, the same way the
// game's scripts do: _GET_PERSCHAR_INDEX_FROM_PED_INDEX returns a 16-byte handle, then
// _IS_PERSISTENT_CHARACTER_VALID and _GET_PERSCHAR_INFO_HASH take that handle unchanged. Returns false
// when the build does not bind the lookup natives or the ped is not a persistent character.
bool resolvePerscharHash(Entity ped, Hash& outHash) {
    outHash = 0;
    if (!g_hasPerscharLookup) return false;
    const Entity perschar = vh::invoke<Entity>(kNativeGetPerscharFromPed, ped);
    if (!perschar.valid()) return false;
    if (g_hasPerscharValid && vh::invoke<BOOL>(kNativeIsPerscharValid, perschar) == 0) return false;
    outHash = vh::invoke<Hash>(kNativeGetPerscharInfoHash, perschar);
    return outHash != 0;
}

// Puts the brown dirt look on the ped (what Apply Dirt and Lock Sweat / Dirt use):
//   - _SET_OUTFIT_DIRT_LEVEL(1): outfit dirt at maximum, when the build binds it,
//   - the dirt/mud damage pack for skin and clothes,
//   - _SET_PED_DAMAGE_CLEANLINESS(0): cleanliness POOR (0 = POOR in the RDR3-matched enum), when bound.
void applyDirt(Entity ped) {
    applyOutfitDirtLevel(ped, 1.0f);
    applyDirtPack(ped);
    if (g_hasCleanliness) PED::_SET_PED_DAMAGE_CLEANLINESS(ped, 0);
}

// Sets the sweat/grime sheen on the ped (what Apply Sweat and Lock Sweat / Dirt use).
void applySweat(Entity ped) {
    PED::SET_PED_SWEAT(ped, 100.0f);
}

// ---- Water dripping ---------------------------------------------------------------------------------------------------

// Starts the game's looped ped_water_drips effect on the ped and returns its handle, or 0 when the core
// asset is not loaded yet or the game did not start the effect.
int startDripFx(Entity ped) {
    if (STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(kPtfxAssetCore) == 0) {
        STREAMING::REQUEST_NAMED_PTFX_ASSET(kPtfxAssetCore);
        return 0;
    }
    GRAPHICS::USE_PARTICLE_FX_ASSET(static_cast<int>(kPtfxAssetCore));
    return _UNNAMED::_0x5841BD5608DDAE5F(static_cast<int>(kPtfxPedWaterDrips), ped, Vector3{}, Vector3{}, 1.0f, FALSE,
                                           FALSE, FALSE, FALSE, 0);
}

void stopDripFx() {
    if (g_dripHandle > 0) {
        GRAPHICS::STOP_PARTICLE_FX_LOOPED(g_dripHandle, FALSE);
        GRAPHICS::REMOVE_PARTICLE_FX(g_dripHandle, FALSE);
    }
    g_dripHandle = 0;
}

void stopDrip() {
    stopDripFx();
    g_dripStartWarned = false;
    if (g_dripping) {
        g_dripping = false;
        logLine(KEROSENE_LOG_INFO, "Water drip: stopped");
    }
}

// Stops the current drip (if any) and makes the drip timer count from zero again.
void resetDripTimer() {
    stopDrip();
    g_dripElapsed = 0.0;
}

// Water dripping: while Lock Wetness is on, Water Dripping is on and Drip Time is above 0, the ped drips
// water with the game's ped_water_drips effect. The timer counts from the moment Lock Wetness was turned
// on (or Water Dripping was turned on, or Drip Time was changed). Drip Time at the top of the slider
// keeps the drip on forever while Lock Wetness is on.
void updateDrip(Entity ped, double dt) {
    const bool want = g_settings.lockWetness && g_settings.dripEnabled && g_settings.dripTime > 0.0f;
    if (!want) {
        stopDrip();
        return;
    }
    const bool forever = g_settings.dripTime >= kMaxDripTime - 0.001f;
    if (g_dripping && !forever && g_dripElapsed >= static_cast<double>(g_settings.dripTime)) {
        stopDrip();
        return;
    }
    // The game can end an attached effect (for example after a ped change): drop the stale handle and
    // start the effect again below.
    if (g_dripHandle > 0 && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(g_dripHandle) == 0) g_dripHandle = 0;
    if (g_dripHandle == 0) {
        const int handle = startDripFx(ped);
        if (handle > 0) {
            g_dripHandle = handle;
            g_dripStartWarned = false;
            if (!g_dripping) {
                g_dripping = true;
                char line[160] = {};
                std::snprintf(line, sizeof line, "Water drip: started (effect 0x%08X, %s)", kPtfxPedWaterDrips,
                              forever ? "forever" : "timer");
                logLine(KEROSENE_LOG_INFO, line);
            }
        } else if (g_dripping) {
            // The effect ended early and cannot start again right now: stop the timer and keep retrying.
            g_dripping = false;
            if (!g_dripStartWarned) {
                g_dripStartWarned = true;
                logLine(KEROSENE_LOG_WARNING, "Water drip: effect ended early and did not restart; retrying");
            }
        } else if (!g_dripStartWarned) {
            g_dripStartWarned = true;
            logLine(KEROSENE_LOG_WARNING,
                    "Water drip: effect did not start yet (core particle asset not loaded or effect failed), retrying");
        }
    }
    if (g_dripping && !forever) g_dripElapsed += dt;
}

// ---- Ground material (Wet-to-Sand Clumping) ---------------------------------------------------------------------------

// Ground material hashes that count as sand/beach for "Wet-to-Sand Clumping".
// GTA VI does not publish its ground material hash table yet, so the list holds:
//   - the sand entries of the RAGE MaterialHash table (same values as the GTA V MaterialHash enum), and
//   - joaat hashes of common sand material names (GTA VI hashes lower-case material names with joaat).
// Whenever the raycast reports a material hash that is not in this list, the tick writes it to
// ViceHook.log ("ground material under the player: 0x........"); add a real beach hash there to kFixed.
bool isSandMaterial(uint32_t hash) {
    if (hash == 0) return false;
    static const uint32_t kFixed[] = {
        0xA0EBF7E4u,  // SandLoose
        0x1E6D775Eu,  // SandCompact
        0x363CBCD5u,  // SandWet
        0x8E4D8AFFu,  // SandTrack
        0xBC4922A4u,  // SandUnderwater
        0x1E5E7A48u,  // SandDryDeep
        0x4CCC2AFFu,  // SandWetDeep
        0x23500534u,  // SandstoneSolid
        0x7209440Eu,  // SandstoneBrittle
    };
    for (const uint32_t value : kFixed) {
        if (value == hash) return true;
    }
    static const char* const kNames[] = {
        "sand",          "sand_loose",      "sand_compact",     "sand_wet",
        "sand_track",    "sand_underwater", "sand_dry_deep",    "sand_wet_deep",
        "sandstone_solid", "sandstone_brittle", "terrain_sand",  "terrain_sand_wet",
        "terrain_sand_dry", "sand_deep",    "beach",            "beach_sand",
    };
    for (const char* name : kNames) {
        if (joaat(name) == hash) return true;
    }
    return false;
}

// Downward ground raycast at the ped. The game's own scripts call
// _GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD(coords, flags, 0, &groundZ, &material, &flags) with three
// out pointers (7 cells); natives.h types the tail as (Any, Entity), so call it by id with pointers.
bool sampleMaterialBelow(const Vector3& position, uint32_t& outMaterial) {
    outMaterial = 0;
    if (!g_hasGroundMaterial) return false;
    alignas(16) float groundZ = 0.0f;
    alignas(16) uint32_t material = 0;
    alignas(16) int32_t hitFlags = 0;
    Vector3 probe = position;
    probe.z = position.z + 1.0f;  // start the ray above the feet so a slope does not start below ground
    const BOOL hit = vh::invoke<BOOL>(kNativeGetGroundZAndMaterial, probe, 1, 0, &groundZ, &material, &hitFlags);
    if (hit == 0) return false;
    outMaterial = material;
    return true;
}

bool isPedWet(Entity ped) {
    if (g_settings.lockWetness && g_settings.wetnessHeight > 0.01f) return true;
    if (ENTITY::IS_ENTITY_IN_WATER(ped) != 0) return true;
    return MISC::GET_RAIN_LEVEL() > 0.05f;
}

// ---- Menu callbacks ---------------------------------------------------------------------------------------------------

// Shows "(Forever)" on the Drip Time row when the slider is at the top (kMaxDripTime), which keeps the
// drip on forever while Lock Wetness is on.
void updateDripTimeLabel() {
    if (!g_api || !g_itemDripTime) return;
    if (!KEROSENE_API_HAS(g_api, item_set_label)) return;
    const bool forever = g_settings.dripTime >= kMaxDripTime - 0.001f;
    g_api->item_set_label(g_api->context, g_itemDripTime, forever ? "Drip Time (Forever)" : "Drip Time");
}

void onLockWetness(void*, int32_t value) {
    g_settings.lockWetness = value != 0;
    resetDripTimer();       // a fresh Lock Wetness on starts the drip timer again
    autoSave();
}

void onWetnessHeight(void*, float value) {
    g_settings.wetnessHeight = clampHeight(value);
    autoSave();
}

void onDripEnabled(void*, int32_t value) {
    g_settings.dripEnabled = value != 0;
    resetDripTimer();       // a fresh Water Dripping on starts the drip timer again
    autoSave();
}

void onDripTime(void*, float value) {
    g_settings.dripTime = clampDripTime(value);
    g_dripElapsed = 0.0;    // the new time counts from now
    if (g_settings.dripTime <= 0.0f) stopDrip();
    updateDripTimeLabel();
    autoSave();
}

void onLockSweatDirt(void*, int32_t value) {
    g_settings.lockSweatDirt = value != 0;
    autoSave();
}

void onWetSandClumping(void*, int32_t value) {
    g_settings.wetSandClumping = value != 0;
    g_sandTimer = 0.0;
    g_onSand = false;
    autoSave();
}

void onLockBlood(void*, int32_t value) {
    g_settings.lockBlood = value != 0;
    autoSave();
}

void onApplyDirt(void*) {
    Entity ped;
    if (!getPlayerPed(ped)) return;
    applyDirt(ped);
    g_dirtApplied = true;
    logLine(KEROSENE_LOG_INFO, "Apply Dirt: applied; Lock Sweat / Dirt will keep it on");
}

void onApplySweat(void*) {
    Entity ped;
    if (!getPlayerPed(ped)) return;
    applySweat(ped);
    g_sweatApplied = true;
    logLine(KEROSENE_LOG_INFO, "Apply Sweat: applied; Lock Sweat / Dirt will keep it on");
}

void onApplyFreshBlood(void*) {
    Entity ped;
    if (!getPlayerPed(ped)) return;
    // The game's scripts put blood and wounds on a ped with these injury packs; damage 0 leaves health alone.
    applyBloodPacks(ped);
}

void onRinseAllClean(void*) {
    Entity ped;
    if (!getPlayerPed(ped)) return;
    // Same steps, same order, as the game's own clean routine, plus the outfit dirt level reset.
    PED::CLEAR_PED_BLOOD_DAMAGE(ped);
    PED::CLEAR_PED_ENV_DIRT(ped);
    applyOutfitDirtLevel(ped, 0.0f);
    PED::CLEAR_PED_WETNESS(ped);
    PED::SET_PED_SWEAT(ped, 0.0f);
    if (g_hasClearSweat) vh::invoke<void>(kNativeClearPedSweat, ped);
    // Ground-dirt layer (natural sand and dirt from the ground): reset every dirt zone of the
    // character and remove its dirt decals from the ped.
    if (g_hasResetPerscharDirt) {
        Hash perschar = 0;
        if (resolvePerscharHash(ped, perschar)) vh::invoke<void>(kNativeResetPerscharDirt, perschar);
    }
    PED::APPLY_PED_DAMAGE_PACK(ped, kDamagePackClean, 0.0f, 1.0f);
    if (g_hasCleanliness) PED::_SET_PED_DAMAGE_CLEANLINESS(ped, 1);  // GOOD
    // Nothing is marked as applied any more, so Lock Sweat / Dirt has nothing to keep until Apply
    // Sweat or Apply Dirt is pressed again.
    g_dirtApplied = false;
    g_sweatApplied = false;
    resetDripTimer();  // Lock Wetness starts the drip again from zero on the next tick while it is on
    g_sandTimer = 0.0;  // sample the ground again at once
}

void onSaveConfigAction(void*) {
    if (!g_api) return;
    if (saveConfig()) {
        g_api->notify(g_api->context, "SurfaceBloodLock.ini saved next to the .asi");
    } else {
        g_api->notify(g_api->context, "Could not save SurfaceBloodLock.ini");
    }
}

// "Turn Everything Off" in Kerosene: stop applying anything and show the switches off.
// The .ini keeps its values until a setting is changed or Save Config is pressed.
// A player model change ends the attached drip effect, so the drip is started again on the new ped.
void onEvent(void*, const KeroEventV1* event) {
    if (!g_api || !event) return;
    if (event->type == KEROSENE_EVENT_PLAYER_MODEL_CHANGED) {
        resetDripTimer();
        return;
    }
    if (event->type != KEROSENE_EVENT_EFFECTS_OFF) return;
    g_settings.lockWetness = false;
    g_settings.dripEnabled = false;
    g_settings.lockSweatDirt = false;
    g_settings.wetSandClumping = false;
    g_settings.lockBlood = false;
    g_dirtApplied = false;
    g_sweatApplied = false;
    g_onSand = false;
    resetDripTimer();
    if (g_itemLockWetness) g_api->item_set_toggle(g_api->context, g_itemLockWetness, 0);
    if (g_itemDripEnabled) g_api->item_set_toggle(g_api->context, g_itemDripEnabled, 0);
    if (g_itemLockSweatDirt) g_api->item_set_toggle(g_api->context, g_itemLockSweatDirt, 0);
    if (g_itemWetSandClumping) g_api->item_set_toggle(g_api->context, g_itemWetSandClumping, 0);
    if (g_itemLockBlood) g_api->item_set_toggle(g_api->context, g_itemLockBlood, 0);
    logLine(KEROSENE_LOG_INFO, "Turn Everything Off: surface locks and water dripping switched off");
}

// ---- Tick -------------------------------------------------------------------------------------------------------------

// Runs every frame on Kerosene's UI fiber. Every active lock calls its PED natives every frame so
// the shader state does not decay. The only throttled call is the ground raycast (Wet-to-Sand Clumping).
void onTick(void*, double dt) {
    if (!g_api) return;
    if (dt < 0.0) dt = 0.0;

    Entity ped;
    if (!getPlayerPed(ped)) return;

    const bool anyLock = g_settings.lockWetness || g_settings.lockSweatDirt || g_settings.lockBlood || g_settings.wetSandClumping;
    if (!anyLock) return;

    // Lock Wetness: wetness is enabled for this frame only, so these calls run every frame. While it is
    // on, the ped also drips water (updateDrip).
    if (g_settings.lockWetness) {
        PED::SET_PED_WETNESS_ENABLED_THIS_FRAME(ped);
        PED::SET_PED_WETNESS_HEIGHT(ped, g_settings.wetnessHeight);
        if (g_hasWetnessAmount && g_settings.wetnessHeight > 0.01f) PED::_SET_PED_WETNESS_AMOUNT(ped, 1.0f);
        updateDrip(ped, dt);
    }

    // Lock Sweat / Dirt: keeps what Apply Sweat and Apply Dirt put on the ped. It does not add sweat
    // or dirt by itself; each part is re-applied every frame only after its Apply action was pressed.
    if (g_settings.lockSweatDirt) {
        if (g_dirtApplied) applyDirt(ped);
        if (g_sweatApplied) applySweat(ped);
    }

    // Lock Blood Decals: re-apply the fresh blood packs every frame so blood from any source (including
    // carrying a bleeding ped) does not fade, wash off or get cleared.
    if (g_settings.lockBlood) {
        applyBloodPacks(ped);
    }

    // Wet-to-Sand Clumping: sample the ground under the ped every 0.4 s. While the ped is wet and on
    // sand, apply the dirt and sweat look every frame so sand sticks to the skin.
    if (g_settings.wetSandClumping) {
        g_sandTimer -= dt;
        if (g_sandTimer <= 0.0) {
            g_sandTimer = 0.4;
            uint32_t material = 0;
            const bool hit = sampleMaterialBelow(ENTITY::GET_ENTITY_COORDS(ped, FALSE), material);
            g_onSand = hit && isSandMaterial(material);
            if (hit && material != g_lastMaterial) {
                g_lastMaterial = material;
                char line[160] = {};
                std::snprintf(line, sizeof line, "ground material under the player: 0x%08X (sand: %s)", material,
                              g_onSand ? "yes" : "no");
                logLine(KEROSENE_LOG_INFO, line);
            }
        }
        if (g_onSand && isPedWet(ped)) {
            applyDirt(ped);
            applySweat(ped);
        }
    }
}

// ---- Init / shutdown --------------------------------------------------------------------------------------------------

void resolveOptionalNatives() {
    g_hasWetnessAmount = nativeExists(kNativeSetPedWetnessAmount) != 0;
    g_hasCleanliness = nativeExists(kNativeSetPedDamageCleanliness) != 0;
    g_hasGroundMaterial = nativeExists(kNativeGetGroundZAndMaterial) != 0;
    g_hasOutfitDirt = nativeExists(kNativeSetOutfitDirtLevel) != 0;
    g_hasClearSweat = nativeExists(kNativeClearPedSweat) != 0;
    g_hasPerscharLookup = nativeExists(kNativeGetPerscharFromPed) != 0 && nativeExists(kNativeGetPerscharInfoHash) != 0;
    g_hasPerscharValid = nativeExists(kNativeIsPerscharValid) != 0;
    g_hasResetPerscharDirt = nativeExists(kNativeResetPerscharDirt) != 0;
}

}  // namespace

KEROSENE_ADDON_MANIFEST(SBL_ADDON_ID, "Surface, Wetness & Blood Lock", "1.0.0", 1);

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = kAddonAbiMinor;
    std::snprintf(out->id, sizeof out->id, "%s", SBL_ADDON_ID);
    std::snprintf(out->name, sizeof out->name, "%s", "Surface, Wetness & Blood Lock");
    std::snprintf(out->version, sizeof out->version, "%s", "1.0.0");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api) return KEROSENE_BAD_ARG;
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;

    g_iniPath = resolveIniPath();
    loadConfig();
    resolveOptionalNatives();
    g_sandTimer = 0.0;
    g_onSand = false;
    g_lastMaterial = 0;
    g_dirtApplied = false;
    g_sweatApplied = false;
    g_dripping = false;
    g_dripStartWarned = false;
    g_dripHandle = 0;
    g_dripElapsed = 0.0;

    api->register_tick(c, onTick, nullptr);

    const KeroMenu page = api->menu_create(c, "Surface, Wetness & Blood Lock");
    if (!page) {
        logLine(KEROSENE_LOG_ERROR, "menu_create failed for the addon page");
        return KEROSENE_OK;
    }

    api->add_header(c, page, "Surface");
    g_itemLockWetness = api->add_toggle(
        c, page, "Lock Wetness",
        "Keeps the player ped soaked. Wetness is re-applied every frame so the ped does not dry out. While it is on, the ped also drips water for the Drip Time set below.",
        g_settings.lockWetness ? 1 : 0, onLockWetness, nullptr);
    api->add_float(c, page, "Wetness Height",
                   "How high up the ped's body stays soaked: 0.0 is the feet, 1.0 the torso, 2.0 the whole body.",
                   g_settings.wetnessHeight, kMinWetnessHeight, kMaxWetnessHeight, 0.05f, "%.2f", onWetnessHeight,
                   nullptr);
    g_itemDripEnabled = api->add_toggle(
        c, page, "Water Dripping",
        "On: Lock Wetness makes the player ped drip water like after leaving a pool. Off: no water dripping.",
        g_settings.dripEnabled ? 1 : 0, onDripEnabled, nullptr);
    g_itemDripTime = api->add_float(c, page, "Drip Time",
                   "How long the ped drips water after Lock Wetness is turned on. 0 = no dripping. 15 (the middle) = a short drip like the game after a pool. 30 (all the way up) = the drip never stops while Lock Wetness is on. To drip again after the time ends, turn Water Dripping off and on.",
                   g_settings.dripTime, kMinDripTime, kMaxDripTime, 1.0f, "%.0f s", onDripTime, nullptr);
    updateDripTimeLabel();

    api->add_header(c, page, "Dirt & Sweat");
    g_itemLockSweatDirt = api->add_toggle(
        c, page, "Lock Sweat / Dirt",
        "Keeps the sweat and dirt you applied. It does not add sweat or dirt by itself: press Apply Sweat and/or Apply Dirt first, then turn this on to keep them on the player ped.",
        g_settings.lockSweatDirt ? 1 : 0, onLockSweatDirt, nullptr);
    g_itemWetSandClumping = api->add_toggle(
        c, page, "Wet-to-Sand Clumping",
        "When the ped is wet (in water, in rain, or Lock Wetness on) and stands on sand, the sand/dirt look is applied so sand sticks to the skin.",
        g_settings.wetSandClumping ? 1 : 0, onWetSandClumping, nullptr);
    api->add_action(c, page, "Apply Dirt",
                    "Applies dirt to the player ped's body now: maximum outfit dirt and the game's dirt/mud damage pack. Lock Sweat / Dirt will keep it on if it is on.",
                    onApplyDirt, nullptr);
    api->add_action(c, page, "Apply Sweat",
                    "Sets sweat on the player ped's body to maximum now. Lock Sweat / Dirt will keep it on if it is on.",
                    onApplySweat, nullptr);

    api->add_header(c, page, "Blood");
    g_itemLockBlood = api->add_toggle(
        c, page, "Lock Blood Decals",
        "Re-applies the fresh blood injury packs to the player ped every frame so blood, including blood from carrying a bleeding ped, stays on the body and does not fade or wash away.",
        g_settings.lockBlood ? 1 : 0, onLockBlood, nullptr);
    api->add_action(c, page, "Apply Fresh Blood",
                    "Applies the game's fresh blood injury packs over the whole body of the player ped now.", onApplyFreshBlood,
                    nullptr);

    api->add_header(c, page, "Actions");
    api->add_action(c, page, "Rinse All Clean",
                    "Clears wetness, environmental dirt, ground dirt (persistent dirt zones), outfit dirt, sweat and blood from the player ped now. Also clears what Apply Sweat / Apply Dirt put on, so Lock Sweat / Dirt keeps nothing until you press them again. Other active locks apply again on the next tick.",
                    onRinseAllClean, nullptr);
    api->add_action(c, page, "Save Config (.ini)",
                    "Writes all settings to SurfaceBloodLock.ini next to SurfaceBloodLock.asi.", onSaveConfigAction,
                    nullptr);

    if (KEROSENE_API_HAS(api, subscribe)) {
        api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEvent, nullptr);
        api->subscribe(c, KEROSENE_EVENT_PLAYER_MODEL_CHANGED, onEvent, nullptr);
    }

    char line[768] = {};
    std::snprintf(line, sizeof line,
                  "SurfaceBloodLock ready: ini=%s wetnessAmount=%s cleanliness=%s groundMaterial=%s outfitDirt=%s clearSweat=%s resetDirt=%s",
                  g_iniPath.empty() ? "(unresolved)" : g_iniPath.c_str(), g_hasWetnessAmount ? "yes" : "no",
                  g_hasCleanliness ? "yes" : "no", g_hasGroundMaterial ? "yes" : "no", g_hasOutfitDirt ? "yes" : "no",
                  g_hasClearSweat ? "yes" : "no", g_hasResetPerscharDirt ? "yes" : "no");
    logLine(KEROSENE_LOG_INFO, line);
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    stopDrip();
    g_api = nullptr;
    g_itemLockWetness = 0;
    g_itemDripEnabled = 0;
    g_itemDripTime = 0;
    g_itemLockSweatDirt = 0;
    g_itemWetSandClumping = 0;
    g_itemLockBlood = 0;
    g_onSand = false;
    g_dirtApplied = false;
    g_sweatApplied = false;
}

}  // extern "C"
