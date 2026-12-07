# Dokumentasi Konsep, Alur Sistem (Flow), & Bedah Kode
**Proyek:** Smart RFID Attendance & Logging System (Berbasis ESP32)  
**File Firmware:** [`esp32_classic_csi.ino`](./esp32_classic_csi.ino) (428 baris)  
**Tim:** Arief Firmansyah (250605110050) & Fadhli Shabri Irawan (250605110062)

> **Catatan:** Dokumen ini menjelaskan alur kerja sistem berdasarkan kode aktual di `esp32_classic_csi.ino` tanpa mengubah kode program, ditambah penjelasan konsep sisi server (Google Apps Script & Google Sheets) sebagai panduan saat demo progres.

---

## 1. Gambaran Umum & Diagram Alur Sistem (End-to-End)

Sistem ini menggabungkan **5 perangkat keras** pada mikrokontroler **DOIT ESP32 DevKit V1** dan **1 layanan cloud (Google Apps Script + Google Sheets)**:

| Komponen | Protokol / Interface | Fungsi Utama di Sistem |
| :--- | :--- | :--- |
| **RFID MFRC522** | SPI (`VSPI`) | Membaca UID unik dari kartu RFID 13.56 MHz (metode presensi utama). |
| **Keypad 4x4** | GPIO Matrix Scan | Input manual NIM / ID cadangan jika kartu tidak terbaca / tertinggal. |
| **OLED SSD1306 (128x64)** | I2C (`0x3C`) | Menampilkan animasi wajah robot *Mochi*, tampilan ketik NIM, loading, dan hasil kirim. |
| **Ultrasonik HC-SR04** | Digital Trigger/Echo | Mendeteksi keberadaan orang di depan alat (radius $\le 30\text{ cm}$) untuk bangun/tidur otomatis layar OLED. |
| **Buzzer Aktif** | Digital Output | Memberikan feedback suara (tombol ditekan, mulai proses, berhasil, atau gagal). |
| **Wi-Fi + Google Apps Script** | HTTPS (`WiFiClientSecure`) | Mengirimkan data `uid` ke URL web app Apps Script untuk dicatat ke Google Sheets. |

### Diagram Alur Utama (`Flowchart`)

```mermaid
flowchart TD
    A["Power ON / Reset ESP32"] --> B["setup(): Inisialisasi Serial, Buzzer, Ultrasonik, OLED, SPI + RC522"]
    B --> C["Tampilkan Mochi Connecting & Tunggu Wi-Fi Terhubung"]
    C --> D["Bunyi Buzzer 2x (Alat Siap)"]
    D --> E["Masuk ke loop()"]

    E --> F{"Ada tombol Keypad ditekan?"}
    F -- Ya --> G["handleKeypadPress(): * hapus, # kirim, lainnya tambah karakter"]
    G -- "#" & input tidak kosong --> P["processAttendance(idToSend)"]
    G -- masih mengetik --> E

    F -- Tidak --> H{"Sedang mengetik & timeout 10 detik?"}
    H -- Ya --> I["Reset isTyping = false, kosongkan input"]
    I --> J
    H -- Tidak --> J{"Ada kartu RFID baru terbaca?"}

    J -- Ya --> K["handleRfidScan(): Baca byte UID -> String Hex Kapital"]
    K --> P
    J -- Tidak --> L{"isTyping == true?"}
    L -- Ya --> E
    L -- Tidak --> M["Cek Ultrasonik tiap 80 ms (radius <= 30 cm)"]

    M --> N{"now - lastPresenceTime < 5000 ms?"}
    N -- "Ya (Awake)" --> O["Jalankan Animasi Mochi (WakeUp / Idle Melirik / Blink)"]
    N -- "Tidak (Sleep)" --> Q["Matikan tampilan OLED (layar kosong)"]
    O --> E
    Q --> E

    P --> R["OLED: Memproses... + Buzzer 1x"]
    R --> S["sendUidToSheets(): HTTPS GET ?uid=<nilai>"]
    S --> T{"HTTP Code == 200?"}
    T -- Ya --> U["OLED: Mochi Senang ^ ^ + 'TERCATAT' + Buzzer 2x"]
    T -- Tidak --> V["OLED: Mochi Error x x + 'GAGAL KIRIM' + Buzzer Panjang"]
    U --> W["Tunggu 1.4 detik, reset timer standby"]
    V --> W
    W --> E
```

