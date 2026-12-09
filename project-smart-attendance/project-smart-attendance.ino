#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "secrets.h"

// ============================================================================
// SMART RFID ATTENDANCE & LOGGING SYSTEM - ENHANCED EDITION (NO PIN CHANGES)
// ============================================================================
// Peningkatan pada versi ENHANCE (tanpa mengubah satu pin pun):
// 1. Custom 4x4 Matrix Keypad Scanner dengan settling time (us), 3x oversampling,
//    debounce stabil (40 ms), anti-ghosting multi-tombol, dan tombol [D] Backspace.
// 2. Proteksi UI OLED: input NIM 10-16 digit tidak menimpa petunjuk tombol,
//    serta pesan status "TERCATAT" / "GAGAL!" bebas overflow layar.
// 3. Ketahanan Wi-Fi: timeout non-blocking di setup() & auto-reconnect di loop().
// 4. Perbaikan RFID: PICC_HaltA() dipanggil sebelum HTTP, cooldown anti-double-tap,
//    dan RFID tidak menghapus input NIM yang sedang diketik.
// 5. Perbaikan animasi Mochi (STATE_WAKEUP stabil, randomSeed, anti-double-redraw)
//    dan perbaikan edge case ultrasonik jarak < 1 cm.
// ============================================================================

// 1. Konfigurasi OLED (I2C: SDA=27, SCL=26) - PIN TETAP
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_SDA 27
#define OLED_SCL 26
#define OLED_ADDR 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// 2. Konfigurasi RFID RC522 (Standar VSPI) - PIN TETAP
#define SS_PIN   21
#define RST_PIN  22
#define MOSI_PIN 23
#define MISO_PIN 19
#define SCK_PIN  18
MFRC522 rfid(SS_PIN, RST_PIN);

// 3. Konfigurasi Sensor Ultrasonik & Buzzer - PIN TETAP
#define TRIG_PIN   14
#define ECHO_PIN   12
#define BUZZER_PIN 13

// 4. Konfigurasi Keypad 4x4 - PIN TETAP
const byte ROWS = 4;
const byte COLS = 4;
const char keys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};
// Pemetaan disesuaikan dengan kabel fisik saat ini (tanpa memindah kabel breadboard):
// Fisik Baris (R1..R4) -> GPIO {25, 33, 32, 5}
// Fisik Kolom (C1..C4) -> GPIO {17, 16, 4, 15}
const byte rowPins[ROWS] = {25, 33, 32, 5};
const byte colPins[COLS] = {17, 16, 4, 15};

// 5. Pengaturan Wi-Fi & Endpoint Server (diambil dari secrets.h)
const char* ssid = WIFI_SSID;
const char* password = WIFI_PASSWORD;
const String googleScriptUrl = GOOGLE_SCRIPT_URL;

// 6. Parameter Waktu & Jarak
const int PRESENCE_DIST_CM = 30;
const unsigned long AWAKE_TIMEOUT_MS = 5000;
const unsigned long ULTRA_INTERVAL_MS = 80;
const unsigned long WAKEUP_DURATION_MS = 260;
const unsigned long BLINK_INTERVAL_MS = 2800;
const unsigned long BLINK_DURATION_MS = 120;
const unsigned long LOOK_INTERVAL_MS = 1900;
const unsigned long KEYPAD_TIMEOUT_MS = 10000;
const unsigned long KEYPAD_SCAN_INTERVAL_MS = 10;
const unsigned long RFID_COOLDOWN_MS = 3000;
const unsigned long WIFI_SETUP_TIMEOUT_MS = 15000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;

enum DisplayState { STATE_NONE, STATE_SLEEP, STATE_WAKEUP, STATE_IDLE, STATE_BLINK };
DisplayState currentDisplayState = STATE_NONE;

unsigned long lastUltraTime = 0;
unsigned long lastPresenceTime = 0;
unsigned long lastWakeupTime = 0;
unsigned long lastBlinkTime = 0;
unsigned long lastLookTime = 0;
unsigned long lastKeypadTime = 0;
unsigned long lastKeypadScanTime = 0;
unsigned long lastWifiCheckTime = 0;
unsigned long lastRfidTime = 0;

