"""fake-node — โหนดจำลองที่ทำตัวเหมือน ESP32 ตาม shared/mqtt-contract.md

ใช้ทดสอบ ingest และ dashboard ก่อนบอร์ดจริงมาถึง พฤติกรรมเลียนบอร์ดจริง:
- ตั้ง Last Will = offline (retain) · ต่อติดแล้วประกาศ online (retain)
- seq นับต่อกันตั้งแต่เปิด · ค่าเซนเซอร์เดินแบบสุ่มทีละนิด ไม่กระโดด
- หลุดจาก broker แล้วต่อกลับเอง (ข้อความ QoS 1 ระหว่างหลุดจะถูกพักไว้แล้วส่งตามทีหลัง)

ตัวอย่าง:
  py tools/fake-node.py                          # node fake-01 ส่งทุก 10 วินาที ไม่หยุด
  py tools/fake-node.py --device-id fake-02 --interval 1 --count 30
  py tools/fake-node.py --no-time                # ส่ง ts=0 เหมือนบอร์ดที่ยังไม่ได้เวลา NTP
  py tools/fake-node.py --bad-every 5            # ทุกข้อความที่ 5 ส่ง payload เสีย ไว้ดูว่า ingest ทิ้งถูก
  py tools/fake-node.py --pm                     # มีเซนเซอร์ฝุ่น PMS5003 ด้วย (ส่ง pm1/pm25/pm10)
  py tools/fake-node.py --no-health              # ไม่ส่ง field สุขภาพบอร์ด เหมือนเฟิร์มแวร์ 0.2.0

ส่ง field สุขภาพบอร์ดเป็นค่าเริ่ม (เหมือนเฟิร์มแวร์ 0.3.0+): uptime_s · heap_free · heap_min_free · rssi_dbm
"""

from __future__ import annotations

import argparse
import json
import random
import re
import sys
import time

import paho.mqtt.client as mqtt


def walk(value: float, step: float, lo: float, hi: float) -> float:
    return min(hi, max(lo, value + random.uniform(-step, step)))


def main() -> None:
    # Windows: ถ้า redirect ลงไฟล์ จะใช้ cp874 ซึ่งพิมพ์ ← ไม่ได้
    # line_buffering: เขียนลงไฟล์ทีละบรรทัด — โปรเซสโดนฆ่าแล้ว log ไม่หาย
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")  # argparse เขียน error ลงที่นี่
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", default="localhost")
    p.add_argument("--port", type=int, default=1883)
    p.add_argument("--device-id", default="fake-01")
    p.add_argument("--interval", type=float, default=10.0, help="วินาทีระหว่างข้อความ (ค่าเริ่ม 10 ตาม ROADMAP)")
    p.add_argument("--count", type=int, default=0, help="ส่งกี่ข้อความแล้วหยุด (0 = ไม่หยุด)")
    p.add_argument("--no-time", action="store_true", help="ส่ง ts=0 ทุกข้อความ")
    p.add_argument("--bad-every", type=int, default=0, help="ทุกข้อความที่ N ส่ง payload ผิด contract")
    p.add_argument("--pm", action="store_true", help="จำลองเซนเซอร์ฝุ่น — ส่ง pm1_ugm3 / pm25_ugm3 / pm10_ugm3")
    p.add_argument("--no-health", action="store_true",
                   help="ไม่ส่ง uptime_s / heap_free / heap_min_free / rssi_dbm (เหมือนเฟิร์มแวร์เก่า)")
    a = p.parse_args()

    if not re.fullmatch(r"[a-z0-9-]+", a.device_id):
        p.error("device-id ใช้ได้แค่ a-z 0-9 และ - (ตาม contract)")

    base = f"iotlab/v1/{a.device_id}"
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=a.device_id)
    client.will_set(f"{base}/status", "offline", qos=1, retain=True)
    client.reconnect_delay_set(min_delay=1, max_delay=30)

    def on_connect(c, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            print(f"ต่อ broker ไม่ได้: {reason_code}")
            return
        print(f"[{a.device_id}] ต่อ {a.host}:{a.port} แล้ว")
        c.publish(f"{base}/status", "online", qos=1, retain=True)

    def on_disconnect(c, userdata, flags, reason_code, properties):
        if reason_code != 0:
            print(f"[{a.device_id}] หลุด ({reason_code}) — กำลังต่อใหม่")

    client.on_connect = on_connect
    client.on_disconnect = on_disconnect
    client.connect_async(a.host, a.port, keepalive=30)
    client.loop_start()

    temp, rh, pres, pm25 = 27.0, 60.0, 1009.0, 20.0
    booted = time.monotonic()
    heap, heap_min, rssi = 210_000.0, 210_000, -62.0  # ใกล้ค่าที่ ESP32 + Wi-Fi + MQTT เห็นจริง
    seq = 0
    try:
        while a.count == 0 or seq < a.count:
            seq += 1
            temp = walk(temp, 0.15, 18, 40)
            rh = walk(rh, 0.5, 20, 95)
            pres = walk(pres, 0.1, 990, 1030)
            msg = {
                "ts": 0 if a.no_time else int(time.time()),
                "seq": seq,
                "temp_c": round(temp, 2),
                "rh_pct": round(rh, 1),
                "pres_hpa": round(pres, 1),
            }
            if a.pm:
                pm25 = walk(pm25, 1.5, 2, 150)
                # PMS5003 ส่งเป็นจำนวนเต็ม · PM1 ≤ PM2.5 ≤ PM10 เสมอ (ฝุ่นเล็กเป็นส่วนหนึ่งของฝุ่นใหญ่)
                msg["pm1_ugm3"] = round(pm25 * 0.7)
                msg["pm25_ugm3"] = round(pm25)
                msg["pm10_ugm3"] = round(pm25 * 1.3)
            if not a.no_health:
                heap = walk(heap, 1500, 180_000, 215_000)
                heap_min = min(heap_min, round(heap))  # ต่ำสุดตั้งแต่บูต — ไม่มีวันขึ้น
                rssi = walk(rssi, 1.5, -85, -45)
                msg["uptime_s"] = int(time.monotonic() - booted)
                msg["heap_free"] = round(heap)
                msg["heap_min_free"] = heap_min
                msg["rssi_dbm"] = round(rssi)
            if a.bad_every and seq % a.bad_every == 0:
                msg["temp_c"] = "27.4"  # สตริงแทนตัวเลข — ingest ต้องทิ้ง
                tag = "  ← จงใจผิด"
            else:
                tag = ""
            client.publish(f"{base}/telemetry", json.dumps(msg), qos=1)
            pm = f" pm25={msg['pm25_ugm3']}" if a.pm else ""
            print(f"[{a.device_id}] seq={seq} temp={msg['temp_c']} rh={msg['rh_pct']}{pm}{tag}")
            if a.count == 0 or seq < a.count:
                time.sleep(a.interval)
    except KeyboardInterrupt:
        pass
    finally:
        # ปิดแบบตั้งใจ Last Will จะไม่ทำงาน — ต้องประกาศ offline เอง
        client.publish(f"{base}/status", "offline", qos=1, retain=True).wait_for_publish(timeout=3)
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    main()
