// RoboEyes on the M5Stack Cardputer 1.14in ST7789 display, driven by an
// M5StampS3 (ESP32-S3) over the display FPC/flat cable.
//
// Libraries: Adafruit GFX, Adafruit ST7735 and ST7789, FluxGarage RoboEyes.
// Board: ESP32S3 Dev Module (Arduino ESP32 core).

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <FastLED.h>
#include <WiFi.h>
#include <NimBLEDevice.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include <esp_system.h>
#undef DEFAULT // RoboEyes uses 0 for DEFAULT; Arduino's macro has a different value.
#include <FluxGarage_RoboEyes.h>

struct WifiCredential {
  const char* ssid;
  const char* password;
};
#include "secrets.h"

// Original Cardputer v1.0 / M5StampS3 display pinout.
static constexpr int PIN_LCD_SCLK = 36;
static constexpr int PIN_LCD_MOSI = 35;
static constexpr int PIN_LCD_CS   = 37;
static constexpr int PIN_LCD_DC   = 34;
static constexpr int PIN_LCD_RST  = 33;
static constexpr int PIN_LCD_BL   = 38;
static constexpr int STAMP_RGB_DATA_PIN = 21; // LED WS2812 integrado ao StampS3
static constexpr int NUM_RGB_LEDS = 1;
static constexpr int SCREEN_W = 240;
static constexpr int SCREEN_H = 135;
static constexpr uint16_t EYE_BLUE = 0x5DFF; // Azul claro saturado para o display RGB.
uint16_t currentEyeColor = EYE_BLUE;

Adafruit_ST7789 panel(PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST);

// Draw RoboEyes into RAM, then transfer one complete frame to the ST7789.
// This avoids exposing the black clear between individual eye drawing calls.
class RoboCanvas : public GFXcanvas16 {
 public:
  RoboCanvas() : GFXcanvas16(SCREEN_W, SCREEN_H) {}
  void clearDisplay() { fillScreen(ST77XX_BLACK); }
  void display() {}
  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    GFXcanvas16::drawPixel(x, y, color == 1 ? currentEyeColor : color);
  }
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    GFXcanvas16::drawFastHLine(x, y, w, color == 1 ? currentEyeColor : color);
  }
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    GFXcanvas16::drawFastVLine(x, y, h, color == 1 ? currentEyeColor : color);
  }
  void flushToPanel() {
    if (getBuffer()) panel.drawRGBBitmap(0, 0, getBuffer(), SCREEN_W, SCREEN_H);
  }
};
RoboCanvas frame;
RoboEyes<RoboCanvas> eyes(frame);

enum MoodId : uint8_t {
  MOOD_CALM, MOOD_CURIOUS, MOOD_HAPPY, MOOD_IRONIC, MOOD_SMUG, MOOD_ANGRY,
  MOOD_BORED, MOOD_SLEEPY, MOOD_SLEEPING, MOOD_WAKING, MOOD_COUNT
};
uint32_t lastMoodChange = 0, lastWifiScan = 0, lastBleScan = 0;
uint32_t lastWeatherUpdate = 0, lastWifiConnectAttempt = 0;
uint32_t nextMoodChange = 0;
uint32_t lastLedUpdate = 0, wifiAckLastStep = 0;
size_t nextWifiNetwork = 0;
bool triedWifiNetwork = false;
uint16_t wifiSeen = 0, bleSeen = 0;
int32_t strongestRssi = -100;
bool wifiScanRunning = false;
bool clockConfigured = false;
bool weatherValid = false;
enum WeatherState : uint8_t { WEATHER_WAIT_WIFI, WEATHER_FETCHING, WEATHER_HTTP_ERROR, WEATHER_JSON_ERROR, WEATHER_NO_LOCATION };
WeatherState weatherState = WEATHER_WAIT_WIFI;
int weatherHttpStatus = 0;
float temperatureC = 0;
int weatherCode = -1;
int rainChance = -1;
bool daylight = true;
MoodId mood = MOOD_CALM;
uint32_t lastRender = 0;
CRGB statusLed[NUM_RGB_LEDS];
bool wifiWasConnected = false;
uint8_t wifiAckSteps = 0;

#ifndef LATITUDE
#define LATITUDE 0.0
#define LONGITUDE 0.0
#endif
#ifndef UTC_OFFSET_SECONDS
#define UTC_OFFSET_SECONDS -10800
#endif