bool isBlinking = false;
bool isTyping = false;
int eyeOffsetX = 0;
String keypadInput = "";
String lastRfidUid = "";

// State Internal Scanner Keypad Stabil
char kpCandidateKey = '\0';
byte kpStableCount = 0;
byte kpReleaseCount = 0;
bool kpWaitRelease = false;

// --- DEKLARASI FUNGSI ---
void initKeypad();
char scanKeypadStable(unsigned long now);
void handleKeypadPress(char key, unsigned long now);
void handleRfidScan();
void processAttendance(String identifier);
long readDistanceCm();
void beepPattern(int times, int durationMs);
bool sendUidToSheets(String uid);
void drawMochiConnecting(byte dotStep);
void drawMochiWakeUp();
void drawMochiIdle(int offsetX);
void drawMochiBlink(int offsetX);
void drawKeypadInput(String input);
void drawMochiLoading();
void drawMochiHappy();
void drawMochiError();
void drawStatusMessage(String title, String subtext, String hint);

void setup() {
  Serial.begin(115200);
  randomSeed(esp_random());

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  initKeypad();

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("OLED tidak terdeteksi! Cek kabel SDA(27)/SCL(26) & alamat I2C."));
    while (true);
  }

  // Inisialisasi SPI & RC522
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(50);

  Serial.print(F("Cek Modul RC522 -> "));
  rfid.PCD_DumpVersionToSerial();

  // Koneksi Wi-Fi dengan batas timeout agar alat tidak hang permanen saat Wi-Fi lambat
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  Serial.print(F("Menghubungkan ke WiFi"));

  unsigned long wifiStart = millis();
  byte dotStep = 0;
  while (WiFi.status() != WL_CONNECTED && (millis() - wifiStart < WIFI_SETUP_TIMEOUT_MS)) {
    drawMochiConnecting(dotStep % 4);
    dotStep++;
    delay(400);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Terhubung! IP: " + WiFi.localIP().toString());
    beepPattern(2, 80);
  } else {
    Serial.println(F("\nWiFi belum terhubung saat boot, lanjut mode siaga (auto-reconnect aktif)."));
    drawStatusMessage("WIFI PENDING", "Auto-Retry", "Alat Siap Scan");
    beepPattern(1, 200);
    delay(1000);
  }

  unsigned long now = millis();
  lastPresenceTime = now;
  lastBlinkTime = now;
  lastLookTime = now;
  lastWifiCheckTime = now;
}

