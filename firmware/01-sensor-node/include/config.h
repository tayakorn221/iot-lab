// config.h — ค่าตั้งที่ไม่ใช่ความลับ (commit ได้) · ความลับอยู่ใน secrets.h
#pragma once

#include <stddef.h>
#include <stdint.h>

// ---------- ตัวตนของโหนด ----------
// ตั้งต่อบอร์ดใน platformio.ini ([env:node-01], [env:node-02]) ไม่ต้องแก้ที่นี่
#ifndef DEVICE_ID
#define DEVICE_ID "node-01"
#endif

#define FW_VERSION "0.6.0"

// ---------- จังหวะ ----------
constexpr uint32_t PUBLISH_INTERVAL_MS = 10000;  // ROADMAP ด่าน 1: ทุก 10 วินาที

// ---------- ขา (ESP32 DevKit 30/38 ขาใช้ขาเดียวกัน) ----------
constexpr int I2C_SDA = 21;
constexpr int I2C_SCL = 22;
constexpr uint32_t I2C_HZ = 100000;  // 100 kHz พอสำหรับอ่านทุก 10 วินาที และทนสายจัมเปอร์ยาวกว่า 400 kHz
constexpr int LED_PIN = 2;           // ไฟสีฟ้าบน NodeMCU ESP32 / DevKit ส่วนใหญ่

// ---------- PMS5003 (UART2 · ขาที่บอร์ดพิมพ์ว่า RX2 / TX2) ----------
constexpr int PMS_RX = 16;                   // ESP32 รับ  ← ขา TX ของ PMS5003
constexpr int PMS_TX = 17;                   // ESP32 ส่ง → ขา RX ของ PMS5003 (ยังไม่ได้สั่งอะไร · ด่าน 3 ใช้สั่งพัก)
constexpr uint32_t PMS_WARMUP_MS = 30000;    // datasheet: หลังพัดลมเริ่มหมุน ≥ 30 วิค่าถึงนิ่ง
constexpr uint32_t PMS_LOST_MS = 10000;      // ปกติได้ frame ทุก ~1 วิ (ช้าสุด ~2.3 วิ) · เงียบเกินนี้ = สายหลุด/ไฟดับ
constexpr int PMS_RX_BUFFER = 1024;          // ≈ 1 วิที่ 9600 bps

// ---------- จอ OLED SSD1306 128×64 (I2C สายเดียวกับ BME280) ----------
constexpr uint8_t OLED_ADDRS[] = {0x3C, 0x3D};  // ส่วนใหญ่ 0x3C · บางรุ่นย้ายตัวต้านทานหลังจอเป็น 0x3D — ลองทั้งคู่
constexpr uint32_t OLED_I2C_HZ = 400000;        // ตอนส่งภาพ 1 KB เร่งเป็น 400 kHz (~25 ms) แล้วคืนเป็น I2C_HZ · จอมีขยะ/กะพริบ = ลดเหลือ 100000
constexpr uint8_t OLED_CONTRAST = 0x40;         // 0–255 · ต่ำไว้ถนอมจอ (จุดเดิมสว่างนาน ๆ ทิ้งรอยค้าง)
constexpr uint32_t OLED_REINIT_EVERY = 30;      // ส่งชุดตั้งค่าจอซ้ำทุก 30 ครั้งที่วาด (~5 นาที) — สายหลวมจนจอรีเซ็ตตัวเอง จะกลับมาติดเอง

