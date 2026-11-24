"""ทดสอบ completeness.summarize() — สร้างฐานผ่านโค้ด ingest จริง (seq_gap ถูกบันทึกแบบเดียวกับของจริง)

รัน:  py -m pytest tools -q
"""

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "platform" / "ingest"))
from completeness import summarize  # noqa: E402
from ingest import Ingest, open_db  # noqa: E402

T0 = 1_793_900_000  # หารด้วย 10 ลงตัว


def feed(ing: Ingest, device: str, seqs_ts: list[tuple[int, int]], **extra) -> None:
    for seq, ts in seqs_ts:
        payload = json.dumps({"ts": ts, "seq": seq, **extra}).encode()
        ing.handle(f"iotlab/v1/{device}/telemetry", payload, ts)


def test_full_hour_is_100_percent(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    feed(Ingest(db), "node-01", [(i + 1, T0 + i * 10) for i in range(360)])
    [r] = summarize(db, T0, T0 + 3600, 10)
    assert (r.expected, r.received, r.pct) == (360, 360, 100.0)
    assert r.longest_silence == 10 and r.gaps == []


def test_router_off_5_min_shows_up_as_gap(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    rows = [(i + 1, T0 + i * 10) for i in range(360)]
    lost = set(range(60, 90))  # หาย 30 ข้อความ = 5 นาที
    feed(Ingest(db), "node-01", [r for r in rows if r[0] - 1 not in lost], rssi_dbm=-60, heap_min_free=190000)
    [r] = summarize(db, T0, T0 + 3600, 10)
    assert r.received == 330
    assert round(r.pct, 2) == 91.67
    assert r.missing_seq == 30 and r.resets == 0
    assert r.longest_silence == 310  # แถวก่อนช่อง → แถวหลังช่อง
    assert r.silence_from == T0 + 59 * 10
    assert (r.rssi_min, r.heap_min_low) == (-60, 190000)


def test_reboot_counted_and_edges_counted_as_silence(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    feed(ing, "node-02", [(100 + i, T0 + 600 + i * 10) for i in range(10)])  # เริ่มส่งช้าไป 10 นาที
    feed(ing, "node-02", [(1 + i, T0 + 800 + i * 10) for i in range(5)])  # รีบูต seq เริ่มใหม่
    [r] = summarize(db, T0, T0 + 1200, 10)
    assert r.resets == 1 and r.missing_seq == 0
    assert r.longest_silence == 600 and r.silence_from == T0  # ขอบต้นช่วงก็นับเป็นความเงียบ
    assert r.received == 15


def test_device_filter_and_window(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    feed(ing, "node-01", [(i + 1, T0 + i * 10) for i in range(100)])
    feed(ing, "node-02", [(i + 1, T0 + i * 10) for i in range(100)])
    reports = summarize(db, T0 + 500, T0 + 1000, 10, device="node-02")
    assert [r.device_id for r in reports] == ["node-02"]
    assert reports[0].received == 50 and reports[0].expected == 50