void loop() {
  unsigned long now = millis();

  // 0. Jaga koneksi Wi-Fi tetap hidup secara non-blocking
  if (WiFi.status() != WL_CONNECTED && (now - lastWifiCheckTime >= WIFI_RECONNECT_INTERVAL_MS)) {
    lastWifiCheckTime = now;
    Serial.println(F("WiFi terputus, mencoba reconnect..."));
    WiFi.reconnect();
  }

  // 1. Cek Input Keypad (Scanner stabil anti-phantom & anti-bleed)
  char key = scanKeypadStable(now);
  if (key != '\0') {
    handleKeypadPress(key, now);
    return;
  }

  // Reset mode ketik jika tidak ada tombol ditekan selama 10 detik
  if (isTyping && (now - lastKeypadTime >= KEYPAD_TIMEOUT_MS)) {
    isTyping = false;
    keypadInput = "";
    lastPresenceTime = now;
    lastBlinkTime = now;
    lastLookTime = now;
    currentDisplayState = STATE_NONE;
    Serial.println(F("Keypad: Timeout input, kembali ke standby."));
  }

  // 2. Cek Kartu RFID (hanya saat tidak sedang mengetik NIM agar ketikan tidak terhapus)
  if (!isTyping && rfid.PICC_IsNewCardPresent()) {
    if (rfid.PICC_ReadCardSerial()) {
      handleRfidScan();
      return;
    } else {
      rfid.PICC_HaltA();
    }
  }

  // Jangan timpa layar OLED dengan animasi Mochi saat pengguna sedang mengetik
  if (isTyping) {
    return;
  }

  // 3. Cek Jarak Sensor Ultrasonik (Radius 30 cm, Interval 80 ms)
  if (now - lastUltraTime >= ULTRA_INTERVAL_MS) {
    lastUltraTime = now;
    long dist = readDistanceCm();
    if (dist > 0 && dist <= PRESENCE_DIST_CM) {
      lastPresenceTime = now;
    }
  }

  bool isAwake = (now - lastPresenceTime) < AWAKE_TIMEOUT_MS;

  // 4. Kontrol Animasi Wajah Mochi di OLED (Non-blocking & Anti-Double-Redraw)
  if (isAwake) {
    if (currentDisplayState == STATE_SLEEP) {
      drawMochiWakeUp();
      currentDisplayState = STATE_WAKEUP;
      lastWakeupTime = now;
      lastLookTime = now;
      lastBlinkTime = now;
      isBlinking = false;
      return;
    }

    if (currentDisplayState == STATE_WAKEUP) {
      if (now - lastWakeupTime >= WAKEUP_DURATION_MS) {
        drawMochiIdle(eyeOffsetX);
        currentDisplayState = STATE_IDLE;
      }
      return;
    }

    if (!isBlinking && (now - lastBlinkTime >= BLINK_INTERVAL_MS)) {
      isBlinking = true;
      lastBlinkTime = now;
      if (currentDisplayState != STATE_BLINK) {
        drawMochiBlink(eyeOffsetX);
        currentDisplayState = STATE_BLINK;
      }
    } else if (isBlinking && (now - lastBlinkTime >= BLINK_DURATION_MS)) {
      isBlinking = false;
      lastBlinkTime = now;
      drawMochiIdle(eyeOffsetX);
      currentDisplayState = STATE_IDLE;
    } else if (!isBlinking && (now - lastLookTime >= LOOK_INTERVAL_MS)) {
      lastLookTime = now;
      int dirs[] = {-5, 0, 5, 0};
      eyeOffsetX = dirs[random(0, 4)];
      drawMochiIdle(eyeOffsetX);
      currentDisplayState = STATE_IDLE;
    } else if (!isBlinking && currentDisplayState != STATE_IDLE) {
      drawMochiIdle(eyeOffsetX);
      currentDisplayState = STATE_IDLE;
    }
  } else {
    if (currentDisplayState != STATE_SLEEP) {
      display.clearDisplay();
      display.display();
      eyeOffsetX = 0;
      isBlinking = false;
      currentDisplayState = STATE_SLEEP;
    }
  }
}

// --- CUSTOM KEYPAD SCANNER STABIL (TANPA UBAH PIN) ---

void initKeypad() {
  for (byte r = 0; r < ROWS; r++) {
    pinMode(rowPins[r], INPUT_PULLUP);
  }
  for (byte c = 0; c < COLS; c++) {
    pinMode(colPins[c], INPUT_PULLUP);
  }
}

