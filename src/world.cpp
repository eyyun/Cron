// Kerosene - World controls, Time & Weather, Mission.
#include "kerosene.h"

namespace world {
namespace {
// ---- world ----
bool g_freeze = false, g_riot = false, g_riotPlayer = false, g_flee = false, g_noCops = false, g_keepClear = false;
bool g_spareMission = true;
int g_traffic = 4, g_peds = 4, g_gravity = 0, g_clearR = 1, g_clearWhat = 0;
const float kDensity[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
const char* const kDensityNames[] = {"Yok", "x0.25", "x0.5", "x0.75", "Normal", "x1.5", "x2"};
const float kClearR[] = {25.f, 50.f, 100.f, 250.f};
const char* const kClearNames[] = {"25 m", "50 m", "100 m", "250 m"};
const char* const kClearWhatNames[] = {"Her Şey", "Yayalar", "Araçlar"};
const char* const kGravity[] = {"Normal", "Düşük", "Çok Düşük", "Sıfır"};
// CLEAR_AREA takes (position, radius, flags) as in RDR2, whose known flag names include PROJECTILES 0x1,
// BROADCAST 0x80000 and AMBIENT_POPULATION 0x100000. Up to 0.9.0 Kerosene passed 0, and Clear Area did nothing
// visible in game. 0x0B5C0583 is the value gta6master (MIT) passes, taken from a reference trainer; it carries
// the ambient population and projectile bits. Not yet confirmed in game here: the sweep below does the work
// either way, with the deletion Kerosene's spawner already uses (tested).
constexpr int kClearAreaFlags = 0x0B5C0583;
std::vector<Entity> g_frozen;
std::vector<Ped> g_rioters;
double g_nextFreeze = 0, g_nextRiot = 0, g_nextKeepClear = 0;

// ---- what is around you ----
// GTA VI's nearby lists are short (yours holds about 16 entries), so a wide area is found the way Visuals finds it:
// your list, then the lists of up to `hops` peds found, then the people in the vehicles found. Every entry is
// checked to exist and to be within r of you.
struct Area {
    std::vector<Ped> peds;
    std::vector<Vehicle> vehs;
};

template <typename T>
void addOnce(std::vector<T>& v, const T& e, size_t cap) {
    if (!e.valid() || v.size() >= cap) return;
    for (const T& o : v)
        if (o == e) return;
    v.push_back(e);
}

int hopsFor(float r) { return r <= 30.f ? 4 : r <= 60.f ? 10 : r <= 120.f ? 20 : 40; }

Area gather(float r, size_t cap, int hops) {
    Area a;
    const Ped me = game::me();
    if (!game::exists(me)) return a;
    const Vector3 c = game::coords(me);
    const Vehicle mine = game::vehicle();
    auto within = [&](const Entity& e) { return game::exists(e) && game::dist(game::coords(e), c) <= r; };
    auto addPed = [&](const Ped& p) {
        if (p.valid() && p != me && within(p) && !PED::IS_PED_A_PLAYER(p)) addOnce(a.peds, p, cap);
    };
    auto addVeh = [&](const Vehicle& v) {
        if (v.valid() && v != mine && within(v)) addOnce(a.vehs, v, cap);
    };
    for (const Ped& p : game::nearbyPeds(r, int(cap))) addOnce(a.peds, p, cap);
    for (const Vehicle& v : game::nearbyVehicles(r, int(cap))) addOnce(a.vehs, v, cap);
    for (size_t i = 0; i < a.peds.size() && hops > 0 && a.peds.size() < cap; ++i, --hops) {
        const Ped src = a.peds[i];
        if (!game::exists(src)) continue;
        for (const Ped& p : game::pedsNear(src, 64)) addPed(p);
        for (const Vehicle& v : game::vehiclesNear(src, 32)) addVeh(v);
    }
    // Drivers and passengers: the nearby lists don't always carry the people in vehicles (seats -1..2, as Visuals).
    for (const Vehicle& v : a.vehs)
        for (int seat = -1; seat < 3; ++seat) addPed(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat));
    return a;
}

bool inVehicle(const Ped& p, const Vehicle& v) {
    if (!p.valid() || !game::exists(v)) return false;
    for (int seat = -1; seat < 3; ++seat)
        if (Entity(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat)) == p) return true;
    return false;
}

// Left alone by Clear Area, Freeze and Riot: you, your story character while you are another ped (hidden under
// you), your bodyguards and anyone riding with you.
bool yours(const Ped& p, const Vehicle& mine) {
    return p == game::me() || p == game::basePed() || PED::IS_PED_A_PLAYER(p) || bodyguards::isBodyguard(p) ||
           (mine.valid() && inVehicle(p, mine));
}

// A story mission's own character or vehicle. IS_ENTITY_A_MISSION_ENTITY can't tell: in game (2026-12-06) it was
// true for all 18 ordinary peds and vehicles around you, so GTA VI's ambient population is script-owned, and the
// game's CLEAR_AREA spared them all too. The population type tells: GTA V's ePopulationType has 7 = mission and
// 1-5 = the random kinds (permanent, parked, patrol, scenario, ambient). What Kerosene spawned is never one.
constexpr uint32_t kPopMission = 7;
bool storyMission(const Entity& e) {
    return g_spareMission && !game::spawnedByKerosene(e) && ENTITY::GET_ENTITY_POPULATION_TYPE(e) == kPopMission;
}

// For the log: how many of each population type, and how many say "mission entity" (one line per Clear Area).
std::string census(const std::vector<Entity>& all) {
    int types[16] = {}, other = 0, mission = 0, ours = 0;
    for (const Entity& e : all) {
        if (!game::exists(e)) continue;
        const uint32_t t = ENTITY::GET_ENTITY_POPULATION_TYPE(e);
        if (t < 16) ++types[t]; else ++other;
        mission += ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) ? 1 : 0;
        ours += game::spawnedByKerosene(e) ? 1 : 0;
    }
    std::string s = "population types";
    for (int t = 0; t < 16; ++t)
        if (types[t]) s += util::fmt(" %d:%d", t, types[t]);
    if (other) s += util::fmt(" other:%d", other);
    return s + util::fmt(", mission-entity flag %d, Kerosene's %d", mission, ours);
}

