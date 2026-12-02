// backlog_fs.h — ที่เก็บ backlog บนแฟลชจริง: LittleFS พาร์ทิชัน "spiffs" ของ partition table ตั้งต้น
// หนึ่ง segment = หนึ่งไฟล์ /q/<id 8 หลัก>.bin · ตรรกะคิวทั้งหมดอยู่ใน backlog.cpp (เทสต์บนโน้ตบุ๊กได้)
#pragma once

#include "backlog.h"

namespace backlog_fs {

class LittleFsStore : public backlog::Store {
 public:
  // mount LittleFS (ครั้งแรกจะ format ให้ ใช้เวลาไม่กี่วินาที) · false = ใช้แฟลชไม่ได้
  bool mount();

  size_t list(uint32_t* ids, size_t max) override;
  bool append(uint32_t id, const uint8_t* rec, size_t len) override;
  size_t count(uint32_t id, size_t recLen) override;
  bool read(uint32_t id, size_t index, uint8_t* rec, size_t len) override;
  bool remove(uint32_t id) override;
};

}  // namespace backlog_fs
