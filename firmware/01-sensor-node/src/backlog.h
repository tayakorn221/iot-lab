// backlog.h — เก็บค่าที่ส่งไม่ได้ไว้ในแฟลช แล้วส่งตามทีหลัง (store-and-forward)
//
// ทำไมต้องมี: broker/เน็ต/โน้ตบุ๊กดับ บอร์ดยังวัดได้ แต่ก่อนหน้านี้ทิ้งค่าไปเลย (คืน 1→2 ธ.ค. 69 หายไป ~14 ชม.)
//
// กติกา
// - เก็บเป็นไฟล์ย่อย (segment) ไฟล์ละ recordsPerSegment ค่า · append อย่างเดียว ไม่เขียนทับกลางไฟล์
//   (LittleFS เขียนกลางไฟล์ = ต้องเขียนใหม่ตั้งแต่จุดนั้นถึงท้ายไฟล์ · append แตะแค่บล็อกท้าย)
// - เต็ม maxSegments แล้ว ทิ้งไฟล์เก่าสุดทั้งไฟล์ — ข้อมูลใหม่สำคัญกว่า
// - ส่งออกเรียงจากเก่าไปใหม่เสมอ · ingest เห็น seq เดินหน้าเหมือนส่งสด
// - ตำแหน่งที่ส่งถึงจำใน RAM เท่านั้น · รีบูตกลางไฟล์ = ส่งไฟล์นั้นซ้ำตั้งแต่ต้น
//   ingest กันซ้ำด้วย unique (device_id, ts, seq) อยู่แล้ว จึงยอมส่งซ้ำแทนการเขียนแฟลชทุกครั้งที่ส่งได้
// - บูตใหม่เริ่มไฟล์ใหม่เสมอ ไม่ต่อท้ายไฟล์เดิม — ไฟดับกลางการเขียน ท้ายไฟล์อาจมีเศษ record
// - record มี checksum · อ่านแล้วไม่ผ่าน = ข้ามและนับเป็น dropped
//
// ไฟล์นี้ไม่พึ่ง Arduino — เทสต์บนโน้ตบุ๊กด้วย pio test -e native · ตัวเขียนแฟลชจริงอยู่ backlog_fs.cpp
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "telemetry.h"

namespace backlog {

constexpr size_t RECORD_LEN = 42;  // 1 version + 39 ข้อมูล + 2 checksum (ดู backlog.cpp)

// Telemetry ↔ ไบต์ขนาดตายตัว · little-endian ทั้งบน ESP32 และโน้ตบุ๊ก
void encode(const Telemetry& t, uint8_t out[RECORD_LEN]);
bool decode(const uint8_t in[RECORD_LEN], Telemetry& out);  // false = version ผิดหรือ checksum ไม่ผ่าน

// ที่เก็บ segment · บนบอร์ด = ไฟล์ใน LittleFS · ในเทสต์ = หน่วยความจำ
class Store {
 public:
  virtual ~Store() = default;
  // id ของ segment ที่มีอยู่ เรียงน้อยไปมาก · คืนจำนวนที่ใส่ใน ids (ไม่เกิน max)
  virtual size_t list(uint32_t* ids, size_t max) = 0;
  virtual bool append(uint32_t id, const uint8_t* rec, size_t len) = 0;  // ไม่มีไฟล์ = สร้างใหม่
  virtual size_t count(uint32_t id, size_t recLen) = 0;                  // record เต็มตัวในไฟล์
  virtual bool read(uint32_t id, size_t index, uint8_t* rec, size_t len) = 0;
  virtual bool remove(uint32_t id) = 0;
};

class Backlog {
 public:
  static constexpr size_t MAX_SEGMENTS_LIMIT = 128;

  Backlog(Store& store, size_t recordsPerSegment, size_t maxSegments);

  // อ่านว่ามีของค้างจากรอบก่อนเท่าไร · false = ที่เก็บใช้ไม่ได้ (ให้ทำงานแบบไม่มี backlog)
  bool begin();

  // เก็บหนึ่งค่า · false = เขียนแฟลชไม่สำเร็จ
  bool push(const Telemetry& t);

  bool empty() const { return pending_ == 0; }
  size_t pending() const { return pending_; }  // ค่าที่ยังไม่ได้ส่ง (รวมที่อาจเสียจาก checksum)
  uint32_t dropped() const { return dropped_; }  // ทิ้งไปเพราะเต็ม หรือ record เสีย

  // ค่าเก่าสุดที่ยังไม่ส่ง · record เสียจะถูกข้ามให้เอง · false = ไม่มีของค้าง
  bool peek(Telemetry& out);
  // ส่งค่าที่ peek ได้สำเร็จแล้ว
  void pop();

 private:
  void dropOldestSegment();
  void advance();

  Store& store_;
  size_t perSeg_;
  size_t maxSeg_;
  uint32_t ids_[MAX_SEGMENTS_LIMIT];
  size_t counts_[MAX_SEGMENTS_LIMIT];  // จำนวน record ต่อ segment (จำไว้ ไม่ต้องถามแฟลชทุกครั้ง)
  size_t nSeg_ = 0;
  size_t cursor_ = 0;      // ตำแหน่งที่ส่งถึงใน segment เก่าสุด
  uint32_t nextId_ = 1;    // id ของ segment ถัดไป · เดินหน้าอย่างเดียว ไม่ใช้ id ซ้ำ
  bool sealed_ = true;     // segment ใหม่สุดห้ามต่อท้าย (มาจากรอบบูตก่อน)
  size_t pending_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace backlog
