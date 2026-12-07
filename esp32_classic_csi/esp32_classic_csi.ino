#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Keypad.h>
#include "secrets.h"

// 1. Konfigurasi OLED (I2C: SDA=27, SCL=26)
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_SDA 27
#define OLED_SCL 26
#define OLED_ADDR 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// 2. Konfigurasi RFID RC522 (Standar VSPI)
#define SS_PIN   21
#define RST_PIN  22
#define MOSI_PIN 23
#define MISO_PIN 19
#define SCK_PIN  18
MFRC522 rfid(SS_PIN, RST_PIN);

// 3. Konfigurasi Sensor Ultrasonik & Buzzer
#define TRIG_PIN   14
#define ECHO_PIN   12
#define BUZZER_PIN 13

// 4. Konfigurasi Keypad 4x4 (Pin Tersisa yang Aman)
const byte ROWS = 4;
const byte COLS = 4;
char keys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};
byte rowPins[ROWS] = {32, 33, 25, 4};
byte colPins[COLS] = {16, 17, 5, 15};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// 5. Pengaturan Wi-Fi & Endpoint Server (diambil dari secrets.h)
const char* ssid = WIFI_SSID;
const char* password = WIFI_PASSWORD;
const String googleScriptUrl = GOOGLE_SCRIPT_URL;

// 6. Parameter Waktu & Jarak Ultrasonik (Dipercepat & Radius 30 cm)
const int PRESENCE_DIST_CM = 30;
const unsigned long AWAKE_TIMEOUT_MS = 5000;
const unsigned long ULTRA_INTERVAL_MS = 80;
const unsigned long BLINK_INTERVAL_MS = 2800;
const unsigned long BLINK_DURATION_MS = 120;
const unsigned long LOOK_INTERVAL_MS = 1900;
const unsigned long KEYPAD_TIMEOUT_MS = 10000;

enum DisplayState { STATE_NONE, STATE_SLEEP, STATE_IDLE, STATE_BLINK };
DisplayState currentDisplayState = STATE_NONE;

unsigned long lastUltraTime = 0;
unsigned long lastPresenceTime = 0;
unsigned long lastBlinkTime = 0;
unsigned long lastLookTime = 0;
unsigned long lastKeypadTime = 0;

bool isBlinking = false;
bool isTyping = false;
int eyeOffsetX = 0;
String keypadInput = "";

void setup() {
  Serial.begin(115200);

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("OLED tidak terdeteksi! Cek kabel SDA(27)/SCL(26) & alamat I2C."));
    while (true);
  }

  // Inisialisasi SPI & RC522
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(50);

  // Diagnostik koneksi RC522 di Serial Monitor
  Serial.print(F("Cek Modul RC522 -> "));
  rfid.PCD_DumpVersionToSerial();

  drawMochiConnecting();
  WiFi.begin(ssid, password);
  Serial.print("Menghubungkan ke WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println("\nWiFi Terhubung! IP: " + WiFi.localIP().toString());

  beepPattern(2, 80);
  lastPresenceTime = millis();
}

void loop() {
  unsigned long now = millis();

  // 1. Cek Input Keypad
  char key = keypad.getKey();
  if (key) {
    handleKeypadPress(key, now);
    return;
  }

  // Reset mode ketik jika tidak ada tombol ditekan selama 10 detik
  if (isTyping && (now - lastKeypadTime >= KEYPAD_TIMEOUT_MS)) {
    isTyping = false;
    keypadInput = "";
    currentDisplayState = STATE_NONE;
  }

  // 2. Prioritas Utama: Cek Kartu RFID Setiap Siklus Loop
  if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) {
    isTyping = false;
    keypadInput = "";
    handleRfidScan();
    return;
  }

  // Jangan timpa layar OLED dengan animasi Mochi saat pengguna sedang mengetik di keypad
  if (isTyping) {
    return;
  }

  // 3. Cek Jarak Sensor Ultrasonik (Radius 30 cm, Interval Cepat 80 ms)
  if (now - lastUltraTime >= ULTRA_INTERVAL_MS) {
    lastUltraTime = now;
    long dist = readDistanceCm();
    if (dist > 0 && dist <= PRESENCE_DIST_CM) {
      lastPresenceTime = now;
    }
  }

  bool isAwake = (now - lastPresenceTime) < AWAKE_TIMEOUT_MS;

  // 4. Kontrol Animasi Wajah Mochi di OLED (Non-blocking)
  if (isAwake) {
    if (currentDisplayState == STATE_SLEEP) {
      drawMochiWakeUp();
      currentDisplayState = STATE_IDLE;
      lastLookTime = now;
      return;
    }

    if (!isBlinking && (now - lastLookTime >= LOOK_INTERVAL_MS)) {
      lastLookTime = now;
      int dirs[] = {-5, 0, 5, 0};
      eyeOffsetX = dirs[random(0, 4)];
      drawMochiIdle(eyeOffsetX);
      currentDisplayState = STATE_IDLE;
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
      if (currentDisplayState != STATE_IDLE) {
        drawMochiIdle(eyeOffsetX);
        currentDisplayState = STATE_IDLE;
      }
    } else if (!isBlinking && currentDisplayState != STATE_IDLE) {
      drawMochiIdle(eyeOffsetX);
      currentDisplayState = STATE_IDLE;
    }
  } else {
    if (currentDisplayState != STATE_SLEEP) {
      display.clearDisplay();
      display.display();
      eyeOffsetX = 0;
      currentDisplayState = STATE_SLEEP;
    }
  }
}