char scanKeypadStable(unsigned long now) {
  if (now - lastKeypadScanTime < KEYPAD_SCAN_INTERVAL_MS) {
    return '\0';
  }
  lastKeypadScanTime = now;

  char detectedKey = '\0';
  byte pressedCount = 0;
  byte hitRow = 0;
  byte hitCol = 0;

  for (byte c = 0; c < COLS; c++) {
    pinMode(colPins[c], OUTPUT);
    digitalWrite(colPins[c], LOW);
    delayMicroseconds(80); // Settling time agar RC kabel breadboard stabil

    for (byte r = 0; r < ROWS; r++) {
      // 3x oversampling per tombol untuk menolak spike EMI sesaat (phantom input)
      byte lowCount = 0;
      for (byte s = 0; s < 3; s++) {
        if (digitalRead(rowPins[r]) == LOW) lowCount++;
        if (s < 2) delayMicroseconds(15);
      }
      if (lowCount == 3) {
        detectedKey = keys[r][c];
        hitRow = r;
        hitCol = c;
        pressedCount++;
      }
    }

    // Pulihkan kolom aktif HIGH sebentar agar kapasitansi baris tidak bocor ke kolom berikutnya
    digitalWrite(colPins[c], HIGH);
    delayMicroseconds(20);
    pinMode(colPins[c], INPUT_PULLUP);
    delayMicroseconds(30);
  }

  // Tunggu tombol benar-benar dilepas stabil (30 ms) sebelum menerima ketukan berikutnya
  if (kpWaitRelease) {
    if (pressedCount == 0) {
      kpReleaseCount++;
      if (kpReleaseCount >= 3) {
        kpWaitRelease = false;
        kpReleaseCount = 0;
        kpCandidateKey = '\0';
        kpStableCount = 0;
      }
    } else {
      kpReleaseCount = 0;
    }
    return '\0';
  }

  // Tolak jika terbaca lebih dari 1 tombol sekaligus (crosstalk / ghosting)
  if (pressedCount != 1) {
    kpCandidateKey = '\0';
    kpStableCount = 0;
    return '\0';
  }

  // Konfirmasi tombol yang sama stabil selama 4 siklus x 10 ms = 40 ms
  if (detectedKey == kpCandidateKey) {
    if (kpStableCount < 255) kpStableCount++;
    if (kpStableCount == 4) {
      kpWaitRelease = true;
      kpReleaseCount = 0;
      Serial.print(F("[KEYPAD] R"));
      Serial.print(hitRow);
      Serial.print(F(" C"));
      Serial.print(hitCol);
      Serial.print(F(" -> "));
      Serial.println(detectedKey);
      return detectedKey;
    }
  } else {
    kpCandidateKey = detectedKey;
    kpStableCount = 1;
  }

  return '\0';
}

void handleKeypadPress(char key, unsigned long now) {
  lastPresenceTime = now;
  lastKeypadTime = now;

  if (key == '*') {
    // Hapus semua & batal ketik
    beepPattern(1, 35);
    keypadInput = "";
    isTyping = false;
    lastBlinkTime = now;
    lastLookTime = now;
    currentDisplayState = STATE_NONE;
    Serial.println(F("Keypad: Input dibatalkan."));
  } else if (key == 'D') {
    // Backspace: hapus 1 digit terakhir saat sedang mengetik
    if (isTyping && keypadInput.length() > 0) {
      beepPattern(1, 30);
      keypadInput.remove(keypadInput.length() - 1);
      if (keypadInput.length() == 0) {
        isTyping = false;
        currentDisplayState = STATE_NONE;
      } else {
        drawKeypadInput(keypadInput);
      }
    }
  } else if (key == '#') {
    // Kirim NIM / ID yang diketik
    if (keypadInput.length() > 0) {
      beepPattern(1, 35);
      String idToSend = keypadInput;
      keypadInput = "";
      isTyping = false;
      Serial.println("Keypad Submit: " + idToSend);
      processAttendance(idToSend);
    } else {
      // Input kosong: beri feedback visual singkat
      beepPattern(1, 120);
      drawStatusMessage("KOSONG", "", "Ketik NIM Dulu");
      delay(800);
      lastPresenceTime = millis();
      currentDisplayState = STATE_NONE;
    }
  } else if (key >= '0' && key <= '9') {
    // Hanya terima digit 0-9 agar input NIM/PIN bersih dari phantom A/B/C
    beepPattern(1, 35);
    if (keypadInput.length() < 16) {
      keypadInput += key;
    }
    isTyping = true;
    drawKeypadInput(keypadInput);
  } else {
    // Tombol A, B, C diabaikan untuk input NIM (tetap dicatat di Serial untuk diagnostik)
    Serial.print(F("Keypad: Tombol non-digit diabaikan -> "));
    Serial.println(key);
  }
}