void setMood(MoodId next) {
  mood = next;
  currentEyeColor = next == MOOD_ANGRY ? ST77XX_RED : EYE_BLUE;
  eyes.open();
  eyes.setHFlicker(OFF, 0);
  eyes.setVFlicker(OFF, 0);
  switch (mood) {
    case MOOD_CURIOUS:
      eyes.setMood(DEFAULT); eyes.setCuriosity(ON); eyes.setPosition(NE);
      eyes.setHFlicker(OFF, 0); break;
    case MOOD_HAPPY:
      eyes.setMood(HAPPY); eyes.setCuriosity(ON); eyes.setPosition(DEFAULT);
      eyes.anim_laugh(); break;
    case MOOD_IRONIC:
      eyes.setMood(ANGRY); eyes.setCuriosity(ON); eyes.setPosition(NW);
      eyes.anim_confused(); break;
    case MOOD_SMUG:
      eyes.setMood(HAPPY); eyes.setCuriosity(ON); eyes.setPosition(E);
      eyes.close(false, true); break; // sorriso e piscada sustentada
    case MOOD_ANGRY:
      eyes.setMood(ANGRY); eyes.setCuriosity(OFF); eyes.setPosition(NE);
      eyes.setHFlicker(ON, 1); break;
    case MOOD_BORED:
      eyes.setMood(TIRED); eyes.setCuriosity(OFF); eyes.setPosition(W);
      eyes.setVFlicker(OFF, 0); break;
    case MOOD_SLEEPY:
      eyes.setMood(TIRED); eyes.setCuriosity(OFF); eyes.setPosition(S);
      eyes.setVFlicker(ON, 1); break;
    case MOOD_SLEEPING:
      eyes.setMood(TIRED); eyes.setCuriosity(OFF); eyes.setPosition(S); eyes.setAutoblinker(OFF, 0, 0);
      eyes.setIdleMode(OFF, 0, 0); eyes.close(); break;
    case MOOD_WAKING:
      eyes.setMood(DEFAULT); eyes.setCuriosity(ON); eyes.setPosition(S);
      eyes.setAutoblinker(ON, 3, 2); eyes.setIdleMode(ON, 2, 2);
      eyes.open(); eyes.blink(); break;
    default:
      eyes.setMood(DEFAULT); eyes.setCuriosity(OFF); eyes.setPosition(DEFAULT);
      eyes.setAutoblinker(ON, 3, 2); eyes.setIdleMode(ON, 2, 2); break;
  }
  lastMoodChange = millis();
  nextMoodChange = lastMoodChange + random(7000, 14000);
  if (next == MOOD_SLEEPING) nextMoodChange = lastMoodChange + random(3500, 7000);
  if (next == MOOD_WAKING) nextMoodChange = lastMoodChange + 2200;
}

void updateStatusLed() {
  const uint32_t now = millis();
  if (now - lastLedUpdate < 20) return;
  lastLedUpdate = now;

  CRGB color;
  if (wifiAckSteps > 0) {
    if (now - wifiAckLastStep >= 180) {
      --wifiAckSteps;
      wifiAckLastStep = now;
    }
    // Seis fases alternadas, começando acesa: três piscadas verdes.
    color = (wifiAckSteps > 0 && (wifiAckSteps & 1)) ? CRGB::Green : CRGB::Black;
  } else {
    switch (mood) {
      case MOOD_CURIOUS: color = CRGB(150, 0, 255); break; // violeta
      case MOOD_HAPPY:   color = CRGB(0, 255, 45); break;  // verde
      case MOOD_IRONIC:  color = CRGB(255, 45, 0); break;  // laranja
      case MOOD_SMUG:    color = CRGB(255, 150, 0); break; // dourado
      case MOOD_ANGRY:   color = CRGB(255, 0, 0); break;   // vermelho
      case MOOD_BORED:   color = CRGB(90, 70, 35); break;  // cinza quente
      case MOOD_SLEEPY:  color = CRGB(0, 25, 180); break;  // azul
      case MOOD_SLEEPING: color = CRGB(0, 0, 65); break;   // azul bem escuro
      case MOOD_WAKING:  color = CRGB(255, 170, 0); break; // amarelo
      default:           color = CRGB(0, 150, 210); break; // ciano
    }
    // Ciclo suave de respiração de aproximadamente 2 segundos.
    const uint8_t breath = 12 + scale8(sin8(now / 8), 150);
    color.nscale8_video(breath);
  }
  statusLed[0] = color;
  FastLED.show();
}

void startWifiScan() {
  WiFi.scanDelete();
  wifiScanRunning = WiFi.scanNetworks(true, true) == WIFI_SCAN_RUNNING;
  lastWifiScan = millis();
}

