from datetime import date, timedelta
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import time
import unittest

from pc.cleanup_sensor_logs import RETENTION_SECONDS, cleanup


@unittest.skipUnless(os.name == "nt", "Windows file-sharing semantics")
class SensorLogCleanupTests(unittest.TestCase):
    def test_only_closed_expired_logs_in_the_dedicated_folder_are_removed(self):
        now = int(time.time())
        old = now - RETENTION_SECONDS - 60
        cutoff = now - RETENTION_SECONDS
        old_date = date.fromtimestamp(old)
        today = date.fromtimestamp(now)
        with TemporaryDirectory() as temp:
            root = Path(temp)
            logs = root / "lhm"
            logs.mkdir()

            def write_file(path, stamp):
                path.write_text("test\n", encoding="ascii")
                os.utime(path, (stamp, stamp))
                return path

            expired = write_file(logs / f"LibreHardwareMonitorLog-{old_date}.csv", old)
            today_log = write_file(logs / f"LibreHardwareMonitorLog-{today}.csv", old)
            boundary = write_file(logs / f"LibreHardwareMonitorLog-{old_date}-1.csv", cutoff)
            updated = write_file(logs / f"LibreHardwareMonitorLog-{old_date}-2.csv", now)
            busy = write_file(logs / f"LibreHardwareMonitorLog-{old_date}-3.csv", old)
            other = write_file(logs / f"DifferentLog-{old_date}.csv", old)
            invalid_name = write_file(logs / "LibreHardwareMonitorLog-2000-02-31.csv", old)
            fake_dir = logs / f"LibreHardwareMonitorLog-{old_date}-4.csv"
            fake_dir.mkdir()
            nested = write_file(fake_dir / f"LibreHardwareMonitorLog-{old_date}.csv", old)
            outside = write_file(root / f"LibreHardwareMonitorLog-{old_date - timedelta(days=1)}.csv", old)
            alias = logs / f"LibreHardwareMonitorLog-{old_date}-5.csv"
            os.link(outside, alias)

            with busy.open("ab"):
                self.assertEqual(cleanup(logs, now_ns=now * 1_000_000_000), 1)
                self.assertFalse(expired.exists())
                for kept in (today_log, boundary, updated, busy, other, invalid_name, fake_dir,
                             nested, alias, outside):
                    self.assertTrue(kept.exists(), kept.name)

            self.assertEqual(cleanup(logs, now_ns=now * 1_000_000_000), 1)
            self.assertFalse(busy.exists())
            self.assertEqual(cleanup(logs, now_ns=now * 1_000_000_000), 0)
