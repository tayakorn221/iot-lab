"""lab_status.py — สรุปสถานะของจริงจากฐาน: โหนดไหนออนไลน์ ข้อมูลล่าสุดเข้ามานานแค่ไหน ค่าล่าสุดเท่าไหร่

อ่านฐานอย่างเดียว · เรียกผ่าน `tools/lab.ps1 status` หรือ `py tools/lab_status.py --db <ไฟล์>`
"""

from __future__ import annotations

import argparse
import sqlite3
import sys
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

TH = timezone(timedelta(hours=7))
STALE_S = 60  # เท่ากับ dashboard: ออนไลน์แต่เงียบเกินนี้ = "เงียบ"


def age_text(seconds: float) -> str:
    s = int(seconds)
    if s < 120:
        return f"{s} วิ"
    if s < 7200:
        return f"{s // 60} นาที"
    if s < 172800:
        return f"{s // 3600} ชม."
    return f"{s // 86400} วัน"


def fmt(v, unit: str, digits: int = 1) -> str:
    return "-" if v is None else f"{v:.{digits}f}{unit}"


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--db", type=Path, required=True)
    a = p.parse_args()

    if not a.db.exists():
        print(f"ไม่มีฐาน {a.db} — ยังไม่เคยเปิด ingest หรือชี้ผิดที่")
        return 1
    db = sqlite3.connect(f"file:{a.db.resolve().as_posix()}?mode=ro", uri=True)
    now = time.time()
    status = dict(db.execute("SELECT device_id, status FROM device_status"))
    rows = db.execute(
        """SELECT t.device_id, t.received_at, t.seq, t.temp_c, t.rh_pct, t.pm25_ugm3
           FROM telemetry t
           JOIN (SELECT device_id, MAX(id) AS id FROM telemetry GROUP BY device_id) last
             ON t.id = last.id
           ORDER BY t.device_id"""
    ).fetchall()

    print(f"ฐาน: {a.db.resolve()}")
    if not rows:
        print("ยังไม่มีข้อมูลสักแถว")
        return 1
    print(f"{'โหนด':<10}{'สถานะ':<10}{'ล่าสุดเมื่อ':<14}{'seq':>6}  {'อุณหภูมิ':>9}{'ความชื้น':>9}{'PM2.5':>12}")
    for dev, received_at, seq, temp, rh, pm25 in rows:
        age = now - received_at
        st = status.get(dev, "?")
        if st == "online" and age > STALE_S:
            st = "เงียบ"
        when = datetime.fromtimestamp(received_at, TH).strftime("%d/%m %H:%M")
        pm = "-" if pm25 is None else f"{pm25:.0f} µg/m³"
        print(
            f"{dev:<10}{st:<10}{age_text(age) + ' ก่อน':<14}{seq:>6}  "
            f"{fmt(temp, '°C'):>9}{fmt(rh, '%'):>9}{pm:>12}   ({when})"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
