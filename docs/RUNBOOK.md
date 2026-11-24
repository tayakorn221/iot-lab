# RUNBOOK — เปิด ปิด เช็ก แฟลช แชร์

ทุกคำสั่งรันใน PowerShell จากโฟลเดอร์ repo (ที่มี `tools\lab.ps1`) · checkout ต้องอยู่บน `main`
ฐานข้อมูลจริงมีที่เดียว: `iot-lab\platform\data\iotlab.sqlite` — รันจาก worktree ใน `_work\` สคริปต์ก็ชี้ฐานนี้ให้เอง

ครั้งแรกบนเครื่องใหม่ ถ้า PowerShell ไม่ยอมรันสคริปต์ (`running scripts is disabled`):

```powershell
Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
```

## ภาพรวม

```
บอร์ด node-01 (BME280 + PMS5003)
   │ Wi-Fi · MQTT ทุก 10 วิ
   ▼
โน้ตบุ๊ก ── broker (Docker) ── ingest ── SQLite ── dashboard :8081 ── เบราว์เซอร์
             lab.ps1 up        lab.ps1 ingest       lab.ps1 dashboard
```

ปิด ingest = ข้อมูลไม่ลงฐาน (broker พักไว้ให้ระยะหนึ่ง) · ปิด dashboard = แค่ดูไม่ได้ ข้อมูลยังเข้า

## 1. เปิดระบบประจำวัน (3 หน้าต่าง)

1. เปิด Docker Desktop จาก Start menu รอไอคอนวาฬนิ่ง
2. หน้าต่างที่ 1 — เปิด broker (สั่งครั้งเดียว ไม่ค้าง):
   ```powershell
   .\tools\lab.ps1 up
   ```
3. หน้าต่างเดิม — เปิด ingest แล้ว**ปล่อยหน้าต่างนี้ค้างไว้**:
   ```powershell
   .\tools\lab.ps1 ingest
   ```
4. หน้าต่างที่ 2 — เปิด dashboard แล้วปล่อยค้างไว้ · เปิด http://127.0.0.1:8081
   ```powershell
   .\tools\lab.ps1 dashboard
   ```
5. เสียบ USB บอร์ด (หรืออะแดปเตอร์ 5V) — ภายใน ~1 นาทีการ์ด node-01 ขึ้นออนไลน์ · ค่า PM2.5 ขึ้นหลังพัดลมหมุนครบ 30 วิ

สคริปต์กันพลาดให้เอง: ingest ตัวที่สองจะไม่ยอมเปิดถ้ามีตัวแรกรันอยู่ (client id ชนกัน) · dashboard ไม่เปิดทับพอร์ตที่มีคนใช้

## 2. เช็กว่าทุกอย่างเดินอยู่ไหม

```powershell
.\tools\lab.ps1 status
```

อ่านแถว "ข้อมูลล่าสุด": node-01 ต้องเป็น `online` และ "ล่าสุดเมื่อ" ไม่เกิน ~20 วิ · ขึ้น `เงียบ` = ออนไลน์แต่ไม่มีข้อมูลเกิน 60 วิ

% ข้อมูลครบและทุกช่องว่าง (ใช้ตรวจเกณฑ์ด่าน 1 และด่าน 2):

```powershell
.\tools\lab.ps1 report -Last 24h
```

## 3. ปิดระบบ

1. หน้าต่าง dashboard และ ingest — กด `Ctrl+C`
2. หยุด broker (ไม่หยุดก็ได้ ตั้งให้ขึ้นเองตอนเปิด Docker):
   ```powershell
   .\tools\lab.ps1 down
   ```

## 4. แฟลชเฟิร์มแวร์

1. ปิดทุกหน้าต่างที่เปิด serial อยู่ (`monitor`) — พอร์ต COM เปิดได้ทีละโปรแกรม
2. ต้องมี `firmware\01-sensor-node\include\secrets.h` ใน repo ที่สั่ง (ไฟล์นี้ไม่อยู่ใน git — worktree ใหม่ต้องก๊อปมาเอง)
3. แฟลช — สคริปต์อ่าน MAC ก่อน ถ้าบอร์ดที่เสียบไม่ใช่ตัวที่สั่ง จะไม่แฟลช:
   ```powershell
   .\tools\lab.ps1 flash -Node node-01
   ```
4. ดู serial หลังแฟลช (`Ctrl+C` ปิด):
   ```powershell
   .\tools\lab.ps1 monitor
   ```

ไม่แน่ใจว่าเสียบบอร์ดไหนอยู่: `.\tools\lab.ps1 mac` · บอร์ดไม่ได้อยู่ COM5: เติม `-ComPort COM7`

## 5. ทดสอบด่าน 1 ที่เหลือ

**รันต่อเนื่อง 24 ชม.** — เปิดระบบตามข้อ 1 ทิ้งไว้ ห้ามปิดโน้ตบุ๊ก (ตั้ง Power ไม่ให้ sleep ตอนเสียบปลั๊ก) · ครบแล้ว:

```powershell
.\tools\lab.ps1 report -Last 24h
```

ช่องว่างในรายงานต้องตรงกับช่วงที่ตั้งใจตัดเท่านั้น — จดเวลาทุกครั้งที่ตั้งใจถอดหรือปิดอะไร

**ปิดเราเตอร์ 5 นาที (ใช้ hotspot มือถือแทน)**

1. ใส่ hotspot ใน `WIFI_NETWORKS` ของ `secrets.h` แล้วแฟลช (ข้อ 4) · โน้ตบุ๊กเกาะ hotspot เดียวกัน
2. จดเวลา แล้วปิด hotspot 5 นาที
3. เปิด hotspot คืน จดเวลาที่เปิด
4. ดูว่าข้อความแรกหลังเปิดคืนห่างจากเวลาที่จดไม่เกิน 60 วิ:
   ```powershell
   .\tools\lab.ps1 report -Last 30m
   ```

## 6. แชร์ให้เพื่อนดู (วงเดียวกัน)

เปิด dashboard แบบให้เครื่องอื่นเข้าได้ — สคริปต์พิมพ์ลิงก์ให้ส่งเพื่อน:

```powershell
.\tools\lab.ps1 dashboard -Lan
```

เพื่อนต้องอยู่ Wi-Fi วงเดียวกับโน้ตบุ๊ก · ถ้าเปิดไม่ขึ้น เกือบทุกครั้งคือ Windows Firewall บล็อก
เปิดพอร์ต 8081 ครั้งเดียว (PowerShell แบบ **Run as administrator**):

```powershell
New-NetFirewallRule -DisplayName "iot-lab dashboard 8081" -Direction Inbound -Protocol TCP -LocalPort 8081 -Action Allow -Profile Any -RemoteAddress LocalSubnet
```

`-RemoteAddress LocalSubnet` = รับเฉพาะเครื่องในวงเดียวกับโน้ตบุ๊ก · Windows ตั้ง Wi-Fi มหาลัยเป็น profile `Public` (เช็กด้วย `Get-NetConnectionProfile`) กฎนี้จึงใส่ `-Profile Any` เพื่อให้ครอบ โดยไม่ต้องเปลี่ยนวงมหาลัยเป็น Private
กฎนี้ยังอยู่เมื่อย้ายไป Wi-Fi ร้านกาแฟ — เลิกแชร์เมื่อไหร่ลบทิ้ง (ด้านล่าง)

เลิกแชร์: ปิดหน้าต่าง dashboard · ลบกฎ:

```powershell
Remove-NetFirewallRule -DisplayName "iot-lab dashboard 8081"
```

dashboard อ่านฐานแบบอ่านอย่างเดียว เพื่อนกดอะไรก็แก้ข้อมูลไม่ได้ · Wi-Fi มหาลัยอาจแยกวงตามตึก เพื่อนอยู่คนละตึกอาจเข้าไม่ถึง

## 7. เทสต์ที่ไม่ต้องใช้บอร์ด

```powershell
.\tools\lab.ps1 test
```

รัน pytest ของ ingest + tools และ `pio test -e native` ของเฟิร์มแวร์ (ต้องมี gcc ใน PATH — เปิด terminal ใหม่หลังลง WinLibs)