void pollWifiScan() {
  if (!wifiScanRunning) return;
  const int16_t result = WiFi.scanComplete();
  if (result == WIFI_SCAN_RUNNING) return;
  wifiSeen = result > 0 ? result : 0;
  strongestRssi = -100;
  for (int i = 0; i < result; ++i) strongestRssi = max(strongestRssi, WiFi.RSSI(i));
  WiFi.scanDelete();
  wifiScanRunning = false;
}

void scanBleBriefly() {
  // Brief active scan; a short, infrequent scan gives nearby BLE activity
  // without maintaining a connection or requiring extra sensors.
  NimBLEScan* scanner = NimBLEDevice::getScan();
  // NimBLE recebe duração em milissegundos: 3000 = três segundos de varredura.
  NimBLEScanResults results = scanner->getResults(3000, false);
  bleSeen = results.getCount();
  Serial.printf("[BLE] scan terminou, dispositivos encontrados: %u\n", bleSeen);
  scanner->clearResults();
  lastBleScan = millis();
}

bool clockIsValid() {
  time_t now;
  time(&now);
  return now > 1700000000;
}

void connectWifiIfNeeded() {
  if (WiFi.status() == WL_CONNECTED || WIFI_NETWORK_COUNT == 0) return;
  if (triedWifiNetwork && millis() - lastWifiConnectAttempt < 20000) return;
  for (size_t checked = 0; checked < WIFI_NETWORK_COUNT; ++checked) {
    const size_t selected = nextWifiNetwork;
    nextWifiNetwork = (nextWifiNetwork + 1) % WIFI_NETWORK_COUNT;
    if (WIFI_NETWORKS[selected].ssid == nullptr || WIFI_NETWORKS[selected].ssid[0] == '\0') continue;
    lastWifiConnectAttempt = millis();
    triedWifiNetwork = true;
    WiFi.begin(WIFI_NETWORKS[selected].ssid, WIFI_NETWORKS[selected].password);
    return;
  }
  // All configured entries are empty; keep the radio scanning but do not
  // repeatedly call WiFi.begin() until the user adds an SSID.
  lastWifiConnectAttempt = millis();
  triedWifiNetwork = true;
}

void updateWeather() {
  if (WiFi.status() != WL_CONNECTED) { weatherState = WEATHER_WAIT_WIFI; return; }
  if (LATITUDE == 0.0 && LONGITUDE == 0.0) { weatherState = WEATHER_NO_LOCATION; return; }
  lastWeatherUpdate = millis(); // Marca também tentativas que falharem.
  weatherState = WEATHER_FETCHING;
  WiFiClientSecure secureClient;
  secureClient.setInsecure();
  HTTPClient http; // Deve ser destruido antes do cliente TLS que ele referencia.
  char url[320];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day&daily=precipitation_probability_max&timezone=auto",
           (double)LATITUDE, (double)LONGITUDE);
  http.setTimeout(10000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(secureClient, url)) {
    weatherState = WEATHER_HTTP_ERROR;
    weatherHttpStatus = -1;
    Serial.println("Clima: nao foi possivel iniciar HTTPS");
    return;
  }
  const int status = http.GET();
  weatherHttpStatus = status;
  if (status == HTTP_CODE_OK) {
    JsonDocument doc;
    const String payload = http.getString();
    const DeserializationError error = deserializeJson(doc, payload);
    if (error == DeserializationError::Ok) {
      temperatureC = doc["current"]["temperature_2m"] | 0.0f;
      weatherCode = doc["current"]["weather_code"] | -1;
      daylight = (doc["current"]["is_day"] | 1) == 1;
      rainChance = doc["daily"]["precipitation_probability_max"][0] | -1;
      weatherValid = weatherCode >= 0;
      weatherState = weatherValid ? WEATHER_FETCHING : WEATHER_JSON_ERROR;
      Serial.printf("Clima SP: %.1f C, codigo %d, chuva %d%%\n", temperatureC, weatherCode, rainChance);
    } else {
      weatherState = WEATHER_JSON_ERROR;
      Serial.printf("Clima: erro JSON: %s\n", error.c_str());
      Serial.printf("Clima: inicio da resposta: %.120s\n", payload.c_str());
    }
  } else {
    weatherState = WEATHER_HTTP_ERROR;
    Serial.printf("Clima: HTTP %d\n", status);
  }
  http.end();
}

const char* moodLabel(MoodId value) {
  switch (value) {
    case MOOD_CURIOUS: return "CURIOSO";
    case MOOD_HAPPY: return "FELIZ";
    case MOOD_IRONIC: return "IRONICO";
    case MOOD_SMUG: return "CONVENC";
    case MOOD_ANGRY: return "RAIVA";
    case MOOD_BORED: return "TEDIO";
    case MOOD_SLEEPY: return "SONO";
    case MOOD_SLEEPING: return "DORME";
    case MOOD_WAKING: return "ACORDA";
    default: return "CALMO";
  }
}