// ---- Clear Area ----
// Kept: you and yours (above), your current and last vehicle and, with Spare Story Missions on, a story mission's
// own peds and vehicles (storyMission). What you spawned with Kerosene goes too. A vehicle carrying a kept ped is
// kept with it.
struct Cleared {
    int peds = 0, vehs = 0, kept = 0;
};

Cleared clearArea(float r, int what, int hops, bool log = false) {
    Cleared out;
    const Ped me = game::me();
    if (!game::exists(me)) return out;
    const Vector3 c = game::coords(me);
    const Vehicle mine = game::vehicle();
    const Vehicle last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    const bool peds = what != 2, vehs = what != 1;
    // Found before the game's own clear, so what it removes is counted too.
    Area a = gather(r, 400, hops);
    if (log) {
        std::vector<Entity> all(a.peds.begin(), a.peds.end());
        all.insert(all.end(), a.vehs.begin(), a.vehs.end());
        util::log("world: clear %.0f m found %d peds, %d vehicles; %s", r, int(a.peds.size()), int(a.vehs.size()), census(all).c_str());
    }

    if (what == 0 && ui::settings.experimental) {
        MISC::CLEAR_AREA(c, r, kClearAreaFlags);
        FIRE::STOP_FIRE_IN_RANGE(c, r);
        GRAPHICS::REMOVE_DECALS_IN_RANGE(c, r);
    }

    auto keptPed = [&](const Ped& p) { return yours(p, mine) || storyMission(p); };
    std::vector<Vehicle> keptVehs;
    for (Vehicle v : a.vehs) {
        if (!game::exists(v)) continue;
        bool keep = v == mine || v == last || storyMission(v);
        for (int seat = -1; seat < 3 && !keep; ++seat) {
            const Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            keep = occ.valid() && game::exists(occ) && keptPed(occ);
        }
        if (keep) keptVehs.push_back(v);
    }
    auto inKeptVehicle = [&](const Ped& p) {
        for (const Vehicle& v : keptVehs)
            if (inVehicle(p, v)) return true;
        return false;
    };

    if (peds)
        for (Ped p : a.peds) {
            if (!game::exists(p)) { ++out.peds; continue; }  // the game's clear took it
            if (keptPed(p) || inKeptVehicle(p)) { ++out.kept; continue; }
            if (game::deleteEntity(p)) ++out.peds;
        }
    if (vehs)
        for (Vehicle v : a.vehs) {
            if (!game::exists(v)) { ++out.vehs; continue; }
            if (std::find(keptVehs.begin(), keptVehs.end(), v) != keptVehs.end()) { ++out.kept; continue; }
            // Its driver and passengers go with it (none of them is kept, or the vehicle would be), so nobody is
            // left standing in the road.
            for (int seat = -1; seat < 3; ++seat) {
                Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
                if (occ.valid() && game::exists(occ) && !PED::IS_PED_A_PLAYER(occ)) game::deleteEntity(occ);
            }
            if (game::deleteEntity(v)) ++out.vehs;
        }
    g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !game::exists(e); }), g_frozen.end());
    g_rioters.erase(std::remove_if(g_rioters.begin(), g_rioters.end(), [](const Ped& e) { return !game::exists(e); }), g_rioters.end());
    return out;
}

