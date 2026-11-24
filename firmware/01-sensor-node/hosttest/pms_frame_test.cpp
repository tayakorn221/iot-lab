// pms_frame_test.cpp — เทสต์ตัวแกะ frame PMS5003 บนโน้ตบุ๊ก (ไม่ต้องมีบอร์ด)
// วิธีรันอยู่ใน hosttest/README.md
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../src/pms_frame.h"

namespace {

int failures = 0;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++failures;                                                \
    }                                                            \
  } while (0)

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

int main() {
  {  // frame ปกติ → ได้ค่า atmospheric ไม่ใช่ CF=1
    PmsParser p;
    CHECK(feedAll(p, frame(12, 18, 23)) == 1);
    CHECK(p.reading().pm1 == 12 && p.reading().pm25 == 18 && p.reading().pm10 == 23);
    CHECK(p.badFrames() == 0);
  }
  {  // ค่ามากกว่า 255 → ต้องประกอบ 16 บิต big-endian ถูก
    PmsParser p;
    CHECK(feedAll(p, frame(300, 512, 700)) == 1);
    CHECK(p.reading().pm25 == 512 && p.reading().pm10 == 700);
  }
  {  // เสียบสายกลาง frame: ขยะนำหน้า (รวม 0x42 หลอก) แล้วตามด้วย frame จริงสองอัน
    PmsParser p;
    std::vector<uint8_t> s = {0x00, 0x4D, 0x42, 0x42, 0x13, 0x42, 0xFF};
    append(s, frame(5, 6, 7));
    append(s, frame(8, 9, 10));
    CHECK(feedAll(p, s) == 2);
    CHECK(p.reading().pm25 == 9);
  }
  {  // "BB M" — 0x42 ซ้ำก่อน 0x4D ต้องยังจับหัวได้
    PmsParser p;
    std::vector<uint8_t> s = {0x42};
    append(s, frame(1, 2, 3));
    CHECK(feedAll(p, s) == 1);
    CHECK(p.reading().pm25 == 2);
  }
  {  // checksum ผิด → ทิ้ง นับ bad · ค่าเดิมไม่ถูกทับ · frame ถัดไปยังอ่านได้
    PmsParser p;
    feedAll(p, frame(10, 20, 30));
    auto bad = frame(40, 50, 60);
    bad[13] ^= 0x01;  // พลิกบิตใน pm25
    CHECK(feedAll(p, bad) == 0);
    CHECK(p.badFrames() == 1);
    CHECK(p.reading().pm25 == 20);
    CHECK(feedAll(p, frame(11, 21, 31)) == 1);
    CHECK(p.reading().pm25 == 21);
  }
  {  // buffer ล้น: byte กลาง frame หายไป 5 ตัว → frame นั้นตก แต่ frame ถัดไปต้องกลับมา
    PmsParser p;
    auto torn = frame(10, 20, 30);
    torn.erase(torn.begin() + 8, torn.begin() + 13);
    std::vector<uint8_t> s = torn;
    append(s, frame(12, 22, 32));
    append(s, frame(13, 23, 33));
    int ok = feedAll(p, s);
    CHECK(ok >= 1);  // frame ที่ขาดกิน byte ของ frame ถัดไป → อาจเสียเพิ่มอีกหนึ่ง แต่ต้องไม่ค้างตลอด
    CHECK(p.reading().pm25 == 23);
    CHECK(p.badFrames() >= 1);
  }
  {  // ช่องความยาวไม่ใช่ 28 → ทิ้งตั้งแต่ byte ที่ 4
    PmsParser p;
    auto f = frame(1, 2, 3);
    f[3] = 20;
    CHECK(feedAll(p, f) == 0);
    CHECK(p.badFrames() == 1);
  }
  {  // checksum ผ่านแต่ค่าเกินเพดาน 1000 → ทิ้ง
    PmsParser p;
    CHECK(feedAll(p, frame(10, 1500, 30)) == 0);
    CHECK(p.badFrames() == 1);
  }

  if (failures == 0) std::printf("OK  all pms_frame tests passed\n");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