void handleKeypadPress(char key, unsigned long now) {
  lastPresenceTime = now;
  lastKeypadTime = now;
  beepPattern(1, 35); // Bip singkat tiap tombol ditekan

  if (key == '*') {
    // Hapus / batal ketik
    keypadInput = "";
    isTyping = false;
    currentDisplayState = STATE_NONE;
    Serial.println("Keypad: Input dibatalkan.");
  } else if (key == '#') {
    // Kirim ID yang diketik ke Google Sheets
    if (keypadInput.length() > 0) {
      String idToSend = keypadInput;
      keypadInput = "";
      isTyping = false;
      Serial.println("Keypad Submit: " + idToSend);
      processAttendance(idToSend);
    }
  } else {
    // Tambah karakter (maksimal 16 karakter)
    if (keypadInput.length() < 16) {
      keypadInput += key;
    }
    isTyping = true;
    drawKeypadInput(keypadInput);
  }
}

void handleRfidScan() {
  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(rfid.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();
  Serial.println("UID Terbaca: " + uid);

  processAttendance(uid);

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

void processAttendance(String identifier) {
  drawMochiLoading(identifier);
  beepPattern(1, 90);

  bool success = sendUidToSheets(identifier);

  if (success) {
    drawMochiHappy();
    beepPattern(2, 70);
    delay(700);
    drawStatusMessage("TERCATAT", identifier);
  } else {
    drawMochiError();
    beepPattern(1, 450);
    delay(700);
    drawStatusMessage("GAGAL KIRIM", identifier);
  }

  delay(1400);

  lastPresenceTime = millis();
  lastBlinkTime = millis();
  lastLookTime = millis();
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
  return duration * 0.034 / 2;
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

void drawMochiConnecting() {
  display.clearDisplay();
  display.fillRoundRect(22, 14, 28, 28, 8, SSD1306_WHITE);
  display.fillRoundRect(78, 14, 28, 28, 8, SSD1306_WHITE);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(10, 50);
  display.print("Connecting WiFi...");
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
  display.setTextSize(1);
  display.setCursor(10, 6);
  display.println("INPUT ID / NIM:");

  display.setTextSize(2);
  display.setCursor(10, 24);
  display.println(input);

  display.setTextSize(1);
  display.setCursor(10, 52);
  display.print("[*] Hapus  [#] Kirim");
  display.display();
}

void drawMochiLoading(String uid) {
  display.clearDisplay();
  display.fillRoundRect(26, 10, 26, 26, 7, SSD1306_WHITE);
  display.fillRoundRect(76, 10, 26, 26, 7, SSD1306_WHITE);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(22, 46);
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

void drawStatusMessage(String title, String subtext) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(12, 10);
  display.println(title);

  display.setTextSize(1);
  display.setCursor(12, 42);
  display.print("ID: ");
  display.println(subtext);
  display.display();
}

// --- KIRIM DATA KE SERVER ---

bool sendUidToSheets(String uid) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi terputus, tidak bisa kirim data.");
    return false;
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
      return (httpCode == 200);
    } else {
      Serial.println("Gagal HTTP GET: " + http.errorToString(httpCode));
      http.end();
      return false;
    }
  } else {
    Serial.println("Gagal inisialisasi HTTP.");
    return false;
  }
}