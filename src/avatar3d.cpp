// Cron - Özel 3D Karakter & Araç Denetleyicisi (larp-gpu D3D12 Motor İçi Paylaşımlı Bellek Köprüsü).
// Tüm 3D çizim, gerçek GTA VI HDR çevre aydınlatması, SSR boya/cam yansımaları, derinlik gizleme
// ve canlı iskelet/kapı/tekerlek animasyonu doğrudan larp.exe (larp-gpu) içinde oyunun kendi karesinde
// 0 ms gecikmeyle yapılır; Cron sadece menü, gizleme, silah görünürlüğü ve canlı araç/iskelet verilerini sağlar.
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "kerosene.h"
#include "avatar3d.h"
#include "avatar3d_dx12.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>

namespace avatar3d {
namespace {

// Exact binary contract mirrored in `larp-upstream/crates/larp-gpu/src/avatar/mod.rs`.
constexpr uint32_t kSharedMagic = 0x4C524156u; // 'LRAV'
constexpr uint32_t kSharedVer   = 1u;
constexpr int kJointCount       = 17;

constexpr uint32_t kFlagCharActive     = 1u << 0;
constexpr uint32_t kFlagVehActive      = 1u << 1;
constexpr uint32_t kFlagLiveBones      = 1u << 2;
constexpr uint32_t kFlagGroundShadow   = 1u << 3;
constexpr uint32_t kFlagDepthOcclusion = 1u << 4;

constexpr uint32_t kVehLightHead  = 1u << 0;
constexpr uint32_t kVehLightBrake = 1u << 1;
constexpr uint32_t kVehLightRev   = 1u << 2;

#pragma pack(push, 8)
struct LarpAvatarShared {
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;

    int32_t  charPreset;
    float    charScale;
    float    charZOffset;
    uint32_t charGlbSeq;

    int32_t  vehPreset;
    float    vehScale;
    float    vehZOffset;
    uint32_t vehGlbSeq;

    uint64_t pedPtr;
    uint64_t skelPtr;
    uint64_t vehPtr;
    int32_t  boneIdx[kJointCount];
    int32_t  pad0;

    float    clockHours;
    float    pedSpeed;
    uint32_t pedInAir;
    uint32_t pedInVeh;
    float    groundZ;
    uint32_t hasGroundZ;

    float    vehSpeed;
    float    vehSteer;
    float    vehDoorFL;
    float    vehDoorFR;
    float    vehGroundOffset;
    uint32_t vehLights;
    uint32_t pedAiming;
    float    vehAccel;

    // Written back by larp-gpu for live diagnostics inside Cron's menu
    uint32_t gpuHeartbeat;
    uint32_t gpuWidth;
    uint32_t gpuHeight;
    uint32_t gpuLiveBones;
    uint32_t gpuDepthOk;
    uint32_t gpuStatusCode;