void handleRfidScan() {
  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(rfid.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();

  // Hentikan sesi kartu segera setelah UID terbaca (sebelum request HTTP)
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();

  unsigned long now = millis();
  if (uid == lastRfidUid && (now - lastRfidTime < RFID_COOLDOWN_MS)) {
    Serial.println("RFID Cooldown (abaikan tap ganda): " + uid);
    return;
  }

  Serial.println("UID Terbaca: " + uid);
  processAttendance(uid);

  lastRfidUid = uid;
  lastRfidTime = millis();
}

void processAttendance(String identifier) {
  drawMochiLoading();
  beepPattern(1, 90);

  bool success = sendUidToSheets(identifier);

  if (success) {
    drawMochiHappy();
    beepPattern(2, 70);
    delay(700);
    drawStatusMessage("TERCATAT", identifier, "Presensi Sukses");
  } else {
    drawMochiError();
    beepPattern(1, 450);
    delay(700);
    drawStatusMessage("GAGAL!", identifier, "Cek WiFi / Server");
  }

  delay(1400);

  unsigned long now = millis();
  lastPresenceTime = now;
  lastBlinkTime = now;
  lastLookTime = now;
  isBlinking = false;
  eyeOffsetX = 0;
  currentDisplayState = STATE_NONE;
}

// --- FUNGSI ULTRASONIK & BUZZER ---

long readDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  unsigned long duration = pulseIn(ECHO_PIN, HIGH, 6000);
  if (duration == 0) return -1;
  long cm = (long)(duration * 0.034 / 2);
  return (cm == 0) ? 1 : cm; // Objek sangat dekat (< 1 cm) tetap dihitung hadir
}

void beepPattern(int times, int durationMs) {
  for (int i = 0; i < times; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(durationMs);
    digitalWrite(BUZZER_PIN, LOW);
    if (times > 1 && i < times - 1) delay(70);
  }
}

// --- ANIMASI WAJAH MOCHI ROBOT & INPUT KEYPAD (OLED 128x64) ---

void drawMochiConnecting(byte dotStep) {
  display.clearDisplay();
  display.fillRoundRect(22, 12, 28, 28, 8, SSD1306_WHITE);
  display.fillRoundRect(78, 12, 28, 28, 8, SSD1306_WHITE);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(10, 48);
  display.print("Connecting WiFi");
  for (byte i = 0; i < dotStep; i++) {
    display.print(".");
  }
  display.display();
}

void drawMochiWakeUp() {
  display.clearDisplay();
  display.fillRoundRect(22, 22, 30, 18, 6, SSD1306_WHITE);
  display.fillRoundRect(76, 22, 30, 18, 6, SSD1306_WHITE);
  display.display();
}

void drawMochiIdle(int offsetX) {
  display.clearDisplay();
  display.fillRoundRect(22 + offsetX, 14, 30, 36, 9, SSD1306_WHITE);
  display.fillRoundRect(76 + offsetX, 14, 30, 36, 9, SSD1306_WHITE);
  display.fillCircle(30 + offsetX, 22, 3, SSD1306_BLACK);
  display.fillCircle(84 + offsetX, 22, 3, SSD1306_BLACK);
  display.display();
}

void drawMochiBlink(int offsetX) {
  display.clearDisplay();
  display.fillRoundRect(22 + offsetX, 30, 30, 5, 2, SSD1306_WHITE);
  display.fillRoundRect(76 + offsetX, 30, 30, 5, 2, SSD1306_WHITE);
  display.display();
}

void drawKeypadInput(String input) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);

  display.setTextSize(1);
  display.setCursor(4, 3);
  display.print("INPUT ID / NIM:");

  // Kotak area ketik agar rapi dan tidak bertumpuk dengan petunjuk bawah
  display.drawRoundRect(2, 15, 124, 30, 4, SSD1306_WHITE);

  if (input.length() <= 9) {
    // 1..9 digit: muat ukuran besar (12 px/karakter -> max 108 px)
    display.setTextSize(2);
    int textWidth = input.length() * 12;
    int startX = (128 - textWidth) / 2;
    display.setCursor(startX, 22);
    display.print(input);
  } else {
    // 10..16 digit (misal NIM 12 digit): otomatis mengecil ke size 1 agar tetap 1 baris rapi
    display.setTextSize(1);
    int textWidth = input.length() * 6;
    int startX = (128 - textWidth) / 2;
    if (startX < 6) startX = 6;
    display.setCursor(startX, 26);
    display.print(input);
  }

  display.setTextSize(1);
  display.setCursor(1, 52);
  display.print("[*]Batal [D]Del [#]OK");
  display.setTextWrap(true);
  display.display();
}

