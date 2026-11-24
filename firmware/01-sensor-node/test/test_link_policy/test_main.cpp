// unit test ของส่วนตัดสินใจการต่อใหม่ (src/link_policy.h) — รันบนโน้ตบุ๊ก:  pio test -e native
//
// สองชั้น:
//   1. ทีละกฎ  — backoff, สลับ mDNS/IP สำรอง, รีบูต 30 นาที, millis() วนกลับ
//   2. จำลองเหตุการณ์ — เดินนาฬิกาปลอมผ่าน "ปิดเราเตอร์ 5 นาที" / "broker ดับ" ด้วยค่าจริงใน config.h
//      แล้ววัดว่ากลับมาต่อ broker ได้ภายในกี่วินาทีหลังของกลับมา
//
// ไม่ได้มาแทนการทดสอบกับเราเตอร์จริง: เวลาสแกน/ล็อกอิน Wi-Fi ข้างล่างเป็นค่าประมาณ ไม่ใช่ค่าที่วัด
#include <stdio.h>
#include <unity.h>

#include "config.h"
#include "link_policy.h"

using link_policy::BrokerSource;
using link_policy::MqttReconnect;
using link_policy::planResolve;
using link_policy::reached;
using link_policy::WifiRetry;

// enum class แปลงเป็น int เองไม่ได้ — Unity เทียบได้แค่ตัวเลข
#define ASSERT_SRC(want, got) TEST_ASSERT_EQUAL_INT((int)(want), (int)(got))

void setUp() {}
void tearDown() {}

// ---------- 1. ทีละกฎ ----------

void test_reached_survives_millis_wraparound() {
  TEST_ASSERT_TRUE(reached(1000, 1000));
  TEST_ASSERT_FALSE(reached(999, 1000));
  // กำหนดไว้ก่อน millis() วนกลับ แล้วตอนนี้วนกลับมาแล้ว = ถึงแล้ว
  TEST_ASSERT_TRUE(reached(0x00000100u, 0xFFFFFF00u));
  // กำหนดไว้หลังวนกลับ แต่ตอนนี้ยังไม่วน = ยังไม่ถึง
  TEST_ASSERT_FALSE(reached(0xFFFFFF00u, 0x00000100u));
}

void test_wifi_first_attempt_is_immediate() {
  WifiRetry w(5000);
  TEST_ASSERT_TRUE(w.dueForAttempt(0));
  TEST_ASSERT_TRUE(w.dueForAttempt(123456));
}

void test_wifi_waits_retry_ms_after_attempt_ends() {
  WifiRetry w(5000);
  w.beginAttempt();
  w.endAttempt(8000);  // สแกน + รอล็อกอินกินเวลาไป 8 วิ — นับรอบใหม่จากตอนลองเสร็จ
  TEST_ASSERT_FALSE(w.dueForAttempt(8000));
  TEST_ASSERT_FALSE(w.dueForAttempt(12999));
  TEST_ASSERT_TRUE(w.dueForAttempt(13000));
}

void test_wifi_retry_survives_millis_wraparound() {
  WifiRetry w(5000);
  w.beginAttempt();
  w.endAttempt(0xFFFFF000u);
  TEST_ASSERT_FALSE(w.dueForAttempt(0xFFFFF000u + 4999u));
  TEST_ASSERT_TRUE(w.dueForAttempt(0xFFFFF000u + 5000u));  // = 0x00000388 หลังวนกลับ
}

void test_wifi_up_edge_fires_once_and_lost_is_reported() {
  WifiRetry w(5000);
  TEST_ASSERT_FALSE(w.beginAttempt());  // ยังไม่เคยต่อ — ไม่ใช่ "หลุด"
  w.endAttempt(100);
  TEST_ASSERT_TRUE(w.observe(true));    // เพิ่งต่อติด
  TEST_ASSERT_FALSE(w.observe(true));   // ต่ออยู่เฉย ๆ ไม่ใช่ขอบใหม่
  TEST_ASSERT_FALSE(w.observe(false));  // หลุด แต่ยังไม่ได้ลองใหม่ = ยังไม่รู้ตัว
  TEST_ASSERT_TRUE(w.beginAttempt());   // ลองใหม่รอบแรกหลังหลุด → พิมพ์ "lost"
  TEST_ASSERT_FALSE(w.beginAttempt());  // รอบถัดไปไม่พิมพ์ซ้ำ
  TEST_ASSERT_TRUE(w.observe(true));    // ต่อติดอีกครั้ง → mqtt_link ล้าง IP broker เดิม
}

void test_resolve_cached_ip_wins() {
  link_policy::ResolvePlan p = planResolve(true, true, true, 3);
  ASSERT_SRC(BrokerSource::Cached, p.first);
  ASSERT_SRC(BrokerSource::None, p.second);
}

