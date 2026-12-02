#include "backlog_fs.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <algorithm>

namespace backlog_fs {

namespace {

constexpr char DIR[] = "/q";

void pathOf(uint32_t id, char* buf, size_t len) { snprintf(buf, len, "%s/%08lu.bin", DIR, (unsigned long)id); }

// "00000123.bin" → 123 · ชื่ออื่นคืน false (ไม่ยุ่งกับไฟล์ที่ไม่ใช่ของเรา)
bool idOf(const char* name, uint32_t& id) {
  const char* base = strrchr(name, '/');
  base = base ? base + 1 : name;
  if (strlen(base) != 12 || strcmp(base + 8, ".bin") != 0) return false;
  uint32_t v = 0;
  for (int i = 0; i < 8; i++) {
    if (base[i] < '0' || base[i] > '9') return false;
    v = v * 10 + (uint32_t)(base[i] - '0');
  }
  id = v;
  return true;
}

}  // namespace

bool LittleFsStore::mount() {
  if (!LittleFS.begin(true)) {  // true = mount ไม่ได้ให้ format ใหม่ (ครั้งแรกบนบอร์ดนี้)
    Serial.println("[backlog] LittleFS mount/format FAILED -- running without backlog");
    return false;
  }
  if (!LittleFS.exists(DIR) && !LittleFS.mkdir(DIR)) {
    Serial.println("[backlog] cannot create /q -- running without backlog");
    return false;
  }
  Serial.printf("[backlog] flash %u/%u KB used\n", (unsigned)(LittleFS.usedBytes() / 1024),
                (unsigned)(LittleFS.totalBytes() / 1024));
  return true;
}

size_t LittleFsStore::list(uint32_t* ids, size_t max) {
  constexpr size_t CAP = backlog::Backlog::MAX_SEGMENTS_LIMIT * 2;
  uint32_t found[CAP];
  size_t n = 0;
  File dir = LittleFS.open(DIR);
  if (!dir || !dir.isDirectory()) return 0;
  for (File f = dir.openNextFile(); f && n < CAP; f = dir.openNextFile()) {
    uint32_t id;
    if (!f.isDirectory() && idOf(f.name(), id)) found[n++] = id;
  }
  std::sort(found, found + n);
  // เกินที่รับได้ เก็บของใหม่สุดไว้ · ของเก่ากว่านั้นลบทิ้ง ไม่ให้ค้างกินแฟลช
  size_t skip = n > max ? n - max : 0;
  for (size_t i = 0; i < skip; i++) remove(found[i]);
  for (size_t i = skip; i < n; i++) ids[i - skip] = found[i];
  return n - skip;
}

bool LittleFsStore::append(uint32_t id, const uint8_t* rec, size_t len) {
  char path[24];
  pathOf(id, path, sizeof path);
  File f = LittleFS.open(path, FILE_APPEND);
  if (!f) return false;
  size_t w = f.write(rec, len);
  f.close();
  return w == len;
}

size_t LittleFsStore::count(uint32_t id, size_t recLen) {
  char path[24];
  pathOf(id, path, sizeof path);
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return 0;
  size_t n = f.size() / recLen;  // เศษท้ายไฟล์ (ไฟดับกลางการเขียน) ไม่นับ
  f.close();
  return n;
}

bool LittleFsStore::read(uint32_t id, size_t index, uint8_t* rec, size_t len) {
  char path[24];
  pathOf(id, path, sizeof path);
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return false;
  bool ok = f.seek(index * len) && f.read(rec, len) == len;
  f.close();
  return ok;
}

bool LittleFsStore::remove(uint32_t id) {
  char path[24];
  pathOf(id, path, sizeof path);
  return LittleFS.remove(path);
}

}  // namespace backlog_fs
