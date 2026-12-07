# Smart Attendance IoT (ESP32)

Sistem presensi pintar berbasis **DOIT ESP32 DevKit V1** yang menggabungkan pembacaan kartu **RFID MFRC522**, input manual **Keypad 4x4**, animasi wajah robot *Mochi* pada layar **OLED SSD1306**, deteksi kehadiran **Sensor Ultrasonik HC-SR04**, **Buzzer aktif**, serta pencatatan otomatis ke **Google Sheets** melalui **Google Apps Script**.

> **Tim Penyusun:** Arief Firmansyah (`250605110050`) & Fadhli Shabri Irawan (`250605110062`)  
> **Dokumentasi Teknis Lengkap:** Lihat [`esp32_classic_csi/DOKUMENTASI_FLOW_SISTEM.md`](./esp32_classic_csi/DOKUMENTASI_FLOW_SISTEM.md)

---

## Fitur Utama

- **Presensi Kartu RFID (13.56 MHz):** Membaca UID kartu secara cepat melalui bus SPI (`VSPI`) dan mengirimkan format heksadesimal huruf kapital ke server.
- **Input Manual NIM / ID (Keypad 4x4):** Mode cadangan jika kartu tertinggal atau tidak terbaca (`*` untuk hapus/batal, `#` untuk kirim).
- **Animasi OLED Interaktif (*Mochi*):** Menampilkan animasi menyambungkan Wi-Fi, bangun tidur, melirik, berkedip, tampilan ketik NIM, loading, serta status `TERCATAT` / `GAGAL KIRIM`.
- **Auto Wake & Sleep (HC-SR04):** Layar OLED menyala otomatis saat terdeteksi orang pada jarak $\le 30\text{ cm}$ dan masuk mode *sleep* setelah 5 detik tanpa aktivitas.
- **Feedback Audio (Buzzer):** Pola bunyi berbeda untuk tombol ditekan, proses kirim, sukses, maupun gagal.
- **Logging Cloud (Google Apps Script):** Mengirimkan parameter `?uid=<nilai>` melalui HTTPS (`WiFiClientSecure`) dengan dukungan *follow redirects*.

---

## Struktur Repositori & Branch

```text
.
├── .gitignore
├── LICENSE
├── README.md
└── esp32_classic_csi/
    ├── DOKUMENTASI_FLOW_SISTEM.md
    ├── esp32_classic_csi.ino
    └── secrets.example.h
```

- Branch **`main`**: Berisi firmware versi dasar (`esp32_classic_csi/`) beserta dokumentasi alur sistem.
- Branch **`enhance`**: Berisi firmware versi peningkatan (`esp32_classic_csi_ENHANCE/`) dengan *custom keypad scanner* anti-ghosting, tombol `[D]` *backspace*, proteksi UI OLED, *auto-reconnect* Wi-Fi, dan *cooldown* anti-*double-tap* RFID.

---

## Konfigurasi Pin (ESP32)

| Komponen | Pin / Interface | GPIO ESP32 |
| :--- | :--- | :--- |
| **OLED SSD1306 (0x3C)** | I2C (`SDA`, `SCL`) | `27`, `26` |
| **RFID MFRC522** | VSPI (`SS/SDA`, `RST`, `MOSI`, `MISO`, `SCK`) | `21`, `22`, `23`, `19`, `18` |
| **Ultrasonik HC-SR04** | `TRIG`, `ECHO` | `14`, `12` |
| **Buzzer Aktif** | Digital Output | `13` |
| **Keypad 4x4** | `ROW` (`R1..R4`) / `COL` (`C1..C4`) | `32, 33, 25, 4` / `16, 17, 5, 15` |

---

## Library Arduino yang Dibutuhkan

Instal library berikut melalui **Arduino IDE Library Manager**:

1. `MFRC522` (by GithubCommunity)
2. `Adafruit GFX Library`
3. `Adafruit SSD1306`
4. `Keypad` (by Mark Stanley, Alexander Brevig)

Library bawaan ESP32 Arduino Core yang digunakan: `SPI`, `Wire`, `WiFi`, `WiFiClientSecure`, dan `HTTPClient`.

---

## Cara Penggunaan

1. **Siapkan File Kredensial (`secrets.h`):**
   Salin file [`esp32_classic_csi/secrets.example.h`](./esp32_classic_csi/secrets.example.h) menjadi `esp32_classic_csi/secrets.h`, lalu isi dengan Wi-Fi dan URL Web App Google Apps Script Anda:
   ```cpp
   #define WIFI_SSID         "NAMA_WIFI_ANDA"
   #define WIFI_PASSWORD     "PASSWORD_WIFI_ANDA"
   #define GOOGLE_SCRIPT_URL "https://script.google.com/macros/s/YOUR_SCRIPT_ID/exec"
   ```
   *(File `secrets.h` di-ignore oleh Git agar kredensial tidak ikut ter-push ke repositori).*
2. **Buka di Arduino IDE:**
   Buka file `esp32_classic_csi/esp32_classic_csi.ino`. Pastikan nama folder dan file `.ino` tetap sama (`esp32_classic_csi`).
3. **Upload ke ESP32:**
   Pilih board **DOIT ESP32 DEVKIT V1** (atau **ESP32 Dev Module**), pilih port COM yang sesuai, lalu klik **Upload**.

---

## Lisensi

Proyek ini dirilis di bawah lisensi [MIT License](./LICENSE).
