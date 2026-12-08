import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from pc import monitor


class AutostartMonitorTests(unittest.TestCase):
    def test_serial_lines_are_inactive_before_the_port_opens(self):
        connection = Mock()

        def open_port():
            self.assertEqual(connection.port, "COM7")
            self.assertIs(connection.dtr, False)
            self.assertIs(connection.rts, False)

        connection.open.side_effect = open_port
        with patch.object(monitor.serial, "Serial", return_value=connection) as serial:
            self.assertIs(monitor.open_serial("COM7"), connection)
            serial.assert_called_once_with(baudrate=115200, write_timeout=1)
            connection.open.assert_called_once()

        connection.open.side_effect = OSError("port disappeared")
        with patch.object(monitor.serial, "Serial", return_value=connection):
            with self.assertRaisesRegex(OSError, "port disappeared"):
                monitor.open_serial("COM7")
        connection.close.assert_called_once()

    def test_check_config_uses_the_normal_parsers_without_opening_serial(self):
        with patch.object(monitor, "run_monitor") as run, patch.object(monitor, "instance_guard") as lock:
            self.assertEqual(monitor.main([
                "--check-config", "--usb-location", "1234:5678", "1-2.3",
                "--shortcuts", "pc/shortcuts.example.json",
            ]), 0)
            run.assert_not_called()
            lock.assert_not_called()

    @unittest.skipUnless(os.name == "nt", "Windows process exclusion")
    def test_file_lock_excludes_another_process_until_exit_and_duplicate_is_success(self):
        contender = """
import sys
from pathlib import Path
from pc import monitor
monitor.INSTANCE_LOCK_PATH = Path(sys.argv[1])
try:
    with monitor.instance_guard():
        pass
except monitor.AlreadyRunning:
    sys.exit(7)
"""
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "monitor.lock"
            with patch.object(monitor, "INSTANCE_LOCK_PATH", path), patch.object(monitor, "run_monitor") as run:
                with monitor.instance_guard():
                    self.assertEqual(subprocess.run([sys.executable, "-B", "-c", contender, str(path)]).returncode, 7)
                    self.assertEqual(monitor.main(["--port", "COM7"]), 0)
                    run.assert_not_called()
                self.assertEqual(subprocess.run([sys.executable, "-B", "-c", contender, str(path)]).returncode, 0)