const char* weatherLabel() {
  if (weatherCode == 0) return "SOL";
  if (weatherCode == 1 || weatherCode == 2) return "ABERTO";
  if (weatherCode == 3) return "NUBLADO";
  if (weatherCode == 45 || weatherCode == 48) return "NEVOA";
  if (weatherCode >= 51 && weatherCode <= 67) return "CHUVA";
  if (weatherCode >= 71 && weatherCode <= 77) return "NEVE";
  if (weatherCode >= 80 && weatherCode <= 82) return "AGUA";
  return "TEMPO";
}

void chooseAmbientMood() {
  const uint32_t now = millis();
  if (now < nextMoodChange) return;
  if (mood == MOOD_SLEEPING) { setMood(MOOD_WAKING); return; }

  int hour = -1;
  if (clockIsValid()) {
    time_t epoch;
    time(&epoch);
    struct tm localTime;
    localtime_r(&epoch, &localTime);
    hour = localTime.tm_hour;
  }

  // Os sinais ambientais pesam mais que a escolha aleatoria de base.
  const bool rainy = weatherValid && ((weatherCode >= 51 && weatherCode <= 82) || rainChance >= 60);
  const bool clearWeather = weatherValid && weatherCode <= 2;
  int calm = 1, curious = 1, happy = 1, ironic = 1, smug = 0, angry = 0;
  int bored = 1, sleepy = 1, sleeping = 0;

  // Horario local via NTP: cada periodo puxa as expressoes correspondentes.
  if (hour >= 5 && hour < 10) curious += 4;
  if (hour >= 10 && hour < 14) happy += 3;
  if (hour >= 14 && hour < 18) { sleepy += 3; bored += 3; }
  if (hour >= 18 && hour < 22) ironic += 4;
  if (hour >= 22 || (hour >= 0 && hour < 5)) { sleepy += 3; sleeping += 4; }

  // Tempo atual e chance de chuva prevista para o dia.
  if (clearWeather && daylight) { happy += 4; smug += 2; }
  else if (clearWeather) { smug += 1; sleepy += 1; }
  if (rainy) { sleepy += 2; bored += 2; ironic += 1; }
  if (weatherValid && rainChance >= 70) { sleepy += 2; bored += 2; }
  if (weatherValid && temperatureC >= 31.0f) { sleepy += 2; bored += 1; }
  if (weatherValid && temperatureC <= 14.0f) sleepy += 1;

  // Wi-Fi expressa densidade do ambiente; RSSI forte indica uma rede proxima.
  if (wifiSeen == 0) { calm += 1; bored += 1; }
  if (wifiSeen >= 5) curious += 2;
  if (wifiSeen >= 12) ironic += 2;
  if (wifiSeen > 0 && strongestRssi >= -55) { happy += 2; smug += 1; }

  // BLE e um sinal de aparelhos proximos, por isso tem peso proprio.
  if (bleSeen >= 1) curious += 2;
  if (bleSeen >= 3) { happy += 3; smug += 2; }
  if (bleSeen >= 6) ironic += 2;
  if (bleSeen >= 10) angry += 2;

  const int total = calm + curious + happy + ironic + smug + angry + bored + sleepy + sleeping;
  int vote = random(total);
  MoodId next;
  if ((vote -= calm) < 0) next = MOOD_CALM;
  else if ((vote -= curious) < 0) next = MOOD_CURIOUS;
  else if ((vote -= happy) < 0) next = MOOD_HAPPY;
  else if ((vote -= ironic) < 0) next = MOOD_IRONIC;
  else if ((vote -= smug) < 0) next = MOOD_SMUG;
  else if ((vote -= angry) < 0) next = MOOD_ANGRY;
  else if ((vote -= bored) < 0) next = MOOD_BORED;
  else if ((vote -= sleepy) < 0) next = MOOD_SLEEPY;
  else next = MOOD_SLEEPING;
  setMood(next);
}

void drawMoodOverlay() {
  if (mood == MOOD_SLEEPING) {
    frame.setTextSize(2);
    frame.setTextColor(EYE_BLUE, ST77XX_BLACK);
    frame.setCursor(SCREEN_W - 45, 16);
    frame.print("Zzz");
  } else if (mood == MOOD_WAKING) {
    frame.setTextSize(2);
    frame.setTextColor(ST77XX_YELLOW, ST77XX_BLACK);
    frame.setCursor(SCREEN_W - 20, 16);
    frame.print("!");
  }
}

