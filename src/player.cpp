// Kerosene - Player.
//
// Every option here uses the natives and the re-apply rhythm ViceMenu ships with (tried in game on
// 2026-11-30): the game's own scripts set these states back, so toggles are re-applied every 500 ms
// (move rate every frame) and switching one off applies the "off" value once.
#include "kerosene.h"

namespace player {
namespace {
State S;
double g_nextSlow = 0;
int g_savedMaxWanted = -1;

void heal() {
    Ped p = game::me();
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
    for (int i = 0; i < 6; ++i) {  // the six per-ped vitals {current, max}
        float mx = PED::VI_GET_PED_VITAL_MAX(p, i);
        if (mx > 0) PED::VI_SET_PED_VITAL(p, mx, i);
    }
}

void setWanted(int level) {
    Ped p = game::me();
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    if (level > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, level);  // only raises, hence the clear first
}

void neverWantedChanged() {
    Ped p = game::me();
    if (S.neverWanted) {
        g_savedMaxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    } else {
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, FALSE);
        PLAYER::SET_MAX_WANTED_LEVEL(g_savedMaxWanted > 0 ? g_savedMaxWanted : 5);
    }
}
}  // namespace

// Run Speed. Why the old slider did nothing: SET_PED_MOVE_RATE_OVERRIDE drops any value above 1.15 (its handler
// at game+0x4BE35C0 returns early when rate > 1.15f), and Kerosene sent 1.1-3.0. In GTA VI the player's on-foot
// speed comes from the animation (root motion): SET_ENTITY_VELOCITY is overwritten the next frame and warping the
// ped every frame stops it dead. What does move a sprinting player is a small relative forward force of type 1
// (measured in game 2026-12-02: sprint peak 7.0 m/s -> 7.5 m/s at 0.6, 7.8 m/s at 1.0; a type-0 push of 3.0 flung
// the player 230 m, so pushes are kept small and stop in the air or above the target speed).
// So: the move rate goes to min(mult, 1.15) and a proportional push holds about mult x the normal speed, up to
// what the engine allows (roughly +15-20%).
void runBoost(const Ped& p, float mult) {
    PED::SET_PED_MOVE_RATE_OVERRIDE(p, std::min(mult, 1.15f));
    if (mult <= 1.001f) return;
    if (!PED::IS_PED_ON_FOOT(p) || ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_SWIMMING(p) ||
        PED::IS_PED_CLIMBING(p) || PED::IS_PED_FALLING(p))
        return;
    const float base = TASK::IS_PED_SPRINTING(p) ? 7.0f : TASK::IS_PED_RUNNING(p) ? 4.5f : TASK::IS_PED_WALKING(p) ? 1.6f : 0.f;
    if (base <= 0.f) return;
    const float hs = ENTITY::GET_ENTITY_SPEED(p);
    const float target = base * mult;
    if (hs < 0.8f || hs > target + 0.5f || hs > 12.f) return;
    const float f = std::max(0.f, std::min(1.5f, 0.6f * (target - hs) + 0.3f));
    ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, game::vec(0.f, f, 0.f), game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
}

// The story wallet is inventory item 7C407083 in slot F8248DC6 of your story character; the record's quantity (+0x30) is the
// cash on the HUD (2480 -> 2447 when 33 was spent, 2026-12). This read is for the display; wallet.cpp changes it (research\cash\NOTES.md).
bool walletRecord(uint64_t guid[2], uint32_t* qty) {
    constexpr uint32_t kWalletItem = 0x7C407083u, kWalletSlot = 0xF8248DC6u;
    const int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, game::basePed());  // _INVENTORY_GET_INVENTORY_ID_FROM_PED
    if (inv == -1) return false;
    alignas(16) uint64_t zero[8] = {}, g[8] = {}, d[16] = {};
    if (!vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, zero, kWalletItem, kWalletSlot, g)) return false;  // INVENTORY_GET_GUID_FROM_ITEMID
    if (!vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, g, d, FALSE)) return false;                        // INVENTORY_GET_INVENTORY_ITEM
    guid[0] = g[0];
    guid[1] = g[1];
    memcpy(qty, reinterpret_cast<const uint8_t*>(d) + 0x30, 4);
    return true;
}

namespace {
// Player > Cash: "$12,345", refreshed at most twice a second while the row is on screen.
std::string cashText() {
    static double s_next = 0;
    static std::string s_text;
    const double t = util::now();
    if (t < s_next) return s_text;
    s_next = t + 0.5;
    uint64_t g[2] = {};
    uint32_t q = 0;
    if (!walletRecord(g, &q)) return s_text = "n/a";
    std::string digits = std::to_string(q), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return s_text = "$" + out;
}
}  // namespace

