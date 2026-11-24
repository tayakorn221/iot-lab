"""completeness — ข้อมูลครบกี่ % ต่อโหนด ในช่วงเวลาที่เลือก (อ่าน SQLite อย่างเดียว ไม่เขียน)

นับ "จุดที่ควรได้" = ความยาวช่วง ÷ รอบส่ง (ค่าเริ่ม 10 วินาที ตาม ROADMAP ด่าน 1)
เทียบกับแถวที่อยู่ในฐานจริง · เกณฑ์ด่าน 2 คือ ≥ 95% ต่อเนื่อง 7 วัน

บอกเพิ่ม:
- ช่วงเงียบนานสุด (ดูจาก ts ของแถวที่ติดกัน รวมขอบต้น/ท้ายช่วง)
- ช่องว่างของ seq จากตาราง seq_gap (ingest 0.3+ บันทึกให้) — กี่ช่อง หายกี่ข้อความ บอร์ดรีบูตกี่ครั้ง
- สุขภาพบอร์ด ถ้าเฟิร์มแวร์ส่งมา: RSSI ต่ำสุด/เฉลี่ย · heap ว่างต่ำสุดตั้งแต่บูต ต้นช่วง → ท้ายช่วง (ลดเรื่อย ๆ = รั่ว)

ตัวอย่าง:
  py tools/completeness.py                                 # 24 ชม.ล่าสุด ทุกโหนด จากฐานจริง
  py tools/completeness.py --last 7d                       # เกณฑ์ด่าน 2
  py tools/completeness.py --since "2026-11-24 09:00" --until "2026-11-25 09:00" --gaps
  py tools/completeness.py --device node-01 --last 2h --gaps   # หลังทดสอบปิดเราเตอร์

เวลาที่พิมพ์และที่ใส่ใน --since/--until เป็นเวลาไทย (UTC+7)
exit code 1 ถ้ามีโหนดไหนต่ำกว่า --target — ใช้ใน script ได้
"""

from __future__ import annotations

import argparse
import re
import sqlite3
import sys
import time
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from pathlib import Path

DEFAULT_DB = Path(__file__).resolve().parent.parent / "platform" / "data" / "iotlab.sqlite"
TH = timezone(timedelta(hours=7))


@dataclass
class Gap:
    kind: str  # gap | reset
    seq_before: int
    seq_after: int
    missing: int
    ts_before: int
    ts_after: int


@dataclass
class DeviceReport:
    device_id: str
    expected: int
    received: int
    first_ts: int | None
    last_ts: int | None
    longest_silence: int  # วินาที
    silence_from: int  # ts ที่เริ่มเงียบ
    gaps: list[Gap] = field(default_factory=list)
    rssi_min: int | None = None
    rssi_avg: float | None = None
    heap_min_first: int | None = None
    heap_min_last: int | None = None
    heap_min_low: int | None = None

    @property
    def pct(self) -> float:
        return 100.0 if self.expected == 0 else min(100.0, 100.0 * self.received / self.expected)

    @property
    def missing_seq(self) -> int:
        return sum(g.missing for g in self.gaps if g.kind == "gap")

    @property
    def resets(self) -> int:
        return sum(1 for g in self.gaps if g.kind == "reset")


def _has(db: sqlite3.Connection, table: str, column: str | None = None) -> bool:
    cols = {r[1] for r in db.execute(f"PRAGMA table_info({table})")}
    return bool(cols) and (column is None or column in cols)


