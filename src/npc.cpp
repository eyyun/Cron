// Kerosene - NPC Inspector (director mode).
//
// Selection: a scan of nearby peds (game::nearbyPeds: GET_PED_NEARBY_PEDS with its layout validated in
// game, or GET_CLOSEST_PED ring sampling), cycled with Next / Previous, or the ped you aim at
// (GET_ENTITY_PLAYER_IS_FREE_AIMING_AT, tested in game by ViceMenu).
// Marker: GTA VI has no script drawing natives, so the marker is drawn on ViceHook's overlay at the
// ped's head, projected with GET_SCREEN_COORD_FROM_WORLD_COORD (or Kerosene's own projection).
// Tasks: GTA VI added arguments to the task natives; the values used are the neutral ones (0 / -1) and
// are marked EXP until confirmed in game. Animations have no task native in this build (no TASK_PLAY_ANIM).
#include "kerosene.h"

namespace npc {
namespace {
bool g_scan = true, g_marker = true, g_lockTasks = true;
int g_radius = 40;
std::vector<Ped> g_list;
Ped g_sel;
double g_nextScan = 0;
int g_weaponSet = 0;
int g_scenario = 0;
std::vector<std::pair<std::string, uint32_t>> g_scenarios;  // Kerosene\scenarios.txt

int selIndex() {
    for (size_t i = 0; i < g_list.size(); ++i)
        if (g_list[i] == g_sel) return int(i);
    return -1;
}

void rescan() {
    g_list = game::nearbyPeds(float(g_radius), 64);
    if (game::exists(g_sel) && selIndex() < 0 && game::dist(game::coords(g_sel), game::coords(game::me())) < g_radius * 1.5f)
        g_list.insert(g_list.begin(), g_sel);  // keep the selection listed while it's near
}

void select(int dir) {
    rescan();
    if (g_list.empty()) { g_sel = Ped{}; return util::notify("No peds within %d m", g_radius); }
    int i = selIndex();
    i = i < 0 ? 0 : (i + dir + int(g_list.size())) % int(g_list.size());
    g_sel = g_list[size_t(i)];
}

bool needSel() {
    if (game::exists(g_sel)) return true;
    g_sel = Ped{};
    util::notify("Select a ped first (Next Ped, or aim at one and use Select Aimed Ped)");
    return false;
}

void hold(Ped p) {
    if (!g_lockTasks) return;
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);  // don't let ambient reactions cancel the task
    PED::SET_PED_KEEP_TASK(p, TRUE);
}

std::string selName() {
    if (!game::exists(g_sel)) return "none";
    return models::prettyName(peds::nameOf(game::modelOf(g_sel)));
}

void loadScenarios() {
    g_scenarios.clear();
    for (const std::string& raw : util::readLines(util::dataDir() + L"scenarios.txt")) {
        std::string l = util::trim(raw);
        if (l.empty() || l[0] == '#') continue;
        // "Label|0xHASH" or "Label|scenario_name" or just "scenario_name"
        std::vector<std::string> p = util::split(l, '|');
        std::string label = util::trim(p[0]), v = util::trim(p.size() > 1 ? p[1] : p[0]);
        uint32_t h = (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? uint32_t(strtoul(v.c_str(), nullptr, 16))
                                                                                   : util::joaat(v.c_str());
        g_scenarios.emplace_back(label, h);
    }
}

void swapAppearance(int dir) {
    if (!needSel()) return;
    uint64_t key = game::modelOf(g_sel), next = 0;
    std::string name;
    if (!peds::outfitVariant(key, dir, &next, &name))
        return util::notify("No other outfit variant of %s is known", peds::nameOf(key).c_str());
    Ped old = g_sel;
    std::string pretty = models::prettyName(name);
    jobs::post(("Re-dressing as " + pretty).c_str(), [old, next, pretty] {
        if (!game::exists(old)) return;
        Vector3 pos = game::coords(old);
        float h = game::heading(old);
        Ped np;
        game::loadModel(next, 4000);
        bool ok = game::createPed(next, pos, h, &np);
        game::releaseModel(next);
        if (!ok) return util::notify("Couldn't create %s (ViceHook.log)", pretty.c_str());
        Ped o = old;
        game::deleteEntity(o);
        g_sel = np;
        util::notify("Now wearing %s", pretty.c_str());
    });
}
}  // namespace

void reset() {
    g_sel = Ped{};
    g_list.clear();
}

int buildMenu() {
    loadScenarios();
    int id = ui::create("NPC Denetleyici", "npc_inspector");
    std::vector<std::string> sets(game::kWeaponSetNames, game::kWeaponSetNames + game::kWeaponSetCount);
    std::vector<std::string> scen;
    for (auto& s : g_scenarios) scen.push_back(s.first);
    if (scen.empty()) scen.push_back("(yok: scenarios.txt)");

    ui::get(id)
        .toggle("Yakındaki NPC'leri Tara", &g_scan, "Etrafındaki NPC'lerin listesini her saniye günceller.")
        .integer("Tarama Yarıçapı", &g_radius, 5, 150, 5, "%d m", "Tarama mesafesi.")
        .action("Sonraki NPC", "Listedeki bir sonraki NPC'yi seçer (en yakından başlar).", [] { select(+1); })
        .val([] { int i = selIndex(); return g_list.empty() ? std::string("0 bulundu") : util::fmt("%d / %zu", i + 1, g_list.size()); })
        .action("Önceki NPC", "Listedeki önceki NPC'yi seçer.", [] { select(-1); })
        .action("Nişan Alınan NPC'yi Seç", "Bir NPC'ye nişan al, menüyü aç ve 20 sn içinde buna bas.", [] {
            Entity e = game::recentAimedPed(20.0);
            if (!game::isPed(e) || PED::IS_PED_A_PLAYER(e)) return util::notify("Önce bir NPC'ye nişan al");
            g_sel = e;
            util::notify("Seçildi: %s", selName().c_str());
        })
        .toggle("3D Seçim İşaretçisi", &g_marker, "Seçili NPC'nin üstünde isim ve mesafe işaretçisi gösterir.")
        .info("Seçili NPC", "Komutların uygulanacağı NPC.", [] { return selName(); })
        .toggle("Görevleri Kilitle", &g_lockTasks, "Çevresel tepkilerin verdiğin komutları iptal etmesini engeller.")
        .action("Dondur", "Seçili NPC'yi olduğu yere sabitler.", [] { if (needSel()) ENTITY::FREEZE_ENTITY_POSITION(g_sel, TRUE); })
        .action("Çöz", "Donmuş NPC'yi serbest bırakır.", [] { if (needSel()) ENTITY::FREEZE_ENTITY_POSITION(g_sel, FALSE); })
        .action("Klonla", "Seçili NPC'nin yanına aynı modelden kopya oluşturur.", [] {
            if (!needSel()) return;
            uint64_t key = game::modelOf(g_sel);
            Vector3 pos = game::offset(g_sel, 1.5f, 0.f, 0.f);
            float h = game::heading(g_sel);
            jobs::post("NPC klonlanıyor", [key, pos, h] {
                Ped c;
                game::loadModel(key, 4000);
                bool ok = game::createPed(key, pos, h, &c);
                game::releaseModel(key);
                if (ok) util::notify("Klonlandı");
                else util::notify("Klonlanamadı (ViceHook.log)");
            });
        })
        .action("Sil", "Seçili NPC'yi dünyadan kaldırır.", [] {
            if (!needSel()) return;
            Ped p = g_sel;
            util::notify(game::deleteEntity(p) ? "Silindi" : "Oyun bu NPC'yi sildirmedi (görev NPC'si olabilir)");
            if (!game::exists(g_sel)) g_sel = Ped{};
        })
        .action("Yanıma Getir", "Seçili NPC'yi önüne ışınlar.", [] {
            if (needSel()) game::teleport(g_sel, game::offset(game::me(), 0.f, 2.0f, 0.f));
        })
        .action("NPC'nin Yanına Git", "Kendini seçili NPC'nin yanına ışınlarsın.", [] {
            if (!needSel()) return;
            bookmarks::rememberSpot();
            game::teleport(game::mover(), game::offset(g_sel, 0.f, -2.0f, 0.f));
        })
        .list("Silah Seti", &g_weaponSet, sets, "Verilecek silah setini seç.")
        .action("Silah Ver", "Seçili NPC'ye yukarıdaki silah setini verir.", [] {
            if (!needSel()) return;
            game::giveWeaponSet(g_sel, g_weaponSet);
            util::notify("%s seti verildi", game::kWeaponSetNames[g_weaponSet]);
        })
        .action("Senden Kaçsın", "Seçili NPC senden kaçar.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_FLEE_PED(g_sel, game::me(), 0, 0);
        })
        .action("Sana Saldırsın", "Seçili NPC seninle dövüşür.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_COMBAT_PED(g_sel, game::me(), 0, 0, 0, 0);
        })
        .action("En Yakın NPC'ye Saldırsın", "Seçili NPC en yakınındaki diğer NPC ile kavga eder.", [] {
            if (!needSel()) return;
            Ped target;
            for (const Ped& p : game::nearbyPeds(60.f, 16))
                if (p != g_sel) { target = p; break; }
            if (!target.valid()) return util::notify("Yakında başka NPC yok");
            hold(g_sel);
            TASK::TASK_COMBAT_PED(g_sel, target, 0, 0, 0, 0);
        })
        .action("Eller Havaya", "10 saniye ellerini kaldırır.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_HANDS_UP(g_sel, 10000, game::me(), -1, 0);
        })
        .action("Kork / Çömel", "10 saniye senden korkup çömelir.", [] {
            if (!needSel()) return;
            hold(g_sel);
            TASK::TASK_COWER(g_sel, 10000, game::me(), 0);
        }).exp()
        .action("Zıpla", "Olduğu yerde zıplar.", [] { if (needSel()) TASK::TASK_JUMP(g_sel, TRUE); }).exp()
        .action("Serbest Dolaş", "Normal şekilde etrafta yürür.", [] {
            if (!needSel()) return;
            TASK::TASK_WANDER_STANDARD(g_sel, 10.f, 10);
        }).exp()
        .action("Sabit Dur", "15 saniye hareketsiz bekler.", [] { if (needSel()) TASK::TASK_STAND_STILL(g_sel, 15000); }).exp()
        .action("Komutları Temizle", "NPC'nin mevcut görevini iptal eder.", [] {
            if (!needSel()) return;
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(g_sel, FALSE);
            TASK::CLEAR_PED_TASKS(g_sel, FALSE, FALSE);
        }).exp()
        .list("Senaryo", &g_scenario, scen, "Cron\\scenarios.txt dosyasındaki senaryolar.")
        .action("Senaryoyu Başlat", "Seçili senaryoyu NPC üzerinde çalıştırır.", [] {
            if (!needSel()) return;
            if (g_scenarios.empty()) return util::notify("Cron\\scenarios.txt içinde senaryo yok");
            hold(g_sel);
            TASK::TASK_START_SCENARIO_IN_PLACE_HASH(g_sel, g_scenarios[size_t(g_scenario)].second, 0, TRUE, 0, -1.0f, FALSE);
        }).exp()
        .action("Animasyon Oynat", "Ana menüdeki Animasyonlar bölümünü kullan.", {}).na()
        .action("Sonraki Kıyafet Varyantı", "NPC'nin bir sonraki kıyafet varyantına geçer (_00 -> _01).", [] { swapAppearance(+1); })
        .action("Önceki Kıyafet Varyantı", "NPC'nin önceki kıyafet varyantına geçer.", [] { swapAppearance(-1); })
        .action("Saç & Parça Düzenleme", "Bu sürümde mevcut değil; yukarıdaki kıyafet varyantlarını kullan.", {}).na();
    return id;
}

