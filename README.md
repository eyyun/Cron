<p align="center">
  <img src="data/banner.png" alt="CRON — GTA VI Türkçe Mod Menü" width="640" />
</p>

<h1 align="center">CRON — GTA VI Türkçe Mod Menü & Trainer</h1>

<p align="center">
  <strong>larp (CNF / GIMZZY / larp-amd) • VIctory • foxhound • darner</strong><br/>
  Tamamen Türkçe arayüz, özel karanlık/kırmızı cam tasarım (reskin) ve <strong>oyun açıkken tek tıkla canlı aktif etme (<code>.cmd</code>)</strong> desteği!
</p>

---

## Özellikler

- **%100 Türkçe Arayüz & Kusursuz Türkçe Karakter Desteği:** Tüm 17 ana menü, alt menüler, açıklamalar, bildirimler ve HUD'lar (`Ç, Ğ, İ, Ö, Ş, Ü` destekli net Segoe UI DirectWrite çizimi).
- **Yeni Özel Tasarım (Reskin) & 6 Dahili Tema:**
  - `Cron Kırmızı` *(varsayılan)* — Koyu obsidyen cam panel, elektrik kırmızı-altın geçişli başlık ve parlak çerçeve
  - `Cron Siber` — Gece mavisi + elektrik turkuaz/mor
  - `Vice Neon` — Pembe-camgöbeği neon
  - `Gece Altını` — Mat siyah + altın
  - `Zümrüt` — Karbon siyah + neon zümrüt
  - `Kış Özel` — Kar efektli özel tema
  - Ek olarak `mods\Cron\themes\` klasöründe canlı yenilenen `.ini` özel tema desteği!
- **Oyun Açıkken Tek Tıkla Canlı Aktif Etme (`Cron-AktifEt.cmd`):** Oyunu kapatıp açmaya gerek yok! Oyun çalışırken `Cron-AktifEt.cmd` dosyasına çift tıklaman yeterli — çalışan oyunu otomatik bulur ve menüyü 1 saniyede canlı olarak aktif eder.
- **Özel 3D Karakter & Araç Modu — Recep İvedik & Fiat 126 Bis `34 KYA 45` (Yeni v1.2.2!):**
  - **Modifiyesiz Tüm Sürümlerde Sıfır Ayarla Çalışır (`Evrensel D3D12`):** Hazır gelen **Recep İvedik** (`mods\Cron\models\recep_ivedik.glb`) ve kırmızı **`34 KYA 45` Fiat 126 Bis** (`mods\Cron\vehicles\fiat_126_bis.glb`) modelleri; **standart `larp`, `Gimzzy`, `VIctory`, `darner` veya `foxhound`** üzerinde **hiçbir `.exe` değiştirmeden** doğrudan `Cron-AktifEt.cmd` veya `Cron-KaliciKur.cmd` ile anında 3D olarak çizilir!
  - *(Opsiyonel)* Duvar/araba arkası gerçek sahne derinliği ve canlı HDR gökyüzü örneklemesi için [`Cron-3DMotorKur.cmd`](Cron-3DMotorKur.cmd) hem standart `larp` hem **`GimzzyLarp V4.0.4`** için Katman 1 derlemelerini ([`eyyun/larp`](https://github.com/eyyun/larp/releases)) otomatik tanıyıp kurabilir.
  - Canlı 17 kemik `crSkeleton` animasyon takibi, doğal hız/kamera senkronu, 1:1 kompakt araç hitbox'ı (`futo` otomatik şasi eşleme + batma koruması), açılan kapılar/tekerlekler/farlar, eldeki silah & telefon görünürlüğü ve kendi `.glb` karakter/araç modellerini ekleme desteği (`mods\Cron\models\` ve `mods\Cron\vehicles\`).
- **3D Canlı Araç & Karakter Vitrini (Showroom Hover Preview):** Araçlar veya Karakterler listesinde bir modelin üzerine geldiğinde sağ tarafta şeffaf Cron vitrin kartı açılır ve oyunun resmi showroom görseli canlı önizlenir (koltuk sayısı ve boyut bilgisiyle).
- **Kapsamlı Trainer Özellikleri:**
  - **Oyuncu:** Ölümsüzlük (God Mode), görünmezlik, dondurma, Noclip (uçma modu), Birinci Şahıs (FPS), aranma seviyesi, Cüzdan/BuckMe para ekleme, koşu hızı, sınırsız dayanıklılık, No Ragdoll, diğer ana karakteri (Jason/Lucia) yanına çağırma.
  - **Silahlar:** Kategorilere göre tüm silahlar, silah setleri (loadout) oluşturma/kaydetme, sınırsız mermi, şarjör değiştirmeme, patlayıcı/yakıcı mermi, ışınlanma/silme/itme silahı, tek mermide öldürme.
  - **Araç Oluşturucu & Ayarları:** Kategorilere göre tüm araçlar, güvenli konum/yol üstü spawn, önceki aracı otomatik silme, **km/h hız göstergesi**, anında tamir, hasarsızlık, motor gücü çarpanı, azami hız artışı, nitro.
  - **Gardırop & Animasyonlar:** Jason & Lucia için tüm kıyafet/saç/dövme/aksesuar kataloğu, 5 kombin slotu, yüzlerce senaryo animasyonu.
  - **Karakterler, NPC Denetleyici & Korumalar:** İstediğin pede dönüşme, yakındaki NPC'leri tarayıp komut verme, seni takip edip koruyan silahlı koruma ekibi.
  - **Konumlar & Işınlanma:** Leonida'da **1.400+ isimli yer**, arama, en yakın 40 yer, harita işaretine (Waypoint) ışınlanma, son ışınlanmayı geri alma, özel yer imleri.
  - **Serbest Kamera, Dünya, Zaman/Hava & Görseller (ESP):** Hayalet Gözlemci, serbest kamera, trafik/yaya yoğunluğu, isyan modu, saat/hava durumu, Yaya/Araç ESP, ekran üstü radar, nişangah, bilgi paneli ve OBS'ten gizleme (Temiz Kayıt Modu).

---

## Kurulum (2 Kolay Yöntem)

[Releases](https://github.com/eyyun/Cron/releases) sayfasından en güncel **`Cron-v1.2.2-larp.zip`** dosyasını indir ve bir klasöre çıkar.

### Yöntem 1 — Oyun Zaten Açıkken Tek Tıkla Aktif Etme (Önerilen)

Oyunu yeniden başlatmana veya oyun klasörüne dosya atmana gerek kalmaz:

1. İndirdiğin zip'i istediğin bir klasöre çıkar (örneğin `Masaüstü\Cron`).
2. Oyunun zaten açıksa direkt, kapalıysa oyunu açtıktan sonra **`Cron-AktifEt.cmd`** dosyasına çift tıkla. *(Ek kurulum veya `larp.exe` değiştirme gerekmez — Recep İvedik ve Fiat 126 Bis modifiyesiz `larp` / `Gimzzy` / `VIctory` / `darner` üzerinde de otomatik çizilir.)*
3. Araç çalışan `larp.exe` / `VIctory` / `darner` / `foxhound` sürecini otomatik algılar ve `ViceHook.dll` + `Cron.asi`'yi canlı olarak yükler.
4. Oyun penceresine dön — sağ üstte **`Cron v1.2.2 hazır`** bildirimi görünür. **`F5`** tuşuna basarak menüyü aç!
5. *(Opsiyonel)* İleri seviye duvar/araba arkası gerçek derinlik gizlemesi ve HDR gökyüzü yansıması istersen oyun kapalıyken **`Cron-3DMotorKur.cmd`** çalıştırıp standart `larp` veya `Gimzzy V4.0.4` Katman 1 motorunu kurabilirsin.

> **İpucu:** `Cron-AktifEt.cmd`'yi iki kez çalıştırsan bile sorun olmaz; Cron zaten yüklüyse bunu algılar ve çift yükleme yapmaz. Oyun Yönetici olarak çalışıyorsa `Cron-AktifEt.cmd`'ye sağ tıklayıp **Yönetici olarak çalıştır** demen yeterlidir.

### Yöntem 2 — Kalıcı Kurulum (Her Açılışta Otomatik Açılsın)

1. Oyun kapalıyken **`Cron-KaliciKur.cmd`** dosyasına çift tıkla.
2. `larp` klasörünü onayla (veya yolunu yapıştır).
3. Oyunu her zamanki gibi (`play.cmd`, `series-s.cmd`, `series-x.cmd`) başlattığında Cron otomatik olarak yüklenir.

**Elle kurulum:** Zip içindeki `bin\` ve `mods\` klasörlerini doğrudan `larp` klasörünün içine kopyalaman yeterlidir:

```text
larp\
├── bin\
│   └── xinput1_4.dll     (otomatik başlatıcı — larp dosyalarına dokunmaz)
└── mods\
    ├── ViceHook.dll      (script hook & Direct2D overlay)
    ├── Cron.asi          (Cron Türkçe mod menüsü)
    └── Cron\             (banner, temalar, konumlar, models\recep_ivedik.glb, vehicles\fiat_126_bis.glb)