void test_resolve_alternates_mdns_and_fallback() {
  // พลาดคู่ครั้ง: mDNS ก่อน ไม่เจอค่อย IP สำรอง · พลาดคี่ครั้ง: IP สำรองเลย
  for (uint32_t fails = 0; fails < 6; fails++) {
    link_policy::ResolvePlan p = planResolve(false, true, true, fails);
    if (fails % 2 == 0) {
      ASSERT_SRC(BrokerSource::Mdns, p.first);
      ASSERT_SRC(BrokerSource::Fallback, p.second);
    } else {
      ASSERT_SRC(BrokerSource::Fallback, p.first);
      ASSERT_SRC(BrokerSource::None, p.second);
    }
  }
}

void test_resolve_single_source() {
  link_policy::ResolvePlan p = planResolve(false, true, false, 1);  // ไม่มี IP สำรอง — mDNS ทุกครั้ง
  ASSERT_SRC(BrokerSource::Mdns, p.first);
  ASSERT_SRC(BrokerSource::None, p.second);
  p = planResolve(false, false, true, 0);  // ไม่ตั้ง mDNS — IP สำรองทุกครั้ง
  ASSERT_SRC(BrokerSource::Fallback, p.first);
  p = planResolve(false, false, false, 0);
  ASSERT_SRC(BrokerSource::None, p.first);
}

void test_backoff_2_4_8_15_15() {
  MqttReconnect m(MQTT_RETRY_MIN_MS, MQTT_RETRY_MAX_MS, RESTART_AFTER_OFFLINE_MS);
  m.begin(0);
  const uint32_t expected[] = {2000, 4000, 8000, 15000, 15000, 15000};
  uint32_t now = 0;
  for (uint32_t want : expected) {
    TEST_ASSERT_TRUE(m.due(now));
    m.onAttemptFailed();
    uint32_t got = m.scheduleRetry(now);
    TEST_ASSERT_EQUAL_UINT32(want, got);
    TEST_ASSERT_FALSE(m.due(now + got - 1));
    now += got;
  }
  TEST_ASSERT_EQUAL_UINT32(6, m.failCount());
}

void test_connect_resets_backoff() {
  MqttReconnect m(2000, 15000, 60000);
  m.scheduleRetry(0);
  m.scheduleRetry(2000);
  m.onAttemptFailed();
  m.onConnected(6000);
  TEST_ASSERT_EQUAL_UINT32(0, m.failCount());
  TEST_ASSERT_TRUE(m.onConnectionLost(9000));
  TEST_ASSERT_TRUE(m.due(9000));  // broker หลุด — ลองใหม่ทันที
  TEST_ASSERT_EQUAL_UINT32(2000, m.scheduleRetry(9000));
}

void test_connection_lost_reported_once() {
  MqttReconnect m(2000, 15000, 60000);
  TEST_ASSERT_FALSE(m.onConnectionLost(0));  // ยังไม่เคยต่อ
  m.onConnected(100);
  TEST_ASSERT_TRUE(m.onConnectionLost(200));
  TEST_ASSERT_FALSE(m.onConnectionLost(300));
}

void test_wifi_lost_drops_session_once() {
  MqttReconnect m(2000, 15000, 60000);
  TEST_ASSERT_FALSE(m.onWifiLost());
  m.onConnected(100);
  TEST_ASSERT_TRUE(m.onWifiLost());
  TEST_ASSERT_FALSE(m.onWifiLost());
}

void test_wifi_reconnected_skips_backoff() {
  MqttReconnect m(2000, 15000, 60000);
  for (uint32_t t = 0; t < 4; t++) {
    m.onAttemptFailed();
    m.scheduleRetry(t * 1000);
  }
  TEST_ASSERT_FALSE(m.due(3500));          // ติด backoff 15 วิอยู่
  m.onWifiReconnected(3500);
  TEST_ASSERT_TRUE(m.due(3500));           // Wi-Fi กลับมา = ลอง broker ทันที
  TEST_ASSERT_EQUAL_UINT32(0, m.failCount());  // เริ่มสลับ mDNS/IP สำรองใหม่ (mDNS ก่อน)
  TEST_ASSERT_EQUAL_UINT32(2000, m.scheduleRetry(3500));
}

void test_restart_after_30_min_offline() {
  MqttReconnect m(MQTT_RETRY_MIN_MS, MQTT_RETRY_MAX_MS, RESTART_AFTER_OFFLINE_MS);
  m.begin(1000);  // นับจากตอนบูต แม้ยังไม่เคยต่อ broker
  TEST_ASSERT_FALSE(m.shouldRestart(1000 + RESTART_AFTER_OFFLINE_MS));
  TEST_ASSERT_TRUE(m.shouldRestart(1000 + RESTART_AFTER_OFFLINE_MS + 1));

  m.onStillConnected(5u * 60u * 1000u);  // ยังต่ออยู่ = นับใหม่
  TEST_ASSERT_FALSE(m.shouldRestart(5u * 60u * 1000u + RESTART_AFTER_OFFLINE_MS));
}

