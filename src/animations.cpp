// Kerosene - Animations: every scenario animation set in the game, played on you or on peds around you.
//
// GTA VI plays its ambient and player animations through scenarios: a scenario info (data/scenario/info/*.zmt,
// keyed by name hash) picks conditional anim groups (data/scenario/conditionalanims) that play the clip
// dictionaries in anim.rpf. The list below is generated from those files, and each entry is labelled from the
// clip dictionaries it plays ("ambient@scenarios@stand@dance@techno@..." -> Dance / "Techno ..."). Individual
// clips can't be played on their own in this build: the clip-playing native takes a script object whose layout
// is reflection-driven (see CHANGELOG), so scenarios are the way in.
#include "kerosene.h"

namespace anims {
namespace {
struct AnimEntry { uint32_t hash; uint8_t group; const char* name; };
#include "animations_data.inc"
const int kCount = int(sizeof(kAnims) / sizeof(kAnims[0]));
const int kGroupCount = int(sizeof(kGroups) / sizeof(kGroups[0]));

int g_groupMenu = -1, g_group = 0, g_searchMenu = -1;
int g_target = 0;   // 0 you, 1 nearest ped, 2 everyone nearby
int g_method = 0;   // 0 in place, 1 at your position
bool g_enter = true;
uint32_t g_last = 0;
std::string g_lastName;
const std::vector<std::string> kTargets = {"Sen", "En Yakın Yaya", "Yakındaki Herkes"};
const std::vector<std::string> kMethods = {"Olduğu Yerde", "Konumuna Sabitle"};

void playOn(const Ped& p, uint32_t h) {
    if (!game::exists(p)) return;
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    if (g_method == 0) {
        TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, h, -1, g_enter ? TRUE : FALSE, 0, -1.0f, FALSE);
    } else {
        Vector3 c = game::coords(p);
        TASK::TASK_START_SCENARIO_AT_POSITION(p, h, c, game::heading(p), -1, FALSE, TRUE, 0, -1.0f, FALSE);
    }
}

std::vector<Ped> targets() {
    std::vector<Ped> out;
    Ped me = game::me();
    if (g_target == 0) out.push_back(me);
    else {
        std::vector<Ped> around = game::nearbyPeds(25.f, 32);
        for (const Ped& p : around) {
            if (p == me || !PED::IS_PED_HUMAN(p)) continue;
            out.push_back(p);
            if (g_target == 1) break;
        }
        if (out.empty()) util::notify("No peds nearby");
    }
    return out;
}

void play(uint32_t h, const std::string& name) {
    g_last = h;
    g_lastName = name;
    for (const Ped& p : targets()) playOn(p, h);
}

void stop() {
    Ped me = game::me();
    if (g_target == 0) TASK::CLEAR_PED_TASKS(me, TRUE, FALSE);
    else
        for (const Ped& p : game::nearbyPeds(25.f, 32))
            if (p != me) TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
}

void addItems(ui::Menu& m, int group, const std::string& filter) {
    const std::string f = util::lower(filter);
    for (int i = 0; i < kCount; ++i) {
        const AnimEntry& a = kAnims[i];
        if (group >= 0 && a.group != group) continue;
        if (!f.empty() && util::lower(a.name).find(f) == std::string::npos &&
            util::lower(kGroups[a.group]).find(f) == std::string::npos)
            continue;
        const uint32_t h = a.hash;
        const std::string name = a.name;
        m.action(name, util::fmt("%s. Scenario 0x%08X.", kGroups[a.group], h), [h, name] { play(h, name); })
            .val([h] { return std::string(h == g_last ? "Playing" : ""); });
    }
}

void search(int menuId) {
    ui::textInput("Search animations (e.g. dance, smoke, sit, phone):", ui::get(menuId).filter, [menuId](const std::string& s) {
        ui::get(menuId).filter = s;
        ui::refresh();
    });
}
}  // namespace

int buildMenu() {
    int id = ui::create("Animasyonlar", "animations");
    g_groupMenu = ui::create("Animasyonlar", "anim_group");
    g_searchMenu = ui::create("Animasyon Ara", "anim_search");

    ui::get(id).rebuild = [](ui::Menu& m) {
        m.action("Animasyonu Durdur", "Aktif animasyonu sonlandırır.", [] { stop(); });
        m.list("Kim Oynatsın", &g_target, kTargets, "Seçtiğin animasyonu kimin yapacağı.");
        m.list("Yöntem", &g_method, kMethods, "Olduğu Yerde durduğu noktada oynatır; Konumuna Sabitle oraya kilitler.");
        m.toggle("Giriş Animasyonu", &g_enter, "Oturma / yakma gibi başlangıç geçişini de oynatır.");
        m.action("Sonuncuyu Tekrarla", "Son oynatılan animasyonu tekrar başlatır.", [] {
            if (!g_last) return util::notify("Henüz animasyon oynatılmadı");
            play(g_last, g_lastName);
        }).val([] { return g_lastName.empty() ? std::string("-") : g_lastName; });
        m.action("Rastgele Animasyon", "Rastgele bir insan animasyonu oynatır.", [] {
            int tries = 0, i;
            do { i = rand() % kCount; } while (std::string(kGroups[kAnims[i].group]) == "Animals" && ++tries < 50);
            play(kAnims[i].hash, kAnims[i].name);
            util::notify("%s", kAnims[i].name);
        });
        m.link("Tüm Animasyonlarda Ara", g_searchMenu, "İsimle animasyon bul: dance, smoke, sit, phone, workout...");
        for (int g = 0; g < kGroupCount; ++g) {
            int n = 0;
            for (int i = 0; i < kCount; ++i) n += kAnims[i].group == g;
            if (!n) continue;
            const int gi = g;
            m.link(kGroups[g], g_groupMenu, util::fmt("%d animasyon.", n), [gi] { g_group = gi; ui::get(g_groupMenu).filter.clear(); })
                .val([n] { return util::fmt("%d", n); });
        }
        m.info("Toplam Animasyon", "Oyun verisindeki senaryo animasyon setleri.", [] { return util::fmt("%d", kCount); });
    };
    ui::get(g_groupMenu).rebuild = [](ui::Menu& m) {
        if (g_group < 0 || g_group >= kGroupCount) return;
        m.title = kGroups[g_group];
        m.action("Animasyonu Durdur", "Aktif animasyonu sonlandırır.", [] { stop(); });
        m.action(m.title + " içinde Ara", "İsme göre filtrele.", [] { search(ui::currentMenu()); });
        if (!m.filter.empty()) m.action("Aramayı Temizle", "Tüm grubu göster.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
        addItems(m, g_group, m.filter);
    };
    ui::get(g_searchMenu).rebuild = [](ui::Menu& m) {
        m.action("Ara...", "Animasyon adının bir kısmını yaz.", [] { search(g_searchMenu); })
            .val([] { return ui::get(g_searchMenu).filter.empty() ? std::string("(yaz)") : "\"" + ui::get(g_searchMenu).filter + "\""; });
        m.action("Animasyonu Durdur", "Aktif animasyonu sonlandırır.", [] { stop(); });
        if (ui::get(g_searchMenu).filter.empty()) return;
        addItems(m, -1, m.filter);
    };
    return id;
}

}  // namespace anims
