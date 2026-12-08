import json
import subprocess
import unittest
from threading import Event
from types import SimpleNamespace
from unittest.mock import Mock, patch

from pc import hardware_sensors, monitor


class HardwareSensorTests(unittest.TestCase):
    def test_nvidia_fields_and_unavailable_values(self):
        self.assertEqual(
            hardware_sensors.parse_gpu("0, 44.12, 0, 8192\r\n"),
            {"gpu": 0, "gpu_temp": 44.12, "vram_used": 0, "vram_total": 8192},
        )
        self.assertEqual(hardware_sensors.parse_gpu("100, [N/A], 9000, 8192"), {"gpu": 100})
        self.assertEqual(hardware_sensors.parse_gpu("nan, 999, 1.5, 8192"), {})
        self.assertEqual(hardware_sensors.parse_gpu("20, 40, 100, [N/A]"), {"gpu": 20, "gpu_temp": 40})
        self.assertEqual(hardware_sensors.parse_gpu("unrecognized output"), {})

    def test_cpu_package_temperature_uses_invariant_numbers(self):
        self.assertEqual(hardware_sensors.parse_cpu("62.125\n"), {"cpu_temp": 62.125})
        for reading in ("", "inf", "62,5", "161"):
            self.assertEqual(hardware_sensors.parse_cpu(reading), {})

    def test_missing_sensor_and_timeout_do_not_raise(self):
        for error in (FileNotFoundError(), subprocess.TimeoutExpired("sensor", 3),
                      subprocess.CalledProcessError(1, "sensor")):
            with patch.object(hardware_sensors.subprocess, "run", side_effect=error) as command:
                self.assertEqual(hardware_sensors.read_sensor(("sensor.exe",), hardware_sensors.parse_cpu), {})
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
            sensors._start("_gpu", ("sensor.exe",), hardware_sensors.parse_gpu, 1)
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
