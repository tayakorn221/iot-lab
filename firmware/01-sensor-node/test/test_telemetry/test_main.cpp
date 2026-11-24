// unit test ของการแปลงข้อมูลเป็น JSON ตาม shared/mqtt-contract.md (v1) — pio test -e native
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "telemetry.h"

void setUp() {}
void tearDown() {}

void test_minimal_payload_has_only_required_fields() {
  Telemetry t;
  t.ts = 0;
  t.seq = 1;
  char buf[256];
  size_t n = telemetryToJson(t, buf, sizeof buf);
  TEST_ASSERT_EQUAL_STRING("{\"ts\":0,\"seq\":1}", buf);
  TEST_ASSERT_EQUAL_size_t(strlen(buf), n);
}

void test_health_fields() {
  Telemetry t;
  t.ts = 1793865600;
  t.seq = 42;
  t.temp_c = 27.41f;
  t.uptime_s = 86400;
  t.heap_free = 201344;
  t.heap_min_free = 0;  // 0 ไบต์เป็นค่าจริงได้ (ไม่ใช่ "ไม่มีค่า")
  t.rssi_dbm = -67;
  char buf[256];
  telemetryToJson(t, buf, sizeof buf);
  TEST_ASSERT_EQUAL_STRING(
      "{\"ts\":1793865600,\"seq\":42,\"temp_c\":27.41,"
      "\"uptime_s\":86400,\"heap_free\":201344,\"heap_min_free\":0,\"rssi_dbm\":-67}",
      buf);
}

void test_rssi_zero_means_not_connected_and_is_omitted() {
  Telemetry t;
  t.uptime_s = 5;
  t.rssi_dbm = 0;
  char buf[256];
  telemetryToJson(t, buf, sizeof buf);
  TEST_ASSERT_NULL(strstr(buf, "rssi_dbm"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"uptime_s\":5"));
}

// ทุก field ค่ายาวสุด ต้องพอ buffer 256 ใน main.cpp (และ MQTT buffer 512 ใน mqtt_link.cpp)
void test_worst_case_payload_fits_main_buffer() {
  Telemetry t;
  t.ts = 4294967295u;
  t.seq = 4294967295u;
  t.temp_c = -40.00f;
  t.rh_pct = 100.0f;
  t.pres_hpa = 1100.0f;
  t.pm1_ugm3 = 999;
  t.pm25_ugm3 = 999;
  t.pm10_ugm3 = 999;
  t.uptime_s = 2147483647;
  t.heap_free = 4194304;
  t.heap_min_free = 4194304;
  t.rssi_dbm = -100;
  char buf[256];
  size_t n = telemetryToJson(t, buf, sizeof buf);  // 0 = ล้น buffer
  char msg[64];
  snprintf(msg, sizeof msg, "worst-case payload %u of %u bytes", (unsigned)n, (unsigned)sizeof buf);
  TEST_MESSAGE(msg);
  TEST_ASSERT_GREATER_THAN_size_t(0, n);
  TEST_ASSERT_EQUAL_size_t(strlen(buf), n);
}

void test_too_small_buffer_returns_zero_and_empty_string() {
  Telemetry t;
  t.uptime_s = 123456;
  char buf[20];
  TEST_ASSERT_EQUAL_size_t(0, telemetryToJson(t, buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("", buf);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_minimal_payload_has_only_required_fields);
  RUN_TEST(test_health_fields);
  RUN_TEST(test_rssi_zero_means_not_connected_and_is_omitted);
  RUN_TEST(test_worst_case_payload_fits_main_buffer);
  RUN_TEST(test_too_small_buffer_returns_zero_and_empty_string);
  return UNITY_END();
}
