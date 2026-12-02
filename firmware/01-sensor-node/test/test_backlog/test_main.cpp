// unit test ของ store-and-forward (src/backlog.cpp) — pio test -e native
// ที่เก็บเป็นหน่วยความจำ แทน LittleFS บนบอร์ด · จำลองไฟดับกลางการเขียน / บิตเพี้ยน / เขียนแฟลชไม่ได้
#include <math.h>
#include <string.h>
#include <unity.h>

#include <algorithm>
#include <map>
#include <vector>

#include "backlog.h"

using backlog::Backlog;
using backlog::RECORD_LEN;

struct MemStore : backlog::Store {
  std::map<uint32_t, std::vector<uint8_t>> files;
  bool failAppend = false;
  int removes = 0;

  size_t list(uint32_t* ids, size_t max) override {
    size_t n = 0;
    for (auto& kv : files) {
      if (n == max) break;
      ids[n++] = kv.first;
    }
    return n;
  }
  bool append(uint32_t id, const uint8_t* rec, size_t len) override {
    if (failAppend) return false;
    auto& f = files[id];
    f.insert(f.end(), rec, rec + len);
    return true;
  }
  size_t count(uint32_t id, size_t recLen) override { return files.count(id) ? files[id].size() / recLen : 0; }
  bool read(uint32_t id, size_t index, uint8_t* rec, size_t len) override {
    if (!files.count(id) || (index + 1) * len > files[id].size()) return false;
    memcpy(rec, files[id].data() + index * len, len);
    return true;
  }
  bool remove(uint32_t id) override {
    removes++;
    return files.erase(id) > 0;
  }
};

Telemetry reading(uint32_t seq) {
  Telemetry t;
  t.ts = 1796180000 + seq * 10;
  t.seq = seq;
  t.temp_c = 22.5f + seq * 0.01f;
  return t;
}

void setUp() {}
void tearDown() {}

// ---------- record ----------

