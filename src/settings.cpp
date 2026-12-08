// Kerosene - Menu settings, diagnostics, about. Settings live in Kerosene\settings.ini.
#include "kerosene.h"

extern bool g_unloaded;  // main.cpp

namespace settingsm {
namespace {
std::wstring path() { return util::dataDir() + L"settings.ini"; }
int g_waiting = -1;  // the hotkey waiting for a key press (Menu Settings > Hotkeys), or -1

struct NativeCheck { const char* feature; const char* name; uint64_t id; };
// The natives each feature group stands on, checked with nativeExists in the running game.
const NativeCheck kChecks[] = {
    {"Spawner", "spawnVehicle (ViceHook)", 0},
    {"Spawner", "IS_MODEL_A_VEHICLE", 0xD21824F5CAB09D98ull},
    {"Spawner", "SET_PED_INTO_VEHICLE", 0x61E3F9C208A4F29Dull},
    {"Spawner", "DELETE_VEHICLE", 0x73B58F071DF56F62ull},
    {"Vehicle", "SET_VEHICLE_FIXED", 0x562E51A9867EED7Dull},
    {"Vehicle", "SET_VEHICLE_CHEAT_POWER_INCREASE", 0xAD41E5E73182066Bull},
    {"Vehicle", "MODIFY_VEHICLE_TOP_SPEED", 0x8B353295CA526C73ull},
    {"Vehicle", "GET_ENTITY_SPEED (speedometer)", 0x5ACC207E04945AEFull},
    {"Model", "SET_PLAYER_MODEL", 0x895CEAF912BFC7FFull},
    {"Model", "IS_MODEL_A_PED", 0x292E82253C0F6216ull},
    {"Story", "_CREATE_PERSISTENT_CHARACTER", 0x9A7C26AEB0891C98ull},
    {"NPC", "GET_PED_NEARBY_PEDS", 0x8173B594DC070A03ull},
    {"NPC", "GET_CLOSEST_PED", 0x58807E9B3CC54789ull},
    {"NPC", "GET_SCREEN_COORD_FROM_WORLD_COORD", 0x3374F13934AF2850ull},
    {"NPC", "TASK_COMBAT_PED", 0xF8453B7B0E991B7Bull},
    {"NPC", "TASK_FLEE_PED", 0x9202831602BAE8A5ull},
    {"NPC", "_GIVE_WEAPON_COLLECTION_TO_PED", 0x338DA2FB7665FB50ull},
    {"Weapons", "VI_GIVE_ITEM_TO_PED_ASYNC", 0xF6B90B9A3B4F8493ull},
    {"Weapons", "IS_PED_CARRYING_WEAPON (loadouts)", 0x2BD74AAD0D65E791ull},
    {"Weapons", "_REMOVE_PED_WEAPONS_OF_TYPE (loadouts)", 0xEA2BB98924C11E6Cull},
    {"Freecam", "CREATE_CAMERA", 0x15B993B9A8320786ull},
    {"Freecam", "RENDER_SCRIPT_CAMS", 0x1B6BD1B0CCD7EE98ull},
    {"World", "SET_TIME_SCALE", 0xAF7AB7A9697D509Full},
    {"World", "SET_WEATHER_TYPE", 0x01F6A4A5A6E8B0E5ull},
    {"World", "CLEAR_AREA", 0x15882A4EC477D569ull},
};
}  // namespace

void load() {
    util::Ini ini;
    if (!ini.load(path())) return;
    ui::Settings& s = ui::settings;
    s.x = std::max(0.f, std::min(0.75f, ini.getf("menu_x", s.x)));
    s.y = std::max(0.f, std::min(0.40f, ini.getf("menu_y", s.y)));
    s.width = std::max(0.20f, std::min(0.34f, ini.getf("menu_width", s.width)));
    ui::reloadThemes();
    s.accent = std::max(0, std::min(ui::themeCount() - 1, ini.geti("accent", s.accent)));
    if (int t = ui::themeByFile(ini.get("theme_file")); t >= 0) s.accent = t;  // özel temalar dosya adıyla saklanır
    s.showLogo = ini.geti("show_logo", s.showLogo) != 0;
    s.snow = ini.geti("snow", s.snow) != 0;
    s.showHints = ini.geti("show_hints", s.showHints) != 0;
    s.pricedown = ini.geti("pricedown_headings", s.pricedown) != 0;
    s.textNudge = std::max(-0.3f, std::min(0.3f, ini.getf("text_nudge", s.textNudge)));
    s.experimental = ini.geti("experimental", s.experimental) != 0;
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
        const ui::Hotkey h = ui::Hotkey(i);
        const std::string v = util::lower(util::trim(ini.get(ui::hotkeyIniKey(h), "auto")));
        s.keys[i] = (v.empty() || v == "auto") ? 0 : ui::keyFromName(v);
        if (!s.keys[i] && !v.empty() && v != "auto")
            util::log("ayarlar: %s = %s kullanilabilir bir tus degil; %s kullaniliyor", ui::hotkeyIniKey(h), v.c_str(),
                      ui::keyName(ui::autoHotkey(h)).c_str());
    }
    for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
        const ui::Hotkey h = ui::Hotkey(i);
        std::string who;
        if (!s.keys[i] || !ui::reservedKey(s.keys[i], &who)) continue;
        const std::string was = ui::keyName(s.keys[i]);
        s.keys[i] = 0;
        util::log("ayarlar: %s = %s (%s icin ayrilmis); yerine %s kullaniliyor", ui::hotkeyIniKey(h), was.c_str(), who.c_str(),
                  ui::keyName(ui::hotkey(h)).c_str());
        util::toast("%s: %s (%s), yeni tuş: %s", ui::hotkeyLabel(h), was.c_str(), who.c_str(), ui::keyName(ui::hotkey(h)).c_str());
    }
    // Clean recording mode always starts off, so a fresh game never hides the menu's notifications.
}