void clearNow() {
    const Cleared c = clearArea(kClearR[g_clearR], g_clearWhat, hopsFor(kClearR[g_clearR]), true);
    std::string kept = c.kept ? util::fmt(", %d korundu (senin veya görev)", c.kept) : std::string();
    if (g_clearWhat == 1) util::notify("%s temizlendi: %d yaya%s", kClearNames[g_clearR], c.peds, kept.c_str());
    else if (g_clearWhat == 2) util::notify("%s temizlendi: %d araç%s", kClearNames[g_clearR], c.vehs, kept.c_str());
    else util::notify("%s temizlendi: %d yaya, %d araç%s", kClearNames[g_clearR], c.peds, c.vehs, kept.c_str());
    if (c.peds + c.vehs == 0 && c.kept > 0 && g_spareMission)
        util::notify("Buradaki her şey görev nesnesi sayılıyor: temizlemek için Görevleri Koru'yu kapat");
    util::log("world: clear %s (%s): %d peds, %d vehicles removed, %d kept, game clear %s", kClearNames[g_clearR],
              kClearWhatNames[g_clearWhat], c.peds, c.vehs, c.kept,
              g_clearWhat == 0 && ui::settings.experimental ? "on" : "off");
}

// ---- time & weather ----
float g_speed = 1.0f;
int g_speedPreset = 0;
const float kSpeeds[] = {1.0f, 0.5f, 0.25f, 0.1f};
const char* const kSpeedNames[] = {"1.0x (normal)", "0.5x", "0.25x", "0.1x"};
int g_hour = 12, g_minute = 0;
bool g_clockFrozen = false, g_holdWeather = false;
int g_weather = 0, g_rain = 0;
double g_nextWeather = 0;
const char* const kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                                 "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const char* const kWeatherNames[] = {"Güneşli", "Açık", "Yüksek Basınç", "Parçalı Bulutlu", "Sisli", "Yoğun Sis", "Şiddetli Yağmur",
                                     "Gök Gürültülü Fırtına", "Şimşekli", "Tropikal Fırtına", "Kasırga"};
const float kRain[] = {0.0f, 0.25f, 0.5f, 1.0f};
const char* const kRainNames[] = {"Kapalı", "Hafif", "Orta", "Şiddetli"};

// ---- mission ----
double g_failArmed = 0;

void applyWeather() { MISC::SET_WEATHER_TYPE(util::joaat(kWeathers[g_weather]), TRUE, FALSE, TRUE, 0.0f, FALSE, FALSE); }

