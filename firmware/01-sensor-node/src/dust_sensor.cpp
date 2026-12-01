#include "dust_sensor.h"

#include <Arduino.h>

#include "config.h"

namespace {

// หาร sum/n แบบปัดเศษ ไม่ปัดทิ้ง
int roundedMean(uint32_t sum, uint32_t n) { return (int)((sum + n / 2) / n); }

}  // namespace

void DustSensor::begin(HardwareSerial& port, int rxPin, int txPin) {
  port_ = &port;
  // buffer ตั้งต้น 256 byte ≈ 0.27 วิที่ 9600 bps · ขยายเผื่อ loop() ติดหา Wi-Fi/broker หลายวินาที
  // (ค้างนานกว่านี้ byte ล้นทิ้ง → frame ที่ขาดถูกตีตกด้วย checksum แล้วกลับเข้าจังหวะเอง)
  port_->setRxBufferSize(PMS_RX_BUFFER);
  port_->begin(9600, SERIAL_8N1, rxPin, txPin);
  Serial.printf("[dust] PMS5003 on UART2 (ESP32 RX=GPIO%d <- PMS TX) -- waiting for frames\n", rxPin);
}

void DustSensor::poll() {
  if (port_ == nullptr) return;
  uint32_t now = millis();
  while (port_->available() > 0) {
    if (parser_.feed((uint8_t)port_->read())) onFrame(parser_.reading(), now);
  }

  if (alive_ && now - lastFrameAt_ > PMS_LOST_MS) {
    Serial.printf("[dust] lost (no frame for %lus) -- check PMS 5V/TX wires, sending without pm*\n",
                  PMS_LOST_MS / 1000);
    alive_ = false;
    warm_ = false;
    sum1_ = sum25_ = sum10_ = n_ = 0;
  }
}

void DustSensor::onFrame(const PmsReading& r, uint32_t now) {
  lastFrameAt_ = now;
  if (!alive_) {
    // frame แรกหลังบูต หรือหลังสายหลุด — ไฟอาจเพิ่งกลับมา พัดลมเพิ่งหมุน นับอุ่นเครื่องใหม่
    alive_ = true;
    everAlive_ = true;
    warm_ = false;
    aliveSince_ = now;
    warnedNoFrames_ = false;
    Serial.printf("[dust] PMS5003 frames OK -- warming up %lus before sending pm*\n", PMS_WARMUP_MS / 1000);
  }
  if (!warm_) {
    if (now - aliveSince_ < PMS_WARMUP_MS) return;  // ช่วงพัดลมยังดูดอากาศไม่นิ่ง — ทิ้ง
    warm_ = true;
    Serial.println("[dust] warm-up done -- sending pm1/pm25/pm10");
  }
  sum1_ += r.pm1;
  sum25_ += r.pm25;
  sum10_ += r.pm10;
  ++n_;
}

void DustSensor::read(Telemetry& t) {
  if (port_ == nullptr) return;
  poll();  // เก็บ byte ที่ค้างล่าสุดก่อนสรุป

  uint32_t bad = parser_.badFrames();
  if (bad != badReported_) {
    Serial.printf("[dust] %lu bad frame(s) dropped (length/checksum/range)\n",
                  (unsigned long)(bad - badReported_));
    badReported_ = bad;
  }

  if (!alive_) {
    if (!warnedNoFrames_) {
      Serial.println("[dust] no PMS5003 frames -- not wired? (VCC=VIN 5V, GND, PMS TX -> GPIO16)");
      warnedNoFrames_ = true;
    }
    return;
  }
  if (n_ == 0) return;  // ยังอุ่นเครื่อง หรือรอบนี้ไม่มี frame ใหม่

  t.pm1_ugm3 = roundedMean(sum1_, n_);
  t.pm25_ugm3 = roundedMean(sum25_, n_);
  t.pm10_ugm3 = roundedMean(sum10_, n_);
  sum1_ = sum25_ = sum10_ = n_ = 0;
}

PmsState DustSensor::state() const {
  if (!alive_) return everAlive_ ? PmsState::Lost : PmsState::Absent;
  return warm_ ? PmsState::Ok : PmsState::Warming;
}

uint32_t DustSensor::warmupLeftS() const {
  if (!alive_ || warm_) return 0;
  uint32_t elapsed = millis() - aliveSince_;
  return elapsed >= PMS_WARMUP_MS ? 0 : (PMS_WARMUP_MS - elapsed + 999) / 1000;
}
