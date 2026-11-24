# hosttest/

เทสต์ที่รันบนโน้ตบุ๊ก ไม่ต้องมีบอร์ด · ครอบเฉพาะโค้ดที่ไม่พึ่ง Arduino (ตอนนี้มีตัวแกะ frame PMS5003 `src/pms_frame.cpp`)
ส่วนที่คุยกับฮาร์ดแวร์ (`dust_sensor.cpp`: อุ่นเครื่อง 30 วิ · เฉลี่ยต่อรอบ · สายหลุด) ต้องตรวจบนบอร์ดจริงตามเช็กลิสต์ใน `../README.md` ข้อ 7

ไม่ได้ใช้ `pio test` เพราะต้องลง Unity และ env `native` เพิ่ม · ที่นี่ใช้ `main()` ธรรมดากับ `g++` ตัวไหนก็ได้

Windows ที่ไม่มี g++ ใช้ toolchain MinGW จาก registry ของ PlatformIO (ลงครั้งเดียว ~100 MB):

```bash
pio pkg install --global --tool "platformio/toolchain-gccmingw32"
```

รันจากโฟลเดอร์ `firmware/01-sensor-node` (`-static` กันปัญหาหา DLL ของ libstdc++ ไม่เจอ — ไม่ใส่จะจบเงียบ ๆ ด้วย exit 127):

```bash
~/.platformio/packages/toolchain-gccmingw32/bin/g++.exe -std=c++11 -Wall -Wextra -static -o ../../../_build/pms_frame_test.exe hosttest/pms_frame_test.cpp src/pms_frame.cpp && ../../../_build/pms_frame_test.exe
```

ผ่าน = บรรทัดเดียว `OK  all pms_frame tests passed` · ไม่ผ่าน = บรรทัด `FAIL ไฟล์:บรรทัด เงื่อนไข` แล้ว exit 1