void unfreezeAll() {
    for (Entity& e : g_frozen)
        if (game::exists(e)) ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    g_frozen.clear();
}

void stopRiot() {
    for (Ped& p : g_rioters)
        if (game::exists(p)) {
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, FALSE);
            TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);
        }
    g_rioters.clear();
}

template <typename T>
std::vector<std::string> names(const T& arr) { return std::vector<std::string>(std::begin(arr), std::end(arr)); }
}  // namespace

void reset() {
    unfreezeAll();
    stopRiot();
    g_freeze = g_riot = g_flee = g_keepClear = false;
    g_traffic = g_peds = 4;  // the density natives are per frame: not calling them hands density back to the game
    if (g_noCops) { g_noCops = false; PED::SET_CREATE_RANDOM_COPS(TRUE); }
    if (g_gravity != 0) { g_gravity = 0; MISC::SET_GRAVITY_LEVEL(0); }
    if (std::fabs(g_speed - 1.f) > 0.001f) { g_speed = 1.f; MISC::SET_TIME_SCALE(1.0f); }
}

int buildWorld() {
    int id = ui::create("Dünya", "world");
    ui::get(id)
        .list("Temizleme Yarıçapı", &g_clearR, names(kClearNames), "Alanı Temizle ve Sürekli Temiz Tut mesafesi.")
        .list("Ne Temizlensin", &g_clearWhat, names(kClearWhatNames),
              "Her Şey: yayalar, araçlar ve (Deneysel açıksa) ateş/mermi/enkaz. Yayalar: sadece insanlar. Araçlar: araçlar ve içindekiler.")
        .action("Alanı Temizle",
                "Etrafındaki yayaları ve araçları siler (seni, korumalarını ve mevcut/son aracını korur).",
                [] { clearNow(); })
        .toggle("Hikaye Görevlerini Koru", &g_spareMission,
                "Hikaye görevine ait karakter ve araçlara dokunmaz, görevin bozulmasını önler.")
        .exp()
        .toggle("Alanı Sürekli Temiz Tut", &g_keepClear,
                "Sen hareket ederken her 1.5 saniyede bir etrafı sessizce temizler.")
        .toggle("Trafiği & Yayaları Dondur", &g_freeze,
                "Etrafındaki (80 m) tüm yaya ve araçları dondurur. Kapatınca hepsi çözülür.",
                [] { if (!g_freeze) unfreezeAll(); })
        .toggle("İsyan Modu (Riot)", &g_riot,
                "Etrafındaki yayalara silah verip birbirine saldırtır (korumaların hariç).",
                [] { if (!g_riot) stopRiot(); })
        .toggle("İsyancılar Sana da Saldırsın", &g_riotPlayer, "İsyancılar seni de hedef alabilir.")
        .list("Trafik Yoğunluğu", &g_traffic, names(kDensityNames),
              "Oyunun oluşturduğu yeni araç yoğunluğu.")
        .exp()
        .list("Yaya Yoğunluğu", &g_peds, names(kDensityNames),
              "Oyunun oluşturduğu yeni yaya yoğunluğu.")
        .exp()
        .toggle("Yayalar Senden Kaçsın", &g_flee, "Etraftaki tüm yayalar senden kaçar.")
        .exp()
        .toggle("Rastgele Polis Yok", &g_noCops,
                "Devriye polisleri oluşturulmaz (aranma yıldızında polis yine gelir).",
                [] { PED::SET_CREATE_RANDOM_COPS(g_noCops ? FALSE : TRUE); })
        .exp()
        .list("Yerçekimi", &g_gravity, names(kGravity), "Dünya yerçekimi seviyesi.",
              [] { MISC::SET_GRAVITY_LEVEL(g_gravity); })
        .exp()
        .action("Haritayı Aç (Sis Kaldır)",
                "Henüz mevcut değil: GTA VI 1.0.2.1'de harita sisini kaldıran native hash'i henüz bulunmadı.", {}).na();
    return id;
}

