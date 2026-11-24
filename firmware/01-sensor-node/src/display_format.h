// display_format.h — ตัดสินว่าจอ OLED แสดงข้อความอะไร (ไม่พึ่ง Arduino — เทสต์บนโน้ตบุ๊กได้)
//
// display.cpp แค่วาด ScreenText ลงตำแหน่งตายตัว · ตรรกะทั้งหมดอยู่ที่นี่
// ฟอนต์ในตัวของ Adafruit GFX ไม่มีภาษาไทย ข้อความบนจอจึงเป็นอังกฤษ
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pms_frame.h"
#include "telemetry.h"

enum class LinkState : uint8_t { NoWifi, NoBroker, Online };

// ระดับ PM2.5 ชุดเดียวกับ dashboard (platform/dashboard/static/index.html → PM_LEVELS)
//   0 ดีมาก ≤15 · 1 ดี ≤25 · 2 ปานกลาง ≤37.5 · 3 เริ่มมีผลต่อสุขภาพ ≤75 · 4 มีผลต่อสุขภาพ · -1 ไม่มีค่า
int pmLevel(int pm25);
const char* pmLevelLabel(int level);  // ป้ายอังกฤษของแต่ละระดับ · "" ถ้าไม่มีค่า

constexpr size_t SCREEN_COLS = 21;  // 128 px ÷ ตัวอักษรกว้าง 6 px

struct ScreenInput {
  const char* deviceId = "";
  LinkState link = LinkState::NoWifi;
  PmsState pms = PmsState::Absent;
  uint32_t warmupLeftS = 0;
  const Telemetry* t = nullptr;  // ผลวัดรอบล่าสุด · nullptr = ยังไม่ได้วัดสักรอบ
};

struct ScreenText {
  char header[SCREEN_COLS + 1];  // "node-01         ONLINE" — ชื่อชิดซ้าย สถานะชิดขวา
  char pm[4];                    // ตัวเลขใหญ่ "19" · "--" ไม่มีค่า · เพดาน "999"
  char note[SCREEN_COLS + 1];    // ระดับฝุ่น หรือสถานะเซนเซอร์ฝุ่น
  char env[SCREEN_COLS + 1];     // "27.3°C 61% 1008hPa" (° = ตัวอักษร 0xF7 ของฟอนต์ GFX)
  int level;                     // -1..4 ใช้วาดแถบระดับ 5 ช่อง
};

void buildScreen(const ScreenInput& in, ScreenText& out);