void test_encode_decode_round_trip_keeps_every_field() {
  Telemetry t;
  t.ts = 1796185978;
  t.seq = 768;
  t.temp_c = 22.61f;
  t.rh_pct = 56.0f;
  t.pres_hpa = 1014.9f;
  t.pm1_ugm3 = 20;
  t.pm25_ugm3 = 27;
  t.pm10_ugm3 = 0;  // 0 เป็นค่าจริง ต้องไม่กลายเป็น "ไม่มีค่า"
  t.uptime_s = 7684;
  t.heap_free = 226572;
  t.heap_min_free = 160708;
  t.rssi_dbm = -51;
  uint8_t rec[RECORD_LEN];
  backlog::encode(t, rec);
  Telemetry r;
  TEST_ASSERT_TRUE(backlog::decode(rec, r));
  char a[256], b[256];
  telemetryToJson(t, a, sizeof a);
  telemetryToJson(r, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING(a, b);  // JSON ที่ส่งย้อนหลังต้องเหมือนส่งสดทุกตัวอักษร
}

void test_missing_fields_stay_missing() {
  Telemetry t;  // ค่าเริ่ม = ไม่มีทุก field
  t.ts = 1796180000;
  t.seq = 1;
  uint8_t rec[RECORD_LEN];
  backlog::encode(t, rec);
  Telemetry r;
  TEST_ASSERT_TRUE(backlog::decode(rec, r));
  TEST_ASSERT_TRUE(isnan(r.temp_c));
  TEST_ASSERT_EQUAL_INT(-1, r.pm25_ugm3);
  TEST_ASSERT_EQUAL_INT(-1, r.uptime_s);
  TEST_ASSERT_EQUAL_INT(0, r.rssi_dbm);
  char buf[256];
  telemetryToJson(r, buf, sizeof buf);
  TEST_ASSERT_EQUAL_STRING("{\"ts\":1796180000,\"seq\":1}", buf);
}

void test_flipped_bit_fails_checksum() {
  uint8_t rec[RECORD_LEN];
  backlog::encode(reading(5), rec);
  rec[10] ^= 0x04;
  Telemetry r;
  TEST_ASSERT_FALSE(backlog::decode(rec, r));
}

// ---------- คิว ----------

void test_drains_oldest_first_across_segments() {
  MemStore s;
  Backlog q(s, 3, 10);
  TEST_ASSERT_TRUE(q.begin());
  TEST_ASSERT_TRUE(q.empty());
  for (uint32_t i = 1; i <= 7; i++) TEST_ASSERT_TRUE(q.push(reading(i)));
  TEST_ASSERT_EQUAL_size_t(7, q.pending());
  TEST_ASSERT_EQUAL_size_t(3, s.files.size());  // 3 + 3 + 1
  for (uint32_t i = 1; i <= 7; i++) {
    Telemetry t;
    TEST_ASSERT_TRUE(q.peek(t));
    TEST_ASSERT_EQUAL_UINT32(i, t.seq);
    q.pop();
  }
  TEST_ASSERT_TRUE(q.empty());
  Telemetry t;
  TEST_ASSERT_FALSE(q.peek(t));
  TEST_ASSERT_EQUAL_size_t(0, s.files.size());  // ส่งครบแล้วไม่เหลือไฟล์ค้าง
}

void test_peek_without_pop_returns_same_reading() {
  MemStore s;
  Backlog q(s, 3, 10);
  q.begin();
  q.push(reading(1));
  q.push(reading(2));
  Telemetry a, b;
  q.peek(a);
  q.peek(b);  // ส่งไม่สำเร็จ = ไม่ pop · รอบหน้าต้องได้ตัวเดิม
  TEST_ASSERT_EQUAL_UINT32(1, a.seq);
  TEST_ASSERT_EQUAL_UINT32(1, b.seq);
}

void test_push_while_draining_keeps_order() {
  MemStore s;
  Backlog q(s, 2, 10);
  q.begin();
  q.push(reading(1));
  q.push(reading(2));
  q.push(reading(3));
  Telemetry t;
  q.peek(t);
  q.pop();             // ส่ง 1 ไปแล้ว
  q.push(reading(4));  // ค่าใหม่ระหว่างกำลังไล่ส่ง ต่อท้ายคิว
  for (uint32_t want = 2; want <= 4; want++) {
    TEST_ASSERT_TRUE(q.peek(t));
    TEST_ASSERT_EQUAL_UINT32(want, t.seq);
    q.pop();
  }
  TEST_ASSERT_TRUE(q.empty());
}

void test_full_drops_oldest_segment_and_counts_it() {
  MemStore s;
  Backlog q(s, 3, 2);  // เก็บได้ 6 ค่า
  q.begin();
  for (uint32_t i = 1; i <= 7; i++) q.push(reading(i));
  // ค่าที่ 7 ต้องเปิด segment ที่ 3 → ทิ้ง segment แรก (1,2,3)
  TEST_ASSERT_EQUAL_UINT32(3, q.dropped());
  TEST_ASSERT_EQUAL_size_t(4, q.pending());
  TEST_ASSERT_EQUAL_size_t(2, s.files.size());
  Telemetry t;
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(4, t.seq);
}

void test_drop_counts_only_unsent_part_of_segment() {
  MemStore s;
  Backlog q(s, 3, 2);
  q.begin();
  for (uint32_t i = 1; i <= 6; i++) q.push(reading(i));
  Telemetry t;
  q.peek(t);
  q.pop();  // ส่ง 1 ไปแล้ว
  q.push(reading(7));  // ทิ้ง segment แรก — เหลือ 2,3 ที่ยังไม่ส่ง
  TEST_ASSERT_EQUAL_UINT32(2, q.dropped());
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(4, t.seq);
}

void test_survives_reboot_and_never_appends_to_old_segment() {
  MemStore s;
  {
    Backlog q(s, 5, 10);
    q.begin();
    for (uint32_t i = 1; i <= 3; i++) q.push(reading(i));
  }
  // จำลองรีบูต: object ใหม่ ที่เก็บเดิม · บอร์ดนับ seq ใหม่จาก 1
  Backlog q(s, 5, 10);
  TEST_ASSERT_TRUE(q.begin());
  TEST_ASSERT_EQUAL_size_t(3, q.pending());
  q.push(reading(1));
  TEST_ASSERT_EQUAL_size_t(2, s.files.size());  // segment เดิมมีที่ว่าง แต่ต้องเปิดไฟล์ใหม่
  uint32_t want[] = {1, 2, 3, 1};  // ของรอบก่อนออกก่อน · ingest จะเห็นเป็น reset ถูกต้อง
  Telemetry t;
  for (uint32_t w : want) {
    TEST_ASSERT_TRUE(q.peek(t));
    TEST_ASSERT_EQUAL_UINT32(w, t.seq);
    q.pop();
  }
}

void test_partial_record_from_power_loss_is_ignored() {
  MemStore s;
  {
    Backlog q(s, 5, 10);
    q.begin();
    q.push(reading(1));
    q.push(reading(2));
  }
  auto& f = s.files.begin()->second;
  f.resize(f.size() - 10);  // ไฟดับกลางการเขียน record ที่ 2
  Backlog q(s, 5, 10);
  q.begin();
  TEST_ASSERT_EQUAL_size_t(1, q.pending());
  Telemetry t;
  TEST_ASSERT_TRUE(q.peek(t));
  TEST_ASSERT_EQUAL_UINT32(1, t.seq);
  q.pop();
  TEST_ASSERT_TRUE(q.empty());
}

void test_corrupt_record_is_skipped_not_stuck() {
  MemStore s;
  Backlog q(s, 5, 10);
  q.begin();
  for (uint32_t i = 1; i <= 3; i++) q.push(reading(i));
  s.files.begin()->second[RECORD_LEN + 7] ^= 0xFF;  // record ที่ 2 เสีย
  Telemetry t;
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(1, t.seq);
  q.pop();
  TEST_ASSERT_TRUE(q.peek(t));
  TEST_ASSERT_EQUAL_UINT32(3, t.seq);
  TEST_ASSERT_EQUAL_UINT32(1, q.dropped());
  q.pop();
  TEST_ASSERT_TRUE(q.empty());
}

void test_failed_write_reports_false_and_next_push_uses_new_segment() {
  MemStore s;
  Backlog q(s, 5, 10);
  q.begin();
  q.push(reading(1));
  s.failAppend = true;
  TEST_ASSERT_FALSE(q.push(reading(2)));
  TEST_ASSERT_EQUAL_size_t(1, q.pending());
  s.failAppend = false;
  TEST_ASSERT_TRUE(q.push(reading(3)));
  TEST_ASSERT_EQUAL_size_t(2, s.files.size());  // ไฟล์ที่เขียนพลาดอาจมีเศษ — ไม่ต่อท้ายอีก
  Telemetry t;
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(1, t.seq);
  q.pop();
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(3, t.seq);
}

void test_lowered_limit_trims_old_segments_on_begin() {
  MemStore s;
  {
    Backlog q(s, 2, 10);
    q.begin();
    for (uint32_t i = 1; i <= 6; i++) q.push(reading(i));
  }
  Backlog q(s, 2, 2);  // config ใหม่เก็บแค่ 2 segment
  q.begin();
  TEST_ASSERT_EQUAL_size_t(2, s.files.size());
  TEST_ASSERT_EQUAL_UINT32(2, q.dropped());
  Telemetry t;
  q.peek(t);
  TEST_ASSERT_EQUAL_UINT32(3, t.seq);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_encode_decode_round_trip_keeps_every_field);
  RUN_TEST(test_missing_fields_stay_missing);
  RUN_TEST(test_flipped_bit_fails_checksum);
  RUN_TEST(test_drains_oldest_first_across_segments);
  RUN_TEST(test_peek_without_pop_returns_same_reading);
  RUN_TEST(test_push_while_draining_keeps_order);
  RUN_TEST(test_full_drops_oldest_segment_and_counts_it);
  RUN_TEST(test_drop_counts_only_unsent_part_of_segment);
  RUN_TEST(test_survives_reboot_and_never_appends_to_old_segment);
  RUN_TEST(test_partial_record_from_power_loss_is_ignored);
  RUN_TEST(test_corrupt_record_is_skipped_not_stuck);
  RUN_TEST(test_failed_write_reports_false_and_next_push_uses_new_segment);
  RUN_TEST(test_lowered_limit_trims_old_segments_on_begin);
  return UNITY_END();
}