### Diagram Urutan Komunikasi (`Sequence Diagram`: Tap Kartu hingga Tercatat sebagai "Fadhli")

```mermaid
sequenceDiagram
    actor User as Fadhli (Pengguna)
    participant Ultra as HC-SR04
    participant ESP as ESP32 + OLED/Buzzer
    participant RC522 as Modul MFRC522
    participant GAS as Google Apps Script (Cloud)
    participant GS as Google Sheets

    User->>Ultra: Berdiri di depan alat (jarak <= 30 cm)
    Ultra-->>ESP: Echo pulse (< 1765 us)
    ESP->>ESP: Update lastPresenceTime -> Mode Awake (Mochi melek/berkedip)

    User->>RC522: Menempelkan Kartu RFID
    RC522-->>ESP: Data UID mentah (4/7 byte via SPI)
    ESP->>ESP: Format UID jadi Hex Kapital (misal "0A3B1F9C")
    ESP->>ESP: OLED tampil "Memproses...", Buzzer bip 1x

    ESP->>GAS: HTTPS GET .../exec?uid=0A3B1F9C
    GAS-->>ESP: HTTP 302 Redirect -> script.googleusercontent.com
    ESP->>GAS: Ikuti Redirect otomatis (HTTPC_FORCE_FOLLOW_REDIRECTS)
    GAS->>GS: Cari UID "0A3B1F9C" di Sheet Master/Database
    GS-->>GAS: Ketemu: Nama = "Fadhli", NIM = "250605110062"
    GAS->>GS: Append baris baru ke Sheet Log (Waktu, UID, Nama "Fadhli", Status)
    GAS-->>ESP: HTTP 200 OK + Response Body (payload)

    ESP->>ESP: Cek httpCode == 200 -> OLED Mochi Happy + "TERCATAT" + Buzzer 2x
```

---

## 2. Konsep Detail: Dari Pengambilan UID hingga Terdeteksi = "Fadhli" di Google Sheets

Banyak yang bertanya saat demo: *"Bagaimana kartu plastik yang cuma berisi angka aneh bisa berubah menjadi nama Fadhli di Google Sheets?"* Proses ini terbagi menjadi **4 tahap berantai**:

### Tahap 1: Bagaimana Kartu RFID Menyimpan & Mengirimkan UID ke ESP32
1. Setiap kartu RFID/Mifare memiliki chip pasif (tanpa baterai) dan kumparan antena di dalamnya, serta memiliki **UID (Unique Identifier)** yang ditanam dari pabrik (biasanya panjangnya **4 byte** atau **7 byte**).
2. Modul **MFRC522** memancarkan medan elektromagnetik frekuensi **13.56 MHz**. Saat kartu mendekat, kumparan kartu menangkap energi dari medan RF tersebut sehingga chip kartu menyala dan membalas sinyal modulasi balik.
3. Di dalam `loop()`, ESP32 terus bertanya lewat bus **SPI**:
   - `rfid.PICC_IsNewCardPresent()` -> *"Apakah ada kartu baru di area antena?"*
   - `rfid.PICC_ReadCardSerial()` -> *"Jika ada, lakukan anti-collision dan baca nomor serinya (UID)!"*
4. Hasil bacaan disimpan oleh library `MFRC522` ke dalam array byte `rfid.uid.uidByte[]` dengan panjang `rfid.uid.size`.
   - Misalnya isi `uidByte` adalah 4 angka desimal/hex: `{0x0A, 0x3B, 0x1F, 0x9C}`.

