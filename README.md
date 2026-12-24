# PS2 Launcher Aero

**PlayStation 2** için **Frutiger Aero / 2000'ler PlayStation** estetiğinde yeniden tasarlanmış, **4:3 tüplü (CRT) ve LCD televizyonlar** için optimize edilmiş oyun & homebrew başlatıcısı (`PS2L.ELF`).

> *A bright 2000s **Frutiger Aero** fork of [PS2-Launcher](https://github.com/Irfanlesnar/PS2-Launcher) (based on [Open PS2 Loader](https://github.com/ps2homebrew/Open-PS2-Loader)) built for real PlayStation 2 hardware & 4:3 CRT/LCD TVs.*

---

## Ne İşe Yarar? / What Is This?

Gerçek PlayStation 2 konsolunda **USB**, **MX4SIO**, **Dahili HDD (APA/exFAT)** ve **SMB (Ağ Paylaşımı)** üzerindeki PS2 oyunlarını, `.ELF` homebrew uygulamalarını ve dosyalarını tek bir parlak, okunaklı, 2000'ler nostaljisi taşıyan arayüzden yönetip çalıştırmanı sağlar.

---

## Öne Çıkan Özellikler

### 1. Frutiger Aero Arayüz & 4 Renk Paketi
- **4:3 TV Dostu Düzen:** Büyük, okunaklı fontlar, güvenli ekran kenar boşlukları (`overscan` uyumlu), yarı saydam cam paneller, yüzen sabun baloncukları, dönen PS2 diski ve parlayan Y2K yıldızları.
- **4 Canlı Renk Paketi** (*Settings → Color Theme* üzerinden anında önizleme + kalıcı kayıt):
  - **Aqua Sky** — Klasik mavi-turkuaz Frutiger Aero
  - **Sakura Pink** — Pembe, lila ve inci beyazı (*Y2K / Fruity Girl Aero*)
  - **Mint Glass** — Nane yeşili ve buz cam
  - **Sunset Peach** — Şeftali-mercan 2000'ler gün batımı

### 2. Gerçek Dikey PS2 DVD Kutuları & Eksiksiz Kapak Desteği
- Oyun kapakları kareye kırpılmadan **tam dikey PS2 DVD kutusu** formunda kristal kılıf çerçevesiyle gösterilir.
- **PNG ve JPEG (`.png`, `.jpg`, `.jpeg`)** kapakları otomatik çözer, yüksek çözünürlüklü kapakları PS2 VRAM'ine uygun şekilde keskinliğini koruyarak ölçekler.
- **SMB ISO Otomatik Disc ID Okuma:** Dosya adı `SLUS_XXX.XX.` ile başlamayan SMB ISO oyunlarının `SYSTEM.CNF` dosyasını okuyup gerçek oyun ID'sini bulur.
- **Çalışan Kapak İndirici (*Settings → Game Covers*):** Eksik kapakları ve logoları doğrudan PS2 üzerinden indirir; aktif SMB bağlantısını kesmez.

### 3. 2000'ler Baloncuklu Ekran Koruyucu (CRT Dostu)
- *Settings → Bubble Screensaver* (`Off / 1 Min / 2 Min / 5 Min` ve `×` ile anında önizleme).
- Tüplü televizyonlarda ekran yanmasını önlemek için koyu gece cam tonuna geçer; 14 yüzen sabun baloncuğu, süzülen yıldızlar ve sürekli hareket eden dönen PS2 diski + canlı PS2 saatini gösterir.

### 4. Dahili PS2 Homebrew Store (SMB'ye Doğrudan Kurulum)
- **Apps** sekmesinde SMB bağlıyken **`△ Homebrew Store`** ile açılır *(SMB bağlı değilse devre dışı kalır)*.
- Resmi [ps2homebrewstore.com](https://ps2homebrewstore.com/) deposundan **16 paket** (Apollo Save Tool, wLaunchELF R3Z, GSM, SMS Media Player, NHDDL, OPL 1.2.0 Beta, PicoDrive, DKWDRV, Super Mario 64 PS2, Hermes, Memory Card Annihilator, ESR, PS2Link, OSDMenu, PowerOff, Reboot) düz HTTP üzerinden canlı ilerleme çubuğuyla indirilir ve `.psu` paketleri otomatik olarak `smb0:APPS\` klasörüne çıkarılır.

### 5. Dahili Dosya Yöneticisi (`Files` Sekmesi)
- `mc0:`, `mc1:`, `mass0:`–`mass4:`, `pfs0:` ve `smb0:` bölümlerinde gezinme.
- **Kopyala, Kes/Taşı, Yapıştır (ilerleme çubuklu), Yeni Klasör, Yeniden Adlandır, Sil** ve doğrudan **`.ELF` çalıştırma**.

### 6. Oyun Bazlı Hızlı Ayarlar (`△ Options`)
Her oyun için ayrı ayrı `CFG/<OyunID>.cfg` dosyasına kaydedilen gerçek çekirdek ayarları:
- **GSM Video Mode:** `Off / NTSC 480i / PAL 576i / 480p / 576p / 720p / 1080i`
- **Virtual Memory Card (VMC Slot 1):** `Off / Generic (8MB) / Game VMC (8MB)` — yoksa 8 MB sanal kartı otomatik oluşturur
- **Cheats (PS2RD):** `Global / Off / Auto-Enable / Select Cheats`
- **Wireless Pad (PADEMU):** `Global / Off (DS2) / USB (PS3/4/Xbox) / Bluetooth`
- **Uyumluluk Modları (Mode 1–6):** Accurate Reads, Synchronous Mode, Unhook Syscalls, Skip Videos, Emulate DVD-DL, Disable IGR

### 7. Geniş Kontrolcü & Depolama Desteği
- **Kontrolcüler:** PS2 DualShock 2, PS3/PS4/PS5 USB & Bluetooth, **Xbox One / Xbox 360 / XInput Kablosuz adaptör** desteği (hem menüde hem oyun içi PADEMU'da).
- **Depolama:** USB (FAT32 / exFAT), MX4SIO, Dahili HDD (APA & exFAT GPT/MBR), SMB Ağ Paylaşımı.

---

## Kurulum / Installation

1. **[Releases](https://github.com/fatihmerta/PS2-Launcher-Aero/releases/latest)** sayfasından **`PS2L.ELF`** dosyasını indir.
2. Dosyayı USB belleğine veya Memory Card'ına (`mc0:/APPS/PS2L.ELF` ya da `mc0:/BOOT/` vb.) kopyala.
3. PS2'nde **wLaunchELF** veya **FreeMcBoot / Fortuna / PS2BBL** menüsünden **`PS2L.ELF`** dosyasını çalıştır.
4. *(İsteğe bağlı)* **Settings → SMB Settings** üzerinden bilgisayarındaki SMB paylaşımını bağla, **Color Theme** ile beğendiğin renk paketini seç ve `□` ile kaydet.

---

## Temel Kontroller

| Tuş | İşlev |
| --- | --- |
| `L1` / `R1` | Sekmeler arası geçiş (**Games \| Apps \| Files \| Settings**) |
| `◀` / `▶` | Oyunlar arasında gezinme / ayar değiştirme |
| `▲` / `▼` | Harf filtresi / listede gezinme |
| `×` | Oyunu / Uygulamayı / Klasörü aç |
| `△` | **Games:** Oyun Ayarları • **Apps:** Homebrew Store (SMB) • **Files:** Dosya İşlemleri |
| `□` | Listeyi yenile / Ayarları kaydet |
| `○` | Geri / İptal |
| `START` | Gelişmiş PS2 Loader Ayarları |

---

## Kaynaktan Derleme / Building from Source

Bu depo GitHub Actions (`.github/workflows/build.yml`) üzerinden `ghcr.io/ps2homebrew/ps2homebrew:main` Docker imajıyla `PS2L.ELF` dosyasını otomatik olarak derler.

---

## Teşekkürler / Credits

- **[Irfanlesnar / PS2-Launcher](https://github.com/Irfanlesnar/PS2-Launcher)** — Temel PS2 Launcher projesi
- **[ps2homebrew / Open-PS2-Loader](https://github.com/ps2homebrew/Open-PS2-Loader)** — Çekirdek PS2 yükleyici, GSM, VMC, PADEMU ve PS2SDK ekosistemi
- **[PS2 Homebrew Store](https://ps2homebrewstore.com/)** — Dahili mağazadaki resmi `.psu` paket deposu
- **[nothings/stb](https://github.com/nothings/stb)** — Gömülü `stb_image.h` JPEG çözücü
