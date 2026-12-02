// 01-sensor-node — ด่าน 1: ESP32 + BME280 (+ PMS5003 · จอ OLED ถ้าต่อ) → MQTT ทุก 10 วินาที
// topic/payload ตาม shared/mqtt-contract.md (v1) · พฤติกรรมเลียน tools/fake-node.py
//
// loop() ไม่มี while วนรอ: ทุกรอบ ดูแล Wi-Fi → ดูแล MQTT → ถึงเวลาก็วัดแล้วส่ง → ไล่ส่งของค้าง → อัปเดตไฟ
// เน็ตหลุด/broker ดับ ระหว่างนั้นยังวัดและนับ seq ต่อ แล้วเก็บลงแฟลช (src/backlog.h) ต่อได้เมื่อไหร่ส่งตามเรียงเก่า→ใหม่
// ที่ยังหาย: ค่าที่วัดตอนบอร์ดยังไม่ได้เวลาจาก NTP (ts = 0 ส่งย้อนหลังแล้ว ingest จะใส่เวลาผิด) และของเกิน 48 ชม.
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "backlog.h"
#include "backlog_fs.h"
#include "config.h"
#include "display.h"
#include "dust_sensor.h"
#include "env_sensor.h"
#include "mqtt_link.h"
#include "net.h"
#include "telemetry.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "include/secrets.h not found -- building with secrets.example.h (cannot join Wi-Fi). Copy it to secrets.h before flashing."
#include "secrets.example.h"
#endif

namespace {

constexpr char TOPIC_TELEMETRY[] = "iotlab/v1/" DEVICE_ID "/telemetry";
constexpr char TOPIC_STATUS[] = "iotlab/v1/" DEVICE_ID "/status";

EnvSensor envSensor;
DustSensor dustSensor;  // ไม่ได้ต่อ PMS5003 ก็ไม่เป็นไร — แค่ไม่มี pm* ในข้อความ

backlog_fs::LittleFsStore backlogStore;
backlog::Backlog pendingQueue(backlogStore, BACKLOG_RECORDS_PER_SEGMENT, BACKLOG_MAX_SEGMENTS);
bool backlogOk = false;  // false = แฟลชใช้ไม่ได้ ทำงานแบบเดิม (ส่งไม่ได้ก็ทิ้ง)
uint32_t drainedThisRun = 0;

uint32_t seq = 0;
uint32_t nextMeasureAt = 0;
uint32_t ledFlashUntil = 0;

Telemetry lastReading;      // ผลวัดรอบล่าสุด ไว้ให้จอวาด
bool haveReading = false;
LinkState shownLink = LinkState::NoWifi;

const char* resetReasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_BROWNOUT: return "BROWNOUT -- power supply too weak / bad USB cable";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_EXT: return "reset pin";
    default: return "other";
  }
}