### Tahap 2: Mengubah Data Biner UID Menjadi String Teks di ESP32
Di dalam fungsi `handleRfidScan()` (baris 226–233), ESP32 mengubah array byte tersebut menjadi teks yang seragam agar mudah dikirim lewat URL:
```cpp
String uid = "";
for (byte i = 0; i < rfid.uid.size; i++) {
  if (rfid.uid.uidByte[i] < 0x10) uid += "0";
  uid += String(rfid.uid.uidByte[i], HEX);
}
uid.toUpperCase();
```
- **Kenapa ada `if (uidByte[i] < 0x10) uid += "0";`?**  
  Karena fungsi `String(0x0A, HEX)` hanya menghasilkan `"a"` (1 karakter), bukan `"0a"` (2 karakter). Penambahan `"0"` menjaga panjang UID tetap konsisten (misal `0A3B1F9C`, bukan `A3B1F9C`).
- **`uid.toUpperCase()`** mengubah seluruh huruf hex menjadi huruf besar (`A–F`) agar pencarian di database tidak bermasalah karena huruf besar/kecil.
- **Bagaimana jika lewat Keypad 4x4?**  
  Jika pengguna mengetik NIM (misal `250605110062`) lalu menekan `#`, variabel `idToSend` berisi `"250605110062"` dan masuk ke fungsi yang sama yaitu `processAttendance(idToSend)`. Jadi, baik UID RFID maupun NIM Keypad sama-sama dikirim melalui parameter URL `?uid=`.

### Tahap 3: Pengiriman Data dari ESP32 ke Google Apps Script (HTTPS + Redirect)
Di fungsi `sendUidToSheets(String uid)` (baris 392–428), ESP32 menyusun alamat HTTP GET:
```text
https://script.google.com/macros/s/.../exec?uid=0A3B1F9C
```
Ada 2 hal penting secara konsep jaringan di sini:
1. **TLS/HTTPS (`WiFiClientSecure`)**: Server Google mewajibkan koneksi terenkripsi HTTPS (port 443). Pada proyek ini digunakan `client.setInsecure()` agar ESP32 langsung percaya pada koneksi SSL tanpa harus menanam file sertifikat root Google di memori flash ESP32.
2. **Mekanisme Redirect (`HTTPC_FORCE_FOLLOW_REDIRECTS`)**: Saat `script.google.com` menerima request GET, Google **tidak langsung** mengirim jawaban `200 OK`, melainkan mengirim `302 Found` (mengalihkan respon ke domain `script.googleusercontent.com`). Oleh karena itu `http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS)` wajib dipasang agar ESP32 otomatis mengikuti pengalihan tersebut sampai mendapat kode `200 OK`.

### Tahap 4: Bagaimana Google Apps Script & Google Sheets Mendeteksi UID = "Fadhli"
> **Catatan Penting:** Kode Google Apps Script berjalan di cloud Google (di balik URL `https://script.google.com/macros/s/.../exec`), bukan di dalam file `.ino`. Secara konseptual, proses "mendeteksi UID ini milik Fadhli" dilakukan di sisi Google Sheets / Apps Script dengan cara membandingkan parameter `uid` yang masuk terhadap **tabel data mahasiswa/kartu**.

Saat request `?uid=0A3B1F9C` sampai ke Google Apps Script, fungsi `doGet(e)` di server menangkap nilainya melalui `e.parameter.uid`. Dari sini ada **dua mekanisme standar** yang biasa dipakai di sistem presensi Google Sheets:

#### Cara A: Pencocokan di Dalam Google Apps Script (`doGet(e)`) — *Server-Side Lookup*
Di dalam file Google Sheets dibuat **2 tab (sheet)**:
1. **Sheet `Database` (Master Data)**: berisi daftar pemilik kartu/NIM.

   | Kolom A (`UID / NIM`) | Kolom B (`NIM`) | Kolom C (`Nama`) | Kolom D (`Kelas`) |
   | :--- | :--- | :--- | :--- |
   | `0A3B1F9C` | `250605110062` | `Fadhli Shabri Irawan` | `TI-B` |
   | `250605110062` | `250605110062` | `Fadhli Shabri Irawan` | `TI-B` |
   | `E4129901` | `250605110050` | `Arief Firmansyah` | `TI-B` |

2. **Sheet `Log_Presensi` (Data Kehadiran)**: tempat mencatat setiap tap kartu.

