#include <Arduino.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <algorithm>
#include <sys/time.h>
#include <time.h>
#include <vector>

#include "ble_monitor.h"
#include "matrix_display.h"
#include "web_ui.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#define DEFAULT_WIFI_SSID ""
#define DEFAULT_WIFI_PASS ""
#endif

namespace {
constexpr char PREFS_NS[] = "pixelclock";
constexpr char TZ_SHANGHAI[] = "CST-8";
constexpr size_t MAX_SAVED_WIFI = 8;
constexpr char AP_SSID[] = "PixelClock-Setup";
constexpr char AP_PASS[] = "12345678";

constexpr char WEATHER_URL_PRIMARY[] =
    "https://api.open-meteo.com/v1/forecast?latitude=34.3416&longitude=108.9398&current=temperature_2m,weather_code&timezone=Asia%2FShanghai";
constexpr char WEATHER_URL_FALLBACK[] =
    "http://t.weather.itboy.net/api/weather/city/101110101";
constexpr uint32_t WEATHER_REFRESH_MS = 15UL * 60UL * 1000UL; // 15 min

struct WifiCred {
  String ssid;
  String pass;
};

enum class CarouselStage : uint8_t {
  AEDL    = 0, // 30s pastel rainbow
  WELCOME = 1, // 2 full rounds slow pastel rainbow
  TIME    = 2, // 10s
  DATE    = 3, // 10s
  WEATHER = 4, // 10s
};

Preferences prefs;
WebServer server(80);
DNSServer dnsServer;
MatrixDisplay display;
ClockConfig cfg;

std::vector<WifiCred> savedWifis;
String activeSsid;
bool apModeActive = false;
bool ntpSynced = false;
volatile bool wifiBusy = false;

SemaphoreHandle_t weatherMutex = nullptr;
WeatherData sharedWeather;

CarouselStage carouselStage = CarouselStage::AEDL;
uint32_t stageStartMs = 0;
bool stageResetPending = true;

uint32_t lastWifiCheckMs = 0;
uint32_t lastApRetryMs = 0;
uint32_t lastFrameMs = 0;
bool forceTextReset = false;
bool pendingReconnect = false;
volatile bool otaBusy = false;
BleMonitor bleMonitor;

WeatherType mapWmoCode(int code, String& outLabel) {
  if (code == 0) { outLabel = "Sunny"; return WeatherType::SUNNY; }
  if (code == 1 || code == 2) { outLabel = "Partly Cloudy"; return WeatherType::PARTLY_CLOUDY; }
  if (code == 3) { outLabel = "Cloudy"; return WeatherType::CLOUDY; }
  if (code == 45 || code == 48) { outLabel = "Fog"; return WeatherType::FOG; }
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) { outLabel = "Rain"; return WeatherType::RAIN; }
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) { outLabel = "Snow"; return WeatherType::SNOW; }
  if (code >= 95) { outLabel = "Thunder"; return WeatherType::THUNDER; }
  outLabel = "Cloudy";
  return WeatherType::CLOUDY;
}

WeatherType mapChineseType(const String& t, String& outLabel) {
  if (t.indexOf("雷") >= 0) { outLabel = "Thunder"; return WeatherType::THUNDER; }
  if (t.indexOf("雪") >= 0) { outLabel = "Snow"; return WeatherType::SNOW; }
  if (t.indexOf("雨") >= 0) { outLabel = "Rain"; return WeatherType::RAIN; }
  if (t.indexOf("雾") >= 0 || t.indexOf("霾") >= 0) { outLabel = "Fog"; return WeatherType::FOG; }
  if (t.indexOf("晴") >= 0) { outLabel = "Sunny"; return WeatherType::SUNNY; }
  if (t.indexOf("多云") >= 0) { outLabel = "Partly Cloudy"; return WeatherType::PARTLY_CLOUDY; }
  outLabel = "Cloudy";
  return WeatherType::CLOUDY;
}

