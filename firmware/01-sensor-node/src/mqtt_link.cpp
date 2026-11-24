#include "mqtt_link.h"

#include <Arduino.h>
#include <MQTT.h>
#include <WiFi.h>

#include "config.h"
#include "link_policy.h"
#include "net.h"

namespace mqtt_link {
namespace {

using link_policy::BrokerSource;

WiFiClient tcp;
MQTTClient client(512);  // buffer 512 ไบต์ — payload เต็มทุก field ราว 220 ไบต์

const char* id = "";
const char* statusTopic = "";
const char* mdnsHost = "";
uint16_t port = 1883;

IPAddress brokerIp;  // IP ที่ต่อติดล่าสุด · 0.0.0.0 = ต้องหาใหม่
// ตัดสินว่าเมื่อไหร่ควรลองต่อ รอนานแค่ไหน และเมื่อไหร่ควรยอมรีบูต (ทดสอบบนโน้ตบุ๊กได้)
link_policy::MqttReconnect policy(MQTT_RETRY_MIN_MS, MQTT_RETRY_MAX_MS, RESTART_AFTER_OFFLINE_MS);

bool isSet(const IPAddress& ip) { return ip != IPAddress(0, 0, 0, 0); }

// หา IP ของ broker สำหรับความพยายามครั้งนี้ — ลำดับตาม link_policy::planResolve()
IPAddress resolve(const char** source) {
  const WifiNetwork* w = net::current();
  IPAddress fallback;
  bool hasFallback = w != nullptr && w->broker_ip[0] != '\0' && fallback.fromString(w->broker_ip);
  link_policy::ResolvePlan plan =
      link_policy::planResolve(isSet(brokerIp), mdnsHost[0] != '\0', hasFallback, policy.failCount());

  for (BrokerSource s : {plan.first, plan.second}) {
    switch (s) {
      case BrokerSource::Cached:
        *source = "cached";
        return brokerIp;
      case BrokerSource::Mdns: {
        IPAddress ip = net::mdnsLookup(mdnsHost);
        if (isSet(ip)) {
          *source = "mDNS";
          return ip;
        }
        Serial.printf("[mqtt] mDNS: %s.local not found\n", mdnsHost);
        break;  // ไปแหล่งที่สอง
      }
      case BrokerSource::Fallback:
        *source = "fallback IP";
        return fallback;
      case BrokerSource::None:
        return IPAddress();
    }
  }
  return IPAddress();
}

void tryConnect() {
  const char* source = "";
  IPAddress ip = resolve(&source);
  if (!isSet(ip)) {
    Serial.println("[mqtt] no broker address (mDNS failed, no fallback IP for this Wi-Fi)");
    policy.onAttemptFailed();
    return;
  }

  Serial.printf("[mqtt] connecting to %s:%u (%s) ...\n", ip.toString().c_str(), port, source);
  client.setHost(ip, port);
  // connect() ค้างได้ ~3 วิ (TCP timeout ของ WiFiClient) + MQTT_COMMAND_TIMEOUT_MS รอ CONNACK
  if (client.connect(id)) {
    brokerIp = ip;
    policy.onConnected(millis());
    // ประกาศ online แบบ retain — ใครเพิ่ง subscribe ก็เห็นสถานะล่าสุดทันที
    bool ok = client.publish(statusTopic, "online", true, 1);
    Serial.printf("[mqtt] connected · status online %s\n", ok ? "sent" : "FAILED");
    return;
  }

  Serial.printf("[mqtt] connect failed: err %d, return code %d\n", (int)client.lastError(),
                (int)client.returnCode());
  if (net::current() != nullptr && policy.failCount() == 0) {
    Serial.println("[mqtt] hint: Wi-Fi OK but broker unreachable -> broker down? firewall on port 1883?"
                   " guest Wi-Fi blocking devices from each other? captive portal?");
  }
  brokerIp = IPAddress();  // IP นี้ใช้ไม่ได้แล้ว รอบหน้าหาใหม่
  policy.onAttemptFailed();
  tcp.stop();
}

}  // namespace

void begin(const char* clientId, const char* statusTopic_, const char* mdnsHost_, uint16_t port_) {
  id = clientId;
  statusTopic = statusTopic_;
  mdnsHost = mdnsHost_;
  port = port_;
  policy.begin(millis());  // นับเวลาออฟไลน์จากตอนบูต

  client.begin(tcp);
  // Last Will: ถ้าบอร์ดหายไปเฉย ๆ (ไฟดับ, เน็ตหลุด) broker ประกาศ offline แทนให้
  client.setWill(statusTopic, "offline", true, 1);
  client.setKeepAlive(MQTT_KEEPALIVE_S);
  client.setTimeout(MQTT_COMMAND_TIMEOUT_MS);
  client.setCleanSession(true);
}

void onWifiReconnected() {
  brokerIp = IPAddress();
  policy.onWifiReconnected(millis());  // ต่อ broker ทันที — สำคัญกับเกณฑ์ "กลับมาส่งเองใน 60 วินาที"
}

void loop(bool wifiUp) {
  if (!wifiUp) {
    if (policy.onWifiLost()) {
      // Wi-Fi หาย แต่ TCP ยังคิดว่าต่ออยู่ — ตัดทิ้งเลย ไม่ต้องรอ keepalive หมดเวลา
      // ห้ามใช้ client.disconnect(): มันส่ง DISCONNECT ซึ่งสั่ง broker ไม่ให้ประกาศ Last Will
      Serial.println("[mqtt] Wi-Fi lost -> dropping MQTT session");
      tcp.stop();
    }
    return;
  }

  if (client.connected()) {
    client.loop();  // ส่ง PINGREQ ตามรอบ keepalive · ตรวจว่า broker ยังอยู่
    if (client.connected()) {
      policy.onStillConnected(millis());
      return;
    }
  }

  if (policy.onConnectionLost(millis())) {
    Serial.printf("[mqtt] lost connection (err %d) -- reconnecting\n", (int)client.lastError());
    tcp.stop();
  }

  if (!policy.due(millis())) return;

  tryConnect();
  if (!client.connected()) {
    uint32_t wait = policy.scheduleRetry(millis());
    Serial.printf("[mqtt] retry in %lus\n", wait / 1000);
  }
}

bool connected() { return client.connected(); }

bool publish(const char* topic, const char* payload) {
  if (!client.connected()) return false;
  bool ok = client.publish(topic, payload, false, 1);
  if (!ok) {
    // ไม่ได้ PUBACK = เส้นทางมีปัญหา · ตัดแล้วให้ loop() ต่อใหม่ แทนที่จะรอ keepalive
    Serial.printf("[mqtt] publish failed (err %d) -- dropping connection\n", (int)client.lastError());
    tcp.stop();
  }
  return ok;
}

bool shouldRestart() { return policy.shouldRestart(millis()); }

}  // namespace mqtt_link
