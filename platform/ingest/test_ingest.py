"""ทดสอบส่วนเขียนฐานของ ingest.py — migrate ฐานเดิม · คอลัมน์สุขภาพบอร์ด · ตาราง seq_gap

ใช้ SQLite ใน tmp_path ไม่แตะ broker และไม่แตะฐานจริง
"""

import json
import sqlite3

from ingest import Ingest, open_db

T0 = 1_793_900_000

# schema ของฐานที่สร้างจาก ingest ก่อนเพิ่มคอลัมน์ฝุ่น/สุขภาพบอร์ด และก่อนมีตาราง seq_gap
OLD_SCHEMA = """
CREATE TABLE telemetry (
    id INTEGER PRIMARY KEY, device_id TEXT NOT NULL, ts INTEGER NOT NULL, ts_source TEXT NOT NULL,
    received_at INTEGER NOT NULL, seq INTEGER NOT NULL, temp_c REAL, rh_pct REAL, pres_hpa REAL,
    raw TEXT NOT NULL
);
CREATE TABLE device_status (device_id TEXT PRIMARY KEY, status TEXT NOT NULL, updated_at INTEGER NOT NULL);
"""


def send(ing: Ingest, seq: int, ts: int, device: str = "node-01", **fields) -> None:
    payload = json.dumps({"ts": ts, "seq": seq, "temp_c": 27.0, **fields}).encode()
    ing.handle(f"iotlab/v1/{device}/telemetry", payload, ts + 1)


def gaps(db: sqlite3.Connection) -> list[tuple]:
    return db.execute(
        "SELECT device_id, kind, seq_before, seq_after, missing, ts_before, ts_after FROM seq_gap ORDER BY id"
    ).fetchall()


def test_migrate_old_db_keeps_rows(tmp_path):
    path = tmp_path / "old.sqlite"
    old = sqlite3.connect(path)
    old.executescript(OLD_SCHEMA)
    old.execute("INSERT INTO telemetry (device_id, ts, ts_source, received_at, seq, temp_c, raw) "
                "VALUES ('node-01', ?, 'device', ?, 7, 26.5, '{}')", (T0, T0))
    old.commit()
    old.close()

    db = open_db(path)
    cols = {r[1] for r in db.execute("PRAGMA table_info(telemetry)")}
    assert {"pm25_ugm3", "uptime_s", "heap_free", "heap_min_free", "rssi_dbm"} <= cols
    assert db.execute("SELECT seq, temp_c, uptime_s FROM telemetry").fetchall() == [(7, 26.5, None)]
    assert gaps(db) == []  # ตาราง seq_gap ถูกสร้างให้ฐานเดิม

    # เปิดซ้ำต้องไม่พัง (ALTER ซ้ำ = error)
    db.close()
    open_db(path).close()


def test_health_fields_saved(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    send(Ingest(db), 1, T0, uptime_s=3600, heap_free=201344, heap_min_free=187200, rssi_dbm=-67)
    row = db.execute("SELECT uptime_s, heap_free, heap_min_free, rssi_dbm FROM telemetry").fetchone()
    assert row == (3600, 201344, 187200, -67)


def test_old_firmware_row_has_null_health(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    send(Ingest(db), 1, T0)
    assert db.execute("SELECT uptime_s, rssi_dbm FROM telemetry").fetchone() == (None, None)


def test_gap_recorded(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    send(ing, 1, T0)
    send(ing, 2, T0 + 10)
    send(ing, 33, T0 + 320)  # ปิดเราเตอร์ ~5 นาที — หาย seq 3..32
    send(ing, 34, T0 + 330)
    assert gaps(db) == [("node-01", "gap", 2, 33, 30, T0 + 10, T0 + 320)]


def test_reset_recorded(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    send(ing, 500, T0)
    send(ing, 3, T0 + 40)  # บอร์ดรีบูต · seq 1-2 หลังบูตไม่ถึง
    assert gaps(db) == [("node-01", "reset", 500, 3, 2, T0, T0 + 40)]


def test_duplicate_does_not_create_gap(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    send(ing, 1, T0)
    send(ing, 1, T0)  # QoS 1 ส่งซ้ำ — unique index กันไว้
    send(ing, 2, T0 + 10)
    assert gaps(db) == []
    assert db.execute("SELECT COUNT(*) FROM telemetry").fetchone() == (2,)


def test_ts_zero_resend_is_not_a_reset(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    ing.handle("iotlab/v1/node-01/telemetry", b'{"ts":0,"seq":4}', T0)
    ing.handle("iotlab/v1/node-01/telemetry", b'{"ts":0,"seq":4}', T0 + 2)  # ซ้ำ แต่ ts ที่ ingest เติมต่างกัน
    assert gaps(db) == []


def test_gaps_tracked_per_device(tmp_path):
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    send(ing, 1, T0, device="node-01")
    send(ing, 1, T0, device="node-02")
    send(ing, 2, T0 + 10, device="node-01")
    send(ing, 5, T0 + 40, device="node-02")
    assert gaps(db) == [("node-02", "gap", 1, 5, 3, T0, T0 + 40)]


def test_gap_across_ingest_restart(tmp_path):
    """ingest ดับแล้วรันใหม่ — ยังรู้ seq ล่าสุดจากฐาน จึงจับช่องว่างข้ามช่วงที่ ingest ดับได้"""
    path = tmp_path / "t.sqlite"
    db = open_db(path)
    send(Ingest(db), 10, T0)
    db.close()

    db = open_db(path)
    send(Ingest(db), 15, T0 + 50)
    assert gaps(db) == [("node-01", "gap", 10, 15, 4, T0, T0 + 50)]


def test_backfill_burst_lands_at_measured_time(tmp_path):
    """บอร์ดเก็บค่าไว้ตอน broker ดับ แล้วส่งตามทีหลังรวดเดียว (firmware v0.6.0 src/backlog.h)"""
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    send(ing, 1, T0)
    arrived = T0 + 3600  # ทั้งชั่วโมงไหลเข้ามาในวินาทีเดียว
    for seq in range(2, 362):
        payload = json.dumps({"ts": T0 + (seq - 1) * 10, "seq": seq, "temp_c": 27.0}).encode()
        ing.handle("iotlab/v1/node-01/telemetry", payload, arrived)
    assert gaps(db) == []
    rows = db.execute("SELECT MIN(ts), MAX(ts), COUNT(*), MIN(ts_source) FROM telemetry").fetchone()
    assert rows == (T0, T0 + 3600, 361, "device")  # กราฟใช้ ts = เวลาวัด ไม่ใช่เวลาที่รับ


def test_backlog_resent_after_reboot_is_deduped(tmp_path):
    """บอร์ดรีบูตกลางการไล่ส่ง → ส่งไฟล์นั้นซ้ำตั้งแต่ต้น แล้วต่อด้วย seq ของรอบบูตใหม่"""
    db = open_db(tmp_path / "t.sqlite")
    ing = Ingest(db)
    for seq in range(1, 6):
        send(ing, seq, T0 + seq * 10)
    for seq in range(1, 11):  # 1-5 ซ้ำ · 6-10 ใหม่
        send(ing, seq, T0 + seq * 10)
    send(ing, 1, T0 + 200)  # รอบบูตใหม่
    assert db.execute("SELECT COUNT(*) FROM telemetry").fetchone() == (11,)
    assert gaps(db) == [("node-01", "reset", 10, 1, 0, T0 + 100, T0 + 200)]