void save() {
    util::Ini ini;
    ini.load(path());  // keep keys other modules store here (freecam_cam_hash)
    const ui::Settings& s = ui::settings;
    ini.setf("menu_x", s.x);
    ini.setf("menu_y", s.y);
    ini.setf("menu_width", s.width);
    ini.seti("accent", s.accent);
    ini.set("theme_file", ui::themeFile(s.accent));
    ini.seti("holiday_2026", 1);
    ini.seti("show_logo", s.showLogo);
    ini.seti("snow", s.snow);
    ini.seti("show_hints", s.showHints);
    ini.seti("pricedown_headings", s.pricedown);
    ini.setf("text_nudge", s.textNudge);
    ini.seti("experimental", s.experimental);
    for (int i = 0; i < int(ui::Hotkey::Count); ++i)
        ini.set(ui::hotkeyIniKey(ui::Hotkey(i)), s.keys[i] ? ui::keyName(s.keys[i]) : std::string("auto"));
    ini.save(path(), "# Cron ayarlari (menu tarafindan yazilir; oyun kapaliyken elle duzenlenebilir)\n"
                     "# Kisayollar (menu_key, clean_key, ghost_key, noclip_key, first_person_key): F1-F12, Home, End, Page Up/Down, Delete veya auto.\n");
}

