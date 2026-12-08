// Cron - giriş noktası. İki script fiber'ı: UI fiber (giriş, menü, her kare çalışan özellikler, HUD)
// asla beklemez; worker fiber (jobs.cpp) oyunu beklemesi gereken ağır işleri çalıştırır.
// ACDevkit/Kerosene v0.9.1-alpha tabanlıdır (MIT).
#include "kerosene.h"
#include "avatar3d.h"

HMODULE g_module = nullptr;
bool g_unloaded = false;

namespace {
void buildMenus() {
    const int home = ui::create("Ana Menü", "main_menu");  // id 0: menünün açıldığı sayfa
    const int playerM = player::buildMenu();
    const int avatarM = avatar3d::buildMenu();
    const int spawner = vehicles::buildSpawner();
    const int vopts = vehicles::buildOptions();
    const int weaponsM = weapons::buildMenu();
    const int pedM = peds::buildMenu();
    const int wardrobeM = wardrobe::buildMenu();
    const int animsM = anims::buildMenu();
    const int npcM = npc::buildMenu();
    const int guardsM = bodyguards::buildMenu();
    const int creator = freecam::buildMenu();
    const int locs = locations::buildMenu();
    const int marks = bookmarks::buildMenu();
    const int worldM = world::buildWorld();
    const int visualsM = visuals::buildMenu();
    const int timeM = world::buildTime();
    const int mission = world::buildMission();
    const int settingsM = settingsm::buildMenu();

    ui::get(creator).link("Kayıtlı Konumlar", marks, "Adlandırılmış X, Y, Z yer imlerin.");
    ui::get(pedM).link("Özel 3D Karakter & Araç", avatarM, "Recep İvedik 4, Fiat 126 Bis, Minecraft Steve, Roblox Noob veya kendi .glb 3D modelinle oyna.").exp();
    ui::get(pedM).link("Gardırop (Jason & Lucia)", wardrobeM, "Oyundaki tüm kıyafet, saç, dövme ve aksesuarlar.");
    ui::get(pedM).link("Animasyonlar", animsM, "Oyundaki tüm senaryo animasyonları (kendinde veya yakındaki NPC'lerde).");
    ui::get(home)
        .link("Oyuncu", playerM, "Ölümsüzlük, görünmezlik, noclip, birinci şahıs, aranma seviyesi, nakit ve can.")
        .link("Özel 3D Karakter & Araç", avatarM, "Recep İvedik 4, Fiat 126 Bis, Minecraft Steve, Roblox Noob veya özel .glb karakter/araç!").exp()
        .link("Silahlar", weaponsM, "Tüm silahlar, hazır setler, sınırsız mermi, patlayıcı mermi ve silah modları.")
        .link("Araç Oluşturucu", spawner, "Kategorilere göre tüm araçlar, içine ışınlanarak spawn, önceki aracı silme.")
        .link("Araç Ayarları", vopts, "Hız göstergesi, tamir, motor gücü, hasarsızlık, boya ve modifiyeler.")
        .link("Gardırop", wardrobeM, "Jason ve Lucia için kıyafet, saç, dövme ve aksesuar seçimi.")
        .link("Animasyonlar", animsM, "Dans, sigara, oturma, telefon, spor ve tüm senaryo animasyonları.")
        .link("Karakterler & Pedler", pedM, "Yanına ped oluştur veya istediğin karaktere dönüş (hikaye, polis, çete, hayvanlar).")
        .link("NPC Denetleyici", npcM, "Yönetmen modu: yakındaki NPC'leri tara, işaretle ve komut ver.")
        .link("Korumalar", guardsM, "Seni takip eden, aracına binen ve saldıranlara karşılık veren silahlı korumalar.")
        .link("Yönetmen & Serbest Kamera", creator, "Hayalet Gözlemci, serbest kamera ve kayıtlı kamera konumları.")
        .link("Konumlar", locs, "Leonida'da 1.400+ isimli yere ışınlan: arama, en yakın, bölge veya kategoriye göre.")
        .link("Işınlanma & Yer İmleri", marks, "İşaretlenen noktaya ışınlan, koordinat gir ve kendi konumlarını kaydet.")
        .link("Dünya", worldM, "Trafik ve yayaları dondur, isyan modu, alanı temizle, yoğunluk ve yerçekimi.")
        .link("Görsel Ayarlar (ESP & HUD)", visualsM, "Yaya/araç ESP, rota işareti, nişangah, radar, bilgi paneli, kayıttan gizle.")
        .link("Zaman & Hava Durumu", timeM, "Ağır çekim, gün saati ayarı, saat dondurma ve hava durumu.")
        .link("Görev", mission, "Aktif görevi başarısız saydır.")
        .link("Menü Ayarları", settingsM, "Konum, Cron temaları, kısayol tuşları, temiz kayıt modu ve tanılama.");
}

void uiMain() {
    static bool started = false;
    if (started) {
        util::log("UI script bu kopyada ikinci kez başlatıldı: ikincisi durduruluyor");
        return;
    }
    started = true;
    instance::waitForTurn();
    srand(GetTickCount());
    settingsm::load();
    speedometer::load();
    visuals::load();
    preview::load();
    avatar3d::load();
    models::load();
    bookmarks::load();
    locations::load();
    buildMenus();

    const uint32_t ver = getGameVersion();
    const std::string key = ui::keyName(ui::hotkey(ui::Hotkey::Menu));
    util::log("Cron v%s hazir (oyun %u, ViceHook %06X, %s): %s menuyu acar", KEROSENE_VERSION_STRING, ver, getHookVersion(),
              ui::layerName(), key.c_str());
    if (ver != KEROSENE_GAME_BUILD)
        util::toast("Cron v%s: test edilmemiş oyun sürümü %u (" KEROSENE_GAME_BUILD_STR " için derlendi)", KEROSENE_VERSION_STRING, ver);
    else
        util::toast("Cron v%s hazır — Menüyü açmak için %s (Gamepad: RB + Sol Ok)", KEROSENE_VERSION_STRING, key.c_str());

    bool recovered = false;
    double last = util::now();
    for (;;) {
        const double now = util::now();
        const float dt = float(std::min(0.1, std::max(0.0, now - last)));
        last = now;
        if (!instance::heartbeat(now)) {
            instance::waitForTurn();
            last = util::now();
            continue;
        }
        if (!g_unloaded) {
            if (!recovered && game::me().valid()) {
                freecam::recoverAfterReload();
                noclip::recoverAfterReload();
                preview::recoverAfterReload();
                avatar3d::recoverAfterReload();
                recovered = true;
            }
            ui::tick(now, dt);
            if (ui::keyPressed(ui::hotkey(ui::Hotkey::CleanMode)) && !ui::textInputActive() && !ui::capturingKey()) {
                ui::settings.cleanMode = !ui::settings.cleanMode;
                if (!ui::settings.cleanMode) util::notify("Temiz kayıt modu kapatıldı");
            }
            models::validateSome(40);
            game::learnRotationUnits();
            game::trackAim(now);
            player::tick(now);
            weapons::tick(now);
            vehicles::tick(now);
            preview::tick(now, dt);
            speedometer::tick(now);
            visuals::tick(now);
            peds::tick();
            game::transformTick(now);
            npc::tick(now);
            bodyguards::tick(now);
            world::tick(now);
            noclip::tick(now, dt);
            freecam::tick(now, dt);
            firstperson::tick(now);
            avatar3d::tick(now, dt);
            selftest::tick(now);
            lab::tick(now);
            npc::drawHud();
            freecam::drawHud();
            noclip::drawHud();
            visuals::draw();
            speedometer::draw();
            preview::draw();
        }
        WAIT(0);
    }
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID lpReserved) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, uiMain);
        scriptRegister(module, jobs::workerMain);
        keyboardHandlerRegister(ui::onKeyboard);
        break;
    case DLL_PROCESS_DETACH:
        avatar3d::shutdown(lpReserved != nullptr);
        firstperson::shutdown();
        keyboardHandlerUnregister(ui::onKeyboard);
        scriptUnregister(module);
        instance::release();
        break;
    }
    return TRUE;
}
