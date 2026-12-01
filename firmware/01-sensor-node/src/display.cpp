#include "display.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>

#include "config.h"

namespace display {
namespace {

Adafruit_SSD1306* oled = nullptr;
TwoWire* bus = nullptr;
uint8_t addr = 0;         // 0 = ตอนนี้ไม่มีจอ
bool warnedMissing = false;
uint32_t draws = 0;       // นับไว้ส่งชุดตั้งค่าซ้ำเป็นระยะ
uint8_t shift = 0;        // เลื่อนภาพทีละ 1 px วนไป กันจุดเดิมสว่างค้างจนเป็นรอย

bool ack(uint8_t a) {
  bus->beginTransmission(a);
  return bus->endTransmission() == 0;
}

uint8_t probe() {
  for (uint8_t a : OLED_ADDRS) {
    if (ack(a)) return a;
  }
  return 0;
}

bool init(uint8_t a) {
  // periphBegin=false: Wire เริ่มไว้แล้วใน setup() ด้วยขา 21/22 — ไม่ให้ไลบรารีเริ่มซ้ำด้วยขาตั้งต้น
  // คืน false ได้กรณีเดียวคือจอง buffer 1 KB ไม่ได้
  if (!oled->begin(SSD1306_SWITCHCAPVCC, a, true, false)) return false;
  oled->ssd1306_command(SSD1306_SETCONTRAST);
  oled->ssd1306_command(OLED_CONTRAST);
  oled->setTextColor(SSD1306_WHITE);
  oled->setTextWrap(false);
  return true;
}

// หาจอ / ตั้งค่าใหม่เมื่อจำเป็น · คืน true ถ้าพร้อมวาด
bool ready() {
  if (oled == nullptr) return false;
  uint8_t a = probe();
  if (a == 0) {
    if (addr != 0) Serial.println("[oled] display gone -- check SDA/SCL/VCC wires (will keep retrying)");
    if (!warnedMissing && addr == 0) {
      Serial.println("[oled] no SSD1306 at 0x3C/0x3D -- running without display (will keep retrying)");
    }
    warnedMissing = true;
    addr = 0;
    return false;
  }
  bool fresh = a != addr;
  if (fresh || draws % OLED_REINIT_EVERY == 0) {
    if (!init(a)) {
      Serial.println("[oled] out of memory for display buffer");
      return false;
    }
    if (fresh) Serial.printf("[oled] SSD1306 found at 0x%02X\n", a);
    addr = a;
    warnedMissing = false;
  }
  return true;
}

}  // namespace

void begin(TwoWire& wire, const char* deviceId, const char* fwVersion) {
  bus = &wire;
  oled = new Adafruit_SSD1306(128, 64, &wire, -1, OLED_I2C_HZ, I2C_HZ);
  if (!ready()) return;
  oled->clearDisplay();
  oled->setTextSize(2);
  oled->setCursor(0, 0);
  oled->print(deviceId);
  oled->setTextSize(1);
  oled->setCursor(0, 24);
  oled->printf("firmware v%s", fwVersion);
  oled->setCursor(0, 40);
  oled->print("starting...");
  oled->display();
  ++draws;
}

void show(const ScreenInput& in) {
  if (!ready()) return;
  ScreenText s;
  buildScreen(in, s);

  int dx = shift % 3;        // 0..2
  int dy = (shift / 3) % 2;  // 0..1
  shift = (shift + 1) % 6;

  oled->clearDisplay();
  oled->setTextSize(1);
  oled->setCursor(dx, dy);
  oled->print(s.header);

  // บล็อกค่าฝุ่น — เริ่มใต้แถบเหลือง 16 px บน
  oled->setCursor(dx, 21 + dy);
  oled->print("PM2.5");
  oled->setTextSize(3);  // ตัวละ 18×24 px
  oled->setCursor(36 + dx, 18 + dy);
  oled->print(s.pm);
  oled->setTextSize(1);
  oled->setCursor(96 + dx, 34 + dy);
  oled->print("ug/m3");

  oled->setCursor(dx, 46 + dy);
  oled->print(s.note);
  if (s.level >= 0) {
    // แถบ 5 ช่อง: ช่องที่ทึบ = ระดับปัจจุบันและต่ำกว่า
    for (int i = 0; i < 5; ++i) {
      int x = 96 + dx + i * 6;
      if (i <= s.level) oled->fillRect(x, 46 + dy, 5, 7, SSD1306_WHITE);
      else oled->drawRect(x, 46 + dy, 5, 7, SSD1306_WHITE);
    }
  }

  oled->setCursor(dx, 56 + dy);
  oled->print(s.env);
  oled->display();
  ++draws;
}

}  // namespace display
