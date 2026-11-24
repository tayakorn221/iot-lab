# tools/

| สคริปต์ | ทำอะไร | สถานะ |
|---|---|---|
| `lab.ps1` | คำสั่งรวมบน Windows: `up` · `ingest` · `dashboard [-Lan]` · `status` · `report` · `mac` · `flash` · `monitor` · `test` · `down` — วิธีใช้ทีละสถานการณ์ใน [`../docs/RUNBOOK.md`](../docs/RUNBOOK.md) | ✅ |
| `lab_status.py` | สรุปค่าล่าสุดและอายุข้อมูลของแต่ละโหนด (ที่ `lab.ps1 status` เรียก · อ่านฐานอย่างเดียว) | ✅ |
| `fake-node.py` | โหนดจำลอง ส่ง payload ตาม contract — ทดสอบ ingest/dashboard ได้ก่อนบอร์ดมาถึง | ✅ |
| `seed-demo.py` | สร้างฐานตัวอย่างประวัติ 26 ชม. (2 โหนด มีช่วงหลุด) ผ่านโค้ด ingest — ดู dashboard ได้ทันที | ✅ |
| `completeness.py` | % ข้อมูลครบต่อโหนดในช่วงที่เลือก + ช่วงเงียบนานสุด + ช่องว่าง seq + สุขภาพบอร์ด (อ่านฐานอย่างเดียว) | ✅ |

test ของสคริปต์ในโฟลเดอร์นี้: `py -m pytest tools -q`

## fake-node.py
```bash
py tools/fake-node.py
```
ตัวเลือกที่ใช้บ่อย:
- `--device-id fake-02` เปิดหลายหน้าต่างคนละ id = จำลองหลายโหนด
- `--interval 1 --count 30` ส่งเร็วและหยุดเอง
- `--no-time` ส่ง `ts=0` เหมือนบอร์ดที่ยังไม่ได้เวลาจาก NTP
- `--bad-every 5` ทุกข้อความที่ 5 ส่ง payload ผิด ไว้ดูว่า ingest ทิ้งถูก

ปิดด้วย Ctrl+C = ประกาศ `offline` เอง · ฆ่าโปรเซสทิ้ง = broker ส่ง Last Will `offline` แทน

⚠️ สถานะ `offline` ค้างอยู่ใน broker ถาวร (retain) — เลิกใช้ id ไหนแล้วล้างด้วย
`docker exec iotlab-broker mosquitto_pub -t iotlab/v1/<id>/status -r -n` ไม่งั้นจะโผล่เป็นโหนดผีใน dashboard

## seed-demo.py
```bash
py tools/seed-demo.py --db platform/data/demo.sqlite
```
ต้องระบุ `--db` เสมอ และสคริปต์ไม่ยอมเขียนลงฐานจริง (`platform/data/iotlab.sqlite`) · รันซ้ำ = ลบฐานตัวอย่างเดิมแล้วสร้างใหม่

## completeness.py
```bash
py tools/completeness.py                    # 24 ชม.ล่าสุด ทุกโหนด จากฐานจริง
py tools/completeness.py --last 7d          # เกณฑ์ด่าน 2 (≥ 95%)
py tools/completeness.py --device node-01 --last 2h --gaps   # หลังทดสอบปิดเราเตอร์
py tools/completeness.py --since "2026-11-24 09:00" --until "2026-11-25 09:00"
```
- "ควรได้" = ความยาวช่วง ÷ `--interval` (ค่าเริ่ม 10 วิ) · โหนดที่เริ่มส่งกลางช่วงจะได้ % ต่ำ — เลือกช่วงให้ตรงกับที่ตั้งใจรัน
- "เงียบนานสุด" นับขอบต้น/ท้ายช่วงด้วย · "seq หาย / รีบูต" มาจากตาราง `seq_gap` ที่ ingest บันทึก (ฐานที่ ingest เวอร์ชันเก่าเขียนจะไม่มี)
- `--gaps` ไล่ทุกช่อง: เวลาก่อน/หลังช่อง · เงียบไปนานเท่าไหร่ · seq หายกี่อัน — ทดสอบปิดเราเตอร์ ดูช่องนี้แล้วเทียบกับเวลาที่เปิดเราเตอร์คืน
- เวลาที่พิมพ์และที่ใส่เป็นเวลาไทย · exit code 1 ถ้ามีโหนดต่ำกว่า `--target`