void measureAndPublish() {
  Telemetry t;
  t.seq = ++seq;
  t.ts = net::unixTime();
  envSensor.read(t);
  dustSensor.read(t);

  // สุขภาพบอร์ด · uptime จาก esp_timer (64 บิต µs) ไม่วนกลับทุก 49 วันแบบ millis()
  t.uptime_s = (int32_t)(esp_timer_get_time() / 1000000);
  t.heap_free = (int32_t)ESP.getFreeHeap();
  t.heap_min_free = (int32_t)ESP.getMinFreeHeap();
  t.rssi_dbm = net::rssi();
  lastReading = t;
  haveReading = true;

  char json[256];
  size_t n = telemetryToJson(t, json, sizeof(json));
  if (n == 0) {
    Serial.println("[pub] JSON buffer too small -- BUG");
    return;
  }

  // ส่งสดได้เฉพาะตอนไม่มีของค้าง — มีของค้างต้องต่อคิว ไม่งั้น seq สลับลำดับ
  bool queueEmpty = !backlogOk || pendingQueue.empty();
  if (mqtt_link::connected() && queueEmpty) {
    bool ok = mqtt_link::publish(TOPIC_TELEMETRY, json);
    Serial.printf("[pub] %s %s\n", ok ? "ok    " : "FAILED", json);
    if (ok) {
      ledFlashUntil = millis() + 80;
      return;
    }
    // ไม่ได้ PUBACK → เก็บไว้ส่งใหม่ · ถ้าจริง ๆ ไปถึงแล้ว ingest กันซ้ำด้วย (device_id, ts, seq)
  }

  if (t.ts == 0) {
    // ยังไม่ได้เวลา NTP — ส่งย้อนหลังไป ingest จะใช้เวลาที่รับแทนเวลาวัด ข้อมูลผิดที่ในกราฟ
    Serial.printf("[pub] not sent, no clock to queue with, dropped seq=%lu %s\n", (unsigned long)t.seq, json);
    return;
  }
  if (!backlogOk) {
    Serial.printf("[pub] offline, dropped seq=%lu %s\n", (unsigned long)t.seq, json);
    return;
  }
  uint32_t droppedBefore = pendingQueue.dropped();
  if (!pendingQueue.push(t)) {
    Serial.printf("[backlog] FLASH WRITE FAILED, dropped seq=%lu\n", (unsigned long)t.seq);
    return;
  }
  Serial.printf("[backlog] queued seq=%lu · waiting %u\n", (unsigned long)t.seq, (unsigned)pendingQueue.pending());
  if (pendingQueue.dropped() != droppedBefore) {
    Serial.printf("[backlog] full -- dropped oldest hour (%lu readings dropped so far)\n",
                  (unsigned long)pendingQueue.dropped());
  }
}

// ส่งของค้างทีละไม่กี่ข้อความต่อรอบ loop() · ส่งไม่ผ่าน = หยุด รอ mqtt_link ต่อใหม่แล้วค่อยลองตัวเดิม
void drainBacklog() {
  if (!backlogOk || pendingQueue.empty() || !mqtt_link::connected()) return;
  uint32_t start = millis();
  for (int i = 0; i < BACKLOG_DRAIN_MAX_PER_LOOP && millis() - start < BACKLOG_DRAIN_BUDGET_MS; i++) {
    Telemetry t;
    if (!pendingQueue.peek(t)) break;
    char json[256];
    if (telemetryToJson(t, json, sizeof(json)) == 0) {
      pendingQueue.pop();  // ไม่ควรเกิด (ขนาดเดียวกับตอนส่งสด) · ข้ามไป ไม่ให้คิวค้าง
      continue;
    }
    if (!mqtt_link::publish(TOPIC_TELEMETRY, json)) {
      Serial.printf("[backlog] resend FAILED seq=%lu -- will retry after reconnect\n", (unsigned long)t.seq);
      return;
    }
    pendingQueue.pop();
    drainedThisRun++;
    if (drainedThisRun % 100 == 0) {
      Serial.printf("[backlog] resent %lu · waiting %u\n", (unsigned long)drainedThisRun,
                    (unsigned)pendingQueue.pending());
    }
  }
  if (pendingQueue.empty()) {
    Serial.printf("[backlog] caught up: resent %lu · dropped %lu since boot\n", (unsigned long)drainedThisRun,
                  (unsigned long)pendingQueue.dropped());
    drainedThisRun = 0;
    ledFlashUntil = millis() + 80;
  }
}

void refreshDisplay(LinkState link) {
  ScreenInput in;
  in.deviceId = DEVICE_ID;
  in.link = link;
  in.pms = dustSensor.state();
  in.warmupLeftS = dustSensor.warmupLeftS();
  in.t = haveReading ? &lastReading : nullptr;
  display::show(in);
  shownLink = link;
}

