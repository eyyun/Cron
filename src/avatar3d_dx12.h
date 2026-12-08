// Cron - Evrensel Motor-Bağımsız D3D12 3D Karakter & Araç Çizicisi (Katman 2 Yedek Motor).
// Standart (modifiyesiz) larp, Gimzzy, VIctory, darner ve foxhound sürümlerinde bile
// hiçbir .exe değişikliği gerektirmeden IDXGISwapChain::Present üzerinde doğrudan 3D GLB çizer.
// larp-gpu 3D köprüsü aktif olduğunda (gpuHeartbeat > 0) otomatik olarak Katman 1'e devreder.
#pragma once

#include <cstdint>

namespace avatar3d_dx12 {

// Mirror of avatar3d's LarpAvatarShared block (size 0x560) passed each script tick.
struct FrameInput {
    uint32_t flags = 0;
    int32_t  charPreset = 0;
    float    charScale = 1.0f;
    float    charZOffset = 0.0f;
    uint32_t charGlbSeq = 0;

    int32_t  vehPreset = 0;
    float    vehScale = 1.0f;
    float    vehZOffset = 0.0f;
    uint32_t vehGlbSeq = 0;

    uint64_t gameBase = 0;
    uint64_t pedPtr = 0;
    uint64_t skelPtr = 0;
    uint64_t vehPtr = 0;
    int32_t  boneIdx[17] = {};

    float    clockHours = 12.0f;
    float    pedSpeed = 0.0f;
    uint32_t pedInAir = 0;
    uint32_t pedInVeh = 0;
    float    groundZ = 0.0f;
    uint32_t hasGroundZ = 0;

    float    vehSpeed = 0.0f;
    float    vehSteer = 0.0f;
    float    vehDoorFL = 0.0f;
    float    vehDoorFR = 0.0f;
    float    vehGroundOffset = 0.44f;
    uint32_t vehLights = 0;
    uint32_t pedActionMask = 0;
    float    vehAccel = 0.0f;

    uint32_t gpuBridgeHeartbeat = 0; // >0 when larp-gpu Tier 1 renderer is active
    bool     pauseOrFadedOut = false;

    char     charGlbPath[512] = {};
    char     vehGlbPath[512] = {};
};

// Installs D3D12/DXGI hooks lazily (safe to call repeatedly; no-ops once installed).
void ensureHooks();

// Pushes latest script-thread telemetry & GLB selections into the Present thread state.
void updateInput(const FrameInput& in);

// Returns >0 once the built-in D3D12 hook has successfully rendered a 3D frame.
uint32_t heartbeat();

// Returns a short status string for Cron's menu diagnostics line.
const char* statusText();

// Unhooks DXGI/D3D12 and releases GPU objects (call on unload / detach).
void shutdown(bool processTerminating);

}  // namespace avatar3d_dx12
