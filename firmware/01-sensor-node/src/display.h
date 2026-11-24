// display.h — จอ OLED SSD1306 128×64 บน I2C ตัวเดียวกับ BME280
//
// ไม่มีจอก็ทำงานต่อปกติ: ทุกครั้งที่วาดจะถามหาจอก่อน (ใช้เวลา < 1 ms)
// เสียบจอทีหลัง / สายหลุดแล้วเสียบคืน → จอติดเองในรอบวาดถัดไป ไม่ต้องรีบูต
//
// หน้าจอ (บน 16 px ของจอสองสีเป็นสีเหลือง):
//   node-01        ONLINE     ← ชื่อโหนด + สถานะเน็ต
//   PM2.5  19  ug/m3          ← ค่าเฉลี่ย 10 วิล่าสุด ตัวเดียวกับที่ส่งขึ้น MQTT
//   GOOD             ▮▮□□□    ← ระดับ (เกณฑ์เดียวกับ dashboard) หรือสถานะเซนเซอร์ฝุ่น
//   27.3°C 61% 1008hPa
#pragma once

#include <Wire.h>

#include "display_format.h"

namespace display {

// เรียกหลัง Wire.begin() · โชว์หน้าบูตถ้าเจอจอ
void begin(TwoWire& wire, const char* deviceId, const char* fwVersion);

// วาดใหม่ทั้งจอ (~25 ms) · เรียกหลังวัดทุกรอบ และเมื่อสถานะเน็ตเปลี่ยน
void show(const ScreenInput& in);

}  // namespace display
