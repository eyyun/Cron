// Cron - Özel 3D Karakter & Özel 3D Araç Denetleyicisi (larp-gpu D3D12 Motor İçi Köprüsü).
// Ayrı overlay penceresi kullanmaz; ayarları, canlı iskelet/araç işaretçilerini ve .glb yollarını
// Local\LarpAvatar3D_v1 paylaşımlı belleğiyle doğrudan larp.exe (larp-gpu) D3D12 hattına aktarır.
#pragma once

#include <cstdint>
#include <string>

namespace avatar3d {

enum class CharPreset : int {
    Off = 0,
    MinecraftSteve = 1,
    RobloxNoob = 2,
    CustomGlb = 3,
};

enum class VehPreset : int {
    Off = 0,
    CustomGlb = 1,
};

enum class HideMode : int {
    AlphaZero = 0,     // SET_ENTITY_ALPHA(0): iskelet & animasyon & sürüş fiziği tam çalışır
    Invisible = 1,     // SET_ENTITY_VISIBLE(FALSE): tam gizle
    ShowOriginal = 2,  // Orijinali gizleme (yan yana kıyasla)
};

struct Config {
    int charPreset = 0;      // CharPreset
    int charHideMode = 0;    // HideMode
    float charScale = 1.0f;  // 0.4 .. 2.5
    float charZOffset = 0.f; // -0.50 .. +0.50 m
    int charGlbIndex = 0;    // mods\Cron\models\*.glb

    int vehPreset = 0;       // VehPreset
    int vehHideMode = 1;     // HideMode::Invisible (hides attached props like truck toolboxes cleanly)
    int vehTargetMode = 0;   // 0 = Jason's '70 Ganado (+ spawned Fiat), 1 = Bindiğim Her Araç
    float vehScale = 1.0f;   // 0.4 .. 2.5
    float vehZOffset = 0.f;  // -0.80 .. +0.80 m
    int vehGlbIndex = 0;     // mods\Cron\vehicles\*.glb

    bool liveBones = true;
    bool groundShadow = true;
    bool depthOcclusion = true;
};

Config& config();

int buildMenu();
void load();
void save();
void tick(double now, float dt);
void recoverAfterReload();
void shutdown(bool processTerminating = false);

std::string statusLine();
std::string boneStatusLine();

}  // namespace avatar3d
