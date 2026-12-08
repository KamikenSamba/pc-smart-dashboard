import json
import subprocess
import tempfile
import unittest
from datetime import datetime
from pathlib import Path
from threading import Event
from types import SimpleNamespace
from unittest.mock import Mock, patch

from pc import hardware_sensors, monitor


class HardwareSensorTests(unittest.TestCase):
    def test_sensor_groups_expire_independently_without_changing_cpu_ram(self):
        clock = Mock(return_value=hardware_sensors.SensorTime(20, 10))
        readings = hardware_sensors.HardwareSensors(clock=clock)
        readings._gpu = hardware_sensors.SensorReading(clock(), {
            "gpu": 72, "gpu_temp": 43, "vram_used": 1000, "vram_total": 8000
        })
        readings._cpu = hardware_sensors.SensorReading(clock(), {"cpu_temp": 58})

        clock.return_value = hardware_sensors.SensorTime(22.99, 12.99)
        self.assertEqual(readings.snapshot(), {"gpu": 72, "gpu_temp": 43, "vram_used": 1000,
                                               "vram_total": 8000, "cpu_temp": 58})
        clock.return_value = hardware_sensors.SensorTime(23, 13)
        self.assertEqual(readings.snapshot(), {"cpu_temp": 58})
        clock.return_value = hardware_sensors.SensorTime(32, 22)
        with patch.object(monitor.psutil, "cpu_percent", return_value=25), \
                patch.object(monitor.psutil, "virtual_memory", return_value=SimpleNamespace(percent=35)):
            self.assertEqual(json.loads(monitor.sample_frame(None, readings)), {"cpu": 25, "ram": 35})

    def test_short_suspend_invalidates_both_caches_until_fresh_queries(self):
        clock = Mock(return_value=hardware_sensors.SensorTime(20, 10))
        readings = hardware_sensors.HardwareSensors(clock=clock)
        readings._cpu = hardware_sensors.SensorReading(clock(), {"cpu_temp": 58})
        with patch.object(hardware_sensors, "read_sensor", side_effect=[{"gpu": 72, "gpu_temp": 43}, {"gpu": 1}]):
            readings._gpu = readings._query_gpu(())
            clock.return_value = hardware_sensors.SensorTime(22, 11)
            self.assertFalse(readings.snapshot())
            readings._gpu = readings._query_gpu(())
            self.assertEqual(readings.snapshot(), {"gpu": 1})

    def test_query_spanning_suspend_cannot_republish_old_data(self):
        clock = Mock(side_effect=[
            hardware_sensors.SensorTime(10, 10), hardware_sensors.SensorTime(11.2, 10.2)
        ])
        readings = hardware_sensors.HardwareSensors(clock=clock)
        with patch.object(hardware_sensors, "read_sensor", return_value={"gpu_temp": 78}):
            self.assertIsNone(readings._query_gpu(()))

    def test_nvidia_fields_and_unavailable_values(self):
        self.assertEqual(
            hardware_sensors.parse_gpu("0, 44.12, 0, 8192\r\n"),
            {"gpu": 0, "gpu_temp": 44.12, "vram_used": 0, "vram_total": 8192},
        )
        self.assertEqual(hardware_sensors.parse_gpu("100, [N/A], 9000, 8192"), {"gpu": 100})
        self.assertEqual(hardware_sensors.parse_gpu("nan, 999, 1.5, 8192"), {})
        self.assertEqual(hardware_sensors.parse_gpu("20, 40, 100, [N/A]"), {"gpu": 20, "gpu_temp": 40})
        self.assertEqual(hardware_sensors.parse_gpu("unrecognized output"), {})

    def test_cpu_csv_uses_cpu_identifier_and_package_name_in_latest_complete_row(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            path = folder / "LibreHardwareMonitorLog-2026-12-08-1.csv"
            sample_time = datetime(2026, 12, 8, 10, 30, 5)
            path.write_bytes(
                b',/lpc/temperature/1,/intelcpu/0/temperature/1,/intelcpu/0/temperature/2\r\n'
                b'Time,"CPU Package","Core Average","CPU Package"\r\n'
                b'12/08/2026 10:30:04,45,50,62\r\n12/08/2026 10:30:05,46,51,62.125\r\n'
                b'12/08/2026 10:30:06,47,52,75'
            )
            self.assertEqual(hardware_sensors.read_cpu_log(folder, sample_time),
                             (sample_time.timestamp(), 62.125))

    def test_cpu_csv_rereading_old_row_does_not_extend_timestamp_or_survive_sleep(self):
        clock = Mock(return_value=hardware_sensors.SensorTime(20, 20))
        wall = Mock(return_value=1000)
        readings = hardware_sensors.HardwareSensors(clock=clock, wall_clock=wall)
        with patch.object(hardware_sensors, "read_cpu_log", return_value=(999, 55)) as read:
            self.assertIsNone(readings._query_cpu(None))
            wall.return_value = 1002
            clock.return_value = hardware_sensors.SensorTime(22, 22)
            read.return_value = (1001, 57)
            fresh = readings._query_cpu(None)
            self.assertEqual(fresh.values, {"cpu_temp": 57})
            self.assertEqual(fresh.time, hardware_sensors.SensorTime(21, 21))
            wall.return_value = 1003
            clock.return_value = hardware_sensors.SensorTime(23, 22)
            self.assertIsNone(readings._query_cpu(None))
            wall.return_value = 1005
            clock.return_value = hardware_sensors.SensorTime(25, 24)
            read.return_value = (1004, 56)
            self.assertEqual(readings._query_cpu(None).values, {"cpu_temp": 56})

    def test_missing_sensor_and_timeout_do_not_raise(self):
        for error in (FileNotFoundError(), subprocess.TimeoutExpired("sensor", 3),
                      subprocess.CalledProcessError(1, "sensor")):
            with patch.object(hardware_sensors.subprocess, "run", side_effect=error) as command:
                self.assertEqual(hardware_sensors.read_sensor(("sensor.exe",), hardware_sensors.parse_gpu), {})
                self.assertEqual(command.call_args.kwargs["timeout"], 3)

    def test_slow_sensor_does_not_hold_serial_sampling(self):
        launched = Event()
        release = Event()

        def wait_for_sensor(*args):
            launched.set()
            release.wait(5)
            return {"gpu": 75.0}

        sensors = hardware_sensors.HardwareSensors()
        with patch.object(hardware_sensors, "read_sensor", side_effect=wait_for_sensor), \
                patch.object(monitor.psutil, "cpu_percent", return_value=25), \
                patch.object(monitor.psutil, "virtual_memory", return_value=SimpleNamespace(percent=35)):
            sensors._start("_gpu", lambda: sensors._query_gpu(("sensor.exe",)), 1)
            try:
                self.assertTrue(launched.wait(2))
                self.assertEqual(json.loads(monitor.sample_frame(None, sensors)), {"cpu": 25, "ram": 35})
                self.assertFalse(release.is_set())
            finally:
                sensors.__exit__()
                release.set()

    def test_optional_fields_share_one_cpu_ram_frame(self):
        sensors = Mock()
        sensors.snapshot.return_value = {"gpu": 77, "cpu_temp": 61, "vram_used": 1024, "vram_total": 8192}
        with patch.object(monitor.psutil, "cpu_percent", return_value=25), \
                patch.object(monitor.psutil, "virtual_memory", return_value=SimpleNamespace(percent=35)):
            frame = monitor.sample_frame(None, sensors)
        self.assertTrue(frame.endswith(b"\n"))
        self.assertLessEqual(len(frame), 256)
        self.assertEqual(json.loads(frame), {"cpu": 25, "ram": 35, **sensors.snapshot.return_value})