// ---------- 2. จำลองเหตุการณ์ ----------
//
// เดิน loop() ของบอร์ดทีละ 10 ms (delay(10) ใน main.cpp) · การลองต่อแต่ละครั้งกินเวลาตามค่าข้างล่าง
// ค่าเวลาเหล่านี้เป็นค่าประมาณจาก log ของ node-01 — ปรับได้ถ้าวัดจริงแล้วต่าง
constexpr uint32_t SCAN_MS = 2500;           // WiFi.scanNetworks()
constexpr uint32_t JOIN_MS = 5000;           // ล็อกอิน WPA2-Enterprise จนได้ IP
constexpr uint32_t MQTT_OK_MS = 300;         // connect + CONNACK
constexpr uint32_t MQTT_FAIL_MS = 3000;      // TCP connect timeout ตอน broker ไม่อยู่
constexpr uint32_t LOOP_MS = 10;

struct Window {
  uint32_t from, until;  // [from, until) ของดับ
  bool contains(uint32_t t) const { return t >= from && t < until; }
};

struct Sim {
  WifiRetry wifi{WIFI_RETRY_MS};
  MqttReconnect mqtt{MQTT_RETRY_MIN_MS, MQTT_RETRY_MAX_MS, RESTART_AFTER_OFFLINE_MS};
  Window apOff{0, 0};
  Window brokerOff{0, 0};
  uint32_t now = 0;
  bool wifiUp = false;
  bool mqttUp = false;
  bool restarted = false;
  uint32_t restartAt = 0;
  uint32_t lastConnectAt = 0;  // ครั้งล่าสุดที่ต่อ broker ติด

  Sim() { mqtt.begin(0); }

  void step() {
    // net::loop()
    if (wifiUp && apOff.contains(now)) wifiUp = false;  // เราเตอร์ดับ
    bool up = wifiUp;
    if (!up && wifi.dueForAttempt(now)) {
      wifi.beginAttempt();
      now += SCAN_MS;
      if (!apOff.contains(now)) {  // สแกนเจอ SSID
        now += JOIN_MS;
        up = true;
      }
      wifi.endAttempt(now);
      wifiUp = up;
    }
    if (wifi.observe(up)) mqtt.onWifiReconnected(now);

    // mqtt_link::loop(up)
    if (!up) {
      if (mqtt.onWifiLost()) mqttUp = false;
    } else if (mqttUp && !brokerOff.contains(now)) {
      mqtt.onStillConnected(now);
    } else {
      mqttUp = false;
      mqtt.onConnectionLost(now);
      if (mqtt.due(now)) {
        if (!brokerOff.contains(now)) {
          now += MQTT_OK_MS;
          mqtt.onConnected(now);
          mqttUp = true;
          lastConnectAt = now;
        } else {
          now += MQTT_FAIL_MS;
          mqtt.onAttemptFailed();
          mqtt.scheduleRetry(now);
        }
      }
    }

    // main.cpp
    if (!restarted && mqtt.shouldRestart(now)) {
      restarted = true;
      restartAt = now;
    }
    now += LOOP_MS;
  }

  void runUntil(uint32_t t) {
    while (now < t && !restarted) step();
  }
};

// ROADMAP ด่าน 1: ปิดเราเตอร์ 5 นาทีแล้วเปิด — กลับมาส่งเองภายใน 60 วินาที
// วัดจาก "เราเตอร์ปล่อยสัญญาณอีกครั้ง" (ไม่รวมเวลาบูตของเราเตอร์เอง) ถึง "ข้อความแรกที่ส่งได้"
// ข้อความแรกออกได้ช้าสุดอีก PUBLISH_INTERVAL_MS หลังต่อ broker ติด
// กวาดความยาวช่วงดับทีละ 250 ms ตลอดหนึ่งรอบสแกน เพื่อให้เราเตอร์กลับมาตรงทุกจังหวะของรอบ แล้วเก็บกรณีแย่สุด
// (ต้องกวาดความยาว ไม่ใช่เวลาเริ่มดับ — เลื่อนเวลาเริ่มดับ รอบสแกนก็เลื่อนตาม จังหวะเทียบกับตอนกลับมาไม่เปลี่ยน)
void test_router_off_5_min_recovers_within_60s() {
  const uint32_t OFF_AT = 60000;
  const uint32_t OFF_FOR = 5u * 60u * 1000u;
  uint32_t worst = 0;
  for (uint32_t extra = 0; extra < WIFI_RETRY_MS + SCAN_MS + JOIN_MS; extra += 250) {
    Sim s;
    s.apOff = {OFF_AT, OFF_AT + OFF_FOR + extra};
    s.runUntil(s.apOff.until + 120000);
    TEST_ASSERT_FALSE_MESSAGE(s.restarted, "ไม่ควรรีบูตเพราะดับแค่ 5 นาที");
    TEST_ASSERT_TRUE_MESSAGE(s.lastConnectAt > s.apOff.until, "ต้องต่อ broker กลับได้เอง");
    uint32_t recover = s.lastConnectAt - s.apOff.until;
    if (recover > worst) worst = recover;
  }
  char msg[96];
  snprintf(msg, sizeof msg, "router back -> broker reconnected: worst %.1f s (+%lu s to first publish)",
           worst / 1000.0, (unsigned long)(PUBLISH_INTERVAL_MS / 1000));
  TEST_MESSAGE(msg);
  // กันการกวาดพลาดจังหวะแย่: กรณีแย่สุดต้องมีรอบที่ต้องรอ WIFI_RETRY_MS เต็ม ๆ
  TEST_ASSERT_GREATER_OR_EQUAL_UINT32(WIFI_RETRY_MS, worst);
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(60000, worst + PUBLISH_INTERVAL_MS);
}

