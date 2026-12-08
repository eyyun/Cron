// Cron - Araç & Karakter Vitrin Kartı (Showroom Hover Preview).
//
// Araçlar veya Karakterler listesinde bir modelin üzerine gelindiğinde, menünün hemen
// yanında kompakt bir Cron vitrin kartı açar ve oyunun kendi data\ttdb\ui\ttdb_ui.ttpf
// havuzundaki resmi 512x256 BC7/BC1 stüdyo showroom fotoğrafını canlı olarak gösterir.
// Dünyaya havada hayalet araç spawnlamaz; duvar/çevre bozulması olmaz, anında açılır.
#include "kerosene.h"

namespace preview {
namespace {

// ---- ayarlar (settings.ini) ----
bool g_vehOn = true;
bool g_pedOn = true;

// ---- aktif hover durumu ----
uint64_t g_hoverKey = 0;
uint8_t g_hoverKind = 0;  // 1 = araç, 2 = ped
std::string g_hoverLabel;
std::string g_hoverCat;
std::string g_hoverModel;

ttpf::Result g_res{};
int g_seats = 0;
float g_dimL = 0.f, g_dimW = 0.f, g_dimH = 0.f;
bool g_haveDims = false;

constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
constexpr uint64_t kGetVehSeats = 0x00C5E83C65A878C9ull;
constexpr const wchar_t* kStateFile = L"state.ini";

constexpr uint32_t withA(uint32_t c, uint32_t a) { return (c & 0xFFFFFF00u) | (a & 0xFFu); }

void queryQuickStats(uint64_t key, uint8_t kind) {
    g_seats = 0;
    g_haveDims = false;
    g_dimL = g_dimW = g_dimH = 0.f;
    if (!key) return;

    if (kind == 1 && game::nativeOk(kGetVehSeats)) {
        int s = vh::invoke<int>(kGetVehSeats, key);
        if (s > 0 && s <= 32) g_seats = s;
    }
    if (game::nativeOk(kGetModelDimensions)) {
        alignas(16) float mn[8] = {}, mx[8] = {};
        vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
        const float w = mx[0] - mn[0], l = mx[1] - mn[1], h = mx[2] - mn[2];
        if (std::isfinite(w) && std::isfinite(l) && std::isfinite(h) &&
            w > 0.2f && w < 25.f && l > 0.2f && l < 50.f && h > 0.3f && h < 25.f) {
            g_dimW = w;
            g_dimL = l;
            g_dimH = h;
            g_haveDims = true;
        }
    }
}

const char* dxgiLabel(uint8_t fmt) {
    switch (fmt) {
    case 98: case 99: return "BC7";
    case 71: case 72: return "BC1";
    case 77: case 78: return "BC3";
    default: return "TTPF";
    }
}

}  // namespace

void load() {
    util::Ini ini;
    if (!ini.load(util::dataDir() + L"settings.ini")) return;
    g_vehOn = ini.geti("preview_vehicles", 1) != 0;
    g_pedOn = ini.geti("preview_peds", 1) != 0;
}

void save() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.seti("preview_vehicles", g_vehOn ? 1 : 0);
    ini.seti("preview_peds", g_pedOn ? 1 : 0);
    ini.save(util::dataDir() + L"settings.ini", "# Cron ayarlari\n");
}

void recoverAfterReload() {
    // Eski 3D önizleme sürümünden kalan bir nesne varsa temizle
    util::Ini ini;
    if (!ini.load(util::dataDir() + kStateFile)) return;
    const std::string v = ini.get("preview_ent");
    if (v.size() == 33 && v[16] == ':') {
        Entity e;
        e.a = strtoull(v.substr(0, 16).c_str(), nullptr, 16);
        e.b = strtoull(v.substr(17).c_str(), nullptr, 16);
        if (game::exists(e) && e != game::me()) game::deleteEntity(e);
        ini.set("preview_ent", "");
        ini.save(util::dataDir() + kStateFile, "# Cron calisma durumu\n");
    }
}

void clearNow() {
    g_hoverKey = 0;
    g_hoverKind = 0;
    g_hoverLabel.clear();
    g_hoverCat.clear();
    g_hoverModel.clear();
    g_res = ttpf::Result{};
    g_seats = 0;
    g_haveDims = false;
}

bool isPreview(const Entity&) { return false; }

void addVehicleRows(ui::Menu& m) {
    m.toggle("Vitrin Önizleme Kartı", &g_vehOn,
             "Araç listesinde gezerken menünün yanında oyunun kendi ttdb_ui.ttpf stüdyo showroom fotoğrafını gösterir.", [] {
                 if (!g_vehOn) clearNow();
                 save();
             });
}

void addPedRows(ui::Menu& m) {
    m.toggle("Karakter Bilgi Kartı", &g_pedOn,
             "Ped listesinde gezerken menünün yanında kompakt model bilgi kartı gösterir.", [] {
                 if (!g_pedOn) clearNow();
                 save();
             });
}