void tick(double now) {
    if (g_sel.valid() && !game::exists(g_sel)) g_sel = Ped{};
    if (g_scan && now >= g_nextScan) {
        g_nextScan = now + 1.0;
        rescan();
        if (!g_sel.valid() && !g_list.empty() && ui::isOpen() && ui::currentMenu() >= 0 &&
            ui::get(ui::currentMenu()).title == "NPC Denetleyici")
            g_sel = g_list.front();
    }
}

void drawHud() {
    if (!g_marker || !game::exists(g_sel) || ui::hidden()) return;
    Vector3 head = game::coords(g_sel);
    head.z += 1.25f + 0.06f * std::sin(float(util::now()) * 4.f);  // gentle bob
    float sx, sy;
    if (!game::worldToScreen(head, &sx, &sy)) return;
    const uint32_t a = ui::accent(), b = ui::accent2();
    // Downward chevron built from pixel rows.
    for (int r = 0; r < 12; ++r) {
        float half = ui::PX(float(12 - r));
        ui::rect(sx - half, sy - ui::PY(14) + ui::PY(float(r)), half * 2.f, ui::PY(1), r < 3 ? b : a);
    }
    float d = game::dist(game::coords(g_sel), game::coords(game::me()));
    std::string label = util::fmt("%s  %.0f m  HP %d", selName().c_str(), d, ENTITY::GET_ENTITY_HEALTH(g_sel));
    float y = sy - ui::PY(26);
    float lw = float(util::utf8Len(label)) * 0.0125f * 0.56f / ui::winAspect();  // estimated text width
    ui::rect(sx - lw * 0.5f - ui::PX(6), y - ui::PY(10), lw + ui::PX(12), ui::PY(20), 0x0A0713C8);
    ui::text(label, sx, y, 0.0125f, 0xFFFFFFFF, 1);
    // Other scanned peds: small dots.
    if (g_scan)
        for (const Ped& p : g_list) {
            if (p == g_sel || !game::exists(p)) continue;
            Vector3 h = game::coords(p);
            h.z += 1.1f;
            float px, py;
            if (game::worldToScreen(h, &px, &py)) ui::rect(px - ui::PX(3), py - ui::PY(3), ui::PX(6), ui::PY(6), (a & 0xFFFFFF00u) | 0x90u);
        }
}

}  // namespace npc