// broker ดับ 3 นาทีโดย Wi-Fi ยังอยู่ — backoff ตันที่ 15 วิ จึงกลับมาไม่เกิน ~15 วิ + ความพยายามที่ค้างอยู่
void test_broker_off_3_min_recovers_within_backoff_cap() {
  uint32_t worst = 0;
  for (uint32_t extra = 0; extra < MQTT_RETRY_MAX_MS + MQTT_FAIL_MS; extra += 250) {
    Sim s;
    s.brokerOff = {60000, 60000 + 3u * 60u * 1000u + extra};
    s.runUntil(s.brokerOff.until + 60000);
    TEST_ASSERT_FALSE(s.restarted);
    TEST_ASSERT_TRUE(s.lastConnectAt >= s.brokerOff.until);
    uint32_t recover = s.lastConnectAt - s.brokerOff.until;
    if (recover > worst) worst = recover;
  }
  char msg[80];
  snprintf(msg, sizeof msg, "broker back -> reconnected: worst %.1f s", worst / 1000.0);
  TEST_MESSAGE(msg);
  TEST_ASSERT_GREATER_OR_EQUAL_UINT32(MQTT_RETRY_MAX_MS, worst);  // กวาดถึงจังหวะที่ต้องรอ backoff เต็มเพดาน
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(MQTT_RETRY_MAX_MS + MQTT_FAIL_MS + MQTT_OK_MS + LOOP_MS, worst);
}

// เราเตอร์ดับยาวกว่า 30 นาที → รีบูตตัวเองหลังไม่ได้ต่อ broker 30 นาที (ไม่เร็วกว่านั้น)
void test_long_outage_restarts_after_30_min() {
  Sim s;
  s.apOff = {60000, 60000 + 40u * 60u * 1000u};
  s.runUntil(s.apOff.until);
  TEST_ASSERT_TRUE(s.restarted);
  uint32_t offline = s.restartAt - s.apOff.from;
  TEST_ASSERT_GREATER_OR_EQUAL_UINT32(RESTART_AFTER_OFFLINE_MS, offline);
  // ตรวจรีบูตทุกรอบ loop แต่หนึ่งรอบค้างได้ถึง สแกน + ล็อกอิน
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(RESTART_AFTER_OFFLINE_MS + SCAN_MS + JOIN_MS + LOOP_MS, offline);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_reached_survives_millis_wraparound);
  RUN_TEST(test_wifi_first_attempt_is_immediate);
  RUN_TEST(test_wifi_waits_retry_ms_after_attempt_ends);
  RUN_TEST(test_wifi_retry_survives_millis_wraparound);
  RUN_TEST(test_wifi_up_edge_fires_once_and_lost_is_reported);
  RUN_TEST(test_resolve_cached_ip_wins);
  RUN_TEST(test_resolve_alternates_mdns_and_fallback);
  RUN_TEST(test_resolve_single_source);
  RUN_TEST(test_backoff_2_4_8_15_15);
  RUN_TEST(test_connect_resets_backoff);
  RUN_TEST(test_connection_lost_reported_once);
  RUN_TEST(test_wifi_lost_drops_session_once);
  RUN_TEST(test_wifi_reconnected_skips_backoff);
  RUN_TEST(test_restart_after_30_min_offline);
  RUN_TEST(test_router_off_5_min_recovers_within_60s);
  RUN_TEST(test_broker_off_3_min_recovers_within_backoff_cap);
  RUN_TEST(test_long_outage_restarts_after_30_min);
  return UNITY_END();
}
