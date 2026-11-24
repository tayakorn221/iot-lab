// unit test ของข้อความบนจอ OLED — pio test -e native
#include <math.h>
#include <string.h>
#include <unity.h>

#include "display_format.h"

void setUp() {}
void tearDown() {}

namespace {

ScreenText render(const ScreenInput& in) {
  ScreenText s;
  memset(&s, 0x7F, sizeof s);  // ขยะไว้ก่อน — ถ้า buildScreen ลืมเติมช่องไหน เทสต์จะเห็น
  buildScreen(in, s);
  return s;
}

Telemetry fullReading() {
  Telemetry t;
  t.temp_c = 27.34f;
  t.rh_pct = 61.4f;
  t.pres_hpa = 1008.2f;
  t.pm25_ugm3 = 19;
  return t;
}

}  // namespace

void test_level_boundaries_match_dashboard() {
  TEST_ASSERT_EQUAL_INT(-1, pmLevel(-1));
  TEST_ASSERT_EQUAL_INT(0, pmLevel(0));
  TEST_ASSERT_EQUAL_INT(0, pmLevel(15));
  TEST_ASSERT_EQUAL_INT(1, pmLevel(16));
  TEST_ASSERT_EQUAL_INT(1, pmLevel(25));
  TEST_ASSERT_EQUAL_INT(2, pmLevel(26));
  TEST_ASSERT_EQUAL_INT(2, pmLevel(37));  // 37 ≤ 37.5
  TEST_ASSERT_EQUAL_INT(3, pmLevel(38));
  TEST_ASSERT_EQUAL_INT(3, pmLevel(75));
  TEST_ASSERT_EQUAL_INT(4, pmLevel(76));
  TEST_ASSERT_EQUAL_INT(4, pmLevel(1000));
  TEST_ASSERT_EQUAL_STRING("", pmLevelLabel(-1));
  TEST_ASSERT_EQUAL_STRING("GOOD", pmLevelLabel(1));
}

void test_normal_screen() {
  Telemetry t = fullReading();
  ScreenInput in;
  in.deviceId = "node-01";
  in.link = LinkState::Online;
  in.pms = PmsState::Ok;
  in.t = &t;
  ScreenText s = render(in);
  TEST_ASSERT_EQUAL_STRING("node-01        ONLINE", s.header);
  TEST_ASSERT_EQUAL_size_t(SCREEN_COLS, strlen(s.header));
  TEST_ASSERT_EQUAL_STRING("19", s.pm);
  TEST_ASSERT_EQUAL_STRING("GOOD", s.note);
  TEST_ASSERT_EQUAL_INT(1, s.level);
  TEST_ASSERT_EQUAL_STRING("27.3\xF7" "C 61% 1008hPa", s.env);
}

void test_link_states_fit_header() {
  ScreenInput in;
  in.deviceId = "node-02";
  in.link = LinkState::NoBroker;
  TEST_ASSERT_EQUAL_STRING("node-02     NO BROKER", render(in).header);
  in.link = LinkState::NoWifi;
  TEST_ASSERT_EQUAL_STRING("node-02       NO WIFI", render(in).header);
  // ชื่อยาวเกินถูกตัด สถานะยังอยู่ครบ
  in.deviceId = "living-room-window-sensor";
  ScreenText s = render(in);
  TEST_ASSERT_EQUAL_size_t(SCREEN_COLS, strlen(s.header));
  TEST_ASSERT_EQUAL_STRING("living-room-w NO WIFI", s.header);
}

void test_before_first_measurement() {
  ScreenInput in;
  in.deviceId = "node-01";
  ScreenText s = render(in);
  TEST_ASSERT_EQUAL_STRING("--", s.pm);
  TEST_ASSERT_EQUAL_STRING("STARTING...", s.note);
  TEST_ASSERT_EQUAL_STRING("", s.env);
  TEST_ASSERT_EQUAL_INT(-1, s.level);
}

void test_pm_missing_explains_why() {
  Telemetry t = fullReading();
  t.pm25_ugm3 = -1;
  ScreenInput in;
  in.deviceId = "node-01";
  in.t = &t;

  in.pms = PmsState::Absent;
  TEST_ASSERT_EQUAL_STRING("NO PM SENSOR", render(in).note);
  in.pms = PmsState::Lost;
  TEST_ASSERT_EQUAL_STRING("PM SENSOR LOST", render(in).note);
  in.pms = PmsState::Warming;
  in.warmupLeftS = 23;
  TEST_ASSERT_EQUAL_STRING("WARM-UP 23s", render(in).note);
  in.pms = PmsState::Ok;
  TEST_ASSERT_EQUAL_STRING("WAITING FOR PM", render(in).note);
  TEST_ASSERT_EQUAL_STRING("--", render(in).pm);
}

void test_pm_value_is_clamped_to_three_digits() {
  Telemetry t = fullReading();
  t.pm25_ugm3 = 1000;
  ScreenInput in;
  in.t = &t;
  ScreenText s = render(in);
  TEST_ASSERT_EQUAL_STRING("999", s.pm);
  TEST_ASSERT_EQUAL_STRING("UNHEALTHY", s.note);
}

void test_env_line_partial_and_missing() {
  Telemetry t;
  t.temp_c = -5.06f;
  t.pres_hpa = 1012.6f;  // BMP280: ไม่มีความชื้น
  ScreenInput in;
  in.t = &t;
  TEST_ASSERT_EQUAL_STRING("-5.1\xF7" "C --% 1013hPa", render(in).env);

  Telemetry none;
  in.t = &none;
  TEST_ASSERT_EQUAL_STRING("NO BME280", render(in).env);
}

void test_env_line_worst_case_fits() {
  Telemetry t;
  t.temp_c = -40.0f;
  t.rh_pct = 100.0f;
  t.pres_hpa = 1100.0f;
  ScreenInput in;
  in.t = &t;
  ScreenText s = render(in);
  TEST_ASSERT_TRUE(strlen(s.env) <= SCREEN_COLS);
  TEST_ASSERT_EQUAL_STRING("-40.0\xF7" "C 100% 1100hPa", s.env);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_level_boundaries_match_dashboard);
  RUN_TEST(test_normal_screen);
  RUN_TEST(test_link_states_fit_header);
  RUN_TEST(test_before_first_measurement);
  RUN_TEST(test_pm_missing_explains_why);
  RUN_TEST(test_pm_value_is_clamped_to_three_digits);
  RUN_TEST(test_env_line_partial_and_missing);
  RUN_TEST(test_env_line_worst_case_fits);
  return UNITY_END();
}