// ไฟบนบอร์ดบอกสถานะ — ไม่ต้องต่อ serial ก็รู้ว่าค้างตรงไหน
//   กะพริบเร็ว (5 ครั้ง/วิ) = หา Wi-Fi
//   กะพริบช้า (1 ครั้ง/วิ)  = ได้ Wi-Fi แล้ว แต่ต่อ broker ไม่ติด
//   ติดค้าง ดับวูบทุก 10 วิ = ส่งข้อมูลปกติ (ดับวูบ = ส่งสำเร็จหนึ่งข้อความ)
void updateLed(bool wifiUp, bool mqttUp) {
  uint32_t now = millis();
  bool on;
  if (!wifiUp) {
    on = (now / 100) % 2;
  } else if (!mqttUp) {
    on = (now / 500) % 2;
  } else {
    on = (int32_t)(now - ledFlashUntil) >= 0;
  }
  digitalWrite(LED_PIN, on ? HIGH : LOW);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);  // ให้ serial monitor ทันจับบรรทัดแรก
  pinMode(LED_PIN, OUTPUT);

  Serial.println();
  Serial.println("========================================");
  Serial.printf("01-sensor-node v%s  device_id=%s\n", FW_VERSION, DEVICE_ID);
  Serial.printf("built %s %s · reset reason: %s\n", __DATE__, __TIME__, resetReasonText(esp_reset_reason()));
  Serial.printf("telemetry -> %s every %lus\n", TOPIC_TELEMETRY, PUBLISH_INTERVAL_MS / 1000);
  Serial.println("========================================");

  Wire.begin(I2C_SDA, I2C_SCL, I2C_HZ);
  envSensor.begin(Wire);
  display::begin(Wire, DEVICE_ID, FW_VERSION);  // จอใช้สาย I2C เดียวกับ BME280
  dustSensor.begin(Serial2, PMS_RX, PMS_TX);

  backlogOk = backlogStore.mount() && pendingQueue.begin();
  if (backlogOk) {
    Serial.printf("[backlog] %u readings waiting from before this boot\n", (unsigned)pendingQueue.pending());
  }

#if defined(HAS_WIFI_EAP) && HAS_WIFI_EAP
  net::begin(DEVICE_ID, WIFI_NETWORKS, sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]), &WIFI_EAP);
#else
  net::begin(DEVICE_ID, WIFI_NETWORKS, sizeof(WIFI_NETWORKS) / sizeof(WIFI_NETWORKS[0]), nullptr);
#endif
  mqtt_link::begin(DEVICE_ID, TOPIC_STATUS, BROKER_MDNS_HOST, BROKER_PORT);

  nextMeasureAt = millis() + 2000;  // ให้เซนเซอร์ตื่นเต็มที่ก่อนวัดครั้งแรก
}

void loop() {
  bool wifiUp = net::loop();
  if (net::takeReconnectedFlag()) mqtt_link::onWifiReconnected();
  mqtt_link::loop(wifiUp);
  dustSensor.poll();  // PMS5003 ส่งมาเองทุก ~1 วิ — ดูดออกจาก buffer ทุกรอบ ไม่ให้ล้น

  uint32_t now = millis();
  bool measured = false;
  if ((int32_t)(now - nextMeasureAt) >= 0) {
    // นับรอบถัดไปจากกำหนดเดิม ไม่ใช่จากตอนนี้ — จังหวะไม่ไหลช้าลงทีละนิด
    nextMeasureAt += PUBLISH_INTERVAL_MS;
    // ถ้าเพิ่งค้างนานเกินรอบ (เช่นหา Wi-Fi) ไม่ต้องส่งรัวชดเชย เริ่มนับใหม่จากตอนนี้
    if ((int32_t)(now - nextMeasureAt) >= 0) nextMeasureAt = now + PUBLISH_INTERVAL_MS;
    measureAndPublish();
    measured = true;
  }
  drainBacklog();

  bool mqttUp = mqtt_link::connected();
  LinkState link = !wifiUp ? LinkState::NoWifi : (!mqttUp ? LinkState::NoBroker : LinkState::Online);
  // วาดจอหลังวัดทุกรอบ และทันทีที่เน็ตหลุด/กลับ — ไม่วาดทุกรอบ loop (วาดหนึ่งครั้ง ~25 ms)
  if (measured || link != shownLink) refreshDisplay(link);

  updateLed(wifiUp, mqttUp);

  if (mqtt_link::shouldRestart()) {
    Serial.printf("[main] no broker for %lu min -- restarting as last resort\n",
                  RESTART_AFTER_OFFLINE_MS / 60000);
    delay(100);
    ESP.restart();
  }

  delay(10);  // ให้ task อื่น (Wi-Fi, idle/watchdog) ได้ CPU บ้าง
}