// Lab: `area R [FLAGS]` runs only the game's CLEAR_AREA with those flags (default Kerosene's) and logs how many of
// the peds and vehicles within R it removed, to settle which flags do what in game.
void labArea(float r, uint32_t flags) {
    const Ped me = game::me();
    if (!game::exists(me)) return util::log("lab: area: no player");
    Area a = gather(r, 400, hopsFor(r));
    std::vector<Entity> all(a.peds.begin(), a.peds.end());
    all.insert(all.end(), a.vehs.begin(), a.vehs.end());
    util::log("lab: area %.0f: %s", r, census(all).c_str());
    MISC::CLEAR_AREA(game::coords(me), r, int(flags));
    int peds = 0, vehs = 0;
    for (const Ped& p : a.peds) peds += !game::exists(p);
    for (const Vehicle& v : a.vehs) vehs += !game::exists(v);
    util::log("lab: area %.0f flags 0x%08X: %d of %d peds, %d of %d vehicles gone", r, flags, peds, int(a.peds.size()), vehs,
              int(a.vehs.size()));
}

int buildTime() {
    int id = ui::create("Zaman & Hava Durumu", "time_weather");
    ui::get(id)
        .list("Ağır Çekim Hazır Ayar", &g_speedPreset, names(kSpeedNames), "Oyun hızı hazır ayarları.", [] { g_speed = kSpeeds[g_speedPreset]; })
        .real("Oyun Hızı", &g_speed, 0.1f, 1.0f, 0.05f, "%.2fx", "Oyun hızını hassas ayarla.")
        .integer("Saat", &g_hour, 0, 23, 1, "%02d:00", "Günün saatini değiştir (kaydırdıkça anında değişir).",
                 [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .integer("Dakika", &g_minute, 0, 55, 5, ":%02d", "Dakikayı ince ayarla.", [] { CLOCK::SET_CLOCK_TIME(g_hour, g_minute, 0, FALSE); })
        .action("Sabah 07:00", "", [] { g_hour = 7; g_minute = 0; CLOCK::SET_CLOCK_TIME(7, 0, 0, FALSE); })
        .action("Öğle 12:00", "", [] { g_hour = 12; g_minute = 0; CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE); })
        .action("Gün Batımı 19:00", "", [] { g_hour = 19; g_minute = 0; CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE); })
        .action("Gece Yarısı 00:00", "", [] { g_hour = 0; g_minute = 0; CLOCK::SET_CLOCK_TIME(0, 0, 0, FALSE); })
        .toggle("Saati Dondur", &g_clockFrozen, "Zamanın ilerlemesini durdurur.", [] { CLOCK::PAUSE_CLOCK(g_clockFrozen ? TRUE : FALSE, FALSE); })
        .list("Hava Durumu", &g_weather, names(kWeatherNames), "Kaydırdıkça hava durumunu değiştirir.", [] { applyWeather(); })
        .toggle("Bu Havayı Sabitle", &g_holdWeather, "Oyunun havayı değiştirmemesi için her 5 saniyede bir yeniden uygular.")
        .action("Normal Havaya Dön", "Hava kontrolünü oyuna geri verir.", [] {
            g_holdWeather = false;
            MISC::CLEAR_WEATHER_TYPE_PERSIST();
        })
        .list("Yağmur Şiddeti", &g_rain, names(kRainNames), "Yağmur yoğunluğunu manuel ayarlar.", [] { MISC::SET_RAIN(kRain[g_rain]); });
    return id;
}

int buildMission() {
    int id = ui::create("Görev", "mission");
    ui::get(id)
        .action("Görevi Başarısız Say (Wasted)",
                "Aktif görevi bitirmek için karakteri öldürür (önce ölümsüzlük kapatılır) ve tekrar dene / atla ekranını açar. Onay için 2 kez bas.",
                [] {
                    double t = util::now();
                    if (t > g_failArmed) {
                        g_failArmed = t + 3.0;
                        return util::notify("Onaylamak için 3 sn içinde tekrar bas");
                    }
                    g_failArmed = 0;
                    player::State before = player::state();
                    player::state().god = false;
                    player::applyOffs(before);
                    ENTITY::SET_ENTITY_HEALTH(game::me(), 0, Entity{}, FALSE, FALSE);
                }).exp()
        .action("Görevi Doğrudan İptal Et", "Bu sürümde mevcut değil; yukarıdaki seçeneği kullan.", {}).na()
        .action("Sonraki Kontrol Noktasına Atla", "Bu sürümde mevcut değil.", {}).na();
    return id;
}