// ---------- เครือข่าย ----------
constexpr uint32_t WIFI_RETRY_MS = 5000;        // ห่างกันอย่างน้อยเท่านี้ระหว่างรอบหา Wi-Fi
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 6000;
constexpr uint32_t WIFI_EAP_CONNECT_TIMEOUT_MS = 15000;  // WPA2-Enterprise คุยกับ RADIUS หลายรอบ ช้ากว่าแบบรหัสเดียวมาก
constexpr uint32_t MDNS_QUERY_TIMEOUT_MS = 1500;
constexpr uint32_t MQTT_RETRY_MIN_MS = 2000;     // ต่อ broker ไม่ติด รอ 2 → 4 → 8 → 15 วินาที
constexpr uint32_t MQTT_RETRY_MAX_MS = 15000;    // เพดานต่ำพอให้ผ่านเกณฑ์ "กลับมาส่งใน 60 วินาที"
constexpr int MQTT_KEEPALIVE_S = 30;             // เท่ากับ fake-node · broker ประกาศ offline หลังเงียบ ~45 วินาที
constexpr int MQTT_COMMAND_TIMEOUT_MS = 2000;    // รอ CONNACK / PUBACK นานสุดเท่านี้

// ทางหนีสุดท้าย: ไม่ได้ต่อ broker นานเท่านี้ → รีบูตตัวเอง (seq เริ่มนับใหม่ — เห็นได้ใน DB)
// ตั้งยาวกว่าการทดสอบด่าน 1 (ปิดเราเตอร์ 5 นาที) มาก เพื่อไม่ให้ไปบังบั๊กการต่อกลับเอง
constexpr uint32_t RESTART_AFTER_OFFLINE_MS = 30UL * 60UL * 1000UL;

// ---------- เก็บค่าตอนส่งไม่ได้ แล้วส่งตามทีหลัง (src/backlog.h) ----------
// 360 ค่า = 1 ชม. ต่อไฟล์ · 48 ไฟล์ = 48 ชม. ≈ 710 KB จากพาร์ทิชัน LittleFS ~1.4 MB · เต็มแล้วทิ้งชั่วโมงเก่าสุด
// เขียนแฟลชเฉพาะตอนส่งไม่ได้ (หรือยังไล่ส่งของค้างไม่หมด) — ตอนออนไลน์ปกติไม่แตะแฟลชเลย
constexpr size_t BACKLOG_RECORDS_PER_SEGMENT = 360;
constexpr size_t BACKLOG_MAX_SEGMENTS = 48;
// ไล่ส่งของค้างรอบละไม่เกินเท่านี้ — กัน loop() ค้างนานจน buffer UART ของ PMS5003 (~1 วิ) ล้น
constexpr int BACKLOG_DRAIN_MAX_PER_LOOP = 10;
constexpr uint32_t BACKLOG_DRAIN_BUDGET_MS = 250;

// ---------- ชนิดข้อมูลที่ secrets.h ใช้ ----------
struct WifiNetwork {
  const char* ssid;
  const char* pass;
  const char* broker_ip;  // IP สำรองของ broker ในเครือข่ายนี้ ("" = ไม่มี ใช้ mDNS อย่างเดียว)
};

// Wi-Fi แบบ WPA2-Enterprise (ล็อกอินด้วยบัญชี) วิธี PEAP/MSCHAPv2 — เช่น Wi-Fi มหาวิทยาลัย
// identity  = ชื่อด้านนอกที่ส่งก่อนเข้าอุโมงค์เข้ารหัส ("" = ใช้ username)
// ca_pem    = ใบรับรอง CA ของ RADIUS server · nullptr = ไม่ตรวจว่าคุยกับ server ตัวจริง (ดูคำเตือนใน secrets.example.h)
struct WifiEap {
  const char* ssid;
  const char* identity;
  const char* username;
  const char* password;
  const char* ca_pem;
  const char* broker_ip;
};

// ---------- ตรวจ device_id ตาม contract ตอน compile ----------
constexpr bool deviceIdCharsOk(const char* s) {
  return *s == '\0' ? true
                    : (((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-') &&
                       deviceIdCharsOk(s + 1));
}
static_assert(DEVICE_ID[0] != '\0' && deviceIdCharsOk(DEVICE_ID),
              "DEVICE_ID ใช้ได้แค่ a-z 0-9 และ - (shared/mqtt-contract.md)");
