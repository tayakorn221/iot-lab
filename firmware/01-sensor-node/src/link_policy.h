// link_policy.h — ส่วน "ตัดสินใจ" ของการต่อ Wi-Fi และ MQTT ใหม่ แยกออกมาให้ทดสอบบนโน้ตบุ๊กได้
//
// ไฟล์นี้ไม่พึ่ง Arduino: ไม่เรียก millis() ไม่แตะ WiFi/MQTT — รับเวลา (ms) กับเหตุการณ์เข้ามา
// แล้วบอกว่า "ถึงเวลาลองหรือยัง / ลองทางไหน / รอเท่าไหร่ / ควรรีบูตไหม"
// net.cpp กับ mqtt_link.cpp เป็นคนลงมือ (สแกน, ต่อ, พิมพ์ log) ตามที่ไฟล์นี้ตัดสิน
//
// ทดสอบ:  pio test -e native   (test/test_link_policy/)
#pragma once

#include <stdint.h>

namespace link_policy {

// ถึงกำหนดแล้วหรือยัง · ทนตอน millis() วนกลับ 0 (ทุก ~49.7 วัน) เพราะเทียบผลต่างแบบมีเครื่องหมาย
inline bool reached(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }

// ---------- Wi-Fi: หลุดแล้วสแกนหาใหม่ทุก retryMs ----------
//
// ใช้ใน net::loop():
//   if (!up && w.dueForAttempt(now)) { if (w.beginAttempt()) log "lost"; up = connectBest(); w.endAttempt(millis()); }
//   if (w.observe(up)) → เพิ่งต่อติด (ตั้ง flag ให้ mqtt_link ล้าง IP broker เดิม)
class WifiRetry {
 public:
  explicit WifiRetry(uint32_t retryMs) : retryMs_(retryMs) {}

  // ยังไม่ได้ต่อ — รอบนี้ควรลองหรือยัง (ครั้งแรกลองทันที · ต่อจากนั้นห่างกันอย่างน้อย retryMs นับจากลองเสร็จ)
  bool dueForAttempt(uint32_t now) const { return !triedOnce_ || now - lastTry_ >= retryMs_; }

  // กำลังจะลองต่อ · คืน true ถ้าก่อนหน้านี้ต่ออยู่ (= เพิ่งหลุด ไว้พิมพ์ "lost")
  bool beginAttempt() {
    triedOnce_ = true;
    bool lost = wasUp_;
    wasUp_ = false;
    return lost;
  }

  // ลองเสร็จแล้ว (ติดหรือไม่ติดก็ตาม) · now = เวลาหลังลองเสร็จ เพราะการลองค้างได้หลายวินาที
  void endAttempt(uint32_t now) { lastTry_ = now; }

  // แจ้งสถานะทุกรอบ · คืน true ครั้งเดียวตอนเปลี่ยนจาก "ไม่ได้ต่อ" เป็น "ต่ออยู่"
  bool observe(bool up) {
    if (up && !wasUp_) {
      wasUp_ = true;
      return true;
    }
    return false;
  }

  bool wasUp() const { return wasUp_; }

