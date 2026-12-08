import contextlib
from contextlib import nullcontext
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from pc import monitor


class ConfigTests(unittest.TestCase):
    def setUp(self):
        self.enterContext(patch.object(monitor, "instance_guard", side_effect=nullcontext))
        scratch = self.enterContext(tempfile.TemporaryDirectory())
        self.root = Path(scratch)
        self.path = self.root / "device.json"
        self.base_args = ["--config", str(self.path)]
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))
        self.stderr = self.enterContext(contextlib.redirect_stderr(io.StringIO()))

    def test_save_and_reopen_usb_identity(self):
        settings = {"vid_pid": "1A86:7523", "usb_location": "1-4.4"}
        with patch.object(monitor, "run_monitor") as run:
            self.assertEqual(monitor.main(self.base_args + ["--usb-location", "1A86:7523", "1-4.4", "--save-config"]), 0)
            run.assert_not_called()
            self.assertEqual(json.loads(self.path.read_text()), settings)
            self.assertEqual(list(self.root.iterdir()), [self.path])
            self.assertEqual(monitor.main(self.base_args), 0)
            with patch.object(monitor.list_ports, "comports") as ports:
                ports.return_value = [type("Port", (), {"vid": 0x1A86, "pid": 0x7523, "location": "1-4.4", "device": "COM7"})()]
                self.assertEqual(run.call_args.args[0](), "COM7")

    def test_explicit_port_overrides_file_without_editing_it(self):
        self.path.write_text('{"port":"COM3"}')
        with patch.object(monitor, "run_monitor") as run:
            self.assertEqual(monitor.main(self.base_args + ["--port", "COM4"]), 0)
            self.assertEqual(run.call_args.args[0](), "COM4")
        self.assertEqual(json.loads(self.path.read_text()), {"port": "COM3"})

    def test_protected_sensor_logs_are_opt_in(self):
        with patch.dict("os.environ", {"ProgramData": str(self.root)}), patch.object(monitor, "run_monitor") as run:
            self.assertEqual(monitor.main(["--port", "COM3", "--protected-sensor-logs"]), 0)
            self.assertEqual(run.call_args.kwargs["log_directory"], self.root / "PCSmartDashboard" / "SensorLogs")

    def test_missing_invalid_or_ambiguous_config_does_not_open_serial(self):
        with patch.object(monitor, "run_monitor") as run:
            for config in (None, "{", '{"port":3}', '{"port":"COM3", "usb_location":"1-4.4"}'):
                with self.subTest(config=config), self.assertRaises(SystemExit) as caught:
                    if config is not None:
                        self.path.write_text(config)
                    monitor.main(self.base_args)
                self.assertEqual(caught.exception.code, 2)
            run.assert_not_called()

    def test_fatal_errors_have_nonzero_exit_and_utf8_log(self):
        log = self.root / "events" / "monitor.log"
        with patch.object(monitor, "run_monitor", side_effect=RuntimeError("計測エラー")):
            self.assertEqual(monitor.main(["--port", "COM3", "--log", str(log)]), 1)
        self.assertIn("計測エラー", self.stderr.getvalue())
        self.assertIn("RuntimeError: 計測エラー", log.read_text(encoding="utf-8"))
