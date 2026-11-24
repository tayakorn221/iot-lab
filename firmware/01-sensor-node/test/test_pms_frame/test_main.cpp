// unit test ของตัวแกะ frame PMS5003 (src/pms_frame.cpp) — pio test -e native -f test_pms_frame
// ย้ายมาจาก hosttest/pms_frame_test.cpp (รัน g++ เปล่า) ให้รวมกับเทสต์อื่นใน env:native · กรณีทดสอบเหมือนเดิมทุกข้อ
#include <unity.h>

#include <vector>

#include "pms_frame.h"

namespace {

// สร้าง frame ที่ถูกต้องตาม datasheet · CF=1 ใส่ค่าต่างจาก atmospheric เพื่อจับว่าอ่านผิดช่อง
std::vector<uint8_t> frame(uint16_t pm1, uint16_t pm25, uint16_t pm10) {
  std::vector<uint8_t> f(32, 0);
  f[0] = 0x42;
  f[1] = 0x4D;
  f[3] = 28;
  auto put = [&](size_t i, uint16_t v) {
    f[i] = v >> 8;
    f[i + 1] = v & 0xFF;
  };
  put(4, 999);  // CF=1 — ต้องไม่ถูกอ่าน
  put(6, 999);
  put(8, 999);
  put(10, pm1);
  put(12, pm25);
  put(14, pm10);
  put(16, 1234);  // จำนวนอนุภาค — ค่าอะไรก็ได้
  f[28] = 0x91;   // รุ่น
  uint16_t sum = 0;
  for (size_t i = 0; i < 30; ++i) sum += f[i];
  put(30, sum);
  return f;
}

// ป้อนทั้งก้อน · คืนจำนวน frame ที่ผ่าน
int feedAll(PmsParser& p, const std::vector<uint8_t>& bytes) {
  int ok = 0;
  for (uint8_t b : bytes) ok += p.feed(b) ? 1 : 0;
  return ok;
}

void append(std::vector<uint8_t>& a, const std::vector<uint8_t>& b) { a.insert(a.end(), b.begin(), b.end()); }

}  // namespace

void setUp() {}
void tearDown() {}

// frame ปกติ → ได้ค่า atmospheric ไม่ใช่ CF=1
void test_normal_frame_reads_atmospheric_values() {
  PmsParser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, frame(12, 18, 23)));
  TEST_ASSERT_EQUAL_INT(12, p.reading().pm1);
  TEST_ASSERT_EQUAL_INT(18, p.reading().pm25);
  TEST_ASSERT_EQUAL_INT(23, p.reading().pm10);
  TEST_ASSERT_EQUAL_INT(0, p.badFrames());
}

// ค่ามากกว่า 255 → ต้องประกอบ 16 บิต big-endian ถูก
void test_values_above_255_are_big_endian() {
  PmsParser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, frame(300, 512, 700)));
  TEST_ASSERT_EQUAL_INT(512, p.reading().pm25);
  TEST_ASSERT_EQUAL_INT(700, p.reading().pm10);
}

// เสียบสายกลาง frame: ขยะนำหน้า (รวม 0x42 หลอก) แล้วตามด้วย frame จริงสองอัน
void test_garbage_before_frames_is_skipped() {
  PmsParser p;
  std::vector<uint8_t> s = {0x00, 0x4D, 0x42, 0x42, 0x13, 0x42, 0xFF};
  append(s, frame(5, 6, 7));
  append(s, frame(8, 9, 10));
  TEST_ASSERT_EQUAL_INT(2, feedAll(p, s));
  TEST_ASSERT_EQUAL_INT(9, p.reading().pm25);
}

// "BB M" — 0x42 ซ้ำก่อน 0x4D ต้องยังจับหัวได้
void test_repeated_start_byte_still_syncs() {
  PmsParser p;
  std::vector<uint8_t> s = {0x42};
  append(s, frame(1, 2, 3));
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, s));
  TEST_ASSERT_EQUAL_INT(2, p.reading().pm25);
}

// checksum ผิด → ทิ้ง นับ bad · ค่าเดิมไม่ถูกทับ · frame ถัดไปยังอ่านได้
void test_bad_checksum_is_dropped_and_counted() {
  PmsParser p;
  feedAll(p, frame(10, 20, 30));
  auto bad = frame(40, 50, 60);
  bad[13] ^= 0x01;  // พลิกบิตใน pm25
  TEST_ASSERT_EQUAL_INT(0, feedAll(p, bad));
  TEST_ASSERT_EQUAL_INT(1, p.badFrames());
  TEST_ASSERT_EQUAL_INT(20, p.reading().pm25);
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, frame(11, 21, 31)));
  TEST_ASSERT_EQUAL_INT(21, p.reading().pm25);
}

// buffer ล้น: byte กลาง frame หายไป 5 ตัว → frame นั้นตก แต่ frame ถัดไปต้องกลับมา
void test_torn_frame_recovers() {
  PmsParser p;
  auto torn = frame(10, 20, 30);
  torn.erase(torn.begin() + 8, torn.begin() + 13);
  std::vector<uint8_t> s = torn;
  append(s, frame(12, 22, 32));
  append(s, frame(13, 23, 33));
  // frame ที่ขาดกิน byte ของ frame ถัดไป → อาจเสียเพิ่มอีกหนึ่ง แต่ต้องไม่ค้างตลอด
  TEST_ASSERT_GREATER_OR_EQUAL_INT(1, feedAll(p, s));
  TEST_ASSERT_EQUAL_INT(23, p.reading().pm25);
  TEST_ASSERT_GREATER_OR_EQUAL_INT(1, p.badFrames());
}

// ช่องความยาวไม่ใช่ 28 → ทิ้งตั้งแต่ byte ที่ 4
void test_wrong_length_field_is_dropped() {
  PmsParser p;
  auto f = frame(1, 2, 3);
  f[3] = 20;
  TEST_ASSERT_EQUAL_INT(0, feedAll(p, f));
  TEST_ASSERT_EQUAL_INT(1, p.badFrames());
}

// checksum ผ่านแต่ค่าเกินเพดาน 1000 → ทิ้ง
void test_value_above_ceiling_is_dropped() {
  PmsParser p;
  TEST_ASSERT_EQUAL_INT(0, feedAll(p, frame(10, 1500, 30)));
  TEST_ASSERT_EQUAL_INT(1, p.badFrames());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_normal_frame_reads_atmospheric_values);
  RUN_TEST(test_values_above_255_are_big_endian);
  RUN_TEST(test_garbage_before_frames_is_skipped);
  RUN_TEST(test_repeated_start_byte_still_syncs);
  RUN_TEST(test_bad_checksum_is_dropped_and_counted);
  RUN_TEST(test_torn_frame_recovers);
  RUN_TEST(test_wrong_length_field_is_dropped);
  RUN_TEST(test_value_above_ceiling_is_dropped);
  return UNITY_END();
}
