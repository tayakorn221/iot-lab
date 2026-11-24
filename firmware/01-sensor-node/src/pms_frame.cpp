#include "pms_frame.h"

namespace {
constexpr uint8_t HEAD0 = 0x42;
constexpr uint8_t HEAD1 = 0x4D;
constexpr uint16_t BODY_LEN = 28;  // byte 4-31
}  // namespace

bool PmsParser::feed(uint8_t b) {
  // หาหัว frame: byte ที่ไม่ใช่หัวถูกทิ้งไปจนกว่าจะเจอ "BM" — เสียบสายกลาง frame หรือ buffer ล้นก็กลับเข้าจังหวะเอง
  if (pos_ == 0) {
    if (b == HEAD0) buf_[pos_++] = b;
    return false;
  }
  if (pos_ == 1) {
    if (b == HEAD1) {
      buf_[pos_++] = b;
    } else if (b != HEAD0) {  // "BB M..." — ตัว B ตัวหลังอาจเป็นหัวจริง จึงค้างไว้ที่ pos 1
      pos_ = 0;
    }
    return false;
  }

  buf_[pos_++] = b;

  if (pos_ == 4 && word(2) != BODY_LEN) {
    ++bad_;
    pos_ = 0;
    return false;
  }
  if (pos_ < FRAME_LEN) return false;

  pos_ = 0;
  uint16_t sum = 0;
  for (size_t i = 0; i < FRAME_LEN - 2; ++i) sum += buf_[i];
  if (sum != word(30)) {
    ++bad_;
    return false;
  }

  PmsReading r;
  r.pm1 = word(10);
  r.pm25 = word(12);
  r.pm10 = word(14);
  if (r.pm1 > MAX_UGM3 || r.pm25 > MAX_UGM3 || r.pm10 > MAX_UGM3) {
    ++bad_;
    return false;
  }
  last_ = r;
  return true;
}
