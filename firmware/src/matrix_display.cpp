#include "matrix_display.h"
#include <ctype.h>
#include <math.h>

void MatrixDisplay::begin(uint8_t initialBrightness, bool rotate180) {
  rotate180_ = rotate180;
  FastLED.addLeds<WS2812B, MATRIX_LED_PIN, GRB>(leds_, MATRIX_NUM_LEDS);
  setBrightness(initialBrightness);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_POWER_MA);
  FastLED.setCorrection(TypicalLEDStrip);
  FastLED.setDither(DISABLE_DITHER);
  FastLED.clear(true);
}

void MatrixDisplay::setBrightness(uint8_t b) {
  if (b > 120) b = 120;
  FastLED.setBrightness(b);
}

void MatrixDisplay::setRotation180(bool r) {
  rotate180_ = r;
}

void MatrixDisplay::clear() {
  FastLED.clear();
}

void MatrixDisplay::show() {
  FastLED.show();
}

CRGB MatrixDisplay::hexToCrgb(uint32_t hex) {
  return CRGB((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF);
}

// Wide-spaced low-saturation rainbow (~90 deg across 32 cols -> <= 3 key hues visible)
CRGB MatrixDisplay::pastelRainbow(int16_t x, int16_t y, uint8_t hueBase, uint8_t sat) {
  uint8_t hue = static_cast<uint8_t>(hueBase + x * 2 + y);
  return CHSV(hue, sat, 255);
}

void MatrixDisplay::fillBackground(const ClockConfig& cfg) {
  uint8_t activeBri = FastLED.getBrightness();
  if (cfg.bgGlow == 0 || activeBri == 0) {
    FastLED.clear();
    return;
  }
  uint16_t target = cfg.bgGlow;
  uint16_t raw = (target * 256U + activeBri) / (static_cast<uint16_t>(activeBri) + 1U);
  if (raw > 255) raw = 255;

  CRGB tint = hexToCrgb(cfg.bgColor);
  CRGB bg(
      static_cast<uint8_t>((static_cast<uint16_t>(tint.r) * raw) / 255U),
      static_cast<uint8_t>((static_cast<uint16_t>(tint.g) * raw) / 255U),
      static_cast<uint8_t>((static_cast<uint16_t>(tint.b) * raw) / 255U));
  fill_solid(leds_, MATRIX_NUM_LEDS, bg);
}

// Physical LED[0] was Bottom-Right before 180 flip; with rotate180=true, LED[0] becomes Top-Left
uint16_t MatrixDisplay::xyToIndex(uint8_t x, uint8_t y) const {
  if (x >= MATRIX_WIDTH || y >= MATRIX_HEIGHT) return 0;
  uint8_t px = rotate180_ ? static_cast<uint8_t>(MATRIX_WIDTH - 1 - x) : x;
  uint8_t py = rotate180_ ? static_cast<uint8_t>(MATRIX_HEIGHT - 1 - y) : y;
  uint8_t colFromRight = (MATRIX_WIDTH - 1) - px;
  if (colFromRight % 2 == 0) {
    return static_cast<uint16_t>(colFromRight) * MATRIX_HEIGHT + (MATRIX_HEIGHT - 1 - py);
  }
  return static_cast<uint16_t>(colFromRight) * MATRIX_HEIGHT + py;
}

void MatrixDisplay::setPixel(int16_t x, int16_t y, CRGB color) {
  if (x >= 0 && x < MATRIX_WIDTH && y >= 0 && y < MATRIX_HEIGHT) {
    leds_[xyToIndex(static_cast<uint8_t>(x), static_cast<uint8_t>(y))] = color;
  }
}

CRGB MatrixDisplay::getPixel(uint8_t x, uint8_t y) const {
  if (x >= MATRIX_WIDTH || y >= MATRIX_HEIGHT) return CRGB::Black;
  return leds_[xyToIndex(x, y)];
}

// ----------------------------------------------------------------------------
// 6x8 Bold Block Letters for "AEDL"
// ----------------------------------------------------------------------------
static const uint8_t AEDL_6X8[4][8] = {
    {0b011110, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b110011, 0b110011}, // A
    {0b111111, 0b111111, 0b110000, 0b111110, 0b111110, 0b110000, 0b111111, 0b111111}, // E
    {0b111110, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111110}, // D
    {0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b111111, 0b111111}, // L
};

void MatrixDisplay::renderAEDL(const ClockConfig& cfg, uint8_t hueBase) {
  fillBackground(cfg);
  const int16_t xs[4] = {1, 9, 17, 25};
  for (uint8_t idx = 0; idx < 4; idx++) {
    for (uint8_t r = 0; r < 8; r++) {
      uint8_t bits = AEDL_6X8[idx][r];
      for (uint8_t c = 0; c < 6; c++) {
        if (bits & (0b100000 >> c)) {
          int16_t px = xs[idx] + c;
          setPixel(px, r, pastelRainbow(px, r, hueBase, 122));
        }
      }
    }
  }
  show();
}

// ----------------------------------------------------------------------------
// 4x7 Sharp Rectilinear Monospaced Digits & Weather Symbols (y=0..6, y=7 blank)
// ----------------------------------------------------------------------------
static const uint8_t DIGITS_4X7[10][7] = {
    {0b1111, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b1111}, // 0
    {0b0010, 0b0110, 0b0010, 0b0010, 0b0010, 0b0010, 0b0111}, // 1
    {0b1111, 0b0001, 0b0001, 0b1111, 0b1000, 0b1000, 0b1111}, // 2
    {0b1111, 0b0001, 0b0001, 0b0111, 0b0001, 0b0001, 0b1111}, // 3
    {0b1001, 0b1001, 0b1001, 0b1111, 0b0001, 0b0001, 0b0001}, // 4
    {0b1111, 0b1000, 0b1000, 0b1111, 0b0001, 0b0001, 0b1111}, // 5
    {0b1111, 0b1000, 0b1000, 0b1111, 0b1001, 0b1001, 0b1111}, // 6
    {0b1111, 0b0001, 0b0001, 0b0010, 0b0010, 0b0010, 0b0010}, // 7
    {0b1111, 0b1001, 0b1001, 0b1111, 0b1001, 0b1001, 0b1111}, // 8
    {0b1111, 0b1001, 0b1001, 0b1111, 0b0001, 0b0001, 0b1111}, // 9
};

void MatrixDisplay::drawDigit4x7(int16_t x0, uint8_t d, CRGB color) {
  if (d > 9) return;
  for (uint8_t r = 0; r < 7; r++) {
    uint8_t rowBits = DIGITS_4X7[d][r];
    for (uint8_t c = 0; c < 4; c++) {
      if (rowBits & (0b1000 >> c)) {
        setPixel(x0 + c, r, color);
      }
    }
  }
}

void MatrixDisplay::drawChar4x7(int16_t x0, char ch, CRGB color) {
  if (ch >= '0' && ch <= '9') {
    drawDigit4x7(x0, ch - '0', color);
    return;
  }
  static const uint8_t GLYPH_C[7]    = {0b1111, 0b1000, 0b1000, 0b1000, 0b1000, 0b1000, 0b1111};
  static const uint8_t GLYPH_DASH[7] = {0b0000, 0b0000, 0b0000, 0b1110, 0b0000, 0b0000, 0b0000};
  const uint8_t* p = (ch == 'C') ? GLYPH_C : (ch == '-') ? GLYPH_DASH : nullptr;
  if (!p) return;
  for (uint8_t r = 0; r < 7; r++) {
    for (uint8_t c = 0; c < 4; c++) {
      if (p[r] & (0b1000 >> c)) {
        setPixel(x0 + c, r, color);
      }
    }
  }
}

// ----------------------------------------------------------------------------
// 3x5 Compact Font (seconds & boot IP hints)
// ----------------------------------------------------------------------------
static void getGlyph3x5Rows(char rawCh, uint8_t out[5]) {
  char ch = static_cast<char>(toupper(static_cast<unsigned char>(rawCh)));
  static const uint8_t DIG3X5[10][5] = {
      {0b111, 0b101, 0b101, 0b101, 0b111}, // 0
      {0b010, 0b110, 0b010, 0b010, 0b111}, // 1
      {0b111, 0b001, 0b111, 0b100, 0b111}, // 2
      {0b111, 0b001, 0b111, 0b001, 0b111}, // 3
      {0b101, 0b101, 0b111, 0b001, 0b001}, // 4
      {0b111, 0b100, 0b111, 0b001, 0b111}, // 5
      {0b111, 0b100, 0b111, 0b101, 0b111}, // 6
      {0b111, 0b001, 0b010, 0b010, 0b010}, // 7
      {0b111, 0b101, 0b111, 0b101, 0b111}, // 8
      {0b111, 0b101, 0b111, 0b001, 0b111}, // 9
  };
  static const uint8_t ALPHA3X5[26][5] = {
      {0b010, 0b101, 0b111, 0b101, 0b101}, {0b110, 0b101, 0b110, 0b101, 0b110},
      {0b111, 0b100, 0b100, 0b100, 0b111}, {0b110, 0b101, 0b101, 0b101, 0b110},
      {0b111, 0b100, 0b110, 0b100, 0b111}, {0b111, 0b100, 0b110, 0b100, 0b100},
      {0b111, 0b100, 0b101, 0b101, 0b111}, {0b101, 0b101, 0b111, 0b101, 0b101},
      {0b111, 0b010, 0b010, 0b010, 0b111}, {0b001, 0b001, 0b001, 0b101, 0b111},
      {0b101, 0b101, 0b110, 0b101, 0b101}, {0b100, 0b100, 0b100, 0b100, 0b111},
      {0b101, 0b111, 0b111, 0b101, 0b101}, {0b110, 0b101, 0b101, 0b101, 0b101},
      {0b111, 0b101, 0b101, 0b101, 0b111}, {0b111, 0b101, 0b111, 0b100, 0b100},
      {0b111, 0b101, 0b101, 0b111, 0b001}, {0b110, 0b101, 0b110, 0b101, 0b101},
      {0b111, 0b100, 0b111, 0b001, 0b111}, {0b111, 0b010, 0b010, 0b010, 0b010},
      {0b101, 0b101, 0b101, 0b101, 0b111}, {0b101, 0b101, 0b101, 0b101, 0b010},
      {0b101, 0b101, 0b111, 0b111, 0b101}, {0b101, 0b101, 0b010, 0b101, 0b101},
      {0b101, 0b101, 0b010, 0b010, 0b010}, {0b111, 0b001, 0b010, 0b100, 0b111},
  };
  if (ch >= '0' && ch <= '9') { memcpy(out, DIG3X5[ch - '0'], 5); return; }
  if (ch >= 'A' && ch <= 'Z') { memcpy(out, ALPHA3X5[ch - 'A'], 5); return; }
  static const uint8_t SP[5] = {0,0,0,0,0}, COL[5] = {0,2,0,2,0}, DOT[5] = {0,0,0,0,2}, DASH[5] = {0,0,7,0,0};
  const uint8_t* p = (ch == ':') ? COL : (ch == '.') ? DOT : (ch == '-') ? DASH : SP;
  memcpy(out, p, 5);
}

void MatrixDisplay::drawGlyph3x5(int16_t x0, int16_t y0, char ch, CRGB color) {
  uint8_t rows[5];
  getGlyph3x5Rows(ch, rows);
  for (uint8_t r = 0; r < 5; r++) {
    for (uint8_t c = 0; c < 3; c++) {
      if (rows[r] & (0b100 >> c)) {
        setPixel(x0 + c, y0 + r, color);
      }
    }
  }
}

// ----------------------------------------------------------------------------
// 8-row Proportional Mixed-Case Pixel Font (for Welcome marquee & custom text)
// ----------------------------------------------------------------------------
struct MixedGlyph {
  uint8_t width;
  uint8_t rows[8]; // bit (width-1) = left .. bit 0 = right
};

static MixedGlyph getMixedGlyph(char ch) {
  static const MixedGlyph UPPER[26] = {
      {4, {0b0110, 0b1001, 0b1001, 0b1111, 0b1001, 0b1001, 0b1001, 0}}, // A
      {4, {0b1110, 0b1001, 0b1001, 0b1110, 0b1001, 0b1001, 0b1110, 0}}, // B
      {4, {0b0111, 0b1000, 0b1000, 0b1000, 0b1000, 0b1000, 0b0111, 0}}, // C
      {4, {0b1110, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b1110, 0}}, // D
      {4, {0b1111, 0b1000, 0b1000, 0b1110, 0b1000, 0b1000, 0b1111, 0}}, // E
      {4, {0b1111, 0b1000, 0b1000, 0b1110, 0b1000, 0b1000, 0b1000, 0}}, // F
      {4, {0b0111, 0b1000, 0b1000, 0b1011, 0b1001, 0b1001, 0b0111, 0}}, // G
      {4, {0b1001, 0b1001, 0b1001, 0b1111, 0b1001, 0b1001, 0b1001, 0}}, // H
      {3, {0b111, 0b010, 0b010, 0b010, 0b010, 0b010, 0b111, 0}},        // I
      {4, {0b0001, 0b0001, 0b0001, 0b0001, 0b1001, 0b1001, 0b0110, 0}}, // J
      {4, {0b1001, 0b1010, 0b1100, 0b1000, 0b1100, 0b1010, 0b1001, 0}}, // K
      {4, {0b1000, 0b1000, 0b1000, 0b1000, 0b1000, 0b1000, 0b1111, 0}}, // L
      {5, {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001, 0}}, // M
      {4, {0b1001, 0b1101, 0b1011, 0b1001, 0b1001, 0b1001, 0b1001, 0}}, // N
      {4, {0b0110, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b0110, 0}}, // O
      {4, {0b1110, 0b1001, 0b1001, 0b1110, 0b1000, 0b1000, 0b1000, 0}}, // P
      {4, {0b0110, 0b1001, 0b1001, 0b1001, 0b1011, 0b1001, 0b0111, 0}}, // Q
      {4, {0b1110, 0b1001, 0b1001, 0b1110, 0b1010, 0b1001, 0b1001, 0}}, // R
      {4, {0b0111, 0b1000, 0b1000, 0b0110, 0b0001, 0b0001, 0b1110, 0}}, // S
      {5, {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0}}, // T
      {4, {0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b0110, 0}}, // U
      {5, {0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b01010, 0b00100, 0}}, // V
      {5, {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b11011, 0b10001, 0}}, // W
      {4, {0b1001, 0b1001, 0b0110, 0b0110, 0b0110, 0b1001, 0b1001, 0}}, // X
      {5, {0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100, 0}}, // Y
      {4, {0b1111, 0b0001, 0b0010, 0b0100, 0b1000, 0b1000, 0b1111, 0}}, // Z
  };
  static const MixedGlyph LOWER[26] = {
      {4, {0, 0, 0b0110, 0b0001, 0b0111, 0b1001, 0b0111, 0}}, // a
      {4, {0b1000, 0b1000, 0b1110, 0b1001, 0b1001, 0b1001, 0b1110, 0}}, // b
      {4, {0, 0, 0b0111, 0b1000, 0b1000, 0b1000, 0b0111, 0}}, // c
      {4, {0b0001, 0b0001, 0b0111, 0b1001, 0b1001, 0b1001, 0b0111, 0}}, // d
      {4, {0, 0, 0b0110, 0b1001, 0b1111, 0b1000, 0b0111, 0}}, // e
      {3, {0b011, 0b100, 0b111, 0b100, 0b100, 0b100, 0b100, 0}}, // f
      {4, {0, 0, 0b0111, 0b1001, 0b1001, 0b0111, 0b0001, 0b0110}}, // g
      {4, {0b1000, 0b1000, 0b1110, 0b1001, 0b1001, 0b1001, 0b1001, 0}}, // h
      {1, {0, 1, 0, 1, 1, 1, 1, 0}}, // i
      {2, {0, 0b01, 0, 0b01, 0b01, 0b01, 0b01, 0b10}}, // j
      {4, {0b1000, 0b1000, 0b1001, 0b1010, 0b1100, 0b1010, 0b1001, 0}}, // k
      {2, {0b11, 0b01, 0b01, 0b01, 0b01, 0b01, 0b11, 0}}, // l
      {5, {0, 0, 0b11010, 0b10101, 0b10101, 0b10101, 0b10101, 0}}, // m
      {4, {0, 0, 0b1110, 0b1001, 0b1001, 0b1001, 0b1001, 0}}, // n
      {4, {0, 0, 0b0110, 0b1001, 0b1001, 0b1001, 0b0110, 0}}, // o
      {4, {0, 0, 0b1110, 0b1001, 0b1001, 0b1110, 0b1000, 0b1000}}, // p
      {4, {0, 0, 0b0111, 0b1001, 0b1001, 0b0111, 0b0001, 0b0001}}, // q
      {4, {0, 0, 0b1011, 0b1100, 0b1000, 0b1000, 0b1000, 0}}, // r
      {4, {0, 0, 0b0111, 0b1000, 0b0110, 0b0001, 0b1110, 0}}, // s
      {3, {0b010, 0b010, 0b111, 0b010, 0b010, 0b010, 0b001, 0}}, // t
      {4, {0, 0, 0b1001, 0b1001, 0b1001, 0b1001, 0b0111, 0}}, // u
      {3, {0, 0, 0b101, 0b101, 0b101, 0b101, 0b010, 0}}, // v
      {5, {0, 0, 0b10001, 0b10001, 0b10101, 0b10101, 0b01010, 0}}, // w
      {3, {0, 0, 0b101, 0b101, 0b010, 0b101, 0b101, 0}}, // x
      {4, {0, 0, 0b1001, 0b1001, 0b1001, 0b0111, 0b0001, 0b0110}}, // y
      {3, {0, 0, 0b111, 0b001, 0b010, 0b100, 0b111, 0}}, // z
  };

  if (ch >= 'A' && ch <= 'Z') return UPPER[ch - 'A'];
  if (ch >= 'a' && ch <= 'z') return LOWER[ch - 'a'];
  if (ch >= '0' && ch <= '9') {
    MixedGlyph g{4, {0, 0, 0, 0, 0, 0, 0, 0}};
    for (int i = 0; i < 7; i++) g.rows[i] = DIGITS_4X7[ch - '0'][i];
    return g;
  }
  switch (ch) {
    case ' ': return {2, {0, 0, 0, 0, 0, 0, 0, 0}};
    case ':': return {1, {0, 1, 1, 0, 1, 1, 0, 0}};
    case '.': return {1, {0, 0, 0, 0, 0, 0, 1, 0}};
    case ',': return {2, {0, 0, 0, 0, 0, 0, 1, 2}};
    case '!': return {1, {1, 1, 1, 1, 1, 0, 1, 0}};
    case '-': return {3, {0, 0, 0, 7, 0, 0, 0, 0}};
    case '+': return {3, {0, 0, 2, 7, 2, 0, 0, 0}};
    case '/': return {3, {1, 1, 2, 2, 2, 4, 4, 0}};
    case '%': return {3, {5, 1, 2, 2, 2, 4, 5, 0}};
    default:  return {3, {6, 1, 2, 2, 0, 2, 0, 0}};
  }
}

int16_t MatrixDisplay::drawMixedGlyph(int16_t x0, char ch, CRGB color, bool useRainbow, uint8_t hueBase) {
  MixedGlyph g = getMixedGlyph(ch);
  uint8_t maskTop = static_cast<uint8_t>(1U << (g.width - 1));
  for (uint8_t r = 0; r < 8; r++) {
    uint8_t rowBits = g.rows[r];
    for (uint8_t c = 0; c < g.width; c++) {
      if (rowBits & (maskTop >> c)) {
        int16_t px = x0 + c;
        setPixel(px, r, useRainbow ? pastelRainbow(px, r, hueBase, 122) : color);
      }
    }
  }
  return g.width;
}

int16_t MatrixDisplay::measureMixedWidth(const String& text) const {
  if (text.length() == 0) return 0;
  int16_t w = 0;
  for (size_t i = 0; i < text.length(); i++) {
    w += getMixedGlyph(text[i]).width;
    if (i + 1 < text.length()) w += 1;
  }
  return w;
}

bool MatrixDisplay::renderScrollRainbow(const String& text, const ClockConfig& cfg, uint8_t hueBase,
                                        uint8_t targetRounds, bool reset) {
  if (reset || text != lastText_) {
    lastText_ = text;
    scrollOffset_ = -static_cast<int16_t>(MATRIX_WIDTH);
    lastScrollMs_ = millis();
    scrollRoundsDone_ = 0;
  }

  int16_t totalW = measureMixedWidth(text);
  if (millis() - lastScrollMs_ >= cfg.scrollSpeedMs) {
    lastScrollMs_ = millis();
    scrollOffset_++;
    if (scrollOffset_ > totalW + 2) {
      scrollRoundsDone_++;
      if (targetRounds > 0 && scrollRoundsDone_ >= targetRounds) {
        return true;
      }
      // Small breathing gap before round 2 flows back in
      scrollOffset_ = -20;
    }
  }

  fillBackground(cfg);
  int16_t cx = -scrollOffset_;
  for (size_t i = 0; i < text.length(); i++) {
    MixedGlyph g = getMixedGlyph(text[i]);
    if (cx + g.width >= 0 && cx < MATRIX_WIDTH) {
      drawMixedGlyph(cx, text[i], CRGB::White, true, hueBase);
    }
    cx += g.width + 1;
  }
  show();
  return false;
}

// ----------------------------------------------------------------------------
// Slide 3: Time (4x7 Big HH:MM + 3x5 Small ss)
// ----------------------------------------------------------------------------
void MatrixDisplay::renderClock(const struct tm& timeinfo, uint32_t usec, bool timeSynced, const ClockConfig& cfg) {
  fillBackground(cfg);

  int hour = timeinfo.tm_hour;
  bool isPm = false;
  if (!cfg.use24h) {
    isPm = (hour >= 12);
    hour = hour % 12;
    if (hour == 0) hour = 12;
  }

  CRGB cMain = hexToCrgb(cfg.clockColor);
  CRGB cColon = hexToCrgb(cfg.colonColor);
  bool colonOn = !cfg.blinkColon || (usec < 500000U);

  if (cfg.showSeconds) {
    drawDigit4x7(1,  hour / 10, cMain);
    drawDigit4x7(6,  hour % 10, cMain);
    if (colonOn) {
      setPixel(11, 1, cColon); setPixel(11, 2, cColon);
      setPixel(11, 4, cColon); setPixel(11, 5, cColon);
    }
    drawDigit4x7(13, timeinfo.tm_min / 10, cMain);
    drawDigit4x7(18, timeinfo.tm_min % 10, cMain);
    drawGlyph3x5(24, 2, '0' + (timeinfo.tm_sec / 10), cColon);
    drawGlyph3x5(28, 2, '0' + (timeinfo.tm_sec % 10), cColon);
  } else {
    drawDigit4x7(3,  hour / 10, cMain);
    drawDigit4x7(9,  hour % 10, cMain);
    if (colonOn) {
      setPixel(15, 1, cColon); setPixel(15, 2, cColon);
      setPixel(15, 4, cColon); setPixel(15, 5, cColon);
    }
    drawDigit4x7(18, timeinfo.tm_min / 10, cMain);
    drawDigit4x7(24, timeinfo.tm_min % 10, cMain);
  }

  if (!cfg.use24h) {
    setPixel(31, 0, isPm ? CRGB(255, 80, 120) : CRGB(80, 200, 255));
  }
  if (!timeSynced && (millis() / 400) % 2 == 0) {
    setPixel(0, 7, CRGB(255, 60, 0));
  }
  show();
}

// ----------------------------------------------------------------------------
// Slide 4: Date (4x7 MM/DD, y=7 blank)
// ----------------------------------------------------------------------------
void MatrixDisplay::renderDate(const struct tm& timeinfo, bool timeSynced, const ClockConfig& cfg) {
  fillBackground(cfg);
  int mon = timeinfo.tm_mon + 1;
  int day = timeinfo.tm_mday;
  CRGB cMain = hexToCrgb(cfg.clockColor);
  CRGB cSlash = hexToCrgb(cfg.colonColor);

  drawDigit4x7(3, mon / 10, cMain);
  drawDigit4x7(8, mon % 10, cMain);

  // 3x7 '/' slash at x=14..16
  static const uint8_t SLASH_3X7[7] = {0b001, 0b001, 0b010, 0b010, 0b010, 0b100, 0b100};
  for (uint8_t r = 0; r < 7; r++) {
    for (uint8_t c = 0; c < 3; c++) {
      if (SLASH_3X7[r] & (0b100 >> c)) {
        setPixel(14 + c, r, cSlash);
      }
    }
  }

  drawDigit4x7(19, day / 10, cMain);
  drawDigit4x7(24, day % 10, cMain);

  if (!timeSynced && (millis() / 400) % 2 == 0) {
    setPixel(0, 7, CRGB(255, 60, 0));
  }
  show();
}

// ----------------------------------------------------------------------------
// Slide 5: Xi'an Weather (8x8 Icon + Temperature °C)
// ----------------------------------------------------------------------------
static CRGB iconCharColor(char ch) {
  switch (ch) {
    case 'Y': return CRGB(255, 205, 30);
    case 'O': return CRGB(255, 115, 15);
    case 'W': return CRGB(224, 242, 254);
    case 'G': return CRGB(75, 145, 235);
    case 'B': return CRGB(14, 165, 233);
    case 'I': return CRGB(125, 211, 252);
    case 'F': return CRGB(130, 175, 210);
    case 'Z': return CRGB(250, 204, 21);
    default:  return CRGB::Black;
  }
}

void MatrixDisplay::renderWeather(const WeatherData& weather, const ClockConfig& cfg) {
  fillBackground(cfg);

  static const char* ICON_SUNNY[8] = {
      "..O..O..", ".O.YY.O.", "..YYYY..", "OYYYYYYO",
      "OYYYYYYO", "..YYYY..", ".O.YY.O.", "..O..O..",
  };
  static const char* ICON_PARTLY[8] = {
      ".O.YY...", "O.YYYY..", ".YYYYWW.", "..WWWWWW",
      ".WWWWWWW", ".GGGGGGG", "........", "........",
  };
  static const char* ICON_CLOUDY[8] = {
      "........", "..WWW...", ".WWWWW..", "WWWWWWWW",
      "WWWWWWWW", "GGGGGGGG", "........", "........",
  };
  static const char* ICON_RAIN_A[8] = {
      "..WWW...", ".WWWWW..", "WWWWWWWW", "GGGGGGGG",
      "........", ".B..B..B", "B..B..B.", "........",
  };
  static const char* ICON_RAIN_B[8] = {
      "..WWW...", ".WWWWW..", "WWWWWWWW", "GGGGGGGG",
      "........", "B..B..B.", ".B..B..B", "........",
  };
  static const char* ICON_SNOW_A[8] = {
      "..WWW...", ".WWWWW..", "GGGGGGGG", "........",
      ".I...I..", "...I...I", ".I...I..", "........",
  };
  static const char* ICON_SNOW_B[8] = {
      "..WWW...", ".WWWWW..", "GGGGGGGG", "........",
      "...I...I", ".I...I..", "...I...I", "........",
  };
  static const char* ICON_THUNDER[8] = {
      "..WWW...", ".WWWWW..", "GGGGGGGG", "...ZZ...",
      "..ZZ....", "...ZZ...", "..Z.....", "........",
  };
  static const char* ICON_FOG[8] = {
      "........", ".FFFFFF.", "........", "FFFFFF..",
      "........", "..FFFFFF", "........", ".FFFFF..",
  };

  bool altFrame = ((millis() / 400) % 2 == 1);
  const char** icon = ICON_CLOUDY;
  switch (weather.icon) {
    case WeatherType::SUNNY:         icon = ICON_SUNNY; break;
    case WeatherType::PARTLY_CLOUDY: icon = ICON_PARTLY; break;
    case WeatherType::CLOUDY:        icon = ICON_CLOUDY; break;
    case WeatherType::RAIN:          icon = altFrame ? ICON_RAIN_B : ICON_RAIN_A; break;
    case WeatherType::SNOW:          icon = altFrame ? ICON_SNOW_B : ICON_SNOW_A; break;
    case WeatherType::THUNDER:       icon = (millis() / 250) % 3 == 0 ? ICON_CLOUDY : ICON_THUNDER; break;
    case WeatherType::FOG:           icon = ICON_FOG; break;
  }

  for (uint8_t r = 0; r < 8; r++) {
    for (uint8_t c = 0; c < 8; c++) {
      char ch = icon[r][c];
      if (ch != '.') {
        setPixel(1 + c, r, iconCharColor(ch));
      }
    }
  }

  if (!weather.valid) {
    CRGB cWait(148, 163, 184);
    drawChar4x7(12, '-', cWait);
    drawChar4x7(17, '-', cWait);
    setPixel(23, 0, cWait); setPixel(24, 0, cWait);
    setPixel(23, 1, cWait); setPixel(24, 1, cWait);
    drawChar4x7(26, 'C', cWait);
    show();
    return;
  }

  int tInt = static_cast<int>(lroundf(weather.tempC));
  CRGB cTemp = (tInt <= 4)  ? CRGB(56, 189, 248) :
               (tInt <= 18) ? CRGB(45, 220, 155) :
               (tInt <= 27) ? CRGB(255, 190, 45) : CRGB(255, 95, 95);

  char numBuf[8];
  snprintf(numBuf, sizeof(numBuf), "%d", tInt);
  String tStr(numBuf);

  // Align cleanly on x = 10..31
  int16_t totalW = static_cast<int16_t>(tStr.length()) * 5 + 7; // digits(4+1) + deg(2+1) + C(4)
  int16_t x = (totalW <= 20) ? 12 : 10;
  for (size_t i = 0; i < tStr.length(); i++) {
    drawChar4x7(x, tStr[i], cTemp);
    x += 5;
  }
  // 2x2 degree symbol at y=0..1
  setPixel(x, 0, cTemp); setPixel(x + 1, 0, cTemp);
  setPixel(x, 1, cTemp); setPixel(x + 1, 1, cTemp);
  x += 3;
  drawChar4x7(x, 'C', cTemp);

  show();
}

// ----------------------------------------------------------------------------
// Custom Text Mode (Mixed-Case Proportional Font)
// ----------------------------------------------------------------------------
void MatrixDisplay::renderText(const String& text, const ClockConfig& cfg, bool resetScroll) {
  if (resetScroll || text != lastText_) {
    lastText_ = text;
    scrollOffset_ = 0;
    lastScrollMs_ = millis();
  }

  fillBackground(cfg);
  CRGB col = hexToCrgb(cfg.textColor);
  int16_t totalW = measureMixedWidth(text);

  if (totalW <= MATRIX_WIDTH) {
    int16_t x0 = (MATRIX_WIDTH - totalW) / 2;
    for (size_t i = 0; i < text.length(); i++) {
      x0 += drawMixedGlyph(x0, text[i], col, false, 0) + 1;
    }
  } else {
    if (millis() - lastScrollMs_ >= cfg.scrollSpeedMs) {
      lastScrollMs_ = millis();
      scrollOffset_++;
      if (scrollOffset_ > totalW + 10) {
        scrollOffset_ = -MATRIX_WIDTH;
      }
    }
    int16_t cx = -scrollOffset_;
    for (size_t i = 0; i < text.length(); i++) {
      MixedGlyph g = getMixedGlyph(text[i]);
      if (cx + g.width >= 0 && cx < MATRIX_WIDTH) {
        drawMixedGlyph(cx, text[i], col, false, 0);
      }
      cx += g.width + 1;
    }
  }
  show();
}

void MatrixDisplay::renderConnecting(uint8_t frame) {
  clear();
  const char* msg = "WIFI...";
  for (size_t i = 0; i < 7; i++) {
    drawGlyph3x5(2 + static_cast<int16_t>(i) * 4, 1, msg[i], CRGB(56, 189, 248));
  }
  uint8_t pos = frame % MATRIX_WIDTH;
  setPixel(pos, 7, CRGB(0, 220, 140));
  if (pos > 0) setPixel(pos - 1, 7, CRGB(0, 90, 60));
  show();
}

void MatrixDisplay::setCanvasFrame(const uint32_t pixels[MATRIX_NUM_LEDS]) {
  for (uint16_t i = 0; i < MATRIX_NUM_LEDS; i++) {
    canvas_[i] = hexToCrgb(pixels[i]);
  }
}

void MatrixDisplay::renderCanvas(const ClockConfig& cfg) {
  fillBackground(cfg);
  for (uint8_t y = 0; y < MATRIX_HEIGHT; y++) {
    for (uint8_t x = 0; x < MATRIX_WIDTH; x++) {
      CRGB px = canvas_[y * MATRIX_WIDTH + x];
      if (px.r || px.g || px.b) {
        setPixel(x, y, px);
      }
    }
  }
  show();
}

void MatrixDisplay::showBootIpHint(const String& ipStr) {
  int16_t totalW = static_cast<int16_t>(ipStr.length()) * 4 - 1;
  for (int16_t offset = -MATRIX_WIDTH; offset <= totalW + 4; offset++) {
    clear();
    for (size_t i = 0; i < ipStr.length(); i++) {
      int16_t cx = -offset + static_cast<int16_t>(i) * 4;
      if (cx >= -4 && cx < MATRIX_WIDTH) {
        drawGlyph3x5(cx, 1, ipStr[i], CRGB(34, 197, 94));
      }
    }
    show();
    delay(45);
  }
}