bool fetchWeatherOnce() {
  WeatherData next;
  bool ok = false;

  // 1) Primary: Open-Meteo Xi'an (~350 bytes JSON)
  {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setTimeout(7000);
    if (http.begin(client, WEATHER_URL_PRIMARY)) {
      int code = http.GET();
      if (code == HTTP_CODE_OK) {
        String body = http.getString();
        JsonDocument doc;
        if (deserializeJson(doc, body) == DeserializationError::Ok && doc["current"].is<JsonObject>()) {
          next.tempC = doc["current"]["temperature_2m"] | 0.0f;
          next.wmoCode = doc["current"]["weather_code"] | 3;
          next.icon = mapWmoCode(next.wmoCode, next.label);
          next.valid = true;
          next.updatedMs = millis();
          ok = true;
        }
      }
      http.end();
    }
  }

  // 2) Fallback: domestic HTTP weather API (Xi'an city code 101110101)
  if (!ok) {
    WiFiClient client;
    HTTPClient http;
    http.setTimeout(7000);
    if (http.begin(client, WEATHER_URL_FALLBACK)) {
      int code = http.GET();
      if (code == HTTP_CODE_OK) {
        String body = http.getString();
        JsonDocument doc;
        if (deserializeJson(doc, body) == DeserializationError::Ok && doc["data"].is<JsonObject>()) {
          String wendu = doc["data"]["wendu"] | "";
          String wType = doc["data"]["forecast"][0]["type"] | "";
          if (!wendu.isEmpty()) {
            next.tempC = wendu.toFloat();
            next.wmoCode = -1;
            next.icon = mapChineseType(wType, next.label);
            next.valid = true;
            next.updatedMs = millis();
            ok = true;
          }
        }
      }
      http.end();
    }
  }

  if (ok) {
    xSemaphoreTake(weatherMutex, portMAX_DELAY);
    sharedWeather = next;
    xSemaphoreGive(weatherMutex);
    Serial.printf("[WEATHER] Xi'an: %.1f C (%s, WMO=%d)\n",
                  next.tempC, next.label.c_str(), next.wmoCode);
  } else {
    Serial.println("[WEATHER] Fetch failed, will retry later.");
  }
  return ok;
}