namespace {
int g_cashIdx = 3;  // $10,000
const int64_t kCashSteps[] = {1000, 2500, 5000, 10000, 15000, 20000};
std::string money(int64_t v) {
    std::string d = std::to_string(v), out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) out += ',';
        out += d[i];
    }
    return "$" + out;
}
std::vector<std::string> cashLabels() {
    std::vector<std::string> v;
    for (int64_t a : kCashSteps) v.push_back(money(a));
    return v;
}
int g_buckIdx = 4;  // $100,000
const int64_t kBuckSteps[] = {1000, 5000, 15000, 50000, 100000, 500000, 1000000, 10000000, 100000000, 999999999};
std::vector<std::string> buckLabels() {
    std::vector<std::string> v;
    for (int64_t a : kBuckSteps) v.push_back(money(a));
    return v;
}
// Player > BuckMe: your bank balance as the game counts it (every bank account), at most once a second while on screen.
std::string buckText() {
    static double s_next = 0;
    static std::string s_text;
    const double t = util::now();
    if (t < s_next) return s_text;
    s_next = t + 1.0;
    int64_t all[4] = {};
    return s_text = wallet::balances(all) == wallet::Result::Ok ? money(all[1]) : "n/a";
}
void buckChange(bool absolute) {
    const int64_t amount = kBuckSteps[std::max(0, std::min(g_buckIdx, int(sizeof kBuckSteps / sizeof *kBuckSteps) - 1))];
    int64_t before = 0, after = 0;
    const wallet::Result r = absolute ? wallet::set(amount, &before, &after, wallet::Bucket::Bank)
                                      : wallet::add(amount, &before, &after, wallet::Bucket::Bank);
    if (r == wallet::Result::Ok) {
        util::notify("BuckMe %s -> %s. Banka ekranını açınca güncellenir", money(before).c_str(), money(after).c_str());
        if (after < before + amount && !absolute) util::notify("BuckMe en fazla %s tutabilir", money(wallet::kBuckMeCap).c_str());
    }
    else if (r == wallet::Result::AtLimit) util::notify("BuckMe zaten %s limitinde", money(wallet::kBuckMeCap).c_str());
    else util::notify("BuckMe değiştirilemedi: %s", wallet::text(r));
}
void cashChange(bool absolute) {
    const int64_t amount = kCashSteps[std::max(0, std::min(g_cashIdx, int(sizeof kCashSteps / sizeof *kCashSteps) - 1))];
    int64_t before = 0, after = 0;
    const wallet::Result r = absolute ? wallet::set(amount, &before, &after) : wallet::add(amount, &before, &after);
    if (r == wallet::Result::Ok) {
        util::notify("Nakit %s -> %s. Bir mağazaya girince ekranda görünür", money(before).c_str(), money(after).c_str());
        if (after < before + amount && !absolute) util::notify("Cüzdan limiti %s; daha büyük harcamalar BuckMe'den çekilir", money(wallet::kWalletCap).c_str());
    }
    else util::notify("Nakit değiştirilemedi: %s", wallet::text(r));
}
}  // namespace

State& state() { return S; }