    char     charGlbPath[512];
    char     vehGlbPath[512];
    char     gpuStatusText[128];
};
#pragma pack(pop)
static_assert(sizeof(LarpAvatarShared) == 0x560, "LarpAvatarShared layout mismatch with larp-gpu");

// Verified GTA VI Xbox Series 1.0.2.1 RVAs & Natives
constexpr uint64_t kRvaLocalPlayerPed   = 0x0AB56E38ull;
constexpr uint64_t kRvaCurrentVehicle   = 0x0AB760C8ull;
constexpr uint64_t kRvaGetPedExprSlot   = 0x04D9FA40ull;
constexpr uint64_t kRvaGetPedAnimOwner  = 0x04DB7870ull;
constexpr uint64_t kOffPedEntityId      = 0x9Cull;
constexpr uint64_t kGetModelDimensions  = 0x2FAB58182347222Aull;

const char* kBoneNames[kJointCount] = {
    "SKEL_Pelvis",
    "SKEL_Spine1",
    "SKEL_Spine4",
    "SKEL_Neck0",
    "SKEL_Head",
    "SKEL_L_UpperArm",
    "SKEL_L_Forearm",
    "SKEL_L_Hand",
    "SKEL_R_UpperArm",
    "SKEL_R_Forearm",
    "SKEL_R_Hand",
    "SKEL_L_Thigh",
    "SKEL_L_Calf",
    "SKEL_L_Foot",
    "SKEL_R_Thigh",
    "SKEL_R_Calf",
    "SKEL_R_Foot",
};

Config g_cfg;
HANDLE g_mapHandle = nullptr;
LarpAvatarShared* g_shared = nullptr;

std::vector<std::string> g_charGlbPaths;
std::vector<std::string> g_charGlbNames;
std::vector<std::string> g_vehGlbPaths;
std::vector<std::string> g_vehGlbNames;
uint32_t g_charGlbSeq = 1;
uint32_t g_vehGlbSeq  = 1;

// Cached ped / skeleton / ground state
Ped g_cachedPed{};
uint64_t g_cachedPedPtr = 0;
uint64_t g_cachedSkelPtr = 0;
int32_t g_cachedBoneIdx[kJointCount] = {};
int g_tickCount = 0;
float g_cachedGroundZ = 0.f;
bool g_hasGroundZ = false;

bool g_hidPed = false;
int g_hidPedMode = -1;
Ped g_hiddenPed{};
int g_propItemSet = 0;
bool g_loggedWeapOnce = false;

// Persistent bound custom vehicle (stays parked in-world even after exiting on foot!)
Vehicle g_boundVeh{};
uint64_t g_boundVehPtr = 0;
float g_vehGroundOffset = 0.44f;
bool g_vehGroundCalibrated = false;
Vector3 g_prevVehPos{};
bool g_hasPrevVehPos = false;
float g_prevVehHeading = 0.f;
float g_prevVehSpeed = 0.f;
bool g_wasInVeh = false;
double g_exitDoorUntil = 0.0;
bool g_manualDoorsOpen = false;
bool g_spawningFiat = false;
Vehicle g_spawnedFiatVeh{};
Vehicle g_swappedGanado{};
Vector3 g_swappedGanadoOrigPos{};
float g_swappedGanadoOrigHeading = 0.f;
bool g_hasSwappedGanadoOrig = false;
bool g_autoSwapTried = false;
Vector3 g_fiatSpawnPos{};
float g_fiatSpawnHeading = 0.f;
float g_fiatSpawnGroundZ = 0.f;
float g_fiatSpawnBottom = 0.44f;
double g_fiatWatchUntil = 0.0;
int g_fiatRescues = 0;
bool g_warnedNoGpuBridge = false;
uint32_t g_noBridgeTicks = 0;

bool isJasonDefaultCar(const Vehicle& v) {
    if (!game::exists(v)) return false;
    if (g_swappedGanado.valid() && v == g_swappedGanado) return false;
    if (g_spawnedFiatVeh.valid() && v == g_spawnedFiatVeh) return true;
    static const uint64_t kGanadoKey  = util::modelKey("ganado");
    static const uint64_t kGanado2Key = util::modelKey("ganado2");
    static const uint64_t kPicadorKey = util::modelKey("picador");
    uint64_t m = game::modelOf(v);
    return (m != 0) && (m == kGanadoKey || m == kGanado2Key || m == kPicadorKey);
}

Vehicle findJasonCarNearby() {
    std::vector<Vehicle> nearby = game::nearbyVehicles(110.f, 48);
    // Pass 1: exact Jason's '70 Ganado (`ganado` / `ganado2` / spawned compact Fiat)
    for (const Vehicle& v : nearby) {
        if (isJasonDefaultCar(v)) return v;
    }
    // Pass 2: player's last driven personal vehicle if it matches Ganado
    Vehicle last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    if (isJasonDefaultCar(last)) return last;
    return Vehicle{};
}

bool g_hidVeh = false;
int g_hidVehMode = -1;
Vehicle g_hiddenVeh{};

// SEH-guarded helpers for reading raw pointers on build 1.0.2.1
bool safeReadU64(uint64_t addr, uint64_t& out) {
    if (addr < 0x10000 || addr > 0x00007FFFFFFFFFFFull) return false;
    __try {
        out = *reinterpret_cast<const uint64_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool safeReadU32(uint64_t addr, uint32_t& out) {
    if (addr < 0x10000 || addr > 0x00007FFFFFFFFFFFull) return false;
    __try {
        out = *reinterpret_cast<const uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t resolveSkelPtrSeh(uint64_t gameBase, uint64_t pedPtr) {
    if (!gameBase || pedPtr < 0x10000 || getGameVersion() != KEROSENE_GAME_BUILD) return 0;
    uint32_t entId = 0;
    if (!safeReadU32(pedPtr + kOffPedEntityId, entId) || entId == 0) return 0;
    __try {
        using FnExprSlot = uint64_t(__fastcall*)(uint32_t);
        using FnAnimOwner = uint64_t(__fastcall*)(uint64_t);
        auto getSlot = reinterpret_cast<FnExprSlot>(gameBase + kRvaGetPedExprSlot);
        auto getAnim = reinterpret_cast<FnAnimOwner>(gameBase + kRvaGetPedAnimOwner);
        uint64_t slotTbl = getSlot(entId);
        if (slotTbl < 0x10000) return 0;
        uint64_t animOwner = getAnim(slotTbl);
        if (animOwner < 0x10000) return 0;
        uint64_t skelWrap = 0;
        if (!safeReadU64(animOwner + 0x80, skelWrap) || skelWrap < 0x10000) return 0;
        uint64_t skel = 0;
        if (!safeReadU64(skelWrap + 0x40, skel) || skel < 0x10000) return 0;
        return skel;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool queryModelDims(uint64_t key, Vector3* outMin, Vector3* outMax) {
    if (!key || !game::nativeOk(kGetModelDimensions)) return false;
    alignas(16) float mn[8] = {}, mx[8] = {};
    vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    if (!std::isfinite(mn[0]) || !std::isfinite(mx[0]) || !std::isfinite(mn[1]) || !std::isfinite(mx[1])
        || !std::isfinite(mn[2]) || !std::isfinite(mx[2])) return false;
    if (mx[0] <= mn[0] || mx[1] <= mn[1] || mx[2] <= mn[2]) return false;
    if (outMin) { outMin->x = mn[0]; outMin->y = mn[1]; outMin->z = mn[2]; }
    if (outMax) { outMax->x = mx[0]; outMax->y = mx[1]; outMax->z = mx[2]; }
    return true;
}

float queryModelBottomFromKey(uint64_t key) {
    Vector3 mn{}, mx{};
    if (queryModelDims(key, &mn, &mx) && mn.z < -0.15f && mn.z > -1.8f) {
        return std::max(0.22f, std::min(1.40f, -mn.z));
    }
    return 0.44f;
}

float queryModelBottom(const Vehicle& v) {
    return queryModelBottomFromKey(game::modelOf(v));
}

// Measure every compact 2-door candidate in GTA VI 1.0.2.1 against our Fiat 126 Bis
// (width 1.44m, length 3.18m, height 1.34m) and pick the closest 1:1 collision hitbox!
struct CompactChoice {
    uint64_t key = 0;
    const char* name = "blista2";
    float w = 1.6f, l = 3.6f, h = 1.35f;
};

CompactChoice pickBestFiatChassis() {
    // Strictly verified 2-door compact hatchbacks/coupes in GTA VI 1.0.2.1 (never vans/scooters/boats!).
    static const char* kCandidates[] = {
        "blista2", "futo", "sentinelclassic2"
    };
    CompactChoice best{};
    float bestScore = 1e9f;
    for (const char* name : kCandidates) {
        uint64_t key = util::modelKey(name);
        if (!game::modelValid(key) || !game::modelIsVehicle(key) || game::modelIsBoat(key)) continue;
        Vector3 mn{}, mx{};
        if (queryModelDims(key, &mn, &mx)) {
            float w = mx.x - mn.x;
            float l = mx.y - mn.y;
            float h = mx.z - mn.z;
            if (w < 1.20f || w > 2.15f || l < 2.25f || l > 4.60f || h < 1.00f || h > 1.80f) continue;
            float score = std::fabs(l - 3.18f) * 1.6f + std::fabs(w - 1.44f) * 2.2f + std::fabs(h - 1.34f);
            util::log("avatar3d: compact chassis candidate '%s' dims=%.2fx%.2fx%.2fm score=%.2f", name, w, l, h, score);
            if (score < bestScore) {
                bestScore = score;
                best = CompactChoice{key, name, w, l, h};
            }
        } else if (!best.key) {
            best = CompactChoice{key, name, 1.72f, 3.85f, 1.32f};
        }
    }
    if (!best.key) {
        best.name = "blista2";
        best.key = util::modelKey(best.name);
        if (!game::modelValid(best.key)) {
            best.name = "futo";
            best.key = util::modelKey(best.name);
        }
    }
    return best;
}

void stashSwappedGanado(const Vehicle& orig, Vector3 stashPos) {
    if (!game::exists(orig)) return;
    ENTITY::SET_ENTITY_INVINCIBLE(orig, TRUE);
    ENTITY::SET_ENTITY_COLLISION(orig, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(orig, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(orig, FALSE);
    ENTITY::SET_ENTITY_ALPHA(orig, 0, FALSE);
    if (game::nativeOk(0xF8A2AA2669087595ull)) VEHICLE::SET_VEHICLE_DOORS_LOCKED(orig, 2);
    Vector3 cur = game::coords(orig);
    if (game::dist(cur, stashPos) > 4.0f) {
        game::teleport(orig, stashPos);
        if (game::dist(game::coords(orig), stashPos) > 8.0f) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(orig, stashPos, TRUE, TRUE, FALSE, -1.0f);
        }
    }
}

void restoreSwappedGanado() {
    if (g_swappedGanado.valid() && game::exists(g_swappedGanado)) {
        if (g_hasSwappedGanadoOrig) {
            game::teleport(g_swappedGanado, g_swappedGanadoOrigPos);
            ENTITY::SET_ENTITY_HEADING(g_swappedGanado, g_swappedGanadoOrigHeading);
        }
        if (game::nativeOk(0xF8A2AA2669087595ull)) VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_swappedGanado, 1);
        ENTITY::RESET_ENTITY_ALPHA(g_swappedGanado);
        ENTITY::SET_ENTITY_VISIBLE(g_swappedGanado, TRUE);
        ENTITY::SET_ENTITY_COLLISION(g_swappedGanado, TRUE, TRUE, FALSE);
        ENTITY::SET_ENTITY_INVINCIBLE(g_swappedGanado, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(g_swappedGanado, FALSE);
    }
    g_swappedGanado = Vehicle{};
    g_hasSwappedGanadoOrig = false;
    g_autoSwapTried = false;
}

void ensureSharedMemory() {
    if (g_shared) return;
    g_mapHandle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                     sizeof(LarpAvatarShared), L"Local\\LarpAvatar3D_v1");
    if (!g_mapHandle) return;
    void* view = MapViewOfFile(g_mapHandle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LarpAvatarShared));
    if (!view) {
        CloseHandle(g_mapHandle);
        g_mapHandle = nullptr;
        return;
    }
    g_shared = reinterpret_cast<LarpAvatarShared*>(view);
    if (g_shared->magic != kSharedMagic || g_shared->version != kSharedVer) {
        std::memset(g_shared, 0, sizeof(LarpAvatarShared));
        g_shared->magic = kSharedMagic;
        g_shared->version = kSharedVer;
        for (int i = 0; i < kJointCount; ++i) g_shared->boneIdx[i] = -1;
    }
}

void scanDir(const std::wstring& dir, std::vector<std::string>& outPaths,
             std::vector<std::string>& outNames, int& idx) {
    outPaths.clear();
    outNames.clear();
    CreateDirectoryW(dir.c_str(), nullptr);

    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring full = dir + fd.cFileName;
            std::ifstream f(full, std::ios::binary);
            char magic[4] = {};
            if (f && f.read(magic, 4) && std::memcmp(magic, "glTF", 4) == 0) {
                outPaths.push_back(util::toUtf8(full));
                outNames.push_back(util::toUtf8(fd.cFileName));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (outPaths.empty()) {
        idx = 0;
    } else {
        idx = std::max(0, std::min(idx, int(outPaths.size()) - 1));
    }
}

void scanAllModels() {
    scanDir(util::dataDir() + L"models\\", g_charGlbPaths, g_charGlbNames, g_cfg.charGlbIndex);
    scanDir(util::dataDir() + L"vehicles\\", g_vehGlbPaths, g_vehGlbNames, g_cfg.vehGlbIndex);
    if (g_charGlbNames.size() > 1 && g_charGlbNames[size_t(g_cfg.charGlbIndex)] == "custom.glb") {
        for (size_t i = 0; i < g_charGlbNames.size(); ++i) {
            if (util::lower(g_charGlbNames[i]).find("recep") != std::string::npos) {
                g_cfg.charGlbIndex = int(i);
                break;
            }
        }
    }
    for (size_t i = 0; i < g_vehGlbNames.size(); ++i) {
        if (util::lower(g_vehGlbNames[i]).find("fiat") != std::string::npos) {
            if (g_cfg.vehGlbIndex >= int(g_vehGlbNames.size())) g_cfg.vehGlbIndex = int(i);
            break;
        }
    }
    ++g_charGlbSeq;
    ++g_vehGlbSeq;
}

void keepHeldPropsVisible(const Ped& ped) {
    // Keep EVERY weapon attach slot and EVERY attached CObject (plus 2-hop weapon attachments)
    // at native alpha=255 and visible=TRUE so guns, phone, and props render 100% natively!
    auto restoreOne = [](const Entity& e) {
        if (!game::exists(e)) return;
        if (ENTITY::GET_ENTITY_ALPHA(e) != 255) ENTITY::RESET_ENTITY_ALPHA(e);
        if (!ENTITY::IS_ENTITY_VISIBLE(e)) ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    };

    // 1) Force current held weapon visible via native WEAPON visibility APIs (critical in RAGE9!)
    const bool armed = (WEAPON::IS_PED_ARMED(ped, 7) != FALSE);
    Entity weap0 = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, 0);
    if (armed || game::exists(weap0)) {
        WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(ped, TRUE, FALSE, FALSE);
        if (game::nativeOk(0xA3F368F3981DE533ull)) {
            WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY(ped, 0, TRUE);
        }
    }

    // 2) All weapon attach points (right hand, left/offhand, slings/holsters)
    int foundWeaps = 0;
    for (int ap = 0; ap < 6; ++ap) {
        Entity weap = (ap == 0) ? weap0 : WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, ap);
        if (game::exists(weap) && weap != ped) {
            restoreOne(weap);
            ++foundWeaps;
        }
    }

    if (!g_loggedWeapOnce && (armed || foundWeaps > 0)) {
        g_loggedWeapOnce = true;
        util::log("avatar3d: weapon diag armed=%d found=%d w0_exists=%d w0_vis=%d w0_alpha=%d ped_vis=%d ped_alpha=%d mode=%d",
                  armed ? 1 : 0, foundWeaps, game::exists(weap0) ? 1 : 0,
                  game::exists(weap0) ? int(ENTITY::IS_ENTITY_VISIBLE(weap0)) : -1,
                  game::exists(weap0) ? ENTITY::GET_ENTITY_ALPHA(weap0) : -1,
                  int(ENTITY::IS_ENTITY_VISIBLE(ped)), ENTITY::GET_ENTITY_ALPHA(ped), g_cfg.charHideMode);
    }

    // 3) Active item-interaction prop (phone, bottle, cigarette, scenario item)
    if (game::nativeOk(0x58EB2497FA5FEFF1ull)) {
        Entity itemEnt = TASK::_GET_ITEM_INTERACTION_ENTITY_FROM_PED(ped, 0);
        if (game::exists(itemEnt) && itemEnt != ped) restoreOne(itemEnt);
    }

    // 4) Every CObject attached directly (or 2-hop, e.g. optic/mag -> weapon -> ped) to the player
    static const bool kCanItemSet =
        game::nativeOk(0xCCDFF9A55E50E9F7ull) && game::nativeOk(0xF6411EB9DF5B40F1ull) &&
        game::nativeOk(0x539FE756AA0D1C8Aull) && game::nativeOk(0xF05489EDD8A5D1D3ull) &&
        game::nativeOk(0xF9ACE1E1A64A83B4ull) &&
        (game::nativeOk(0xAFE31A23E7FECC6Dull) || game::nativeOk(0x2B1050F111FB3F50ull));
    static const bool kHasObjFromItem = game::nativeOk(0xAFE31A23E7FECC6Dull);
    static const bool kHasEntFromItem = game::nativeOk(0x2B1050F111FB3F50ull);
    if (!kCanItemSet) return;
    if (!g_propItemSet || !ITEMSET::IS_ITEMSET_VALID(g_propItemSet)) {
        g_propItemSet = ITEMSET::CREATE_ITEMSET(TRUE);
    }
    if (!g_propItemSet) return;

    ITEMSET::_CLEAR_ITEMSET(g_propItemSet);
    Vector3 pos = game::coords(ped);
    ENTITY::_GET_ENTITIES_NEAR_POINT(pos, 2.2f, g_propItemSet, 3);  // 3 = Objects/Props
    if (game::nativeOk(0xC5BC713F4A53174Dull)) {
        PED::FIND_ALL_ATTACHED_CARRIABLE_ENTITIES(ped, g_propItemSet);
    }
    int n = std::min(ITEMSET::GET_ITEMSET_SIZE(g_propItemSet), 48);
    for (int i = 0; i < n; ++i) {
        int item = ITEMSET::GET_INDEXED_ITEM_IN_ITEMSET(g_propItemSet, i);
        Entity obj{};
        if (kHasObjFromItem) obj = MISC::_GET_OBJECT_FROM_INDEXED_ITEM(item);
        if (!game::exists(obj) && kHasEntFromItem) obj = MISC::_GET_ENTITY_FROM_ITEM(item);
        if (!game::exists(obj) || obj == ped) continue;
        bool onPed = (ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(obj, ped) != FALSE);
        if (!onPed && ENTITY::IS_ENTITY_ATTACHED(obj)) {
            Entity parent = ENTITY::GET_ENTITY_ATTACHED_TO(obj);
            if (parent == ped) {
                onPed = true;
            } else if (game::exists(parent) && parent != obj) {
                onPed = (ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY(parent, ped) != FALSE)
                        || (ENTITY::GET_ENTITY_ATTACHED_TO(parent) == ped);
            }
        }
        if (onPed) restoreOne(obj);
    }
}

void restorePed(const Ped& ped) {
    if (!g_hidPed) return;
    Ped t = game::exists(ped) ? ped : g_hiddenPed;
    if (game::exists(t)) {
        ENTITY::RESET_ENTITY_ALPHA(t);
        if (!player::state().invisible) ENTITY::SET_ENTITY_VISIBLE(t, TRUE);
        keepHeldPropsVisible(t);
    }
    g_hidPed = false;
    g_hidPedMode = -1;
    g_hiddenPed = Ped{};
}

void applyPedHide(const Ped& ped) {
    if (g_hidPed && g_hiddenPed.valid() && g_hiddenPed != ped) restorePed(g_hiddenPed);
    if (g_cfg.charHideMode == int(HideMode::ShowOriginal)) { restorePed(ped); return; }
    if (g_cfg.charHideMode == int(HideMode::Invisible)) {
        // Preferred mode for GTA VI weapons: ped alpha stays 255 (no zero-alpha inheritance
        // onto attached firearms!), ped body is hidden via SET_ENTITY_VISIBLE(FALSE), and
        // SET_PED_CURRENT_WEAPON_VISIBLE(TRUE) keeps held guns 100% visible!
        // Never call FORCE_PED_AI_AND_ANIMATION_UPDATE per-frame on the local player ped:
        // stepping AI+animation a second time per tick doubles animation speed and throws
        // the camera on jumps, climbs, and animation transitions.
        if (ENTITY::GET_ENTITY_ALPHA(ped) != 255) ENTITY::RESET_ENTITY_ALPHA(ped);
        if (ENTITY::IS_ENTITY_VISIBLE(ped)) ENTITY::SET_ENTITY_VISIBLE(ped, FALSE);
    } else {
        if (g_hidPedMode == int(HideMode::Invisible) && !player::state().invisible)
            ENTITY::SET_ENTITY_VISIBLE(ped, TRUE);
        if (ENTITY::GET_ENTITY_ALPHA(ped) != 0) {
            ENTITY::SET_ENTITY_ALPHA(ped, 0, FALSE);
        }
    }
    keepHeldPropsVisible(ped);
    g_hidPed = true;
    g_hidPedMode = g_cfg.charHideMode;
    g_hiddenPed = ped;
}

void restoreVeh(const Vehicle& veh) {
    if (!g_hidVeh) return;
    Vehicle t = game::exists(veh) ? veh : g_hiddenVeh;
    if (game::exists(t)) {
        ENTITY::RESET_ENTITY_ALPHA(t);
        ENTITY::SET_ENTITY_VISIBLE(t, TRUE);
    }
    g_hidVeh = false;
    g_hidVehMode = -1;
    g_hiddenVeh = Vehicle{};
}

void applyVehHide(const Vehicle& veh) {
    if (g_hidVeh && g_hiddenVeh.valid() && g_hiddenVeh != veh) restoreVeh(g_hiddenVeh);
    if (!game::exists(veh) || g_cfg.vehHideMode == int(HideMode::ShowOriginal)) {
        restoreVeh(veh);
        return;
    }
    if (g_cfg.vehHideMode == int(HideMode::AlphaZero)) {
        if (g_hidVehMode == int(HideMode::Invisible)) ENTITY::SET_ENTITY_VISIBLE(veh, TRUE);
        ENTITY::SET_ENTITY_ALPHA(veh, 0, FALSE);
    } else {
        ENTITY::RESET_ENTITY_ALPHA(veh);
        ENTITY::SET_ENTITY_VISIBLE(veh, FALSE);
    }
    g_hidVeh = true;
    g_hidVehMode = g_cfg.vehHideMode;
    g_hiddenVeh = veh;
}

void unbindVehicle() {
    restoreVeh(g_boundVeh);
    if (g_spawnedFiatVeh.valid() && g_swappedGanado.valid()) {
        // When disabling 3D vehicle after auto-swapping Ganado, delete the temp compact chassis & restore Ganado!
        Vehicle tmp = g_spawnedFiatVeh;
        g_spawnedFiatVeh = Vehicle{};
        if (game::exists(tmp) && game::vehicle() != tmp) game::deleteEntity(tmp);
        restoreSwappedGanado();
    }
    g_boundVeh = Vehicle{};
    g_boundVehPtr = 0;
    g_vehGroundCalibrated = false;
    g_hasPrevVehPos = false;
    g_manualDoorsOpen = false;
}

void bindVehicle(const Vehicle& v) {
    if (!game::exists(v)) return;
    if (g_boundVeh.valid() && g_boundVeh != v) restoreVeh(g_boundVeh);
    g_boundVeh = v;
    g_vehGroundOffset = queryModelBottom(v);
    g_vehGroundCalibrated = false;
    g_hasPrevVehPos = false;
    g_prevVehSpeed = 0.f;
    g_manualDoorsOpen = false;
    vmods::Info vi{};
    if (vmods::inspect(v, &vi)) {
        g_boundVehPtr = vi.vehicle ? vi.vehicle : vi.entity;
    } else {
        g_boundVehPtr = 0;
    }
}

void swapGanadoToCompactFiat(const Vehicle& ganado) {
    if (g_spawningFiat || g_autoSwapTried || !game::exists(ganado)) return;
    g_spawningFiat = true;
    g_autoSwapTried = true;
    Vehicle orig = ganado;

    if (!jobs::post("Fiat 126 Bis 1:1 Hitbox", [orig] {
        CompactChoice ch = pickBestFiatChassis();
        if (!ch.key || !game::loadModel(ch.key, 6000)) {
            g_spawningFiat = false;
            return;
        }
        if (!game::exists(orig)) {
            game::releaseModel(ch.key);
            g_spawningFiat = false;
            return;
        }
        // Wait briefly if driveway physics/terrain is still settling right after load
        for (int i = 0; i < 20 && game::exists(orig); ++i) {
            Vector3 p = game::coords(orig);
            float probeZ = 0.f;
            if (game::groundZ(p, &probeZ) && std::fabs(p.z - probeZ) < 2.5f && ENTITY::GET_ENTITY_SPEED(orig) < 0.5f) {
                break;
            }
            WAIT(50);
        }
        if (!game::exists(orig)) {
            game::releaseModel(ch.key);
            g_spawningFiat = false;
            return;
        }

        Vector3 origPos = game::coords(orig);
        float h = game::heading(orig);
        float origBottom = queryModelBottom(orig);
        float futoBottom = queryModelBottomFromKey(ch.key);

        float baseZ = origPos.z - origBottom;
        float gz = 0.f;
        if (game::groundZ(origPos, &gz) && gz <= origPos.z + 0.5f && gz > origPos.z - origBottom - 2.5f) {
            baseZ = gz;
        }
        Vector3 spawnPos = game::vec(origPos.x, origPos.y, baseZ + futoBottom + 0.30f);
        Vector3 stashPos = game::vec(origPos.x, origPos.y, origPos.z + 45.0f);

        // Cleanly ghost, lock, freeze, and stash Jason's giant Ganado +45m straight up (above water,
        // zero driveway overlap, zero F-enter hijack!) BEFORE creating the compact Fiat chassis,
        // then WAIT so RAGE9 physics broadphase completely clears the driveway slot!
        g_swappedGanado = orig;
        g_swappedGanadoOrigPos = origPos;
        g_swappedGanadoOrigHeading = h;
        g_hasSwappedGanadoOrig = true;
        stashSwappedGanado(orig, stashPos);
        WAIT(120);
        // Re-assert stash once more after waiting in case driveway script touched it on load
        stashSwappedGanado(orig, stashPos);
        WAIT(40);

        Vector3 origAfter = game::exists(orig) ? game::coords(orig) : stashPos;
        float clearedDist = game::dist(origAfter, origPos);

        Vehicle v{};
        bool ok = game::createVehicle(ch.key, spawnPos, h, &v);
        game::releaseModel(ch.key);
        if (!ok || !game::exists(v)) {
            restoreSwappedGanado();
            g_spawningFiat = false;
            return;
        }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(v, game::vec(0.f, 0.f, 0.f));
        if (game::exists(orig) && game::nativeOk(0x7DDC3C721FC840F9ull)) {
            ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(v, orig, FALSE);
            ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(orig, v, FALSE);
        }
        g_spawnedFiatVeh = v;
        g_fiatSpawnPos = spawnPos;
        g_fiatSpawnHeading = h;
        g_fiatSpawnGroundZ = baseZ;
        g_fiatSpawnBottom = futoBottom;
        g_fiatWatchUntil = util::now() + 4.0;
        g_fiatRescues = 0;

        bindVehicle(v);
        applyVehHide(v);
        util::log("avatar3d: Ganado auto-swapped to compact 1:1 Fiat hitbox '%s' (%.2fx%.2fx%.2fm) at (%.1f,%.1f,%.2f) ground=%.2f origCleared=%.1fm",
                  ch.name, ch.w, ch.l, ch.h, spawnPos.x, spawnPos.y, spawnPos.z, baseZ, clearedDist);
        util::notify("Fiat 126 Bis hazır! (1:1 hitbox: %s %.1fx%.1fm)", ch.name, ch.w, ch.l);
        g_spawningFiat = false;
    })) {
        g_spawningFiat = false;
    }
}

void spawnCompactFiat() {
    if (g_spawningFiat) {
        util::notify("Fiat 126 Bis zaten çağrılıyor...");
        return;
    }
    g_spawningFiat = true;
    // Select fiat_126_bis.glb automatically if present
    for (size_t i = 0; i < g_vehGlbNames.size(); ++i) {
        if (util::lower(g_vehGlbNames[i]).find("fiat") != std::string::npos) {
            g_cfg.vehGlbIndex = int(i);
            ++g_vehGlbSeq;
            break;
        }
    }
    g_cfg.vehPreset = int(VehPreset::CustomGlb);
    save();
    ui::refresh();

    if (!jobs::post("Fiat 126 Bis", [] {
        CompactChoice ch = pickBestFiatChassis();
        if (!ch.key || !game::loadModel(ch.key, 6000)) {
            util::notify("Kompakt araç yüklenemedi (%s)", ch.name);
            g_spawningFiat = false;
            return;
        }
        Ped me = game::me();
        if (!game::exists(me)) {
            game::releaseModel(ch.key);
            g_spawningFiat = false;
            return;
        }
        Vector3 pos = game::offset(me, 0.f, 4.8f, 0.4f);
        float futoBottom = queryModelBottomFromKey(ch.key);
        float baseZ = game::coords(me).z - 1.0f;
        float gz = pos.z;
        if (game::groundZ(pos, &gz) && gz <= pos.z + 2.0f && gz > baseZ - 3.0f) {
            baseZ = gz;
        }
        pos.z = baseZ + futoBottom + 0.30f;
        float h = game::heading(me);
        Vehicle v{};
        bool ok = game::createVehicle(ch.key, pos, h, &v);
        game::releaseModel(ch.key);
        if (!ok || !game::exists(v)) {
            util::notify("Fiat 126 Bis oluşturulamadı");
            g_spawningFiat = false;
            return;
        }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(v, game::vec(0.f, 0.f, 0.f));
        g_spawnedFiatVeh = v;
        g_fiatSpawnPos = pos;
        g_fiatSpawnHeading = h;
        g_fiatSpawnGroundZ = baseZ;
        g_fiatSpawnBottom = futoBottom;
        g_fiatWatchUntil = util::now() + 4.0;
        g_fiatRescues = 0;

        bindVehicle(v);
        applyVehHide(v);
        util::notify("Fiat 126 Bis hazır! (1:1 hitbox: %s %.1fx%.1fm)", ch.name, ch.w, ch.l);
        g_spawningFiat = false;
    })) {
        g_spawningFiat = false;
    }
}

void copyPath(char* dst, size_t cap, const std::string& src) {
    size_t n = std::min(src.size(), cap - 1);
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

float wrapAngle(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

}  // namespace

Config& config() { return g_cfg; }

std::string statusLine() {
    if (!g_shared) return "Paylaşımlı bellek yok";
    if (g_shared->gpuHeartbeat != 0) {
        if (g_shared->gpuStatusText[0] != '\0') return std::string(g_shared->gpuStatusText);
        return util::fmt("larp-gpu D3D12 (%ux%u • %s)", g_shared->gpuWidth, g_shared->gpuHeight,
                         g_shared->gpuDepthOk ? "Depth OK" : "Depth Yok");
    }
    if (avatar3d_dx12::heartbeat() != 0) return std::string(avatar3d_dx12::statusText());
    return "Evrensel D3D12 bekleniyor";
}

std::string boneStatusLine() {
    if (!g_shared || (g_shared->gpuHeartbeat == 0 && avatar3d_dx12::heartbeat() == 0)) return "Bekleniyor";
    if (g_shared->gpuHeartbeat == 0) return "CANLI (Evrensel D3D12)";
    if (g_shared->gpuLiveBones >= 10)
        return util::fmt("CANLI (%u/17 • 0ms GPU)", g_shared->gpuLiveBones);
    return g_cfg.liveBones ? "Prosedürel (otomatik)" : "Prosedürel (seçili)";
}

void load() {
    ensureSharedMemory();
    avatar3d_dx12::ensureHooks();
    util::Ini ini;
    ini.load(util::dataDir() + L"avatar3d.ini");
    g_cfg.charPreset     = std::max(0, std::min(3, ini.geti("char_preset", 0)));
    // char_hide_v2 defaults to 1 (HideMode::Invisible + SET_PED_CURRENT_WEAPON_VISIBLE + FORCE_PED_AI_AND_ANIMATION_UPDATE)
    // so held firearms are NOT killed by RAGE9's zero-alpha inheritance on CPed!
    g_cfg.charHideMode   = std::max(0, std::min(2, ini.geti("char_hide_v2", 1)));
    g_cfg.charScale      = std::max(0.4f, std::min(2.5f, ini.getf("char_scale", 1.0f)));
    g_cfg.charZOffset    = std::max(-0.5f, std::min(0.5f, ini.getf("char_z_offset", 0.0f)));
    g_cfg.charGlbIndex   = std::max(0, ini.geti("char_glb_index", 0));
    g_cfg.vehPreset      = std::max(0, std::min(1, ini.geti("veh_preset", 0)));
    // Use veh_hide_v2 defaulting to 1 (Invisible) so attached vehicle props (e.g. Ganado toolbox) never poke out!
    g_cfg.vehHideMode    = std::max(0, std::min(2, ini.geti("veh_hide_v2", 1)));
    g_cfg.vehTargetMode  = std::max(0, std::min(1, ini.geti("veh_target_mode", 0)));
    g_cfg.vehScale       = std::max(0.4f, std::min(2.5f, ini.getf("veh_scale", 1.0f)));
    g_cfg.vehZOffset     = std::max(-0.8f, std::min(0.8f, ini.getf("veh_z_offset", 0.0f)));
    g_cfg.vehGlbIndex    = std::max(0, ini.geti("veh_glb_index", 0));
    g_cfg.liveBones      = ini.geti("live_bones", 1) != 0;
    g_cfg.groundShadow   = ini.geti("ground_shadow", 1) != 0;
    g_cfg.depthOcclusion = ini.geti("depth_occlusion", 1) != 0;
    for (int i = 0; i < kJointCount; ++i) g_cachedBoneIdx[i] = -1;
    scanAllModels();
}

void save() {
    util::Ini ini;
    ini.seti("char_preset", g_cfg.charPreset);
    ini.seti("char_hide_v2", g_cfg.charHideMode);
    ini.setf("char_scale", g_cfg.charScale);
    ini.setf("char_z_offset", g_cfg.charZOffset);
    ini.seti("char_glb_index", g_cfg.charGlbIndex);
    ini.seti("veh_preset", g_cfg.vehPreset);
    ini.seti("veh_hide_v2", g_cfg.vehHideMode);
    ini.seti("veh_target_mode", g_cfg.vehTargetMode);
    ini.setf("veh_scale", g_cfg.vehScale);
    ini.setf("veh_z_offset", g_cfg.vehZOffset);
    ini.seti("veh_glb_index", g_cfg.vehGlbIndex);
    ini.seti("live_bones", g_cfg.liveBones ? 1 : 0);
    ini.seti("ground_shadow", g_cfg.groundShadow ? 1 : 0);
    ini.seti("depth_occlusion", g_cfg.depthOcclusion ? 1 : 0);
    ini.save(util::dataDir() + L"avatar3d.ini", "# Cron Özel 3D Karakter & Araç ayarları\n");
}

void recoverAfterReload() {
    Ped p = game::me();
    if (game::exists(p) && g_cfg.charPreset == 0) ENTITY::RESET_ENTITY_ALPHA(p);
    Vehicle v = game::vehicle();
    if (game::exists(v) && g_cfg.vehPreset == 0) {
        ENTITY::RESET_ENTITY_ALPHA(v);
        ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
    }
}

void shutdown(bool processTerminating) {
    avatar3d_dx12::shutdown(processTerminating);
    if (processTerminating) return;
    restorePed(game::me());
    unbindVehicle();
    restoreVeh(game::vehicle());
    if (g_propItemSet) {
        if (ITEMSET::IS_ITEMSET_VALID(g_propItemSet)) ITEMSET::DESTROY_ITEMSET(g_propItemSet);
        g_propItemSet = 0;
    }
    if (g_shared) {
        g_shared->flags = 0;
        g_shared->charPreset = 0;
        g_shared->vehPreset = 0;
        ++g_shared->seq;
        UnmapViewOfFile(g_shared);
        g_shared = nullptr;
    }
    if (g_mapHandle) {
        CloseHandle(g_mapHandle);
        g_mapHandle = nullptr;
    }
}

void tick(double now, float dt) {
    ensureSharedMemory();
    if (!g_shared) return;
    avatar3d_dx12::ensureHooks();
    const float safeDt = (dt > 0.0005f && dt < 0.25f) ? dt : (1.f / 30.f);

    Ped ped = game::me();
    Vehicle curVeh = game::vehicle();
    Vehicle enteringVeh{};
    bool gettingIn = false;
    if (game::exists(ped)) {
        gettingIn = (PED::IS_PED_GETTING_INTO_A_VEHICLE(ped) != FALSE);
        if (gettingIn) {
            enteringVeh = PED::GET_VEHICLE_PED_IS_ENTERING(ped, FALSE);
        }
    }

    const bool anyRendererLive = (g_shared->gpuHeartbeat != 0) || (avatar3d_dx12::heartbeat() != 0);

    // Track persistent bound vehicle:
    //  * TargetMode 0 ("Jason'ın Aracı"): automatically finds & replaces Jason's default '70 Ganado
    //    even while parked in the driveway before you ever enter it (other traffic cars stay normal!).
    //  * TargetMode 1 ("Bindiğim Her Araç"): replaces any vehicle you climb into, and keeps it parked on exit.
    const bool vehPresetOn = g_cfg.vehPreset != int(VehPreset::Off) && !ui::hidden();
    if (vehPresetOn) {
        if (g_cfg.vehTargetMode == 0) {
            if (game::exists(curVeh) && isJasonDefaultCar(curVeh)) {
                if (curVeh != g_boundVeh) bindVehicle(curVeh);
            } else if (!game::exists(g_boundVeh) && (g_tickCount % 20) == 0) {
                Vehicle jcar = findJasonCarNearby();
                if (game::exists(jcar)) {
                    bindVehicle(jcar);
                    util::log("avatar3d: Jason's default vehicle auto-replaced (model=0x%016llX, bottom=%.2fm)",
                              (unsigned long long)game::modelOf(jcar), g_vehGroundOffset);
                    // Automatically swap parked giant Ganado pickup -> exact compact Fiat hitbox chassis
                    // ONLY once larp-gpu 3D renderer heartbeat is confirmed live!
                    if (anyRendererLive && jcar != g_spawnedFiatVeh && !g_autoSwapTried && (!game::exists(curVeh) || curVeh != jcar)) {
                        swapGanadoToCompactFiat(jcar);
                    }
                }
            }
        } else {
            if (game::exists(curVeh)) {
                if (curVeh != g_boundVeh) bindVehicle(curVeh);
            } else if (gettingIn && game::exists(enteringVeh) && !game::exists(g_boundVeh)) {
                bindVehicle(enteringVeh);
            }
        }
        // Release bound vehicle only if deleted or player walked >120 m away
        if (g_boundVeh.valid()) {
            if (!game::exists(g_boundVeh)) {
                unbindVehicle();
            } else if (game::exists(ped) && (!game::exists(curVeh) || curVeh != g_boundVeh)) {
                if (game::dist(game::coords(ped), game::coords(g_boundVeh)) > 120.f) {
                    unbindVehicle();
                }
            }
        }
        // Keep swapped original Ganado strictly stashed +45m above, invisible, frozen, and non-colliding
        // so GTA VI's driveway/personal-vehicle script NEVER pops it back onto the Fiat!
        if (g_swappedGanado.valid() && game::exists(g_swappedGanado)) {
            if (game::exists(curVeh) && curVeh == g_swappedGanado) {
                restoreSwappedGanado();
                bindVehicle(curVeh);
            } else if (g_hasSwappedGanadoOrig) {
                if (ENTITY::IS_ENTITY_VISIBLE(g_swappedGanado)) ENTITY::SET_ENTITY_VISIBLE(g_swappedGanado, FALSE);
                if (ENTITY::GET_ENTITY_ALPHA(g_swappedGanado) != 0) ENTITY::SET_ENTITY_ALPHA(g_swappedGanado, 0, FALSE);
                if ((g_tickCount % 10) == 0) {
                    Vector3 stashPos = game::vec(g_swappedGanadoOrigPos.x, g_swappedGanadoOrigPos.y, g_swappedGanadoOrigPos.z + 45.0f);
                    stashSwappedGanado(g_swappedGanado, stashPos);
                    if (g_spawnedFiatVeh.valid() && game::exists(g_spawnedFiatVeh) && game::nativeOk(0x7DDC3C721FC840F9ull)) {
                        ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_spawnedFiatVeh, g_swappedGanado, FALSE);
                        ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_swappedGanado, g_spawnedFiatVeh, FALSE);
                    }
                }
            }
        }
        // Anti-sink watch (4.0s after spawn): if driveway collision streamed late and Fiat started dropping,
        // cleanly re-place it onto the fresh groundZ with zero velocity!
        if (now < g_fiatWatchUntil && g_spawnedFiatVeh.valid() && game::exists(g_spawnedFiatVeh)
            && (!game::exists(curVeh) || curVeh != g_spawnedFiatVeh)) {
            Vector3 at = game::coords(g_spawnedFiatVeh);
            if (at.z < g_fiatSpawnGroundZ - 0.15f && g_fiatRescues < 6) {
                float gz = g_fiatSpawnGroundZ;
                if (game::groundZ(g_fiatSpawnPos, &gz) && std::fabs(gz - g_fiatSpawnGroundZ) < 4.0f) {
                    g_fiatSpawnGroundZ = gz;
                }
                Vector3 fix = game::vec(g_fiatSpawnPos.x, g_fiatSpawnPos.y, g_fiatSpawnGroundZ + g_fiatSpawnBottom + 0.35f);
                game::teleport(g_spawnedFiatVeh, fix);
                ENTITY::SET_ENTITY_HEADING(g_spawnedFiatVeh, g_fiatSpawnHeading);
                ENTITY::SET_ENTITY_VELOCITY(g_spawnedFiatVeh, game::vec(0.f, 0.f, 0.f));
                ++g_fiatRescues;
                util::log("avatar3d: rescued Fiat from sinking (z=%.2f < ground=%.2f -> placed at z=%.2f, try #%d)",
                          at.z, g_fiatSpawnGroundZ, fix.z, g_fiatRescues);
            }
        }
    } else if (g_boundVeh.valid()) {
        unbindVehicle();
    }

    Vehicle activeVeh = (g_cfg.vehTargetMode == 0)
                            ? g_boundVeh
                            : (game::exists(curVeh) ? curVeh : g_boundVeh);
    const bool pedInActiveVeh = game::exists(curVeh) && (curVeh == activeVeh)
                                && (!game::exists(ped) || PED::IS_PED_SITTING_IN_ANY_VEHICLE(ped) != FALSE);
    const bool wantChar = g_cfg.charPreset != int(CharPreset::Off) && game::exists(ped) && !ui::hidden();
    const bool wantVeh  = vehPresetOn && game::exists(activeVeh);

    const bool usingPhone = wantChar && game::exists(ped)
                            && game::nativeOk(0x7D0DA88AD501AD08ull)
                            && (PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(ped, FALSE) != FALSE);
    if (anyRendererLive) {
        g_noBridgeTicks = 0;
        if (wantChar) applyPedHide(ped);
        else restorePed(ped);

        if (wantVeh) applyVehHide(activeVeh);
        else restoreVeh(activeVeh);
    } else {
        // Never turn the player/car invisible while neither Tier 1 nor Tier 2 rendered yet!
        restorePed(ped);
        restoreVeh(activeVeh);
        if ((wantChar || wantVeh) && !g_warnedNoGpuBridge) {
            ++g_noBridgeTicks;
            if (g_noBridgeTicks >= 180u) {
                g_warnedNoGpuBridge = true;
                util::log("avatar3d: no Tier 1/Tier 2 D3D12 renderer heartbeat after 180 ticks (%s)", avatar3d_dx12::statusText());
            }
        }
    }

    if (!wantChar && !wantVeh) {
        avatar3d_dx12::updateInput(avatar3d_dx12::FrameInput{});
        if (g_shared->flags != 0) {
            g_shared->flags = 0;
            g_shared->charPreset = 0;
            g_shared->vehPreset = 0;
            ++g_shared->seq;
        }
        g_wasInVeh = false;
        return;
    }

    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    uint64_t pedPtr = 0, vehPtr = 0;
    if (base && getGameVersion() == KEROSENE_GAME_BUILD) {
        safeReadU64(base + kRvaLocalPlayerPed, pedPtr);
        if (game::exists(curVeh) && curVeh == activeVeh) {
            safeReadU64(base + kRvaCurrentVehicle, vehPtr);
        }
    }
    if (wantVeh) {
        if (vehPtr == 0) {
            if (activeVeh == g_boundVeh && g_boundVehPtr >= 0x10000) {
                vehPtr = g_boundVehPtr;
            } else {
                vmods::Info vi{};
                if (vmods::inspect(activeVeh, &vi)) {
                    vehPtr = vi.vehicle ? vi.vehicle : vi.entity;
                    if (activeVeh == g_boundVeh) g_boundVehPtr = vehPtr;
                }
            }
        } else if (activeVeh == g_boundVeh) {
            g_boundVehPtr = vehPtr;
        }
    }

    // Re-resolve skeleton pointer & 17 bone indices ONLY when ped changes (or every 30 ticks if 0)
    ++g_tickCount;
    const bool pedChanged = (ped != g_cachedPed) || (pedPtr != g_cachedPedPtr);
    if (wantChar && (pedChanged || (g_cachedSkelPtr == 0 && (g_tickCount % 30) == 1))) {
        g_cachedPed = ped;
        g_cachedPedPtr = pedPtr;
        g_cachedSkelPtr = resolveSkelPtrSeh(base, pedPtr);
        for (int i = 0; i < kJointCount; ++i) {
            g_cachedBoneIdx[i] = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(ped, int(util::joaat(kBoneNames[i])));
        }
    }

    if ((g_tickCount % 4) == 0 && game::exists(ped)) {
        Vector3 c = game::coords(ped);
        float gz = c.z - 0.98f;
        g_hasGroundZ = game::groundZ(c, &gz) && std::fabs((c.z - 0.98f) - gz) < 1.2f;
        if (g_hasGroundZ) g_cachedGroundZ = gz;
    }

    // Live action bitmask (weapon aiming/shooting, phone/item interaction, melee combat)
    // so Recep's arms & torso track real GTA VI hands, phone, firearms, and punches 1:1!
    uint32_t pedActionMask = 0u;
    if (wantChar && game::exists(ped) && !pedInActiveVeh) {
        Entity weap0 = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, 0);
        Entity weap1 = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, 1);
        if (game::exists(weap0) || game::exists(weap1)
            || (PLAYER::IS_PLAYER_FREE_AIMING(game::player()) != FALSE)
            || (PED::IS_PED_SHOOTING(ped) != FALSE)) {
            pedActionMask |= 1u;  // armed / aiming / shooting
        }
        if (usingPhone
            || (game::nativeOk(0x0742F4121381B7F0ull) && TASK::IS_PED_RUNNING_TASK_ITEM_INTERACTION(ped, FALSE) != FALSE)) {
            pedActionMask |= 2u;  // smartphone / held prop interaction
        }
        if ((game::nativeOk(0xE152AEA6B1DF64D3ull) && PED::IS_PED_IN_MELEE_COMBAT(ped) != FALSE)
            || (game::nativeOk(0x72CA8A3B6BECD283ull) && PED::IS_PED_RUNNING_MELEE_TASK(ped) != FALSE)) {
            pedActionMask |= 4u;  // melee / hand-to-hand combat
        }
        if (gettingIn || now < g_exitDoorUntil) {
            pedActionMask |= 8u;  // entering / exiting vehicle (clamp torso & backward arm bend!)
        }
    }

    // Live vehicle physics telemetry: exact ground height, signed speed, accel, steering, doors & lights!
    float vehSpeed = 0.f;
    float vehSteer = 0.f;
    float vehAccel = 0.f;
    float doorFL = 0.f;
    float doorFR = 0.f;
    uint32_t vehLights = 0u;
    int hr = CLOCK::GET_CLOCK_HOURS(), mn = CLOCK::GET_CLOCK_MINUTES();
    float clockHours = float(hr) + float(mn) / 60.f;

    if (wantVeh && game::exists(activeVeh)) {
        Vector3 vpos = game::coords(activeVeh);
        Vector3 vfwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(activeVeh);
        float vh = game::heading(activeVeh);

        // Live exact tire-bottom grounding when vehicle sits on all wheels!
        if ((g_tickCount % 3) == 0 && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(activeVeh) != FALSE) {
            float vgz = vpos.z - g_vehGroundOffset;
            if (game::groundZ(vpos, &vgz)) {
                float measured = vpos.z - vgz;
                if (measured > 0.20f && measured < 1.35f) {
                    if (!g_vehGroundCalibrated) {
                        g_vehGroundOffset = measured;
                        g_vehGroundCalibrated = true;
                    } else {
                        g_vehGroundOffset += (measured - g_vehGroundOffset) * 0.15f;
                    }
                }
            }
        }

        // Signed forward/reverse velocity + longitudinal acceleration
        float rawSpeed = ENTITY::GET_ENTITY_SPEED(activeVeh);
        if (g_hasPrevVehPos) {
            float dx = (vpos.x - g_prevVehPos.x) / safeDt;
            float dy = (vpos.y - g_prevVehPos.y) / safeDt;
            float dz = (vpos.z - g_prevVehPos.z) / safeDt;
            float dotFwd = dx * vfwd.x + dy * vfwd.y + dz * vfwd.z;
            vehSpeed = (rawSpeed > 0.08f) ? ((dotFwd >= 0.f) ? rawSpeed : -rawSpeed) : 0.f;
            vehAccel = std::max(-20.f, std::min(20.f, (vehSpeed - g_prevVehSpeed) / safeDt));

            float dh = wrapAngle(vh - g_prevVehHeading) / safeDt;
            if (std::fabs(vehSpeed) > 0.6f) {
                float sign = (vehSpeed >= 0.f) ? 1.f : -1.f;
                vehSteer = std::max(-1.f, std::min(1.f, (dh * sign) * 0.45f));
            }
        }
        g_prevVehPos = vpos;
        g_prevVehHeading = vh;
        g_prevVehSpeed = vehSpeed;
        g_hasPrevVehPos = true;

        // Instant keyboard steering response (works even at 0 km/h while sitting in driver seat!)
        bool keyA = (GetAsyncKeyState('A') & 0x8000) != 0;
        bool keyD = (GetAsyncKeyState('D') & 0x8000) != 0;
        bool keyS = (GetAsyncKeyState('S') & 0x8000) != 0;
        bool keySpace = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        if (pedInActiveVeh) {
            if (keyA && !keyD) vehSteer = 1.0f;
            else if (keyD && !keyA) vehSteer = -1.0f;
        }

        // Live door animations: native door state + enter/exit sync + manual test toggle!
        if (g_wasInVeh && !pedInActiveVeh) {
            g_exitDoorUntil = now + 1.25;
        }
        g_wasInVeh = pedInActiveVeh;

        if (g_manualDoorsOpen) {
            doorFL = 1.0f;
            doorFR = 1.0f;
        } else {
            if (VEHICLE::IS_VEHICLE_DOOR_FULLY_OPEN(activeVeh, 0) != FALSE) doorFL = 1.0f;
            if (VEHICLE::IS_VEHICLE_DOOR_FULLY_OPEN(activeVeh, 1) != FALSE) doorFR = 1.0f;
            // Swing appropriate door open smoothly while Recep walks up and climbs into the Fiat!
            if (gettingIn && enteringVeh == activeVeh && game::exists(ped)) {
                Vector3 dp = game::coords(ped);
                float rx = vfwd.y, ry = -vfwd.x; // RAGE vehicle +X right vector
                float side = (dp.x - vpos.x) * rx + (dp.y - vpos.y) * ry;
                if (side > 0.25f) doorFR = 1.0f;
                else doorFL = 1.0f;
            }
            // Swing driver door open while stepping out of the Fiat!
            if (now < g_exitDoorUntil && !pedInActiveVeh) {
                doorFL = 1.0f;
            }
        }

        // Live headlights (dusk/night) & brake lights (braking, handbrake, or strong decel)
        if (clockHours < 6.4f || clockHours > 18.6f) vehLights |= kVehLightHead;
        if (pedInActiveVeh && ((keyS && vehSpeed > 0.4f) || keySpace || vehAccel < -3.0f)) {
            vehLights |= kVehLightBrake;
        }
        if (vehSpeed < -0.35f) vehLights |= kVehLightRev;
    } else {
        g_wasInVeh = false;
    }

    uint32_t flags = 0;
    if (wantChar) flags |= kFlagCharActive;
    if (wantVeh)  flags |= kFlagVehActive;
    if (g_cfg.liveBones)      flags |= kFlagLiveBones;
    if (g_cfg.groundShadow)   flags |= kFlagGroundShadow;
    if (g_cfg.depthOcclusion) flags |= kFlagDepthOcclusion;

    g_shared->charPreset  = g_cfg.charPreset;
    g_shared->charScale   = g_cfg.charScale;
    g_shared->charZOffset = g_cfg.charZOffset;
    g_shared->charGlbSeq  = g_charGlbSeq;

    g_shared->vehPreset   = g_cfg.vehPreset;
    g_shared->vehScale    = g_cfg.vehScale;
    g_shared->vehZOffset  = g_cfg.vehZOffset;
    g_shared->vehGlbSeq   = g_vehGlbSeq;

    g_shared->pedPtr  = pedPtr;
    g_shared->skelPtr = g_cachedSkelPtr;
    g_shared->vehPtr  = vehPtr;
    for (int i = 0; i < kJointCount; ++i) g_shared->boneIdx[i] = g_cachedBoneIdx[i];

    g_shared->clockHours      = clockHours;
    g_shared->pedSpeed        = game::exists(ped) ? ENTITY::GET_ENTITY_SPEED(ped) : 0.f;
    g_shared->pedInAir        = (game::exists(ped) && ENTITY::IS_ENTITY_IN_AIR(ped) != FALSE) ? 1u : 0u;
    g_shared->pedInVeh        = pedInActiveVeh ? 1u : 0u;
    g_shared->groundZ         = g_cachedGroundZ;
    g_shared->hasGroundZ      = g_hasGroundZ ? 1u : 0u;
    g_shared->vehSpeed        = vehSpeed;
    g_shared->vehSteer        = vehSteer;
    g_shared->vehDoorFL       = doorFL;
    g_shared->vehDoorFR       = doorFR;
    g_shared->vehGroundOffset = g_vehGroundOffset;
    g_shared->vehLights       = vehLights;
    g_shared->pedAiming       = pedActionMask;
    g_shared->vehAccel        = vehAccel;

    if (!g_charGlbPaths.empty() && g_cfg.charGlbIndex < int(g_charGlbPaths.size()))
        copyPath(g_shared->charGlbPath, sizeof(g_shared->charGlbPath), g_charGlbPaths[size_t(g_cfg.charGlbIndex)]);
    else
        g_shared->charGlbPath[0] = '\0';

    if (!g_vehGlbPaths.empty() && g_cfg.vehGlbIndex < int(g_vehGlbPaths.size()))
        copyPath(g_shared->vehGlbPath, sizeof(g_shared->vehGlbPath), g_vehGlbPaths[size_t(g_cfg.vehGlbIndex)]);
    else
        g_shared->vehGlbPath[0] = '\0';

    g_shared->flags = flags;
    ++g_shared->seq;

    avatar3d_dx12::FrameInput dxIn{};
    dxIn.flags = flags;
    dxIn.charPreset = g_cfg.charPreset;
    dxIn.charScale = g_cfg.charScale;
    dxIn.charZOffset = g_cfg.charZOffset;
    dxIn.charGlbSeq = g_charGlbSeq;
    dxIn.vehPreset = g_cfg.vehPreset;
    dxIn.vehScale = g_cfg.vehScale;
    dxIn.vehZOffset = g_cfg.vehZOffset;
    dxIn.vehGlbSeq = g_vehGlbSeq;
    dxIn.gameBase = base;
    dxIn.pedPtr = pedPtr;
    dxIn.skelPtr = g_cachedSkelPtr;
    dxIn.vehPtr = vehPtr;
    for (int i = 0; i < kJointCount; ++i) dxIn.boneIdx[i] = g_cachedBoneIdx[i];
    dxIn.clockHours = g_shared->clockHours;
    dxIn.pedSpeed = g_shared->pedSpeed;
    dxIn.pedInAir = g_shared->pedInAir;
    dxIn.pedInVeh = g_shared->pedInVeh;
    dxIn.groundZ = g_shared->groundZ;
    dxIn.hasGroundZ = g_shared->hasGroundZ;
    dxIn.vehSpeed = g_shared->vehSpeed;
    dxIn.vehSteer = g_shared->vehSteer;
    dxIn.vehDoorFL = g_shared->vehDoorFL;
    dxIn.vehDoorFR = g_shared->vehDoorFR;
    dxIn.vehGroundOffset = g_shared->vehGroundOffset;
    dxIn.vehLights = g_shared->vehLights;
    dxIn.pedActionMask = g_shared->pedAiming;
    dxIn.vehAccel = g_shared->vehAccel;
    dxIn.gpuBridgeHeartbeat = g_shared->gpuHeartbeat;
    dxIn.pauseOrFadedOut = ui::hidden() || (CAM::IS_SCREEN_FADED_OUT() != FALSE);
    std::memcpy(dxIn.charGlbPath, g_shared->charGlbPath, sizeof(dxIn.charGlbPath));
    std::memcpy(dxIn.vehGlbPath, g_shared->vehGlbPath, sizeof(dxIn.vehGlbPath));
    avatar3d_dx12::updateInput(dxIn);
}

int buildMenu() {
    const int id = ui::create("Özel 3D Karakter & Araç", "player");
    ui::get(id).rebuild = [](ui::Menu& m) {
        m.items.clear();
        m.list("3D Karakter", &g_cfg.charPreset,
               {"Kapalı", "Minecraft Steve", "Roblox Noob", "Özel GLB"},
               "larp-gpu D3D12 motoru içinde çevre ışığına uyumlu 3D özel karakter çizer.",
               [] {
                   if (g_cfg.charPreset == 0) restorePed(game::me());
                   save();
                   ui::refresh();
               }).exp();

        if (!g_charGlbNames.empty()) {
            m.list("Karakter GLB", &g_cfg.charGlbIndex, g_charGlbNames,
                   "mods\\Cron\\models\\ içindeki .glb karakterini seç (örn. recep_ivedik.glb).",
                   [] { ++g_charGlbSeq; save(); });
        } else {
            m.info("Karakter GLB", "mods\\Cron\\models\\ içine .glb ekle.", [] { return std::string("Yok"); });
        }

        m.list("Orijinal Karakter", &g_cfg.charHideMode,
               {"Alpha 0", "Gizle + Silah (Önerilen)", "Göster"},
               "Gizle + Silah modu Jason'ı gizlerken eldeki silahları ve 60 FPS animasyonu korur.",
               [] { save(); });

        m.real("Karakter Boyutu", &g_cfg.charScale, 0.4f, 2.5f, 0.1f, "%.1fx",
               "Karakter ölçeğini canlı ayarla.", [] { save(); });

        m.real("Karakter Z Ayarı", &g_cfg.charZOffset, -0.50f, 0.50f, 0.02f, "%+.2f m",
               "Ayakların yere tam basması için yükseklik ayarı.", [] { save(); });

        m.action("Fiat 126 Bis Çağır (Kompakt 2 Kapı)",
                 "Fiat 126 Bis boyutuna birebir uyan kompakt 2 kapılı araç çağırır ve anında bağlar!",
                 spawnCompactFiat);

        m.list("3D Özel Araç", &g_cfg.vehPreset,
               {"Kapalı", "Özel GLB Araç"},
               "Jason'ın varsayılan aracını (veya bindiğin aracı) kapısı açılan, tekeri dönen kırmızı 34 KYA 45 Fiat 126 Bis ile değiştirir.",
               [] {
                   if (g_cfg.vehPreset == 0) unbindVehicle();
                   save();
                   ui::refresh();
               }).exp();

        m.list("Araç Değiştirme Hedefi", &g_cfg.vehTargetMode,
               {"Jason'ın Aracı (Ganado Oto)", "Bindiğim Her Araç"},
               "Jason'ın '70 Ganado aracını park halindeyken bile otomatik Fiat 126 Bis yapar; diğer trafik araçları normal kalır.",
               [] {
                   unbindVehicle();
                   save();
               });

        if (!g_vehGlbNames.empty()) {
            m.list("Araç GLB", &g_cfg.vehGlbIndex, g_vehGlbNames,
                   "mods\\Cron\\vehicles\\ içindeki .glb aracını seç (örn. fiat_126_bis.glb).",
                   [] { ++g_vehGlbSeq; save(); });
        } else {
            m.info("Araç GLB", "mods\\Cron\\vehicles\\ içine .glb ekle.", [] { return std::string("Yok"); });
        }

        m.toggle("Araç Kapılarını Aç/Kapat", &g_manualDoorsOpen,
                 "Fiat 126 Bis kapılarını manuel açıp iç mekanı incele (binip inerken otomatik açılır).",
                 [] {});

        m.list("Orijinal Araç", &g_cfg.vehHideMode,
               {"Alpha 0", "Tam Gizle (Önerilen)", "Göster"},
               "Tam Gizle orijinal kamyonet/araba ek parçalarını (alet kutusu vb.) tamamen saklar, fizik/ses tam çalışır.",
               [] { save(); });

        m.real("Araç Boyutu", &g_cfg.vehScale, 0.4f, 2.5f, 0.1f, "%.1fx",
               "Özel aracın boyutunu canlı ayarla.", [] { save(); });

        m.real("Araç Z Ayarı", &g_cfg.vehZOffset, -0.80f, 0.80f, 0.02f, "%+.2f m",
               "Tekerleklerin yola tam oturması için ince yükseklik ayarı (otomatik kalibre edilir).", [] { save(); });

        m.toggle("Duvar Arkası Gizleme", &g_cfg.depthOcclusion,
                 "GTA VI gerçek Scene Depth Buffer ile duvar/araba arkasına geçince gizler.",
                 [] { save(); });

        m.toggle("Canlı Kemik (0ms GPU)", &g_cfg.liveBones,
                 "GTA VI crSkeleton kemiklerini doğrudan GPU karesinde 0 ms gecikmeyle okur.",
                 [] { save(); });

        m.action("GLB Listesini Yenile",
                 "mods\\Cron\\models\\ ve vehicles\\ klasörlerini yeniden tarar.",
                 [] {
                     scanAllModels();
                     util::notify("Yenilendi: %d karakter, %d araç GLB", int(g_charGlbPaths.size()), int(g_vehGlbPaths.size()));
                     ui::refresh();
                 });

        m.info("Render Motoru", "larp-gpu D3D12 MRT PBR + IBL durumu.", statusLine);
        m.info("Kemik Takibi", "crSkeleton canlı okuma durumu.", boneStatusLine);
    };
    return id;
}

}  // namespace avatar3d