void weatherBackgroundTask(void* /*param*/) {
  uint32_t lastAttemptMs = 0;
  for (;;) {
    bool connected = (!apModeActive && !wifiBusy && WiFi.status() == WL_CONNECTED);
    bool needFetch = false;
    xSemaphoreTake(weatherMutex, portMAX_DELAY);
    bool hasValid = sharedWeather.valid;
    uint32_t age = millis() - sharedWeather.updatedMs;
    xSemaphoreGive(weatherMutex);

    if (connected) {
      if (!hasValid && (lastAttemptMs == 0 || millis() - lastAttemptMs > 20000)) {
        needFetch = true;
      } else if (hasValid && age >= WEATHER_REFRESH_MS) {
        needFetch = true;
      }
    }

    if (needFetch) {
      lastAttemptMs = millis();
      fetchWeatherOnce();
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void saveWifiListToNvs() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (const auto& w : savedWifis) {
    JsonObject obj = arr.add<JsonObject>();
    obj["s"] = w.ssid;
    obj["p"] = w.pass;
  }
  String json;
  serializeJson(doc, json);

  prefs.begin(PREFS_NS, false);
  prefs.putBool("wInit", true);
  prefs.putString("wList", json);
  prefs.end();
}

void loadSettings() {
  prefs.begin(PREFS_NS, true);
  bool wInit        = prefs.getBool("wInit", false);
  String wListJson  = prefs.getString("wList", "");
  cfg.mode            = static_cast<DisplayMode>(prefs.getUChar("mode", static_cast<uint8_t>(DisplayMode::CAROUSEL)));
  cfg.brightness      = prefs.getUChar("bri", 28);
  cfg.nightOff        = prefs.getBool("nOff", true);
  cfg.bleAuto         = prefs.getBool("bAuto", true);
  cfg.bleHoldMin      = prefs.getUChar("bHold", 10);
  cfg.rotate180       = prefs.getBool("rot180", true);
  cfg.use24h        = prefs.getBool("use24h", true);
  cfg.showSeconds   = prefs.getBool("sec", true);
  cfg.blinkColon    = prefs.getBool("blink", true);
  cfg.clockColor    = prefs.getUInt("clkCol", 0xFAFAFA);
  cfg.colonColor    = prefs.getUInt("colCol", 0x008CFF);
  cfg.textColor     = prefs.getUInt("txtCol", 0x38BDF8);
  cfg.bgGlow        = prefs.getUChar("bgGlow", 0);
  cfg.bgColor       = prefs.getUInt("bgCol", 0xFFFFFF);
  cfg.scrollSpeedMs = prefs.getUShort("spd", 60);
  cfg.customText    = prefs.getString("text", "Welcome To Actual Electronic Design Lab");
  prefs.end();

  if (cfg.brightness < 1) cfg.brightness = 1;
  if (cfg.brightness > 120) cfg.brightness = 120;
  if (cfg.bleHoldMin < 3) cfg.bleHoldMin = 3;
  if (cfg.bleHoldMin > 60) cfg.bleHoldMin = 60;

  savedWifis.clear();
  if (!wListJson.isEmpty()) {
    JsonDocument doc;
    if (deserializeJson(doc, wListJson) == DeserializationError::Ok && doc.is<JsonArray>()) {
      for (JsonObject obj : doc.as<JsonArray>()) {
        String s = obj["s"] | "";
        String p = obj["p"] | "";
        if (!s.isEmpty() && savedWifis.size() < MAX_SAVED_WIFI) {
          savedWifis.push_back({s, p});
        }
      }
    }
  }

  if (!wInit) {
    String seedSsid = DEFAULT_WIFI_SSID;
    String seedPass = DEFAULT_WIFI_PASS;
    if (!seedSsid.isEmpty()) {
      savedWifis.push_back({seedSsid, seedPass});
    }
    saveWifiListToNvs();
  }
}

void saveConfig() {
  prefs.begin(PREFS_NS, false);
  prefs.putUChar("mode", static_cast<uint8_t>(cfg.mode));
  prefs.putUChar("bri", cfg.brightness);
  prefs.putBool("nOff", cfg.nightOff);
  prefs.putBool("bAuto", cfg.bleAuto);
  prefs.putUChar("bHold", cfg.bleHoldMin);
  prefs.putBool("rot180", cfg.rotate180);
  prefs.putBool("use24h", cfg.use24h);
  prefs.putBool("sec", cfg.showSeconds);
  prefs.putBool("blink", cfg.blinkColon);
  prefs.putUInt("clkCol", cfg.clockColor);
  prefs.putUInt("colCol", cfg.colonColor);
  prefs.putUInt("txtCol", cfg.textColor);
  prefs.putUChar("bgGlow", cfg.bgGlow);
  prefs.putUInt("bgCol", cfg.bgColor);
  prefs.putUShort("spd", cfg.scrollSpeedMs);
  prefs.putString("text", cfg.customText);
  prefs.end();
}

void startFallbackAp(bool showIpHint = true) {
  apModeActive = true;
  activeSsid = AP_SSID;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  IPAddress apIp = WiFi.softAPIP();
  dnsServer.start(53, "*", apIp);
  Serial.printf("[WIFI] Fallback AP active: SSID='%s' PASS='%s' IP=%s\n",
                AP_SSID, AP_PASS, apIp.toString().c_str());
  lastApRetryMs = millis();
  if (showIpHint) {
    display.showBootIpHint("AP " + apIp.toString());
  }
}

bool connectBestSavedWifi(bool showAnimations = true) {
  wifiBusy = true;
  if (savedWifis.empty()) {
    Serial.println("[WIFI] No saved networks configured.");
    startFallbackAp(showAnimations);
    wifiBusy = false;
    return false;
  }

  dnsServer.stop();
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("pixelclock");
  WiFi.setAutoReconnect(true);

  Serial.printf("[WIFI] Scanning 2.4GHz networks (saved=%u)...\n",
                static_cast<unsigned>(savedWifis.size()));
  int n = WiFi.scanNetworks(false, false);

  struct Candidate { size_t idx; int32_t rssi; };
  std::vector<Candidate> candidates;

  if (n > 0) {
    for (size_t i = 0; i < savedWifis.size(); i++) {
      int32_t bestRssi = -999;
      for (int k = 0; k < n; k++) {
        if (WiFi.SSID(k) == savedWifis[i].ssid && WiFi.RSSI(k) > bestRssi) {
          bestRssi = WiFi.RSSI(k);
        }
      }
      if (bestRssi > -999) candidates.push_back({i, bestRssi});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.rssi > b.rssi; });
  }
  WiFi.scanDelete();

  if (candidates.empty()) {
    Serial.println("[WIFI] No saved networks found nearby.");
    startFallbackAp(showAnimations);
    wifiBusy = false;
    return false;
  }

  uint8_t animFrame = 0;
  for (const auto& c : candidates) {
    const WifiCred& cred = savedWifis[c.idx];
    Serial.printf("[WIFI] Trying '%s' (RSSI %ld dBm)...\n",
                  cred.ssid.c_str(), static_cast<long>(c.rssi));
    WiFi.begin(cred.ssid.c_str(), cred.pass.c_str());

    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 12000) {
      if (showAnimations) display.renderConnecting(animFrame++);
      delay(120);
    }

    if (WiFi.status() == WL_CONNECTED) {
      apModeActive = false;
      activeSsid = cred.ssid;
      String ipStr = WiFi.localIP().toString();
      Serial.printf("[WIFI] Connected to '%s'! IP: %s  RSSI: %d dBm\n",
                    activeSsid.c_str(), ipStr.c_str(), WiFi.RSSI());
      if (MDNS.begin("pixelclock")) {
        MDNS.addService("http", "tcp", 80);
        Serial.println("[MDNS] http://pixelclock.local ready");
      }
      configTzTime(TZ_SHANGHAI, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
      Serial.println("[NTP] Time sync requested (CST-8 / Asia/Shanghai)");
      if (showAnimations) display.showBootIpHint(ipStr);
      wifiBusy = false;
      return true;
    }
    WiFi.disconnect(true);
  }

  Serial.println("[WIFI] All matching networks failed to connect.");
  startFallbackAp(showAnimations);
  wifiBusy = false;
  return false;
}

void setupOta() {
  ArduinoOTA.setHostname("pixelclock");
  ArduinoOTA.onStart([]() {
    otaBusy = true;
    bleMonitor.pauseForOta();
    display.clear();
    display.show();
    Serial.println("[OTA] Update starting...");
  });
  ArduinoOTA.onEnd([]() { Serial.println("[OTA] Update complete!"); });
  ArduinoOTA.onError([](ota_error_t err) {
    otaBusy = false;
    Serial.printf("[OTA] Error[%u]\n", err);
  });
  ArduinoOTA.begin();
}

bool isNightOffActive(const struct tm& tmNow, bool synced) {
  return cfg.nightOff && synced && (tmNow.tm_hour >= 23 || tmNow.tm_hour < 10);
}

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", WEB_UI_HTML);
}

