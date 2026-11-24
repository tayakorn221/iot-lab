// dust_sensor.h — เซนเซอร์ฝุ่น Plantower PMS5003 ทาง UART (Serial2)
//
// เซนเซอร์ส่ง frame มาเองทุก ~1 วินาที เราแค่คอยเก็บ:
//   poll()  เรียกทุกรอบ loop() — ดูด byte ที่ค้างใน buffer ไปแกะ ไม่รอ ไม่ block
//   read()  เรียกตอนวัด (ทุก 10 วิ) — เติม pm*_ugm3 ด้วยค่าเฉลี่ยของ frame ที่เข้ามาตั้งแต่รอบก่อน
// ไม่เติม field (= ไม่ส่ง) เมื่อ: ยังไม่เคยได้ frame · 30 วิแรกหลังพัดลมเริ่มหมุน · ไม่มี frame ใหม่ในรอบนี้
// โหนดที่ไม่ได้ต่อ PMS5003 ก็ใช้เฟิร์มแวร์นี้ได้ — แค่ไม่มี pm* ในข้อความ (contract v1 อนุญาต)
#pragma once

#include <HardwareSerial.h>

#include "pms_frame.h"
#include "telemetry.h"

class DustSensor {
 public:
  void begin(HardwareSerial& port, int rxPin, int txPin);
  void poll();
  void read(Telemetry& t);

  PmsState state() const;
  uint32_t warmupLeftS() const;  // วินาทีที่เหลือก่อนส่งค่าได้ · 0 ถ้าไม่ได้อุ่นเครื่องอยู่

 private:
  void onFrame(const PmsReading& r, uint32_t now);

  HardwareSerial* port_ = nullptr;
  PmsParser parser_;

  bool everAlive_ = false;  // เคยได้ frame สักครั้งตั้งแต่บูต — แยก "ไม่ได้ต่อ" กับ "สายหลุดกลางทาง"
  bool alive_ = false;      // มี frame เข้ามาภายใน PMS_LOST_MS ล่าสุด
  bool warm_ = false;       // พ้นช่วงอุ่นเครื่องแล้ว
  uint32_t aliveSince_ = 0; // เวลาที่ frame แรกของรอบนี้เข้ามา (ใช้แทนเวลาที่พัดลมเริ่มหมุน)
  uint32_t lastFrameAt_ = 0;

  // สะสมไว้เฉลี่ยตอน read()
  uint32_t sum1_ = 0, sum25_ = 0, sum10_ = 0, n_ = 0;

  uint32_t badReported_ = 0;
  bool warnedNoFrames_ = false;
};
