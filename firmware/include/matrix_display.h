#pragma once

#include <Arduino.h>
#include <FastLED.h>

constexpr uint8_t  MATRIX_LED_PIN  = 14;
constexpr uint16_t MATRIX_WIDTH    = 32;
constexpr uint16_t MATRIX_HEIGHT   = 8;
constexpr uint16_t MATRIX_NUM_LEDS = MATRIX_WIDTH * MATRIX_HEIGHT; // 256
constexpr uint32_t MAX_POWER_MA    = 1200; // Safe limit for 5V 2A PSU (Wi-Fi headroom)

enum class DisplayMode : uint8_t {
  CLOCK    = 0,
  TEXT     = 1,
  CANVAS   = 2,
  OFF      = 3,
  CAROUSEL = 4,
};

enum class WeatherType : uint8_t {
  SUNNY = 0,
  PARTLY_CLOUDY = 1,
  CLOUDY = 2,
  RAIN = 3,
  SNOW = 4,
  THUNDER = 5,
  FOG = 6,
};

struct WeatherData {
  bool        valid     = false;
  float       tempC     = 0.0f;
  int         wmoCode   = -1;
  WeatherType icon      = WeatherType::CLOUDY;
  String      label     = "N/A";
  uint32_t    updatedMs = 0;
};

struct ClockConfig {
  DisplayMode mode        = DisplayMode::CAROUSEL;
  uint8_t brightness      = 28;        // Daytime / normal brightness (1..120)
  bool    nightOff        = true;      // Auto-off during 23:00..10:00
  bool    bleAuto         = true;      // Auto-on/off by BLE presence outside nightOff
  uint8_t bleHoldMin      = 10;        // Minutes of quiet before auto-off (3..60)
  bool    rotate180       = true;      // 180-deg display flip
  bool    use24h          = true;
  bool    showSeconds     = true;      // 4x7 HH:MM + 3x5 ss
  bool    blinkColon      = true;      // Phase-locked to sub-second tick
  uint32_t clockColor     = 0xFAFAFA;  // Crisp white
  uint32_t colonColor     = 0x008CFF;  // Electric blue
  uint32_t textColor      = 0x38BDF8;  // Sky blue
  uint8_t  bgGlow         = 0;         // Faint ambient white on unused cells (0..10)
  uint32_t bgColor        = 0xFFFFFF;  // Ambient background tint
  uint16_t scrollSpeedMs  = 60;        // ms per pixel step for marquee text
  String   customText     = "Welcome To Actual Electronic Design Lab";
};

class MatrixDisplay {
 public:
  void begin(uint8_t initialBrightness, bool rotate180);
  void setBrightness(uint8_t b);
  void setRotation180(bool r);
  void clear();
  void fillBackground(const ClockConfig& cfg);
  void show();

  uint16_t xyToIndex(uint8_t x, uint8_t y) const;
  void setPixel(int16_t x, int16_t y, CRGB color);
  CRGB getPixel(uint8_t x, uint8_t y) const;

  void renderAEDL(const ClockConfig& cfg, uint8_t hueBase);
  // Returns true once `targetRounds` full scroll passes have completed
  bool renderScrollRainbow(const String& text, const ClockConfig& cfg, uint8_t hueBase,
                           uint8_t targetRounds, bool reset);
  void renderClock(const struct tm& timeinfo, uint32_t usec, bool timeSynced, const ClockConfig& cfg);
  void renderDate(const struct tm& timeinfo, bool timeSynced, const ClockConfig& cfg);
  void renderWeather(const WeatherData& weather, const ClockConfig& cfg);

  void renderText(const String& text, const ClockConfig& cfg, bool resetScroll = false);
  void renderConnecting(uint8_t frame);
  void setCanvasFrame(const uint32_t pixels[MATRIX_NUM_LEDS]);
  void renderCanvas(const ClockConfig& cfg);
  void showBootIpHint(const String& ipStr);

  static CRGB hexToCrgb(uint32_t hex);
  static CRGB pastelRainbow(int16_t x, int16_t y, uint8_t hueBase, uint8_t sat = 122);

 private:
  CRGB leds_[MATRIX_NUM_LEDS]{};
  CRGB canvas_[MATRIX_NUM_LEDS]{};
  bool rotate180_ = true;

  int16_t scrollOffset_ = 0;
  uint32_t lastScrollMs_ = 0;
  uint8_t scrollRoundsDone_ = 0;
  String lastText_;

  void drawDigit4x7(int16_t x0, uint8_t d, CRGB color);
  void drawChar4x7(int16_t x0, char ch, CRGB color);
  void drawGlyph3x5(int16_t x0, int16_t y0, char ch, CRGB color);
  int16_t drawMixedGlyph(int16_t x0, char ch, CRGB color, bool useRainbow, uint8_t hueBase);
  int16_t measureMixedWidth(const String& text) const;
};