void handleStatus() {
  struct timeval tv{};
  gettimeofday(&tv, nullptr);
  struct tm tmNow{};
  localtime_r(&tv.tv_sec, &tmNow);
  if (tmNow.tm_year + 1900 >= 2024) {
    ntpSynced = true;
  }

  char timeBuf[48] = "0000-00-00 00:00:00";
  snprintf(timeBuf, sizeof(timeBuf), "%04u-%02u-%02u %02u:%02u:%02u",
           static_cast<unsigned>((tmNow.tm_year + 1900) % 10000),
           static_cast<unsigned>((tmNow.tm_mon + 1) % 100),
           static_cast<unsigned>(tmNow.tm_mday % 100),
           static_cast<unsigned>(tmNow.tm_hour % 100),
           static_cast<unsigned>(tmNow.tm_min % 100),
           static_cast<unsigned>(tmNow.tm_sec % 100));

  WeatherData wSnap;
  xSemaphoreTake(weatherMutex, portMAX_DELAY);
  wSnap = sharedWeather;
  xSemaphoreGive(weatherMutex);

  bool nightActive = isNightOffActive(tmNow, ntpSynced);
  BlePresenceInfo pres = bleMonitor.getPresenceInfo();
  bool bleSleepActive = (!nightActive && cfg.bleAuto && cfg.mode != DisplayMode::OFF &&
                         bleMonitor.isReady() && !pres.occupied);
  const char* sleepReason = "none";
  if (cfg.mode == DisplayMode::OFF) sleepReason = "manual_off";
  else if (nightActive) sleepReason = "night_schedule";
  else if (bleSleepActive) sleepReason = "ble_empty";

  JsonDocument doc;
  doc["ssid"] = apModeActive ? String(AP_SSID) + " (AP)" : activeSsid;
  doc["ip"] = apModeActive ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  doc["rssi"] = apModeActive ? 0 : WiFi.RSSI();
  doc["ap_mode"] = apModeActive;
  doc["ntp_synced"] = ntpSynced;
  doc["time"] = timeBuf;
  doc["saved_wifi_count"] = savedWifis.size();
  doc["mode"] = static_cast<uint8_t>(cfg.mode);
  doc["carousel_stage"] = static_cast<uint8_t>(carouselStage);
  doc["brightness"] = cfg.brightness;
  doc["nightOff"] = cfg.nightOff;
  doc["nightActive"] = nightActive;
  doc["bleAuto"] = cfg.bleAuto;
  doc["bleHoldMin"] = cfg.bleHoldMin;
  doc["bleReady"] = bleMonitor.isReady();
  doc["bleOccupied"] = pres.occupied;
  doc["bleQuietMin"] = pres.quietMinutes;
  doc["bleSleepActive"] = bleSleepActive;
  doc["bleRpaMa5"] = pres.rpaMa5;
  doc["bleRpa78Ma5"] = pres.rpa78Ma5;
  doc["displayOn"] = !(cfg.mode == DisplayMode::OFF || nightActive || bleSleepActive);
  doc["sleepReason"] = sleepReason;
  doc["rotate180"] = cfg.rotate180;
  doc["use24h"] = cfg.use24h;
  doc["showSeconds"] = cfg.showSeconds;
  doc["blinkColon"] = cfg.blinkColon;
  doc["clockColor"] = cfg.clockColor;
  doc["colonColor"] = cfg.colonColor;
  doc["textColor"] = cfg.textColor;
  doc["bgGlow"] = cfg.bgGlow;
  doc["bgColor"] = cfg.bgColor;
  doc["scrollSpeedMs"] = cfg.scrollSpeedMs;
  doc["customText"] = cfg.customText;
  doc["weather_valid"] = wSnap.valid;
  doc["weather_temp"] = wSnap.tempC;
  doc["weather_code"] = wSnap.wmoCode;
  doc["weather_label"] = wSnap.label;

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleConfig() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) != DeserializationError::Ok) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  if (doc["mode"].is<uint8_t>()) {
    uint8_t m = doc["mode"];
    if (m <= 4) {
      cfg.mode = static_cast<DisplayMode>(m);
      if (cfg.mode == DisplayMode::CAROUSEL) {
        carouselStage = CarouselStage::AEDL;
        stageStartMs = millis();
        stageResetPending = true;
      }
    }
  }
  if (doc["brightness"].is<uint8_t>()) {
    uint8_t b = doc["brightness"];
    if (b < 1) b = 1;
    if (b > 120) b = 120;
    cfg.brightness = b;
  }
  if (doc["nightOff"].is<bool>()) cfg.nightOff = doc["nightOff"];
  if (doc["bleAuto"].is<bool>()) cfg.bleAuto = doc["bleAuto"];
  if (doc["bleHoldMin"].is<uint8_t>()) {
    uint8_t h = doc["bleHoldMin"];
    if (h < 3) h = 3;
    if (h > 60) h = 60;
    cfg.bleHoldMin = h;
    bleMonitor.setHoldMinutes(cfg.bleHoldMin);
  }
  if (doc["rotate180"].is<bool>()) {
    cfg.rotate180 = doc["rotate180"];
    display.setRotation180(cfg.rotate180);
  }
  if (doc["use24h"].is<bool>()) cfg.use24h = doc["use24h"];
  if (doc["showSeconds"].is<bool>()) cfg.showSeconds = doc["showSeconds"];
  if (doc["blinkColon"].is<bool>()) cfg.blinkColon = doc["blinkColon"];
  if (doc["clockColor"].is<uint32_t>()) cfg.clockColor = doc["clockColor"];
  if (doc["colonColor"].is<uint32_t>()) cfg.colonColor = doc["colonColor"];
  if (doc["textColor"].is<uint32_t>()) cfg.textColor = doc["textColor"];
  if (doc["bgGlow"].is<uint8_t>()) {
    uint8_t g = doc["bgGlow"];
    if (g > 10) g = 10;
    cfg.bgGlow = g;
  }
  if (doc["bgColor"].is<uint32_t>()) cfg.bgColor = doc["bgColor"];
  if (doc["scrollSpeedMs"].is<uint16_t>()) {
    uint16_t spd = doc["scrollSpeedMs"];
    if (spd < 25) spd = 25;
    if (spd > 500) spd = 500;
    cfg.scrollSpeedMs = spd;
  }
  if (doc["customText"].is<const char*>()) {
    cfg.customText = doc["customText"].as<String>();
    forceTextReset = true;
  }

  saveConfig();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleFrame() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) != DeserializationError::Ok) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }
  JsonArray arr = doc["pixels"].as<JsonArray>();
  if (arr.isNull() || arr.size() != MATRIX_NUM_LEDS) {
    server.send(400, "application/json", "{\"error\":\"pixels must have 256 ints\"}");
    return;
  }
  uint32_t buf[MATRIX_NUM_LEDS];
  uint16_t i = 0;
  for (JsonVariant v : arr) buf[i++] = v.as<uint32_t>();
  display.setCanvasFrame(buf);
  cfg.mode = DisplayMode::CANVAS;
  saveConfig();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleWifiList() {
  JsonDocument doc;
  JsonArray arr = doc["networks"].to<JsonArray>();
  for (const auto& w : savedWifis) {
    JsonObject obj = arr.add<JsonObject>();
    obj["ssid"] = w.ssid;
    obj["active"] = (!apModeActive && w.ssid == activeSsid);
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleWifiScan() {
  wifiBusy = true;
  int n = WiFi.scanNetworks(false, false);
  struct Scanned { String ssid; int32_t rssi; bool enc; };
  std::vector<Scanned> list;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.isEmpty()) continue;
    int32_t rssi = WiFi.RSSI(i);
    bool enc = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    bool found = false;
    for (auto& item : list) {
      if (item.ssid == s) {
        if (rssi > item.rssi) item.rssi = rssi;
        found = true;
        break;
      }
    }
    if (!found) list.push_back({s, rssi, enc});
  }
  WiFi.scanDelete();
  wifiBusy = false;

  std::sort(list.begin(), list.end(),
            [](const Scanned& a, const Scanned& b) { return a.rssi > b.rssi; });

  JsonDocument doc;
  JsonArray arr = doc["results"].to<JsonArray>();
  for (size_t i = 0; i < list.size() && i < 20; i++) {
    JsonObject obj = arr.add<JsonObject>();
    obj["ssid"] = list[i].ssid;
    obj["rssi"] = list[i].rssi;
    obj["enc"] = list[i].enc;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleWifiAdd() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) != DeserializationError::Ok) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }
  String ssid = doc["ssid"] | "";
  String pass = doc["pass"] | "";
  bool connectNow = doc["connectNow"] | false;
  ssid.trim();
  if (ssid.isEmpty()) {
    server.send(400, "application/json", "{\"error\":\"empty ssid\"}");
    return;
  }
  bool updated = false;
  for (auto& w : savedWifis) {
    if (w.ssid == ssid) { w.pass = pass; updated = true; break; }
  }
  if (!updated) {
    if (savedWifis.size() >= MAX_SAVED_WIFI) {
      server.send(400, "application/json", "{\"error\":\"max 8 saved networks reached\"}");
      return;
    }
    savedWifis.push_back({ssid, pass});
  }
  saveWifiListToNvs();
  server.send(200, "application/json", "{\"ok\":true}");
  if (connectNow) pendingReconnect = true;
}