void tick(double now) {
    Ped me = game::me();
    if (!me.valid()) return;
    // Every frame. SET_TIME_SCALE is held while slowed (as ViceMenu does) and set back to 1.0 once.
    static bool s_slowed = false;
    if (std::fabs(g_speed - 1.f) > 0.001f) { MISC::SET_TIME_SCALE(g_speed); s_slowed = true; }
    else if (s_slowed) { MISC::SET_TIME_SCALE(1.0f); s_slowed = false; }

    if (g_traffic != 4) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_traffic]);
    }
    if (g_peds != 4) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);
        PED::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[g_peds]);  // as gta6master holds it too
    }
    if (g_flee) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(me);
    static double s_nextCops = 0;  // a switch, not a per-frame native: held every 0.75 s in case a script turns it back
    if (g_noCops && now >= s_nextCops) { s_nextCops = now + 0.75; PED::SET_CREATE_RANDOM_COPS(FALSE); }
    if (g_keepClear && now >= g_nextKeepClear) {
        g_nextKeepClear = now + 1.5;
        clearArea(kClearR[g_clearR], g_clearWhat, std::max(2, hopsFor(kClearR[g_clearR]) / 2));  // lighter: it repeats
    }

    if (g_holdWeather && now >= g_nextWeather) { g_nextWeather = now + 5.0; applyWeather(); }

    // Freeze traffic & peds: once a second, freeze whatever is new around you.
    if (g_freeze && now >= g_nextFreeze) {
        g_nextFreeze = now + 1.0;
        auto add = [](const Entity& e) {
            for (const Entity& f : g_frozen) if (f == e) return;
            ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
            g_frozen.push_back(e);
        };
        const Area a = gather(80.f, 96, 8);
        const Vehicle mine = game::vehicle();
        for (const Ped& p : a.peds)
            if (!yours(p, mine) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) add(p);
        for (const Vehicle& v : a.vehs) {
            bool carriesYours = false;
            for (int seat = -1; seat < 3 && !carriesYours; ++seat) {
                const Ped occ = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
                carriesYours = occ.valid() && game::exists(occ) && yours(occ, mine);
            }
            if (!carriesYours) add(v);
        }
        g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !game::exists(e); }), g_frozen.end());
    }
    // Riot: every 2 s, arm new peds and point each idle one at a random neighbour.
    if (g_riot && now >= g_nextRiot) {
        g_nextRiot = now + 2.0;
        std::vector<Ped> crowd;
        const Vehicle mine = game::vehicle();
        for (const Ped& p : gather(60.f, 32, 6).peds)
            if (crowd.size() < 24 && !yours(p, mine)) crowd.push_back(p);
        for (size_t i = 0; i < crowd.size(); ++i) {
            Ped p = crowd[i];
            if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
            bool known = false;
            for (const Ped& r : g_rioters) known = known || r == p;
            if (!known) {
                game::giveWeaponSet(p, int(i % 3));
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
                g_rioters.push_back(p);
            }
            Ped target;
            if (g_riotPlayer && rand() % 4 == 0) target = me;
            else if (crowd.size() > 1) target = crowd[(i + 1 + size_t(rand()) % (crowd.size() - 1)) % crowd.size()];
            if (target.valid() && target != p && !PED::IS_PED_IN_COMBAT(p, target)) TASK::TASK_COMBAT_PED(p, target, 0, 0, 0, 0);
        }
        g_rioters.erase(std::remove_if(g_rioters.begin(), g_rioters.end(), [](const Ped& e) { return !game::exists(e); }), g_rioters.end());
    }
}

}  // namespace world