**Alur logika di Apps Script:**
1. Apps Script mengambil nilai yang dikirim ESP32: `var uidMasuk = e.parameter.uid;` (misal `"0A3B1F9C"`).
2. Script membaca seluruh baris di Sheet `Database` (`getDataRange().getValues()`).
3. Script melakukan perulangan (`for`) membandingkan setiap sel di Kolom A dengan `uidMasuk`.
4. Jika ketemu baris yang cocok (`row[0] == uidMasuk`):
   - Script mengambil `nama = row[2]` $\rightarrow$ `"Fadhli Shabri Irawan"`, dan `nim = row[1]`.
   - Status diset `"Hadir"` (atau `"Terdaftar"`).
5. Jika tidak ada di Sheet `Database`:
   - `nama = "Tidak Terdaftar"`, status bisa dicatat sebagai `"Guest / Unknown"`.
6. Script mencatat waktu server (`new Date()`) dan memanggil `sheetLog.appendRow([waktu, uidMasuk, nim, nama, status])` sehingga langsung muncul baris baru di Google Sheets:
   - `03/12/2026 14:30:05 | 0A3B1F9C | 250605110062 | Fadhli Shabri Irawan | Hadir`
7. Terakhir, `doGet(e)` mengembalikan respon teks (`ContentService.createTextOutput("OK - Fadhli")`), yang membuat ESP32 menerima HTTP code `200` dan menampilkan `"TERCATAT"` di layar OLED.

#### Cara B: Pencocokan Menggunakan Rumus Google Sheets (`VLOOKUP` / `XLOOKUP`)
Pada pola kedua, Apps Script bekerja lebih sederhana: hanya mencatat `[Timestamp, UID]` ke Sheet `Log_Presensi` memakai `appendRow()`. Lalu di kolom `Nama` pada Sheet `Log_Presensi`, Google Sheets secara otomatis mencocokkan UID terhadap Sheet `Database` menggunakan rumus:
```excel
=ARRAYFORMULA(IF(B2:B="", "", IFERROR(VLOOKUP(B2:B, Database!A:C, 3, FALSE), "Tidak Terdaftar")))
```
- Begitu Apps Script menulis `0A3B1F9C` di sel `B2`, rumus `VLOOKUP` langsung mencari `0A3B1F9C` pada kolom A di tab `Database`, lalu mengambil nilai kolom ke-3 yaitu `"Fadhli Shabri Irawan"`.

> **Fakta pada Firmware Saat Ini:** Pada baris 414–418 di `esp32_classic_csi.ino`, ESP32 baru memeriksa `return (httpCode == 200);` dan mencetak respon server ke Serial Monitor (`Serial.println("Respon Server: " + payload);`), namun belum menampilkan nama `"Fadhli"` ke layar OLED (yang tampil di OLED saat ini adalah `"TERCATAT"` dan `"ID: <UID/NIM>"`).

---

## 3. Penjelasan Lengkap Setiap Blok Kode (`esp32_classic_csi.ino`)

Berikut bedah seluruh 428 baris kode dari atas ke bawah agar mudah dipahami dan dijelaskan saat sesi tanya-jawab demo.

---

### Blok 1: Library / Header (Baris 1–9)
```cpp
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Keypad.h>
```
- `SPI.h` & `MFRC522.h`: Komunikasi serial sinkron kecepatan tinggi (SPI) untuk membaca modul RFID RC522.
- `Wire.h`, `Adafruit_GFX.h`, `Adafruit_SSD1306.h`: Komunikasi I2C (`Wire`) dan library grafis untuk menggambar teks, kotak bulat, serta lingkaran (animasi wajah Mochi) pada layar OLED 128x64.
- `WiFi.h`, `WiFiClientSecure.h`, `HTTPClient.h`: Menghubungkan ESP32 ke Wi-Fi, membuat koneksi SSL/TLS terenkripsi (`HTTPS`), dan melakukan request `HTTP GET` beserta follow redirect.
- `Keypad.h`: Library pemindaian matriks tombol 4x4 (*row-column scanning* dan *debouncing* dasar).

---

### Blok 2: Konfigurasi Pin & Inisialisasi Objek Periferal (Baris 11–48)