void drawStatus() {
  frame.fillRect(0, SCREEN_H - 16, SCREEN_W, 16, ST77XX_BLACK);
  frame.setTextSize(1);
  frame.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  frame.setCursor(2, SCREEN_H - 12);
  if (clockIsValid()) {
    time_t epoch; time(&epoch);
    struct tm localTime; localtime_r(&epoch, &localTime);
    frame.printf("%02d:%02d ", localTime.tm_hour, localTime.tm_min);
  } else frame.print("--:-- ");
  if (weatherValid) frame.printf("%.0fC %s %d%% ", temperatureC, weatherLabel(), rainChance);
  else if (weatherState == WEATHER_WAIT_WIFI) frame.print("CLIMA:WIFI ");
  else if (weatherState == WEATHER_FETCHING) frame.print("CLIMA:BUSCA ");
  else if (weatherState == WEATHER_NO_LOCATION) frame.print("CLIMA:LOCAL ");
  else if (weatherState == WEATHER_JSON_ERROR) frame.print("CLIMA:JSON ");
  else frame.printf("CLIMA:HTTP%d ", weatherHttpStatus);
  frame.printf("W%u B%u %s", wifiSeen, bleSeen, moodLabel(mood));
}

void setup() {
  Serial.begin(115200);
  delay(250);
  Serial.printf("\n[BOOT] reset=%d heap=%u minHeap=%u framebuffer=%s\n",
                (int)esp_reset_reason(), ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                frame.getBuffer() ? "OK" : "FALHOU");
  FastLED.addLeds<WS2812, STAMP_RGB_DATA_PIN, GRB>(statusLed, NUM_RGB_LEDS);
  FastLED.setBrightness(180);
  statusLed[0] = CRGB::Black;
  FastLED.show();
  pinMode(PIN_LCD_BL, OUTPUT);
  digitalWrite(PIN_LCD_BL, HIGH);
  SPI.begin(PIN_LCD_SCLK, -1, PIN_LCD_MOSI, PIN_LCD_CS);
  panel.init(135, 240);       // Painel nativo; montagem do Cardputer fica invertida.
  panel.setRotation(3);       // Inverte o painel em 180 graus.
  panel.setSPISpeed(40000000);
  frame.fillScreen(ST77XX_BLACK);
  eyes.begin(SCREEN_W, SCREEN_H, 60);
  eyes.setAutoblinker(ON, 3, 2);
  eyes.setIdleMode(ON, 2, 2);
  eyes.setWidth(48, 48);
  eyes.setHeight(50, 50);
  eyes.setBorderradius(12, 12);
  eyes.setSpacebetween(16);
  eyes.open();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  NimBLEDevice::init("");
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);
  NimBLEDevice::getScan()->setActiveScan(true);
  NimBLEDevice::getScan()->setInterval(45);
  NimBLEDevice::getScan()->setWindow(15);
  Serial.printf("[BOOT] radios inicializados; heap=%u minHeap=%u\n",
                ESP.getFreeHeap(), ESP.getMinFreeHeap());
  randomSeed(esp_random());
  setMood(MOOD_CALM);
  startWifiScan();
}

void loop() {
  // Render and transfer complete buffered frames to prevent screen flashing.
  if (millis() - lastRender >= 17) {
    frame.fillScreen(ST77XX_BLACK);
    eyes.drawEyes();
    drawMoodOverlay();
    drawStatus();
    frame.flushToPanel();
    lastRender = millis();
  }
  pollWifiScan();
  const uint32_t now = millis();
  connectWifiIfNeeded();
  const bool wifiConnected = WiFi.status() == WL_CONNECTED;
  if (wifiConnected && !wifiWasConnected) {
    wifiAckSteps = 5; // acesa/apagada três vezes
    wifiAckLastStep = now;
  }
  wifiWasConnected = wifiConnected;
  if (WiFi.status() == WL_CONNECTED && !clockConfigured) {
    configTime(UTC_OFFSET_SECONDS, 0, "pool.ntp.org", "time.nist.gov");
    clockConfigured = true;
  }
  const uint32_t weatherRetryInterval = weatherValid ? 900000 : 60000;
  if (WiFi.status() == WL_CONNECTED &&
      (lastWeatherUpdate == 0 || now - lastWeatherUpdate > weatherRetryInterval)) updateWeather();
  if (!wifiScanRunning && now - lastWifiScan > 15000) startWifiScan();
  if (now - lastBleScan > 30000) scanBleBriefly();

  // Ambient radio activity nudges the expression. When the air is quiet,
  // moods still change randomly so the face remains animated offline.
  chooseAmbientMood();
  updateStatusLed();
}