def summarize(db: sqlite3.Connection, start: int, end: int, interval: float,
              device: str | None = None) -> list[DeviceReport]:
    """สรุปช่วง [start, end) วินาที UTC · ทุกโหนดที่มีข้อมูลในช่วง (หรือเฉพาะ device)"""
    devices = [device] if device else [r[0] for r in db.execute(
        "SELECT DISTINCT device_id FROM telemetry WHERE ts >= ? AND ts < ? ORDER BY 1", (start, end))]
    has_gap_table = _has(db, "seq_gap")
    has_health = _has(db, "telemetry", "rssi_dbm")
    expected = int((end - start) // interval)

    reports = []
    for dev in devices:
        ts_list = [r[0] for r in db.execute(
            "SELECT ts FROM telemetry WHERE device_id = ? AND ts >= ? AND ts < ? ORDER BY ts", (dev, start, end))]
        # ช่วงเงียบ: รวมขอบต้น (start → แถวแรก) และขอบท้าย (แถวสุดท้าย → end)
        points = [start, *ts_list, end]
        longest, silence_from = 0, start
        for a, b in zip(points, points[1:]):
            if b - a > longest:
                longest, silence_from = b - a, a
        rep = DeviceReport(dev, expected, len(ts_list), ts_list[0] if ts_list else None,
                           ts_list[-1] if ts_list else None, longest, silence_from)

        if has_gap_table:
            rep.gaps = [Gap(*r) for r in db.execute(
                "SELECT kind, seq_before, seq_after, missing, ts_before, ts_after FROM seq_gap "
                "WHERE device_id = ? AND ts_after >= ? AND ts_after < ? ORDER BY ts_after", (dev, start, end))]

        if has_health:
            rssi_min, rssi_avg = db.execute(
                "SELECT MIN(rssi_dbm), AVG(rssi_dbm) FROM telemetry "
                "WHERE device_id = ? AND ts >= ? AND ts < ?", (dev, start, end)).fetchone()
            rep.rssi_min, rep.rssi_avg = rssi_min, rssi_avg
            heaps = [r[0] for r in db.execute(
                "SELECT heap_min_free FROM telemetry WHERE device_id = ? AND ts >= ? AND ts < ? "
                "AND heap_min_free IS NOT NULL ORDER BY ts", (dev, start, end))]
            if heaps:
                rep.heap_min_first, rep.heap_min_last, rep.heap_min_low = heaps[0], heaps[-1], min(heaps)
        reports.append(rep)
    return reports


# ---------- พิมพ์ผล ----------

def fmt_t(ts: int | None) -> str:
    return "-" if ts is None else datetime.fromtimestamp(ts, TH).strftime("%d/%m %H:%M:%S")


def fmt_dur(s: int) -> str:
    h, rem = divmod(int(s), 3600)
    m, sec = divmod(rem, 60)
    return f"{h}ชม. {m:02d}น." if h else f"{m}น. {sec:02d}วิ" if m else f"{sec}วิ"


def print_report(reports: list[DeviceReport], start: int, end: int, interval: float, target: float,
                 show_gaps: bool) -> None:
    print(f"ช่วง {fmt_t(start)} → {fmt_t(end)} (เวลาไทย) · ยาว {fmt_dur(end - start)} · "
          f"รอบส่ง {interval:g} วิ · เกณฑ์ {target:g}%")
    if not reports:
        print("ไม่มีข้อมูลของโหนดไหนในช่วงนี้")
        return
    print()
    print(f"{'โหนด':<12} {'ควรได้':>7} {'ได้':>7} {'ครบ':>7}  {'ผล':<4} {'เงียบนานสุด':<24} "
          f"{'seq หาย':>7} {'รีบูต':>5}")
    for r in reports:
        ok = "ผ่าน" if r.pct >= target else "ตก"
        silence = f"{fmt_dur(r.longest_silence)} @ {fmt_t(r.silence_from)}"
        print(f"{r.device_id:<12} {r.expected:>7} {r.received:>7} {r.pct:>6.1f}%  {ok:<4} {silence:<24} "
              f"{r.missing_seq:>7} {r.resets:>5}")
    for r in reports:
        notes = []
        if r.rssi_min is not None:
            notes.append(f"RSSI ต่ำสุด {r.rssi_min} dBm เฉลี่ย {r.rssi_avg:.0f} dBm")
        if r.heap_min_first is not None:
            notes.append(f"heap ว่างต่ำสุด {r.heap_min_first:,} → {r.heap_min_last:,} ไบต์ "
                         f"(ต่ำสุดในช่วง {r.heap_min_low:,})")
        if notes:
            print(f"  {r.device_id}: " + " · ".join(notes))
    if show_gaps:
        for r in reports:
            print(f"\nช่องว่าง seq ของ {r.device_id} ({len(r.gaps)} ช่อง)")
            for g in r.gaps:
                what = (f"หาย {g.missing} ข้อความ" if g.kind == "gap"
                        else f"บอร์ดรีบูต (seq {g.seq_before} → {g.seq_after}, หลังบูตหาย {g.missing})")
                print(f"  {fmt_t(g.ts_before)} → {fmt_t(g.ts_after)}  เงียบ {fmt_dur(g.ts_after - g.ts_before):<10}"
                      f"  seq {g.seq_before} → {g.seq_after}  {what}")


# ---------- อ่านอาร์กิวเมนต์ ----------

def parse_when(s: str) -> int:
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M", "%Y-%m-%d"):
        try:
            return int(datetime.strptime(s, fmt).replace(tzinfo=TH).timestamp())
        except ValueError:
            pass
    raise argparse.ArgumentTypeError(f"อ่านเวลาไม่ออก: {s!r} (ใช้ 'YYYY-MM-DD HH:MM' เวลาไทย)")


def parse_span(s: str) -> int:
    m = re.fullmatch(r"(\d+(?:\.\d+)?)([mhd])", s)
    if not m:
        raise argparse.ArgumentTypeError(f"ช่วงเวลาไม่ถูก: {s!r} (เช่น 90m · 24h · 7d)")
    return int(float(m.group(1)) * {"m": 60, "h": 3600, "d": 86400}[m.group(2)])


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--db", type=Path, default=DEFAULT_DB)
    p.add_argument("--last", type=parse_span, help="ช่วงย้อนหลังจากตอนนี้ (หรือจาก --until) เช่น 24h · 7d")
    p.add_argument("--since", type=parse_when, help="เริ่ม (เวลาไทย) 'YYYY-MM-DD HH:MM'")
    p.add_argument("--until", type=parse_when, help="จบ (เวลาไทย) · ค่าเริ่ม = ตอนนี้")
    p.add_argument("--device", help="เฉพาะโหนดนี้")
    p.add_argument("--interval", type=float, default=10.0, help="วินาทีต่อหนึ่งข้อความ (ค่าเริ่ม 10)")
    p.add_argument("--target", type=float, default=95.0, help="เกณฑ์ผ่าน %% (ค่าเริ่ม 95 ตามด่าน 2)")
    p.add_argument("--gaps", action="store_true", help="ไล่ทุกช่องว่าง seq ในช่วง")
    a = p.parse_args()

    if a.since is not None and a.last is not None:
        p.error("ใช้ --since หรือ --last อย่างใดอย่างหนึ่ง")
    end = a.until if a.until is not None else int(time.time())
    start = a.since if a.since is not None else end - (a.last or 24 * 3600)
    if start >= end:
        p.error("ช่วงเวลาว่าง (--since ต้องก่อน --until)")
    if not a.db.exists():
        p.error(f"ไม่พบฐาน {a.db}")

    db = sqlite3.connect(f"file:{a.db.resolve().as_posix()}?mode=ro", uri=True)  # อ่านอย่างเดียว ไม่ชน ingest
    reports = summarize(db, start, end, a.interval, a.device)
    print_report(reports, start, end, a.interval, a.target, a.gaps)
    if not _has(db, "seq_gap"):
        print("\n(ฐานนี้ยังไม่มีตาราง seq_gap — รัน ingest เวอร์ชันใหม่ก่อน ช่อง 'seq หาย/รีบูต' จึงจะมีค่า)")
    return 0 if reports and all(r.pct >= a.target for r in reports) else 1


if __name__ == "__main__":
    sys.exit(main())