1. **OLED SSD1306 (Baris 11–17):**
   - Resolusi layar `128x64`, `OLED_SDA = 27`, `OLED_SCL = 26`, alamat I2C `0x3C`.
   - Parameter `-1` pada `Adafruit_SSD1306(..., &Wire, -1)` artinya layar OLED I2C tidak memakai pin hardware `RESET` terpisah.
2. **RFID RC522 via VSPI (Baris 19–25):**
   - `SS_PIN (SDA) = 21`, `RST_PIN = 22`, `MOSI = 23`, `MISO = 19`, `SCK = 18`.
   - `SS_PIN` dipindah dari pin default `5` ke `21` karena pin `5` dipakai oleh keypad.
3. **Ultrasonik HC-SR04 & Buzzer (Baris 27–30):**
   - `TRIG_PIN = 14` (mengirim pulsa suara 40 kHz), `ECHO_PIN = 12` (menerima pantulan), `BUZZER_PIN = 13`.
4. **Keypad 4x4 (Baris 32–43):**
   - Array `keys[4][4]` mendefinisikan tata letak karakter fisik `1-9`, `0`, `*`, `#`, dan `A-D`.
   - `rowPins = {32, 33, 25, 4}` dihubungkan ke 4 pin baris; `colPins = {16, 17, 5, 15}` ke 4 pin kolom.
   - `makeKeymap(keys)` menerjemahkan posisi `(baris, kolom)` yang tertekan menjadi karakter `char`.
5. **Pengaturan Wi-Fi & Server (Baris 45–48):**
   - `ssid = "UIN-WIFI"`, `password = ""` (Wi-Fi terbuka tanpa password).
   - `googleScriptUrl`: URL deployment Web App dari Google Apps Script yang berakhir dengan `/exec`.

---

### Blok 3: Parameter Waktu, State Machine, & Variabel Global (Baris 50–71)

- **Konstanta Waktu & Jarak (Baris 51–57):**
  - `PRESENCE_DIST_CM = 30`: Jarak maksimal seseorang dianggap berada di depan alat (30 cm).
  - `AWAKE_TIMEOUT_MS = 5000`: Layar tetap menyala selama 5 detik setelah objek terakhir terdeteksi.
  - `ULTRA_INTERVAL_MS = 80`: Sensor ultrasonik hanya ditembak setiap 80 ms (tidak setiap iterasi loop, agar gelombang suara sebelumnya sudah mereda dan CPU tidak sibuk terus).
  - `BLINK_INTERVAL_MS = 2800` & `BLINK_DURATION_MS = 120`: Mochi berkedip tiap 2,8 detik selama 0,12 detik.
  - `LOOK_INTERVAL_MS = 1900`: Mochi melirik kiri/tengah/kanan tiap 1,9 detik.
  - `KEYPAD_TIMEOUT_MS = 10000`: Jika user berhenti mengetik selama 10 detik, input otomatis dibatalkan.