```

### Kaldırma

**`Cron-Kaldir.cmd`** dosyasına çift tıkla veya `larp` klasöründen `bin\xinput1_4.dll` ile `mods\` klasörünü sil.

---

## Kontroller

| İşlem | Klavye (`larp`) | Gamepad |
|---|---|---|
| **Menüyü Aç / Kapat** | `F5` *(VIctory: `F7`, darner: `F6`)* | `RB + Sol Ok` *(PS: `R1 + Sol Ok`)* |
| **Menüde Gezin** | `Yukarı / Aşağı Ok` *(veya Numpad 8/2)* | `D-Pad Yukarı / Aşağı` |
| **Değer Değiştir / Sayfa Atla** | `Sol / Sağ Ok` *(veya Numpad 4/6)* | `D-Pad Sol / Sağ` |
| **Seç / Onayla** | `Enter` *(veya Numpad 5)* | `A` *(PS: Çarpı)* |
| **Geri** | `Backspace` *(veya Numpad 0)* | `B` *(PS: Daire)* |
| **Hayalet Gözlemci** | `F4` | — |
| **Noclip (Uçma Modu)** | `F11` | — |
| **Birinci Şahıs (FPS)** | `F12` | — |
| **Temiz Kayıt Modu (OBS)** | `F8` | — |
| **Eklentiyi Canlı Yenile** | `Insert` | — |

> `larp`'ın kendi tuşlarıyla (`F2`, `F6`, `F7`, `F9`, `F10`) çakışmaz; tüm kısayolları oyun içinden **Menü Ayarları → Kısayol Tuşları** bölümünden değiştirebilirsin.

---

## Kaynak Koddan Derleme

Visual Studio 2022 (veya Build Tools — *"Desktop development with C++"* bileşeni) ile tek tıkla derlenir:

```cmd
build.bat
```

Çıktılar:
- `build\Cron.asi`
- `build\CronAktifEt.exe`

---

## Emeği Geçenler & Lisans

- Bu proje **[ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene)** (`v0.9.1-alpha`, MIT Lisansı) temel alınarak Türkçe yerelleştirme, yeni görsel arayüz (reskin), özel banner/temalar ve canlı `.cmd` aktif edici eklenerek hazırlanmıştır.
- Script hook ve Direct2D overlay altyapısı: **[ViceHook](https://github.com/0x000NULL/vicehook)** (MIT Lisansı).
- Yalnızca çevrimdışı hikaye modu içindir; Rockstar Games veya Take-Two Interactive ile hiçbir bağlantısı yoktur. Oyun dosyası içermez.
- Lisans: [MIT](LICENSE)