int buildMenu() {
    int id = ui::create("Menü Ayarları", "menu_settings");
    int diag = ui::create("Tanılama", "diagnostics");
    int about = ui::create("Hakkında", "about");
    int keysM = ui::create("Kısayol Tuşları", "hotkeys");
    std::vector<std::string> accents = ui::themeNames();
    ui::Settings& s = ui::settings;
    auto persist = [] { save(); };

    ui::get(id)
        .real("Yatay Konum (X)", &s.x, 0.0f, 0.75f, 0.005f, "%.3f", "Menünün yatay konumu (0 = sol kenar). Otomatik kaydedilir.", persist)
        .real("Dikey Konum (Y)", &s.y, 0.0f, 0.40f, 0.005f, "%.3f", "Menünün dikey konumu (0 = üst kenar).", persist)
        .real("Menü Genişliği", &s.width, 0.20f, 0.34f, 0.005f, "%.3f", "Ekran genişliğine oranı.", persist)
        .list("Tema / Renk", &s.accent, accents, "Cron tema paletini seç (Cron Kırmızı, Cron Siber, Vice Neon, Gece Altını, Zümrüt, Kış Özel). "
              "Özel temalar için Cron\\themes klasörüne .ini dosyası bırakabilirsin (anında yenilenir).", persist)
        .action("Temaları Yenile", "Cron\\themes klasöründeki özel temaları yeniden tarar.", [] {
            int n = ui::reloadThemes();
            util::notify("%d özel tema bulundu", n);
        })
        .toggle("Logo Afişini Göster", &s.showLogo, "Üst kısımda Cron\\banner.png afişini veya çizili CRON başlığını gösterir.", persist)
        .toggle("Kar Efekti", &s.snow, "Kış Özel temasında (ve snow=1 özel temalarda) üst şeritte kar yağışı.", persist)
        .toggle("Alt Kısayol Çubuğu", &s.showHints, "Menünün altında tuş ipuçlarını gösterir.", persist)
        .toggle("Pricedown Başlıklar", &s.pricedown, "Başlıkları GTA Pricedown fontuyla çizer (Türkçe karakterler için kapalı / Segoe UI önerilir).", persist)
        .real("Metin Dikey Ayarı", &s.textNudge, -0.30f, 0.30f, 0.02f, "%+.2f", "Satır içi yazı hizası kayık görünürse yukarı/aşağı kaydırır.", persist)
        .toggle("Deneysel Özellikler", &s.experimental,
                "DENEY etiketli özellikler henüz oyunda tam doğrulanmamış native'leri kullanır. Kapalıysa kilitlenir.", persist)
        .toggle("Temiz Kayıt Modu", &s.cleanMode,
                "OBS / kayıt için: menü kapalıyken Cron ekrana hiçbir şey çizmez ve bildirim göstermez.")
        .link("Kısayol Tuşları", keysM, "Menü, Temiz Kayıt, Hayalet Gözlemci, Noclip ve Birinci Şahıs tuşlarını değiştir.")
        .link("Tanılama", diag, "Bu oyun sürümünün neleri desteklediğini canlı kontrol et.")
        .action("Veri Dosyalarını Yenile", "Cron klasöründeki vehicles.txt, peds.txt, bookmarks.txt ve locations.txt dosyalarını yeniden okur.", [] {
            models::load();
            bookmarks::load();
            locations::load();
            util::notify("Veri dosyaları yenilendi");
        })
        .action("Tüm Özellikleri Kapat", "Tüm aktif Cron efektlerini kapatır: oyuncu, dünya, görseller, NPC, serbest kamera, noclip.", [] {
            freecam::ghost(false);
            freecam::setActive(false);
            noclip::off();
            firstperson::off();
            player::reset();
            world::reset();
            visuals::reset();
            npc::reset();
            preview::clearNow();
            util::notify("Tüm Cron efektleri kapatıldı");
        })
        .action("Arayüzü Sıfırla", "Varsayılan konum, boyut ve Cron Kırmızı temasına döner.", [] {
            ui::Settings keep = ui::settings;
            ui::settings = ui::Settings{};
            ui::settings.experimental = keep.experimental;
            for (int i = 0; i < int(ui::Hotkey::Count); ++i) ui::settings.keys[i] = keep.keys[i];
            save();
            util::notify("Menü arayüzü sıfırlandı");
        })
        .action("Cron'u Devre Dışı Bırak", "Her şeyi kapatır ve oyun yeniden başlayana (veya Insert yenilemesine) kadar menü tuşunu yoksayar.", [] {
            freecam::ghost(false);
            freecam::setActive(false);
            noclip::off();
            firstperson::off();
            player::reset();
            world::reset();
            visuals::reset();
            npc::reset();
            preview::clearNow();
            ui::close();
            g_unloaded = true;
            util::notify("Cron devre dışı bırakıldı");
        })
        .link("Hakkında", about, "Sürüm, emeği geçenler ve lisanslar.");

    ui::get(keysM).rebuild = [](ui::Menu& m) {
        for (int i = 0; i < int(ui::Hotkey::Count); ++i) {
            const ui::Hotkey h = ui::Hotkey(i);
            m.action(ui::hotkeyLabel(h),
                     "Seç ve istediğin tuşa bas: F1-F12, Home, End, Page Up/Down, Delete, Numpad * / - +, Scroll Lock veya Pause. Esc iptal eder.",
                     [h] {
                         g_waiting = int(h);
                         ui::refresh();
                         ui::captureKey([h](int vk) {
                             g_waiting = -1;
                             if (!vk) {
                                 util::notify("%s değiştirilmedi", ui::hotkeyLabel(h));
                                 return ui::refresh();
                             }
                             std::string who;
                             if (ui::reservedKey(vk, &who)) {
                                 util::notify("%s (%s): başka bir tuş seç", ui::keyName(vk).c_str(), who.c_str());
                                 return ui::refresh();
                             }
                             int moved = -1;
                             for (int j = 0; j < int(ui::Hotkey::Count); ++j) {
                                 if (j == int(h) || ui::hotkey(ui::Hotkey(j)) != vk) continue;
                                 if (ui::settings.keys[j]) {
                                     util::notify("%s zaten %s için atanmış: önce onu değiştir", ui::keyName(vk).c_str(),
                                                  ui::hotkeyLabel(ui::Hotkey(j)));
                                     return ui::refresh();
                                 }
                                 moved = j;
                             }
                             ui::settings.keys[int(h)] = vk;
                             save();
                             if (moved >= 0)
                                 util::notify("%s: %s (%s -> %s oldu)", ui::hotkeyLabel(h), ui::keyName(vk).c_str(),
                                              ui::hotkeyLabel(ui::Hotkey(moved)), ui::keyName(ui::hotkey(ui::Hotkey(moved))).c_str());
                             else
                                 util::notify("%s: %s", ui::hotkeyLabel(h), ui::keyName(vk).c_str());
                             ui::refresh();
                         });
                     })
                .val([h] {
                    if (g_waiting == int(h) && ui::capturingKey()) return std::string("Bir tuşa bas...");
                    const std::string name = ui::keyName(ui::hotkey(h));
                    return ui::settings.keys[int(h)] ? name : name + " (oto)";
                });
        }
        m.action("Kısayolları Sıfırla", "Otomatik tuşlara dön: larp için F5 / F8 / F4 / F11 / F12; VIctory için F7 / F8 / F9 / F11 / F5.", [] {
                for (int& k : ui::settings.keys) k = 0;
                save();
                util::notify("Kısayollar sıfırlandı: %s / %s / %s / %s / %s", ui::keyName(ui::hotkey(ui::Hotkey::Menu)).c_str(),
                             ui::keyName(ui::hotkey(ui::Hotkey::CleanMode)).c_str(), ui::keyName(ui::hotkey(ui::Hotkey::Ghost)).c_str(),
                             ui::keyName(ui::hotkey(ui::Hotkey::Noclip)).c_str(), ui::keyName(ui::hotkey(ui::Hotkey::FirstPerson)).c_str());
                ui::refresh();
            })
            .info("Gamepad", "Kontrolcüde menü RB + Sol Ok (PlayStation: R1 + Sol Ok) ile açılır. Değiştirilemez.",
                  [] { return std::string("RB + Sol"); })
            .info("Emülatör", "Otomatik tuşlar buna göre seçilir: larp F2/F6/F7/F9/F10, darner F1-F3/F7/F8 kullanır.",
                  [] { return std::string(ui::layerName()); });
    };

    ui::get(diag).rebuild = [](ui::Menu& m) {
        m.info("Cron", "Eklenti sürümü.", [] { return std::string("v" KEROSENE_VERSION_STRING); })
            .info("Oyun Sürümü", "Cron " KEROSENE_GAME_BUILD_STR " üzerinde test edilmiştir.", [] {
                uint32_t v = getGameVersion();
                return v == KEROSENE_GAME_BUILD ? std::string(KEROSENE_GAME_BUILD_STR " (UYUMLU)") : util::fmt("%u (test edilmedi)", v);
            })
            .info("ViceHook", "Hook sürümü.", [] {
                uint32_t v = getHookVersion();
                return util::fmt("%u.%u.%u", (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
            })
            .info("Tek Kopya Kontrolü", "Aynı anda sadece bir kopyanın çalışmasını garanti eder, çift spawn hatasını önler.", [] { return instance::status(); })
            .info("Araç Modelleri", "Kabul edilen / kontrol edilen / listelenen.", [] {
                return util::fmt("%d / %d / %zu", models::accepted(models::VEHICLES), models::checked(models::VEHICLES), models::list(models::VEHICLES).size());
            })
            .info("Ped Modelleri", "Kabul edilen / kontrol edilen / listelenen.", [] {
                return util::fmt("%d / %d / %zu", models::accepted(models::PEDS), models::checked(models::PEDS), models::list(models::PEDS).size());
            })
            .info("Kamera Açı Birimi", "Oyundan otomatik öğrenilir.", [] { return std::string(game::rotIsDegrees() ? "derece" : "radyan"); })
            .info("Arka Plan İşi", "", [] { return jobs::busy() ? std::string(jobs::current()) : std::string("boşta"); })
            .info("Silah Taşıma Sınıfları", "Silah setlerinin uzun namlu/tabanca/yakın dövüş ayrımı.", [] {
                std::string why;
                return carry::supported(&why) ? std::string("oyundan okunuyor") : "silah grubuna göre (" + why + ")";
            });
        for (const NativeCheck& c : kChecks) {
            bool ok = c.id == 0 || game::nativeOk(c.id);
            m.info(util::fmt("%s: %s", c.feature, c.name), ok ? "Bu oyun sürümünde aktif." : "Bu oyun sürümünde BULUNAMADI.",
                   [ok] { return std::string(ok ? "aktif" : "EKSİK"); });
            if (!ok) m.na();
        }
    };

    ui::get(about)
        .info("Cron", "GTA VI için Türkçe & özel arayüzlü hikaye modu trainer menüsü (MIT).", [] { return std::string("v" KEROSENE_VERSION_STRING); })
        .info("Taban Proje", "ACDevkit/Kerosene v0.9.1-alpha tabanlıdır (MIT Lisansı): github.com/ACDevkit/Kerosene.")
        .info("Hedef Sürüm", "", [] { return std::string(KEROSENE_GAME_BUILD_STR); })
        .info("ViceHook", "Script hook, overlay ve araç oluşturma: github.com/0x000NULL/vicehook (MIT).")
        .info("GTA VI NativeDB", "Native isimleri ve imzaları: ScriptHook VI NativeDB (CC BY 4.0).")
        .info("Sadece Çevrimdışı", "Yalnızca hikaye modu içindir. Çevrimiçi oyuna asla dokunmaz.");
    return id;
}

}  // namespace settingsm