void applyOffs(const State& b) {
    Ped p = game::me();
    if (!p.valid()) return;
    if (b.god && !S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, TRUE); }
    if (b.invisible && !S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    if (b.freeze && !S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    if (b.policeIgnore && !S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, FALSE);
    if (b.everyoneIgnore && !S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, FALSE);
    if (b.noRagdoll && !S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, TRUE);
    if (b.neverWanted != S.neverWanted) neverWantedChanged();
    if (std::fabs(b.runSpeed - 1.f) > 0.001f && std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(p, 1.0f);
    g_nextSlow = 0;  // apply the "on" side at once
}

void reset() {
    State before = S;
    S = State{};
    applyOffs(before);
}

int buildMenu() {
    int id = ui::create("Oyuncu", "player");
    auto changed = [](bool State::*flag) {
        return [flag] { State b = S; b.*flag = !(S.*flag); applyOffs(b); };
    };
    ui::get(id)
        .toggle("Ölümsüzlük (God Mode)", &S.god, "Hasar almaz ve ölmezsin. Oyun sıfırlamasın diye yarım saniyede bir yenilenir.",
                changed(&State::god))
        .toggle("Görünmezlik", &S.invisible, "Karakterini görünmez yapar.", changed(&State::invisible))
        .toggle("Oyuncuyu Dondur", &S.freeze, "Karakterini olduğu yere sabitler.", changed(&State::freeze));
    noclip::toggleRow(ui::get(id));
    firstperson::rows(ui::get(id));
    ui::get(id)
        .toggle("Polis Seni Görmezden Gelsin", &S.policeIgnore, "Polisler sana tepki vermez.", changed(&State::policeIgnore))
        .toggle("Herkes Seni Görmezden Gelsin", &S.everyoneIgnore, "Hiçbir NPC sana tepki vermez.", changed(&State::everyoneIgnore))
        .toggle("Asla Aranma", &S.neverWanted, "Aranma seviyeni sürekli 0 yıldızda tutar.", changed(&State::neverWanted))
        .action("Aranma Seviyesini Temizle", "Mevcut aranma yıldızlarını anında siler.", [] {
            PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
            util::notify("Aranma seviyesi temizlendi");
        })
        .integer("Aranma Seviyesi", &S.wanted, 0, 5, 1, "%d yıldız", "Seviye seç, sonra Aranma Seviyesini Uygula'ya bas.")
        .action("Aranma Seviyesini Uygula", "Aranma seviyeni yukarıda seçtiğin yıldıza çıkarır.", [] {
            setWanted(S.wanted);
            util::notify("Aranma seviyesi: %d yıldız", PLAYER::GET_PLAYER_WANTED_LEVEL(game::me()));
        })
        .info("Cüzdan (Nakit)", "Hikaye karakterinin cüzdanındaki nakit para.", cashText).exp()
        .list("Nakit Miktarı", &g_cashIdx, cashLabels(), "Nakit Ekle veya Nakti Ayarla için miktar (cüzdan limiti $20.000).").exp();
    {
        std::string why;
        const bool ok = wallet::supported(&why);
        const char* tail = " Üstteki satır hemen güncellenir; oyunun kendi ekranı bir sonraki alışverişte veya mağazada güncellenir (limit $20.000).";
        ui::get(id)
            .action("Nakit Ekle", ok ? std::string("Seçili miktarı cüzdanına ekler.") + tail : "Kullanılamıyor: " + why + ".", [] { cashChange(false); });
        if (ok) ui::get(id).exp(); else ui::get(id).na();
        ui::get(id)
            .action("Nakti Ayarla", ok ? std::string("Cüzdanını tam seçili miktara ayarlar.") + tail : "Kullanılamıyor: " + why + ".", [] { cashChange(true); });
        if (ok) ui::get(id).exp(); else ui::get(id).na();
        const char* buckTail = " Banka bakiyene ekler (en fazla $999.999.999). Banka ekranını açınca görünür.";
        ui::get(id)
            .info("Banka (BuckMe)", "Toplam banka bakiyen (saniyede bir güncellenir).", buckText).exp()
            .list("Banka Miktarı", &g_buckIdx, buckLabels(), "BuckMe Ekle için eklenecek miktar.").exp()
            .action("BuckMe Para Ekle", ok ? std::string("Seçili miktarı banka hesabına ekler.") + buckTail : "Kullanılamıyor: " + why + ".", [] { buckChange(false); });
        if (ok) ui::get(id).exp(); else ui::get(id).na();
        ui::get(id)
            .action("BuckMe Ayarla", "Henüz aktif değil; bunun yerine BuckMe Para Ekle kullan.", [] {})
            .na();
    }
    ui::get(id)
        .action("Canı & Değerleri Doldur", "Canını ve tüm temel değerlerini %100 yapar.", [] { heal(); util::notify("Can dolduruldu"); })
        .real("Koşu Hızı", &S.runSpeed, 1.0f, 1.5f, 0.05f, "%.2fx", "Yürürken ve koşarken hızını artırır (oyun motoru sınırı ~%15-20).",
              [] { if (std::fabs(S.runSpeed - 1.f) <= 0.001f) PED::SET_PED_MOVE_RATE_OVERRIDE(game::me(), 1.0f); })
        .toggle("Düşme / Savrulma Yok", &S.noRagdoll, "Darbe aldığında yere düşmezsin (No Ragdoll).", changed(&State::noRagdoll))
        .toggle("Sınırsız Dayanıklılık", &S.stamina, "Yorulmadan sonsuza kadar koş.")
        .action("Diğer Karakteri Yanına Çağır", "Diğer hikaye karakterini (Jason/Lucia) önüne ışınlar.", [] {
            Ped o = PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (!game::exists(o)) return util::notify("Diğer karakter şu an mevcut değil");
            game::teleport(o, game::offset(game::me(), 0, 2.5f, 0));
            util::notify("Diğer karakter yanına getirildi");
        });
    return id;
}

void tick(double now) {
    Ped p = game::me();
    if (!p.valid()) return;
    S.runSpeed = std::max(1.0f, std::min(1.5f, S.runSpeed));  // older settings allowed up to 3.0
    if (std::fabs(S.runSpeed - 1.f) > 0.001f) runBoost(p, S.runSpeed);
    if (S.neverWanted) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    }
    if (now < g_nextSlow) return;
    g_nextSlow = now + 0.5;
    if (S.god) { ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, FALSE); }
    if (S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    if (S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    if (S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, TRUE);
    if (S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, TRUE);
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    if (S.stamina) PED::_RESTORE_PED_STAMINA(p, 100.f);
}

}  // namespace player