void drawMochiLoading() {
  display.clearDisplay();
  display.fillRoundRect(26, 10, 26, 26, 7, SSD1306_WHITE);
  display.fillRoundRect(76, 10, 26, 26, 7, SSD1306_WHITE);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(28, 46);
  display.print("Memproses...");
  display.display();
}

void drawMochiHappy() {
  display.clearDisplay();
  display.setTextSize(3);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(20, 14);
  display.print("^   ^");
  display.drawCircle(64, 44, 6, SSD1306_WHITE);
  display.fillRect(57, 37, 15, 7, SSD1306_BLACK);
  display.display();
}

void drawMochiError() {
  display.clearDisplay();
  display.setTextSize(3);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(20, 18);
  display.print("x   x");
  display.display();
}

void drawStatusMessage(String title, String subtext, String hint) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);

  if (title.length() <= 10) {
    display.setTextSize(2);
    int titleX = (128 - (int)title.length() * 12) / 2;
    if (titleX < 0) titleX = 0;
    display.setCursor(titleX, 6);
    display.print(title);
  } else {
    display.setTextSize(1);
    int titleX = (128 - (int)title.length() * 6) / 2;
    if (titleX < 0) titleX = 0;
    display.setCursor(titleX, 10);
    display.print(title);
  }

  display.setTextSize(1);
  if (subtext.length() > 0) {
    String idLine = "ID: " + subtext;
    int idX = (128 - (int)idLine.length() * 6) / 2;
    if (idX < 2) idX = 2;
    display.setCursor(idX, 32);
    display.print(idLine);
  }

  if (hint.length() > 0) {
    int hintX = (128 - (int)hint.length() * 6) / 2;
    if (hintX < 2) hintX = 2;
    display.setCursor(hintX, 50);
    display.print(hint);
  }

  display.setTextWrap(true);
  display.display();
}

// --- KIRIM DATA KE SERVER ---

bool sendUidToSheets(String uid) {
  // Jika Wi-Fi sempat putus, coba pulihkan sebentar sebelum menyerah
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("WiFi terputus, mencoba hubungkan ulang sebelum kirim..."));
    WiFi.reconnect();
    unsigned long waitStart = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - waitStart < 4000)) {
      delay(200);
    }
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println(F("WiFi tetap terputus, gagal kirim data."));
      return false;
    }
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  String url = googleScriptUrl + "?uid=" + uid;

  // Gunakan FORCE_FOLLOW_REDIRECTS untuk Google Apps Script
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setRedirectLimit(5);
  http.setTimeout(10000);

  Serial.println("Mengirim ke: " + url);
  if (http.begin(client, url)) {
    int httpCode = http.GET();
    Serial.println("HTTP Code: " + String(httpCode));

    if (httpCode > 0) {
      String payload = http.getString();
      Serial.println("Respon Server: " + payload);
      http.end();

      if (httpCode != 200) {
        return false;
      }
      // Tolak jika respon 200 ternyata halaman login Google / error exception Apps Script
      if (payload.indexOf("accounts.google.com") >= 0 || payload.indexOf("Exception:") >= 0) {
        Serial.println(F("Respon HTTP 200 berisi error/login redirect, dianggap gagal."));
        return false;
      }
      return true;
    } else {
      Serial.println("Gagal HTTP GET: " + http.errorToString(httpCode));
      http.end();
      return false;
    }
  } else {
    Serial.println(F("Gagal inisialisasi HTTP."));
    return false;
  }
}