- **State Machine & Flag (Baris 59–71):**
  - `enum DisplayState { STATE_NONE, STATE_SLEEP, STATE_IDLE, STATE_BLINK };`: Melacak kondisi layar OLED saat ini supaya layar tidak digambar ulang terus-menerus jika statusnya belum berubah (mencegah layar berkedip/*flicker*).
  - `lastUltraTime`, `lastPresenceTime`, `lastBlinkTime`, `lastLookTime`, `lastKeypadTime`: Menyimpan timestamp `millis()` untuk timing **non-blocking** (pengganti `delay()`).
  - `isBlinking`, `isTyping`, `eyeOffsetX`, `keypadInput`: Menyimpan status kedipan, status mode ketik manual, arah lirikan mata (`-5`, `0`, `5`), dan string NIM yang sedang diketik.

---

### Blok 4: Fungsi `setup()` — Tahap Booting (Baris 73–109)

Dijalankan **1 kali** saat ESP32 menyala:
1. `Serial.begin(115200);` — Mengaktifkan komunikasi debug ke Serial Monitor laptop.
2. Menyiapkan pin `BUZZER_PIN` & `TRIG_PIN` sebagai `OUTPUT` (posisi awal `LOW`), serta `ECHO_PIN` sebagai `INPUT`.
3. `Wire.begin(OLED_SDA, OLED_SCL);` — Memulai bus I2C di pin custom `27` dan `26`, lalu memanggil `display.begin(...)`. Jika OLED gagal terdeteksi, program berhenti di `while (true);` (baris 84–87).
4. `SPI.begin(...)` & `rfid.PCD_Init();` — Menginisialisasi SPI dan chip RC522, lalu memanggil `rfid.PCD_DumpVersionToSerial()` (baris 96) untuk memastikan firmware RC522 terbaca (biasanya muncul versi `0x92` atau `0x91` di Serial Monitor jika wiring SPI benar).
5. `drawMochiConnecting();` — Menampilkan teks `"Connecting WiFi..."` di OLED.
6. `WiFi.begin(ssid, password);` & `while (WiFi.status() != WL_CONNECTED)` — Menghubungkan ESP32 ke `UIN-WIFI` hingga mendapat alamat IP.
7. `beepPattern(2, 80);` — Membunyikan buzzer 2 kali sebagai tanda alat sudah online dan siap dipakai, lalu mencatat `lastPresenceTime = millis()` agar layar langsung bangun saat awal nyala.

---

### Blok 5: Fungsi `loop()` — Siklus Utama Non-Blocking (Baris 111–194)

Dijalankan berulang-ulang secara terus-menerus dengan urutan prioritas:

1. **Prioritas 1 — Baca Keypad (Baris 115–119):**
   - `char key = keypad.getKey();` mengecek apakah ada tombol yang baru ditekan. Jika ada, langsung masuk `handleKeypadPress(key, now)` lalu `return;` (memulai ulang loop dari atas agar respons tombol cepat).
2. **Timeout Mode Ketik (Baris 122–126):**
   - Jika `isTyping == true` tetapi selama 10 detik (`KEYPAD_TIMEOUT_MS`) tidak ada tombol ditekan, `keypadInput` dikosongkan dan mode ketik dimatikan.
3. **Prioritas 2 — Baca RFID (Baris 129–134):**
   - Mengecek `rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()`. Jika ada kartu ditempel, mode ketik (jika ada) dibatalkan dan langsung memanggil `handleRfidScan()`.
4. **Pengunci Layar Mode Ketik (Baris 137–139):**
   - `if (isTyping) return;` memastikan animasi wajah Mochi di bagian bawah `loop()` **tidak menimpa** layar input NIM selama pengguna masih mengetik di keypad.
5. **Deteksi Kehadiran Ultrasonik (Baris 142–150):**
   - Setiap `80 ms`, `readDistanceCm()` mengukur jarak. Jika `dist > 0 && dist <= 30`, `lastPresenceTime` diperbarui ke `now`.
   - `bool isAwake = (now - lastPresenceTime) < AWAKE_TIMEOUT_MS;` bernilai `true` jika dalam 5 detik terakhir ada orang di depan alat.
6. **Mesin Animasi Wajah Mochi (Baris 153–193):**
   - Jika `isAwake == true`:
     - Saat baru bangun dari `STATE_SLEEP`, menggambar `drawMochiWakeUp()` (mata setengah terbuka).
     - Tiap `1900 ms`, memilih arah mata acak dari `{-5, 0, 5, 0}` untuk melirik (`drawMochiIdle(eyeOffsetX)`).
     - Tiap `2800 ms`, menutup mata selama `120 ms` (`drawMochiBlink`) lalu membuka kembali (`drawMochiIdle`).
   - Jika `isAwake == false`:
     - Jika belum dalam `STATE_SLEEP`, membersihkan layar OLED (`display.clearDisplay(); display.display();`) agar OLED masuk mode gelap/hemat layar.

---

### Blok 6: Fungsi `handleKeypadPress()` — Pengolah Input Manual (Baris 196–224)

Dipanggil setiap kali 1 tombol keypad terdeteksi:
- Memperbarui `lastPresenceTime` & `lastKeypadTime` (supaya layar tidak mati saat mengetik) dan membunyikan bip singkat `35 ms`.
- **Jika tombol `'*'` (Baris 201–206):** Membatalkan input (`keypadInput = ""`, `isTyping = false`), sehingga layar kembali ke animasi Mochi.
- **Jika tombol `'#'` (Baris 207–215):** Jika `keypadInput` tidak kosong, menyalinnya ke `idToSend`, mengosongkan buffer, lalu memanggil `processAttendance(idToSend)` untuk dikirim ke Google Sheets.
- **Tombol lainnya (`0–9`, `A–D`) (Baris 216–223):** Menambahkan karakter ke `keypadInput` (maksimal 16 karakter), menyalakan flag `isTyping = true`, dan menggambar teks input ke OLED melalui `drawKeypadInput(keypadInput)`.

---

### Blok 7: Fungsi `handleRfidScan()` — Pengolah Kartu RFID (Baris 226–239)

Dipanggil saat kartu RFID terbaca:
1. Membentuk string `uid` dalam format **hexadesimal huruf kapital** dari `rfid.uid.uidByte[0 .. size-1]` (baris 227–232).
2. Mencetak UID ke Serial Monitor (`UID Terbaca: ...`).
3. Memanggil `processAttendance(uid);` untuk menampilkan animasi dan mengirim UID ke Google Sheets.
4. Memanggil `rfid.PICC_HaltA()` dan `rfid.PCD_StopCrypto1()` untuk mengakhiri sesi komunikasi dengan kartu supaya siap membaca scan berikutnya.

---

### Blok 8: Fungsi `processAttendance()` — Orkestrator Proses Presensi (Baris 241–267)

Menangani alur yang sama untuk **RFID maupun Keypad**:
1. Menampilkan wajah proses `"Memproses..."` (`drawMochiLoading`) + bip 1x (`90 ms`).
2. Memanggil `bool success = sendUidToSheets(identifier);` (blokir sementara hingga server membalas atau timeout 10 detik).
3. **Jika `success == true`:**
   - Menampilkan Mochi senang (`^ ^`), bip 2x (`70 ms`), tunggu `700 ms`, lalu tampilkan teks `"TERCATAT"` dan `"ID: <identifier>"`.
4. **Jika `success == false`:**
   - Menampilkan Mochi error (`x x`), bip panjang 1x (`450 ms`), tunggu `700 ms`, lalu tampilkan teks `"GAGAL KIRIM"` dan `"ID: <identifier>"`.
5. Menahan pesan status selama `1400 ms` (`delay(1400)`), lalu me-reset seluruh timer (`lastPresenceTime`, `lastBlinkTime`, `lastLookTime`, `currentDisplayState = STATE_NONE`) agar setelah selesai presensi wajah Mochi kembali normal.

---

### Blok 9: Fungsi Sensor Ultrasonik & Buzzer (Baris 269–290)

- **`readDistanceCm()` (Baris 271–281):**
  - Mengirim pulsa `HIGH` selama `10 µs` di `TRIG_PIN` untuk memicu gelombang ultrasonik HC-SR04.
  - `pulseIn(ECHO_PIN, HIGH, 6000)` mengukur lama pantulan kembali dalam mikrodetik, dengan **timeout `6000 µs` (6 ms)** (setara ~1 meter). Jika tidak ada pantulan (`duration == 0`), mengembalikan `-1` agar loop tidak macet menunggu 1 detik seperti default `pulseIn()`.
  - Menghitung jarak dengan rumus kecepatan suara di udara ($0.034\text{ cm}/\mu\text{s}$ dibagi 2 karena bolak-balik): `duration * 0.034 / 2`.
- **`beepPattern(int times, int durationMs)` (Baris 283–290):**
  - Menyalakan `BUZZER_PIN` (`HIGH`) selama `durationMs`, lalu `LOW`. Jika `times > 1`, memberi jeda `70 ms` antar bunyi.

---

### Blok 10: Fungsi Tampilan OLED (Baris 292–388)

Seluruh fungsi memakai pola: `display.clearDisplay()` $\rightarrow$ gambar ke buffer RAM $\rightarrow$ `display.display()` (kirim seluruh buffer 1024 byte ke OLED via I2C):
- `drawMochiConnecting()` (L294): Dua mata kotak bulat + teks `"Connecting WiFi..."`.
- `drawMochiWakeUp()` (L305): Dua mata pipih (tinggi 18 px), efek bangun tidur.
- `drawMochiIdle(int offsetX)` (L312): Dua mata bulat besar (tinggi 36 px) dengan pupil hitam (`fillCircle` warna `SSD1306_BLACK`) yang bergeser sesuai `offsetX` (`-5`, `0`, `5`).
- `drawMochiBlink(int offsetX)` (L321): Dua garis horizontal tipis (tinggi 5 px), efek mata berkedip.
- `drawKeypadInput(String input)` (L328): Judul `"INPUT ID / NIM:"`, teks input ukuran `2`, dan petunjuk `"[*] Hapus  [#] Kirim"` di bawah.
- `drawMochiLoading(String uid)` (L345): Mata fokus + teks `"Memproses..."`.
- `drawMochiHappy()` (L356): Teks mata `"^   ^"` + mulut tersenyum (lingkaran yang setengah bagian atasnya ditutup kotak hitam).
- `drawMochiError()` (L367): Teks mata `"x   x"`.
- `drawStatusMessage(String title, String subtext)` (L376): Judul besar (`TERCATAT` / `GAGAL KIRIM`) + baris kecil `"ID: <subtext>"`.

---

### Blok 11: Fungsi `sendUidToSheets()` — Pengirim Data Cloud (Baris 390–428)

1. Mengecek `if (WiFi.status() != WL_CONNECTED)`: jika putus, langsung batal dan return `false`.
2. Membuat objek `WiFiClientSecure client;` dan memanggil `client.setInsecure();` untuk koneksi HTTPS tanpa verifikasi sertifikat CA.
3. Menyusun URL `googleScriptUrl + "?uid=" + uid`.
4. Mengkonfigurasi `HTTPClient http`:
   - `HTTPC_FORCE_FOLLOW_REDIRECTS` (maksimal 5 redirect) untuk menangani HTTP 302 khas Google Apps Script.
   - `setTimeout(10000)` memberi batas waktu tunggu respon maksimal 10 detik.
5. Menjalankan `int httpCode = http.GET();`:
   - Jika `httpCode > 0`: membaca isi respon server (`http.getString()`), mencetak ke Serial Monitor, menutup koneksi (`http.end()`), dan mengembalikan `true` jika `httpCode == 200`.
   - Jika `httpCode <= 0` (timeout / gagal koneksi): mencetak pesan error (`http.errorToString(httpCode)`) dan mengembalikan `false`.

---

## 4. Poin Cepat Persiapan Tanya-Jawab Saat Demo Progres

- **Kenapa pakai 2 protokol komunikasi berbeda (SPI untuk RFID, I2C untuk OLED)?**  
  Karena modul MFRC522 memang bekerja lewat SPI (4 pin data + RST, kecepatan tinggi), sedangkan OLED SSD1306 bekerja lewat I2C (hanya butuh 2 pin SDA/SCL). Karena beda bus, keduanya tidak bentrok sama sekali.
- **Kenapa `pulseIn` dikasih batas `6000` mikrodetik?**  
  Supaya saat tidak ada orang di depan alat, ESP32 maksimal hanya menunggu 6 ms (jarak ~1 meter). Tanpa angka `6000`, default `pulseIn` menunggu sampai 1 detik penuh yang akan membuat pembacaan RFID dan keypad terasa macet.
- **Kenapa kirim ke Google Sheets pakai `HTTPC_FORCE_FOLLOW_REDIRECTS`?**  
  Karena Google Apps Script Web App selalu menjawab request awal dengan redirect `302` ke `script.googleusercontent.com` sebelum menjalankan skrip dan membalas `200 OK`.
- **Bagaimana Google Sheets tahu kartu tertentu milik "Fadhli"?**  
  ESP32 membaca UID fisik kartu (misal `0A3B1F9C`) lalu mengirimnya via query `?uid=0A3B1F9C`. Di Google Sheets, UID tersebut dicocokkan dengan tabel master (`Database`) yang sudah memetakan `0A3B1F9C -> Fadhli` (baik melalui skrip lookup di Apps Script `doGet(e)` maupun rumus `VLOOKUP` di Google Sheets), lalu dicatat ke log presensi bersama timestamp-nya.