void tick(double, float) {
    const ui::Item* it = ui::selectedItem();
    const bool want = ui::isOpen() && !ui::hidden() && !ui::textInputActive() && it &&
                      it->previewKey != 0 &&
                      ((it->previewKind == 1 && g_vehOn) || (it->previewKind == 2 && g_pedOn));

    if (!want) {
        if (g_hoverKey) clearNow();
        return;
    }

    if (it->previewKey != g_hoverKey || it->previewKind != g_hoverKind) {
        g_hoverKey = it->previewKey;
        g_hoverKind = it->previewKind;
        g_hoverLabel = it->label;
        g_hoverCat = it->previewCat;
        g_hoverModel = it->previewModel;
        queryQuickStats(g_hoverKey, g_hoverKind);
        if (g_hoverKind == 1 && !g_hoverModel.empty()) {
            g_res = ttpf::vehicleShowroom(g_hoverModel);
        } else {
            g_res = ttpf::Result{ttpf::Status::NotFound};
        }
    }
}

void draw() {
    if (!g_hoverKey || !ui::isOpen() || ui::hidden() || ui::textInputActive()) return;

    const uint32_t acc = ui::accent();
    const uint32_t acc2 = ui::accent2();
    const float px1 = ui::PX(1.f), py1 = ui::PY(1.f);
    const float px2 = ui::PX(2.f), py2 = ui::PY(2.f);
    const float padX = ui::PX(10.f), padY = ui::PY(8.f);

    // Menünün hemen yanına yapışık kompakt vitrin kartı
    const float cardW = 0.254f;
    const float gap = 0.009f;
    const bool menuLeft = (ui::settings.x + ui::settings.width * 0.5f) < 0.5f;
    const float cardX = menuLeft ? (ui::settings.x + ui::settings.width + gap) : (ui::settings.x - gap - cardW);
    const float cardY = ui::settings.y;

    const float imgW = cardW - padX * 2.f;
    // Tam 2:1 (512x256) en-boy oranı: ekran oranıyla düzeltilmiş gerçek yükseklik
    const float imgH = (g_hoverKind == 1) ? (imgW * 0.5f * ui::winAspect()) : 0.088f;

    const float metaH = 0.025f;
    const float titleH = 0.026f;
    const float infoH = 0.036f;
    const float specsH = 0.023f;
    const float footH = 0.024f;
    const float cardH = py2 + padY + metaH + titleH + padY * 0.5f + imgH + padY + infoH + specsH + footH;

    // 1. Yumuşak dış parıltı + arka plan + ince çerçeve
    for (int k = 3; k >= 1; --k) {
        const float gx = ui::PX(float(k) * 1.5f), gy = ui::PY(float(k) * 1.5f);
        ui::rect(cardX - gx, cardY - gy, cardW + gx * 2.f, cardH + gy * 2.f, withA(acc, 0x0A));
    }
    ui::rect(cardX, cardY, cardW, cardH, 0x0B0C12F2);
    const uint32_t borderCol = withA(acc, 0x66);
    ui::rect(cardX - px1, cardY - py1, cardW + px2, py1, borderCol);
    ui::rect(cardX - px1, cardY + cardH, cardW + px2, py1, borderCol);
    ui::rect(cardX - px1, cardY, px1, cardH, borderCol);
    ui::rect(cardX + cardW, cardY, px1, cardH, borderCol);

    // Üst 2px vurgu şeridi
    ui::rect(cardX, cardY, cardW * 0.55f, py2, acc);
    ui::rect(cardX + cardW * 0.55f, cardY, cardW * 0.45f, py2, acc2);

    float y = cardY + py2 + padY;

    // 2. Üst meta satırı: sol rozet (+ ARAÇ / + PED), sağ teknik etiket (512x256 BC7)
    const float pillW = 0.056f, pillH = 0.019f;
    ui::rect(cardX + padX, y + (metaH - pillH) * 0.5f, pillW, pillH, withA(acc, 0x30));
    ui::rect(cardX + padX, y + (metaH - pillH) * 0.5f, pillW, py1, withA(acc, 0x99));
    ui::rect(cardX + padX, y + (metaH + pillH) * 0.5f - py1, pillW, py1, withA(acc, 0x99));
    ui::text(g_hoverKind == 1 ? "+ ARAÇ" : "+ PED", cardX + padX + pillW * 0.5f, y + metaH * 0.5f, 0.0108f, 0xECECF4FF, 1);

    std::string rightMeta;
    if (g_res.status == ttpf::Status::Ok) {
        rightMeta = util::fmt("%d×%d %s", g_res.width, g_res.height, dxgiLabel(g_res.dxgi));
    } else if (!g_hoverCat.empty()) {
        rightMeta = util::upperTr(g_hoverCat);
    } else {
        rightMeta = "TTDB_UI";
    }
    ui::text(rightMeta, cardX + cardW - padX, y + metaH * 0.5f, 0.0112f, acc2, 2);
    y += metaH;

    // 3. Araç / karakter adı
    ui::text(g_hoverLabel, cardX + padX, y + titleH * 0.46f, 0.0185f, 0xFFFFFFFF, 0);
    y += titleH + padY * 0.5f;

    // 4. Stüdyo vitrin görseli (512x256 2:1)
    const float imgX = cardX + padX;
    const float imgY = y;
    ui::rect(imgX - px1, imgY - py1, imgW + px2, imgH + py2, withA(acc, 0x55));
    ui::rect(imgX, imgY, imgW, imgH, 0x131522FF);

    if (g_hoverKind == 1 && g_res.status == ttpf::Status::Ok && g_res.tex >= 0) {
        drawImage(g_res.tex, imgX, imgY, imgW, imgH, 1.0f);
        // Görselin alt kenarında koyu cam şerit
        const float capH = 0.020f;
        ui::rect(imgX, imgY + imgH - capH, imgW, capH, 0x08090ECC);
        ui::text("OYUN KAYNAĞI  •  TTDB_UI VİTRİN", imgX + ui::PX(7.f), imgY + imgH - capH * 0.5f, 0.0100f, 0xCFD3E6FF, 0);
        if (!g_hoverCat.empty()) {
            ui::text(util::upperTr(g_hoverCat), imgX + imgW - ui::PX(7.f), imgY + imgH - capH * 0.5f, 0.0100f, acc2, 2);
        }
    } else {
        // BCPack / görseli olmayan araç / ped için şık stüdyo yer tutucu
        ui::rect(imgX, imgY, imgW, py1, withA(acc2, 0x44));
        ui::rect(imgX, imgY + imgH - py1, imgW, py1, withA(acc, 0x44));
        const char* msg = "Vitrin görseli bu modelde yok";
        const char* sub = "Enter ile oyuna anında çağırabilirsin";
        if (g_hoverKind == 2) {
            msg = "Karakter / Ped Modeli";
            sub = "Enter ile oluştur veya dönüş";
        } else if (g_res.status == ttpf::Status::Bcpack) {
            msg = "BCPack Sıkıştırmalı Görsel";
            sub = "Bu araç BCPack kodlamalı (spawn tam çalışır)";
        } else if (g_res.status == ttpf::Status::NoPool) {
            msg = "ttdb_ui.ttpf Bulunamadı";
            sub = "Oyun klasöründeki data\\ttdb\\ui yolu okunamadı";
        }
        ui::text(msg, imgX + imgW * 0.5f, imgY + imgH * 0.43f, 0.0130f, 0xECECF4FF, 1);
        ui::text(sub, imgX + imgW * 0.5f, imgY + imgH * 0.62f, 0.0108f, 0x8B90A8FF, 1);
    }
    y += imgH + padY;

    // 5. Vurgulu bilgi şeridi
    ui::rect(cardX + padX, y, imgW, infoH, withA(acc, 0x26));
    ui::rect(cardX + padX, y, px2, infoH, acc);
    const char* infoLine1 = (g_res.status == ttpf::Status::Ok)
                                ? "Vitrin görseli oyun dosyalarından canlı yüklendi"
                                : (g_hoverKind == 1 ? "Dünyada anında oluşturulabilir araç modeli" : "Dünyada kullanılabilir karakter modeli");
    const std::string infoLine2 = (g_res.status == ttpf::Status::Ok)
                                      ? std::string("data\\ttdb\\ui\\ttdb_ui.ttpf")
                                      : util::fmt("Model: %s", g_hoverModel.empty() ? "-" : g_hoverModel.c_str());
    ui::text(infoLine1, cardX + padX + ui::PX(8.f), y + infoH * 0.32f, 0.0112f, 0xFFFFFFFF, 0);
    ui::text(infoLine2, cardX + padX + ui::PX(8.f), y + infoH * 0.70f, 0.0106f, 0xC8CCE0FF, 0);
    y += infoH;

    // 6. Asset ID + boyut / koltuk satırı
    std::string specs = util::fmt("ID: 0x%016llX", (unsigned long long)g_hoverKey);
    if (g_hoverKind == 1) {
        if (g_seats > 0) specs += util::fmt("  •  %d Koltuk", g_seats);
        if (g_haveDims) specs += util::fmt("  •  %.1fm×%.1fm", g_dimL, g_dimW);
    } else if (g_haveDims) {
        specs += util::fmt("  •  Boy %.2fm", g_dimH);
    }
    ui::text(specs, cardX + padX, y + specsH * 0.52f, 0.0106f, 0x9FA4BCFF, 0);
    y += specsH;

    // 7. Alt bilgi şeridi
    ui::rect(cardX, y, cardW, footH, 0x06070CF8);
    ui::rect(cardX, y, cardW, py1, withA(acc, 0x55));
    ui::rect(cardX, y + footH - py2, cardW * 0.55f, py2, acc);
    ui::rect(cardX + cardW * 0.55f, y + footH - py2, cardW * 0.45f, py2, acc2);
    ui::text(ttpf::available() ? "TTDB_UI HAZIR" : "CRON VİTRİN", cardX + padX, y + footH * 0.5f, 0.0104f, 0x2EE6A6FF, 0);
    ui::text(g_hoverKind == 1 ? "Enter: Oluştur" : "Enter: Seç", cardX + cardW - padX, y + footH * 0.5f, 0.0110f, acc, 2);
}

}  // namespace preview
