// pms_frame.h — แกะ frame จาก Plantower PMS5003 ทีละ byte (ไม่พึ่ง Arduino — เทสต์บนโน้ตบุ๊กได้)
//
// PMS5003 โหมด active (ค่าตั้งต้น) ส่ง frame 32 byte ทาง UART 9600 8N1 เองทุก ~1 วินาที:
//   byte 0-1   หัว 0x42 0x4D ("BM")
//   byte 2-3   ความยาวที่เหลือ = 28 เสมอ
//   byte 4-9   PM1.0 / PM2.5 / PM10 แบบ CF=1 (ค่าสำหรับห้องแล็บ — ไม่ใช้)
//   byte 10-15 PM1.0 / PM2.5 / PM10 แบบ atmospheric (ค่าสำหรับอากาศทั่วไป — ตัวที่ส่ง)
//   byte 16-27 จำนวนอนุภาคต่อ 0.1 ลิตร แยกตามขนาด (ยังไม่ใช้)
//   byte 28-29 รุ่น + รหัส error
//   byte 30-31 checksum = ผลรวม byte 0-29
// ทุกค่าเป็น 16 บิต big-endian (byte สูงมาก่อน)
#pragma once

#include <stddef.h>
#include <stdint.h>

// สถานะเซนเซอร์ฝุ่นตอนนี้ — DustSensor บอก · จอใช้แสดง
enum class PmsState : uint8_t {
  Absent,   // ยังไม่เคยได้ frame ตั้งแต่บูต (ไม่ได้ต่อ / สาย TX ไม่ถึง)
  Warming,  // ได้ frame แล้ว แต่ยังไม่ครบ PMS_WARMUP_MS
  Ok,       // ส่งค่าได้
  Lost,     // เคยได้ แล้วเงียบเกิน PMS_LOST_MS
};

struct PmsReading {
  uint16_t pm1 = 0;   // µg/m³ atmospheric
  uint16_t pm25 = 0;
  uint16_t pm10 = 0;
};

class PmsParser {
 public:
  static constexpr size_t FRAME_LEN = 32;
  static constexpr uint16_t MAX_UGM3 = 1000;  // เพดานที่ datasheet ระบุ · เกินนี้ = frame เพี้ยนที่บังเอิญ checksum ผ่าน

  // ป้อน byte ที่อ่านได้ · คืน true เมื่อจบ frame ที่ถูกต้อง แล้วค่าอยู่ใน reading()
  bool feed(uint8_t b);

  const PmsReading& reading() const { return last_; }
  uint32_t badFrames() const { return bad_; }  // หัวถูกแต่ความยาว/checksum/ค่าผิด — นับสะสมตั้งแต่บูต

 private:
  uint8_t buf_[FRAME_LEN] = {};
  size_t pos_ = 0;
  PmsReading last_;
  uint32_t bad_ = 0;

  uint16_t word(size_t i) const { return (uint16_t)((buf_[i] << 8) | buf_[i + 1]); }
};