 private:
  uint32_t retryMs_;
  uint32_t lastTry_ = 0;
  bool triedOnce_ = false;
  bool wasUp_ = false;
};

// ---------- MQTT: หา broker ทางไหน ----------
enum class BrokerSource : uint8_t { None, Cached, Mdns, Fallback };

// ลองแหล่งแรกก่อน · ถ้าแหล่งแรกไม่ได้ IP (mDNS ไม่ตอบ) ค่อยใช้แหล่งที่สอง
struct ResolvePlan {
  BrokerSource first;
  BrokerSource second;
};

// hasCached   = มี IP ที่ต่อติดล่าสุดจำไว้
// hasMdns     = ตั้งชื่อ mDNS ของ broker ไว้
// hasFallback = Wi-Fi ชุดนี้มี IP สำรองของ broker
// failCount   = ต่อพลาดติดกันกี่ครั้งแล้ว — สลับ mDNS กับ IP สำรอง (คู่ = mDNS ก่อน · คี่ = IP สำรอง)
//               เผื่อ mDNS ได้ IP ที่ต่อไม่ติด (เช่นเครื่อง broker มีหลายการ์ดเครือข่าย)
ResolvePlan planResolve(bool hasCached, bool hasMdns, bool hasFallback, uint32_t failCount);

// ---------- MQTT: เว้นระยะต่อใหม่ + ทางหนีสุดท้าย (รีบูต) ----------
//
// เว้นระยะ min → ×2 → ... → เพดาน max (ค่าจริง 2 → 4 → 8 → 15 → 15 วินาที)
// ต่อติดหรือ Wi-Fi เพิ่งกลับมา = เริ่มนับจาก min ใหม่ และ (กรณี Wi-Fi) ลองทันที
// ไม่ได้ต่อ broker นานเกิน restartAfterMs → shouldRestart() = true
class MqttReconnect {
 public:
  MqttReconnect(uint32_t minDelayMs, uint32_t maxDelayMs, uint32_t restartAfterMs)
      : minDelay_(minDelayMs), maxDelay_(maxDelayMs), restartAfter_(restartAfterMs), retryDelay_(minDelayMs) {}

  // ตอนบูต — นับเวลาออฟไลน์จากตอนนี้
  void begin(uint32_t now) { lastOnline_ = now; }

  bool due(uint32_t now) const { return reached(now, nextAttempt_); }

  void onConnected(uint32_t now) {
    failCount_ = 0;
    retryDelay_ = minDelay_;
    wasConnected_ = true;
    lastOnline_ = now;
  }

  // ลองแล้วไม่ติด (หาที่อยู่ไม่ได้ หรือ connect ไม่ผ่าน)
  void onAttemptFailed() { failCount_++; }

  // ตั้งเวลาลองครั้งถัดไป · คืนระยะรอที่ใช้ (ไว้พิมพ์ log) แล้วขยายระยะรอบหน้า
  uint32_t scheduleRetry(uint32_t now) {
    uint32_t d = retryDelay_;
    nextAttempt_ = now + d;
    retryDelay_ = d * 2 < maxDelay_ ? d * 2 : maxDelay_;
    return d;
  }

  // Wi-Fi เพิ่งต่อใหม่ — อาจย้ายเครือข่าย · ลืมประวัติพลาด แล้วลองทันที
  void onWifiReconnected(uint32_t now) {
    failCount_ = 0;
    retryDelay_ = minDelay_;
    nextAttempt_ = now;
  }

  // Wi-Fi หาย · คืน true ถ้าก่อนหน้านี้ต่อ broker อยู่ (ต้องตัด TCP ทิ้ง)
  bool onWifiLost() {
    bool was = wasConnected_;
    wasConnected_ = false;
    return was;
  }

  // broker หลุดทั้งที่ Wi-Fi ยังอยู่ · คืน true ถ้าเพิ่งหลุด (ไม่ใช่หลุดค้างมาแล้ว) แล้วลองใหม่ทันที
  bool onConnectionLost(uint32_t now) {
    if (!wasConnected_) return false;
    wasConnected_ = false;
    nextAttempt_ = now;
    return true;
  }

  // ยังต่อ broker อยู่ — เรียกทุกรอบ
  void onStillConnected(uint32_t now) { lastOnline_ = now; }

  bool shouldRestart(uint32_t now) const { return now - lastOnline_ > restartAfter_; }

  uint32_t failCount() const { return failCount_; }
  uint32_t lastOnlineAt() const { return lastOnline_; }
  uint32_t nextAttemptAt() const { return nextAttempt_; }

 private:
  uint32_t minDelay_;
  uint32_t maxDelay_;
  uint32_t restartAfter_;
  uint32_t retryDelay_;
  uint32_t nextAttempt_ = 0;
  uint32_t failCount_ = 0;
  uint32_t lastOnline_ = 0;
  bool wasConnected_ = false;
};

}  // namespace link_policy
