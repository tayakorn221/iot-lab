#include "backlog.h"

#include <math.h>
#include <string.h>

namespace backlog {

namespace {

constexpr uint8_t RECORD_VERSION = 0xA1;  // เปลี่ยนรูปแบบ record เมื่อไหร่ ขึ้นเลขใหม่ · ของเก่าจะถูกข้าม

// CRC-16/CCITT-FALSE — สั้น พอจับไฟดับกลางการเขียนหรือบิตเพี้ยนได้
uint16_t crc16(const uint8_t* p, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= (uint16_t)p[i] << 8;
    for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

struct Out {
  uint8_t* p;
  void u8(uint8_t v) { *p++ = v; }
  void u16(uint16_t v) { u8(v & 0xFF); u8(v >> 8); }
  void u32(uint32_t v) { u16(v & 0xFFFF); u16(v >> 16); }
  void f32(float v) { uint32_t u; memcpy(&u, &v, 4); u32(u); }  // NaN = "ไม่มีค่า" เก็บได้ตรงตัว
};

struct In {
  const uint8_t* p;
  uint8_t u8() { return *p++; }
  uint16_t u16() { uint16_t lo = u8(); return (uint16_t)(lo | (u8() << 8)); }
  uint32_t u32() { uint32_t lo = u16(); return lo | ((uint32_t)u16() << 16); }
  float f32() { uint32_t u = u32(); float v; memcpy(&v, &u, 4); return v; }
};

int16_t clamp16(int v) { return v < -1 ? -1 : (v > 32767 ? 32767 : (int16_t)v); }
int8_t clampRssi(int v) { return v < -128 ? -128 : (v > 0 ? 0 : (int8_t)v); }

}  // namespace

// รูปแบบ record (42 ไบต์):
//   version u8 · ts u32 · seq u32 · temp_c f32 · rh_pct f32 · pres_hpa f32
//   pm1/pm25/pm10 i16 (-1 = ไม่มี) · uptime_s heap_free heap_min_free i32 (-1 = ไม่มี) · rssi i8 (0 = ไม่มี)
//   crc16 ของ 40 ไบต์ข้างหน้า
void encode(const Telemetry& t, uint8_t out[RECORD_LEN]) {
  Out w{out};
  w.u8(RECORD_VERSION);
  w.u32(t.ts);
  w.u32(t.seq);
  w.f32(t.temp_c);
  w.f32(t.rh_pct);
  w.f32(t.pres_hpa);
  w.u16((uint16_t)clamp16(t.pm1_ugm3));
  w.u16((uint16_t)clamp16(t.pm25_ugm3));
  w.u16((uint16_t)clamp16(t.pm10_ugm3));
  w.u32((uint32_t)t.uptime_s);
  w.u32((uint32_t)t.heap_free);
  w.u32((uint32_t)t.heap_min_free);
  w.u8((uint8_t)clampRssi(t.rssi_dbm));
  w.u16(crc16(out, RECORD_LEN - 2));
}

bool decode(const uint8_t in[RECORD_LEN], Telemetry& out) {
  In r{in + RECORD_LEN - 2};
  if (in[0] != RECORD_VERSION || r.u16() != crc16(in, RECORD_LEN - 2)) return false;
  r.p = in + 1;
  Telemetry t;
  t.ts = r.u32();
  t.seq = r.u32();
  t.temp_c = r.f32();
  t.rh_pct = r.f32();
  t.pres_hpa = r.f32();
  t.pm1_ugm3 = (int16_t)r.u16();
  t.pm25_ugm3 = (int16_t)r.u16();
  t.pm10_ugm3 = (int16_t)r.u16();
  t.uptime_s = (int32_t)r.u32();
  t.heap_free = (int32_t)r.u32();
  t.heap_min_free = (int32_t)r.u32();
  t.rssi_dbm = (int8_t)r.u8();
  out = t;
  return true;
}

Backlog::Backlog(Store& store, size_t recordsPerSegment, size_t maxSegments)
    : store_(store),
      perSeg_(recordsPerSegment < 1 ? 1 : recordsPerSegment),
      maxSeg_(maxSegments < 1 ? 1 : (maxSegments > MAX_SEGMENTS_LIMIT ? MAX_SEGMENTS_LIMIT : maxSegments)) {}

bool Backlog::begin() {
  nSeg_ = store_.list(ids_, MAX_SEGMENTS_LIMIT);
  pending_ = 0;
  cursor_ = 0;
  for (size_t i = 0; i < nSeg_; i++) {
    counts_[i] = store_.count(ids_[i], RECORD_LEN);
    pending_ += counts_[i];
  }
  while (nSeg_ > maxSeg_) dropOldestSegment();  // เพิ่งลดเพดานใน config
  nextId_ = nSeg_ ? ids_[nSeg_ - 1] + 1 : 1;
  sealed_ = true;  // ไม่ต่อท้ายไฟล์ของรอบบูตก่อน
  return true;
}

bool Backlog::push(const Telemetry& t) {
  uint8_t rec[RECORD_LEN];
  encode(t, rec);

  bool needNew = nSeg_ == 0 || sealed_ || counts_[nSeg_ - 1] >= perSeg_;
  if (!needNew) {
    if (!store_.append(ids_[nSeg_ - 1], rec, RECORD_LEN)) {
      sealed_ = true;  // อาจเขียนไปครึ่ง record · ไฟล์นี้ห้ามต่อท้ายอีก
      return false;
    }
    counts_[nSeg_ - 1]++;
    pending_++;
    return true;
  }

  if (nSeg_ >= maxSeg_) dropOldestSegment();
  uint32_t id = nextId_++;
  if (!store_.append(id, rec, RECORD_LEN)) {
    store_.remove(id);  // เศษที่อาจเขียนไปแล้ว
    return false;
  }
  ids_[nSeg_] = id;
  counts_[nSeg_] = 1;
  nSeg_++;
  sealed_ = false;
  pending_++;
  return true;
}

bool Backlog::peek(Telemetry& out) {
  uint8_t rec[RECORD_LEN];
  while (nSeg_ > 0) {
    if (cursor_ >= counts_[0]) {
      advance();
      continue;
    }
    if (store_.read(ids_[0], cursor_, rec, RECORD_LEN) && decode(rec, out)) return true;
    // record เสีย (ไฟดับกลางการเขียน / บิตเพี้ยน) — ข้ามไป ไม่ให้ค้างอยู่ที่ตัวนี้ตลอด
    dropped_++;
    pending_--;
    cursor_++;
  }
  return false;
}

void Backlog::pop() {
  if (nSeg_ == 0 || cursor_ >= counts_[0]) return;
  cursor_++;
  pending_--;
  if (cursor_ >= counts_[0]) advance();
}

// segment เก่าสุดส่งครบแล้ว → ลบทิ้ง
void Backlog::advance() {
  store_.remove(ids_[0]);
  for (size_t i = 1; i < nSeg_; i++) {
    ids_[i - 1] = ids_[i];
    counts_[i - 1] = counts_[i];
  }
  nSeg_--;
  cursor_ = 0;
}

// เต็มเพดาน → ทิ้ง segment เก่าสุดพร้อมค่าที่ยังไม่ได้ส่งในนั้น
void Backlog::dropOldestSegment() {
  size_t left = counts_[0] > cursor_ ? counts_[0] - cursor_ : 0;
  dropped_ += (uint32_t)left;
  pending_ -= left;
  advance();
}

}  // namespace backlog
