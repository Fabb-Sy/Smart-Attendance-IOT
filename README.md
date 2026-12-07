# Smart Attendance IoT (ESP32) — Enhanced Edition

Sistem presensi pintar berbasis **DOIT ESP32 DevKit V1** (branch **`enhance`**) yang menggabungkan pembacaan kartu **RFID MFRC522**, input manual **Keypad 4x4**, animasi wajah robot *Mochi* pada layar **OLED SSD1306**, deteksi kehadiran **Sensor Ultrasonik HC-SR04**, **Buzzer aktif**, serta pencatatan otomatis ke **Google Sheets** melalui **Google Apps Script**.

> **Tim Penyusun:** Arief Firmansyah (`250605110050`) & Fadhli Shabri Irawan (`250605110062`)  
> **Catatan Branch:** Branch `enhance` ini hanya berisi firmware versi peningkatan (`esp32_classic_csi_ENHANCE/`). Untuk firmware versi dasar dan dokumentasi alur awal, lihat branch [`main`](../../tree/main).

---

## Peningkatan pada Versi `ENHANCE`

1. **Custom 4x4 Matrix Keypad Scanner (Tanpa Library `Keypad.h`):**
   - Dilengkapi *settling time* (µs), *3x oversampling* untuk menolak *phantom input* / EMI, *debounce* 40 ms, serta proteksi anti-*ghosting* jika lebih dari 1 tombol terbaca bersamaan.
   - Mendukung tombol `[D]` (*Backspace*), `[*]` (Batal/Hapus semua), `[#]` (Kirim), dan filter input khusus digit `0–9`.
2. **Proteksi UI OLED:**
   - Input NIM `1–9` digit tampil besar (`textSize 2`) dan otomatis mengecil ke `textSize 1` untuk `10–16` digit di dalam kotak input agar tidak menimpa petunjuk tombol.
   - Pesan status `TERCATAT` / `GAGAL!` / `KOSONG` terpusat otomatis tanpa *overflow* layar.
3. **Ketahanan Koneksi Wi-Fi:**
   - *Setup timeout* 15 detik agar alat tidak macet saat boot (`WIFI PENDING` jika belum tersambung), ditambah *auto-reconnect* periodik di `loop()` dan percobaan ulang singkat sebelum mengirim data.
4. **Perbaikan Alur RFID & Validasi Server:**
   - `PICC_HaltA()` dan `PCD_StopCrypto1()` dipanggil sebelum request HTTP.
   - *Cooldown* anti-*double-tap* selama 3 detik (`RFID_COOLDOWN_MS`) untuk UID yang sama.
   - Scan RFID diabaikan saat pengguna sedang mengetik NIM agar ketikan tidak terhapus.
   - Validasi respons HTTP `200` menolak halaman redirect login (`accounts.google.com`) atau `Exception:` dari Apps Script.
5. **Perbaikan Animasi & Sensor:**
   - Penambahan `STATE_WAKEUP` stabil, `randomSeed(esp_random())`, anti-*double-redraw*, dan penanganan jarak ultrasonik `< 1 cm` agar tetap terhitung hadir.

---

## Struktur Repositori (Branch `enhance`)

```text
.
├── .gitignore
├── LICENSE
├── README.md
└── esp32_classic_csi_ENHANCE/
    ├── esp32_classic_csi_ENHANCE.ino
    └── secrets.example.h
```

---

## Konfigurasi Pin (ESP32)

| Komponen | Pin / Interface | GPIO ESP32 |
| :--- | :--- | :--- |
| **OLED SSD1306 (0x3C)** | I2C (`SDA`, `SCL`) | `27`, `26` |
| **RFID MFRC522** | VSPI (`SS/SDA`, `RST`, `MOSI`, `MISO`, `SCK`) | `21`, `22`, `23`, `19`, `18` |
| **Ultrasonik HC-SR04** | `TRIG`, `ECHO` | `14`, `12` |
| **Buzzer Aktif** | Digital Output | `13` |
| **Keypad 4x4** | `ROW` (`R1..R4`) / `COL` (`C1..C4`) | `25, 33, 32, 5` / `17, 16, 4, 15` |

---

## Library Arduino yang Dibutuhkan

Instal library berikut melalui **Arduino IDE Library Manager**:

1. `MFRC522` (by GithubCommunity)
2. `Adafruit GFX Library`
3. `Adafruit SSD1306`

*(Library `Keypad` tidak diperlukan lagi pada versi ini karena sudah menggunakan custom scanner di dalam firmware).*  
Library bawaan ESP32 Arduino Core yang digunakan: `SPI`, `Wire`, `WiFi`, `WiFiClientSecure`, dan `HTTPClient`.

---

## Cara Penggunaan

1. **Siapkan File Kredensial (`secrets.h`):**
   Salin file [`esp32_classic_csi_ENHANCE/secrets.example.h`](./esp32_classic_csi_ENHANCE/secrets.example.h) menjadi `esp32_classic_csi_ENHANCE/secrets.h`, lalu isi dengan Wi-Fi dan URL Web App Google Apps Script Anda:
   ```cpp
   #define WIFI_SSID         "NAMA_WIFI_ANDA"
   #define WIFI_PASSWORD     "PASSWORD_WIFI_ANDA"
   #define GOOGLE_SCRIPT_URL "https://script.google.com/macros/s/YOUR_SCRIPT_ID/exec"
   ```
   *(File `secrets.h` di-ignore oleh Git agar kredensial tidak ikut ter-push ke repositori).*
2. **Buka di Arduino IDE:**
   Buka file `esp32_classic_csi_ENHANCE/esp32_classic_csi_ENHANCE.ino`. Pastikan nama folder dan file `.ino` tetap sama (`esp32_classic_csi_ENHANCE`).
3. **Upload ke ESP32:**
   Pilih board **DOIT ESP32 DEVKIT V1** (atau **ESP32 Dev Module**), pilih port COM yang sesuai, lalu klik **Upload**.

---

## Lisensi

Proyek ini dirilis di bawah lisensi [MIT License](./LICENSE).