void handleWifiDelete() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"missing body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) != DeserializationError::Ok) {
    server.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }
  String ssid = doc["ssid"] | "";
  ssid.trim();
  savedWifis.erase(
      std::remove_if(savedWifis.begin(), savedWifis.end(),
                     [&](const WifiCred& w) { return w.ssid == ssid; }),
      savedWifis.end());
  saveWifiListToNvs();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleWifiConnectNow() {
  server.send(200, "application/json", "{\"ok\":true}");
  pendingReconnect = true;
}

void handleBleStatus() {
  JsonDocument doc;
  doc["ready"] = bleMonitor.isReady();
  doc["scanning"] = bleMonitor.isScanning();
  doc["scan_count"] = bleMonitor.getScanCount();
  doc["sample_count"] = bleMonitor.getSampleCount();
  doc["capacity"] = bleMonitor.getCapacity();
  doc["interval_sec"] = BleMonitor::SCAN_INTERVAL_MS / 1000UL;
  doc["duration_sec"] = BleMonitor::SCAN_DURATION_SEC;
  doc["free_heap"] = ESP.getFreeHeap();
  doc["min_free_heap"] = ESP.getMinFreeHeap();
  doc["psram_size"] = ESP.getPsramSize();
  doc["free_psram"] = ESP.getFreePsram();

  BlePresenceInfo pres = bleMonitor.getPresenceInfo();
  doc["occupied"] = pres.occupied;
  doc["quiet_minutes"] = pres.quietMinutes;
  doc["hold_minutes"] = pres.holdMinutes;
  doc["rpa_ma5"] = pres.rpaMa5;
  doc["rpa78_ma5"] = pres.rpa78Ma5;
  doc["tr75_ma5"] = pres.tr75Ma5;
  doc["r75_ma5"] = pres.r75Ma5;

  BleSample latest{};
  if (bleMonitor.getLatestSample(latest)) {
    char timeBuf[24];
    BleMonitor::formatEpoch(latest.epoch, timeBuf, sizeof(timeBuf));
    JsonObject lt = doc["latest"].to<JsonObject>();
    lt["time"] = timeBuf;
    lt["epoch"] = latest.epoch;
    lt["uptime_sec"] = latest.uptimeSec;
    lt["total"] = latest.total;
    lt["r65"] = latest.rssi65;
    lt["r75"] = latest.rssi75;
    lt["r85"] = latest.rssi85;
    lt["pub"] = latest.addrPublic;
    lt["static_rand"] = latest.addrStaticRand;
    lt["rpa"] = latest.addrRpa;
    lt["apple"] = latest.appleCount;
    lt["persistent"] = latest.persistent;
    lt["transient"] = latest.transientTotal;
    lt["transient_r75"] = latest.transientR75;
    lt["rpa78"] = latest.rpa78;
    lt["occupied"] = latest.occupiedFlag;
    lt["max_rssi"] = latest.maxRssi;
  }

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleBleHistoryCsv() {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.sendHeader("Content-Disposition", "attachment; filename=\"ble_history.csv\"");
  server.send(200, "text/csv; charset=utf-8", "");
  server.sendContent("time,epoch,uptime_sec,total,r65,r75,r85,pub,static_rand,rpa,apple,persistent,transient,transient_r75,rpa78,occupied,max_rssi\n");

  BleSample batch[16];
  std::vector<char> chunk(1800);
  char timeBuf[24];
  size_t idx = 0;

  for (;;) {
    size_t n = bleMonitor.copyHistorySlice(idx, batch, 16);
    if (n == 0) break;
    size_t pos = 0;
    for (size_t i = 0; i < n; i++) {
      const BleSample& s = batch[i];
      BleMonitor::formatEpoch(s.epoch, timeBuf, sizeof(timeBuf));
      int written = snprintf(
          chunk.data() + pos, chunk.size() - pos,
          "%s,%lu,%lu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d\n",
          timeBuf,
          static_cast<unsigned long>(s.epoch),
          static_cast<unsigned long>(s.uptimeSec),
          static_cast<unsigned>(s.total),
          static_cast<unsigned>(s.rssi65),
          static_cast<unsigned>(s.rssi75),
          static_cast<unsigned>(s.rssi85),
          static_cast<unsigned>(s.addrPublic),
          static_cast<unsigned>(s.addrStaticRand),
          static_cast<unsigned>(s.addrRpa),
          static_cast<unsigned>(s.appleCount),
          static_cast<unsigned>(s.persistent),
          static_cast<unsigned>(s.transientTotal),
          static_cast<unsigned>(s.transientR75),
          static_cast<unsigned>(s.rpa78),
          static_cast<unsigned>(s.occupiedFlag),
          static_cast<int>(s.maxRssi));
      if (written > 0 && pos + static_cast<size_t>(written) < chunk.size()) {
        pos += static_cast<size_t>(written);
      }
    }
    if (pos > 0) server.sendContent(chunk.data(), pos);
    idx += n;
  }
  server.sendContent("");
}

void handleBleDevices() {
  std::vector<BleDeviceInfo> devs(32);
  size_t n = bleMonitor.copyLatestDevices(devs.data(), devs.size());
  JsonDocument doc;
  doc["count"] = n;
  JsonArray arr = doc["devices"].to<JsonArray>();
  for (size_t i = 0; i < n; i++) {
    JsonObject obj = arr.add<JsonObject>();
    obj["mac"] = devs[i].mac;
    obj["type"] = devs[i].typeLabel;
    obj["rssi"] = devs[i].rssi;
    obj["company_id"] = devs[i].companyId;
    obj["age_sec"] = devs[i].ageSec;
    obj["seen_count"] = devs[i].seenCount;
    obj["persistent"] = devs[i].persistent;
    obj["name"] = devs[i].name;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void setupWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/config", HTTP_POST, handleConfig);
  server.on("/api/frame", HTTP_POST, handleFrame);
  server.on("/api/wifi/list", HTTP_GET, handleWifiList);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  server.on("/api/wifi/add", HTTP_POST, handleWifiAdd);
  server.on("/api/wifi/delete", HTTP_POST, handleWifiDelete);
  server.on("/api/wifi/connect", HTTP_POST, handleWifiConnectNow);
  server.on("/api/ble/status", HTTP_GET, handleBleStatus);
  server.on("/api/ble/history.csv", HTTP_GET, handleBleHistoryCsv);
  server.on("/api/ble/devices", HTTP_GET, handleBleDevices);
  server.onNotFound([]() {
    if (apModeActive) handleRoot();
    else server.send(404, "application/json", "{\"error\":\"not found\"}");
  });
  server.begin();
  Serial.println("[HTTP] Web console started on port 80");
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String cmd = Serial.readStringUntil('\n');
  cmd.trim();
  if (cmd == "ip" || cmd == "status") {
    xSemaphoreTake(weatherMutex, portMAX_DELAY);
    WeatherData w = sharedWeather;
    xSemaphoreGive(weatherMutex);
    Serial.printf("[INFO] AP=%d SSID=%s IP=%s RSSI=%d NTP=%s WEATHER=%.1fC(%s) MODE=%u STAGE=%u\n",
                  apModeActive ? 1 : 0,
                  activeSsid.c_str(),
                  (apModeActive ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str(),
                  apModeActive ? 0 : WiFi.RSSI(),
                  ntpSynced ? "SYNCED" : "WAIT",
                  w.tempC, w.label.c_str(),
                  static_cast<unsigned>(cfg.mode),
                  static_cast<unsigned>(carouselStage));
  } else if (cmd == "next") {
    carouselStage = static_cast<CarouselStage>((static_cast<uint8_t>(carouselStage) + 1) % 5);
    stageStartMs = millis();
    stageResetPending = true;
    Serial.printf("[CAROUSEL] Stage -> %u\n", static_cast<unsigned>(carouselStage));
  } else if (cmd == "clearwifi") {
    savedWifis.clear();
    saveWifiListToNvs();
    pendingReconnect = true;
  } else if (cmd == "reconnect") {
    pendingReconnect = true;
  }
}

void renderCarouselStep() {
  uint32_t now = millis();
  uint32_t elapsed = now - stageStartMs;
  uint8_t hueBase = static_cast<uint8_t>((now / 45) & 0xFF);

  switch (carouselStage) {
    case CarouselStage::AEDL: {
      display.renderAEDL(cfg, hueBase);
      if (elapsed >= 30000UL) {
        carouselStage = CarouselStage::WELCOME;
        stageStartMs = now;
        stageResetPending = true;
      }
      break;
    }
    case CarouselStage::WELCOME: {
      bool done = display.renderScrollRainbow(
          "Welcome To Actual Electronic Design Lab", cfg, hueBase, 2, stageResetPending);
      stageResetPending = false;
      if (done) {
        carouselStage = CarouselStage::TIME;
        stageStartMs = now;
      }
      break;
    }
    case CarouselStage::TIME: {
      struct timeval tv{};
      gettimeofday(&tv, nullptr);
      struct tm tmNow{};
      localtime_r(&tv.tv_sec, &tmNow);
      if (tmNow.tm_year + 1900 >= 2024) ntpSynced = true;
      ClockConfig timeCfg = cfg;
      timeCfg.showSeconds = true;
      display.renderClock(tmNow, static_cast<uint32_t>(tv.tv_usec), ntpSynced, timeCfg);
      if (elapsed >= 10000UL) {
        carouselStage = CarouselStage::DATE;
        stageStartMs = now;
      }
      break;
    }
    case CarouselStage::DATE: {
      struct timeval tv{};
      gettimeofday(&tv, nullptr);
      struct tm tmNow{};
      localtime_r(&tv.tv_sec, &tmNow);
      if (tmNow.tm_year + 1900 >= 2024) ntpSynced = true;
      display.renderDate(tmNow, ntpSynced, cfg);
      if (elapsed >= 10000UL) {
        carouselStage = CarouselStage::WEATHER;
        stageStartMs = now;
      }
      break;
    }
    case CarouselStage::WEATHER: {
      WeatherData wSnap;
      xSemaphoreTake(weatherMutex, portMAX_DELAY);
      wSnap = sharedWeather;
      xSemaphoreGive(weatherMutex);
      display.renderWeather(wSnap, cfg);
      if (elapsed >= 10000UL) {
        carouselStage = CarouselStage::AEDL;
        stageStartMs = now;
      }
      break;
    }
  }
}
} // namespace

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== 8x32 AEDL Pixel Clock Starting ===");

  weatherMutex = xSemaphoreCreateMutex();
  loadSettings();
  display.begin(cfg.brightness, cfg.rotate180);

  connectBestSavedWifi(true);
  xTaskCreatePinnedToCore(weatherBackgroundTask, "weather_task", 8192, nullptr, 1, nullptr, 0);

  setupOta();
  setupWebServer();
  bleMonitor.begin(&wifiBusy, &otaBusy, cfg.bleHoldMin);
  stageStartMs = millis();
  stageResetPending = true;
}

void loop() {
  if (apModeActive) dnsServer.processNextRequest();
  server.handleClient();
  ArduinoOTA.handle();
  handleSerialCommands();

  if (pendingReconnect) {
    pendingReconnect = false;
    delay(250);
    connectBestSavedWifi(true);
  }

  if (!apModeActive && millis() - lastWifiCheckMs > 15000) {
    lastWifiCheckMs = millis();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("[WIFI] Connection lost, scanning saved networks...");
      connectBestSavedWifi(false);
    }
  }

  if (apModeActive && !savedWifis.empty() && millis() - lastApRetryMs > 180000) {
    lastApRetryMs = millis();
    if (WiFi.softAPgetStationNum() == 0) {
      Serial.println("[WIFI] Idle AP periodic retry...");
      connectBestSavedWifi(false);
    }
  }

  if (millis() - lastFrameMs < 20) {
    delay(2);
    return;
  }
  lastFrameMs = millis();

  struct timeval tvNow{};
  gettimeofday(&tvNow, nullptr);
  struct tm tmCur{};
  localtime_r(&tvNow.tv_sec, &tmCur);
  if (tmCur.tm_year + 1900 >= 2024) ntpSynced = true;
  display.setBrightness(cfg.brightness);

  static bool wasAutoSleep = false;
  static uint32_t lastSleepClearMs = 0;
  const bool nightOffNow = isNightOffActive(tmCur, ntpSynced);
  const bool bleEmptySleep = (!nightOffNow && cfg.bleAuto && cfg.mode != DisplayMode::OFF &&
                              bleMonitor.isReady() && !bleMonitor.isOccupied());
  if (nightOffNow || bleEmptySleep) {
    uint32_t nowMs = millis();
    if (!wasAutoSleep || (nowMs - lastSleepClearMs >= 1000)) {
      display.clear();
      display.show();
      lastSleepClearMs = nowMs;
      wasAutoSleep = true;
    }
    delay(10);
    return;
  }
  if (wasAutoSleep) {
    wasAutoSleep = false;
    if (cfg.mode == DisplayMode::CAROUSEL) {
      carouselStage = CarouselStage::AEDL;
      stageStartMs = millis();
      stageResetPending = true;
    } else if (cfg.mode == DisplayMode::TEXT) {
      forceTextReset = true;
    }
  }

  if (apModeActive && (cfg.mode == DisplayMode::CLOCK || cfg.mode == DisplayMode::CAROUSEL) && !ntpSynced) {
    ClockConfig apCfg = cfg;
    apCfg.textColor = 0x38BDF8;
    apCfg.scrollSpeedMs = 65;
    display.renderText("AP: PixelClock-Setup 192.168.4.1", apCfg, false);
    return;
  }

  switch (cfg.mode) {
    case DisplayMode::CAROUSEL:
      renderCarouselStep();
      break;
    case DisplayMode::CLOCK: {
      struct timeval tv{};
      gettimeofday(&tv, nullptr);
      struct tm tmNow{};
      localtime_r(&tv.tv_sec, &tmNow);
      if (tmNow.tm_year + 1900 >= 2024) ntpSynced = true;
      display.renderClock(tmNow, static_cast<uint32_t>(tv.tv_usec), ntpSynced, cfg);
      break;
    }
    case DisplayMode::TEXT:
      display.renderText(cfg.customText, cfg, forceTextReset);
      forceTextReset = false;
      break;
    case DisplayMode::CANVAS:
      display.renderCanvas(cfg);
      break;
    case DisplayMode::OFF:
      display.clear();
      display.show();
      break;
  }
}
