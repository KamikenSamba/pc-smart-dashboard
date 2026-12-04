from concurrent.futures import Future
from pathlib import Path
import json
import logging
import os
import tempfile
import threading
import unittest
from unittest.mock import Mock, patch

from pc import monitor, shortcut_link as link, shortcuts

LOG = logging.getLogger("test-shortcuts")
OPEN = shortcuts.Button("browser", "Browser", 1, 0x35AF72, shortcuts.Action("web", "https://example.org"))
LOCK = shortcuts.Button("lock", "Lock", 8, 0xFF0066, shortcuts.Action("lock"))


class ConfigTests(unittest.TestCase):
    def test_example_and_empty_cells(self):
        pages = shortcuts.read_pages(Path("pc/shortcuts.example.json"))
        self.assertEqual(len(pages), 2)
        self.assertIsNone(pages[0][3])
        self.assertTrue(pages[0][7].hold)
        self.assertEqual(pages[1][1].action.kind, "play_pause")

    def test_invalid_actions_and_paths(self):
        for value in (
            {"type": "shell", "text": "hello"},
            {"type": "app", "path": "relative.exe"},
            {"type": "app", "path": r"\\remote\share\test.exe"},
            {"type": "web", "url": "file:///C:/note.txt"},
            {"type": "web", "url": "data:text/plain,hello"},
            {"type": "web", "url": "https://user@host.example/"},
            {"type": "keys", "keys": ["WIN", "L"]},
            {"type": "keys", "keys": ["CTRL", "CTRL", "A"]},
            {"type": "mute", "path": "extra"},
        ):
            with self.subTest(value=value), self.assertRaises(ValueError):
                shortcuts.read_action(value)

    def test_malformed_duplicate_and_over_capacity(self):
        with tempfile.TemporaryDirectory() as dir_:
            path = Path(dir_) / "shortcuts.json"
            button = {"id": "b", "label": "Label", "icon": "volume", "color": "#6255AA", "action": {"type": "mute"}}
            for value in (
                '{"pages":[],"pages":[[]]}',
                '{"pages":[NaN]}',
                json.dumps({"pages": [[button], [button]]}),
                json.dumps({"pages": [[None] * 13]}),
                json.dumps({"pages": [[dict(button, label="A label too long")]]}),
                json.dumps({"pages": [[]] * 9}),
            ):
                with self.subTest(value=value):
                    path.write_text(value, encoding="utf-8")
                    with self.assertRaises(ValueError):
                        shortcuts.read_pages(path)

    def test_invalid_config_fails_before_open_and_legacy_is_opt_in(self):
        with tempfile.TemporaryDirectory() as dir_, patch.object(monitor, "run_monitor") as run:
            path = Path(dir_) / "missing.json"
            with self.assertRaises(SystemExit) as error, patch("sys.stderr"):
                monitor.main(["--port", "COM3", "--shortcuts", str(path)])
            self.assertEqual(error.exception.code, 2)
            run.assert_not_called()
            self.assertEqual(monitor.main(["--port", "COM3"]), 0)
            self.assertEqual(len(run.call_args.args), 1)
            run.reset_mock()
            self.assertEqual(monitor.main([
                "--port", "COM3", "--shortcuts", "pc/shortcuts.example.json",
            ]), 0)
            self.assertEqual(len(run.call_args.args[1]), 2)


class WindowsActionTests(unittest.TestCase):
    def test_launch_uses_explicit_argv_and_local_path_only(self):
        with tempfile.TemporaryDirectory() as dir_, patch.object(shortcuts.subprocess, "Popen") as launch:
            app = Path(dir_) / "trusted name.exe"
            app.touch()
            shortcuts.execute_action(shortcuts.Action("app", str(app)))
            launch.assert_called_once_with([str(app)], shell=False)
            app.unlink()
            with self.assertRaises(FileNotFoundError):
                shortcuts.execute_action(shortcuts.Action("app", str(app)))

    def test_web_and_media_and_lock_use_fixed_dispatch(self):
        with patch.object(shortcuts.webbrowser, "open", return_value=True) as browse:
            shortcuts.execute_action(OPEN.action)
            browse.assert_called_once_with(OPEN.action.argument, new=2)
        with patch.object(shortcuts, "send_keys") as send:
            for kind, key in shortcuts.MEDIA_KEYS.items():
                shortcuts.execute_action(shortcuts.Action(kind))
                send.assert_called_with((key,))
        with patch.object(shortcuts.ctypes, "WinDLL", create=True) as dll:
            dll.return_value.LockWorkStation.return_value = 1
            shortcuts.execute_action(LOCK.action)
            dll.return_value.LockWorkStation.assert_called_once_with()

    @unittest.skipUnless(os.name == "nt", "Windows INPUT ABI")
    def test_sendinput_orders_down_then_up_and_checks_result(self):
        observed = []

        def send(count, events, size):
            self.assertEqual(size, 40 if shortcuts.ctypes.sizeof(shortcuts.ctypes.c_void_p) == 8 else 28)
            observed.extend((event.data.keyboard.vk, event.data.keyboard.flags) for event in events)
            return count

        with patch.object(shortcuts.ctypes, "WinDLL") as dll:
            user32 = dll.return_value
            user32.GetAsyncKeyState.return_value = 0
            user32.SendInput.side_effect = send
            shortcuts.send_keys((0x5B, 0x44))
            self.assertEqual(observed, [(0x5B, 1), (0x44, 0), (0x44, 2), (0x5B, 3)])
            user32.SendInput.side_effect = None
            user32.SendInput.return_value = 0
            with self.assertRaises(OSError):
                shortcuts.send_keys((0x44,))


class LinkTests(unittest.TestCase):
    def setUp(self):
        self.worker = Mock()
        self.future = Future()
        self.worker.submit.return_value = self.future
        self.pages = ((OPEN, None, LOCK), ())
        self.session = link.ShortcutSession(self.pages, self.worker, LOG)
        self.session.accept({"type": "shortcut_hello"})

    def packet(self, session=None, **values):
        return {"type": "shortcut_press", "session": self.session.token if session is None else session,
                "request": "abcd" * 4, "id": "browser", "hold": False, **values}

    def pop(self, now=0):
        return json.loads(self.session.next_packet(now))

    def test_page_description_includes_only_metadata_and_mask(self):
        self.session.accept({"type": "shortcut_page", "session": self.session.token, "page": 0})
        self.assertEqual(self.pop()["pages"], 2)
        first, lock, end = [self.pop() for _ in range(3)]
        self.assertEqual(first["label"], "Browser")
        self.assertEqual(first["color"], 0x35AF72)
        self.assertNotIn("action", first)
        self.assertEqual(lock["slot"], 2)
        self.assertTrue(lock["hold"])
        self.assertEqual(end["mask"], 5)

    def test_press_validates_whitelist_schema_and_hold(self):
        self.session.accept(self.packet(id="unknown"))
        self.assertEqual(self.pop()["status"], "rejected")
        self.session.accept(self.packet(id="lock", request="1234" * 4))
        self.assertEqual(self.pop()["status"], "rejected")
        self.session.accept(self.packet(hold=1, request="3333" * 4))
        self.assertEqual(self.pop()["status"], "rejected")
        self.session.accept(self.packet(request="4444" * 4, command="unused"))
        self.worker.submit.assert_not_called()
        self.session.accept(self.packet(id="lock", hold=True, request="5555" * 4))
        self.worker.submit.assert_called_once_with(LOCK.action)

    def test_duplicate_never_dispatches_twice_and_reply_tracks_id(self):
        packet = self.packet()
        self.session.accept(packet)
        self.session.accept(packet)
        self.future.set_result(None)
        result = self.pop()
        self.assertEqual((result["request"], result["status"]), (packet["request"], "ok"))
        self.session.accept(packet)
        self.assertEqual(self.pop()["status"], "duplicate")
        self.worker.submit.assert_called_once_with(OPEN.action)

    def test_reconnect_cancels_unscheduled_and_rejects_old_token(self):
        request = self.packet()
        self.session.accept(request)
        self.session.close()
        self.assertTrue(self.future.cancelled())
        self.session = link.ShortcutSession(self.pages, self.worker, LOG)
        self.assertIsNone(self.session.next_packet(0))
        self.session.accept({"type": "shortcut_hello"})
        self.session.accept(request)
        self.assertEqual(self.pop()["type"], "shortcut_offer")
        self.assertEqual(self.worker.submit.call_count, 1)

    def test_executor_failure_and_busy_are_reported(self):
        self.session.accept(self.packet())
        self.session.accept(self.packet(request="2222" * 4))
        self.assertEqual(self.pop()["status"], "busy")
        self.future.set_exception(OSError("not accepted"))
        with self.assertLogs(LOG, level="WARNING"):
            self.assertEqual(self.pop()["status"], "error")
        self.worker.submit.assert_called_once()

    def test_worker_runs_in_background_without_queueing_waiting_actions(self):
        started, release = threading.Event(), threading.Event()

        def run(_action):
            started.set()
            release.wait(5)

        worker = link.ActionWorker(run)
        first = worker.submit(OPEN.action)
        try:
            self.assertTrue(started.wait(2))
            self.assertIsNone(worker.submit(LOCK.action))
        finally:
            release.set()
        self.assertIsNone(first.result(timeout=2))

    def test_framer_recovers_after_oversized_invalid_duplicate_and_partial(self):
        lines = link.Lines()
        self.assertEqual(list(lines.feed(b"x" * 300 + b"\nnot JSON\n{}\x00\n"
                                        b'{"id":1,"id":2}\n{"ok"')), [])
        self.assertEqual(list(lines.feed(b":true}\r\n")), [{"ok": True}])

    def test_legacy_firmware_without_hello_receives_only_cpu_and_ram(self):
        fake = Mock(in_waiting=0, out_waiting=0)
        fake.read.return_value = b""
        fake.write.side_effect = len
        now = 0.0

        def sleep(_):
            nonlocal now
            now += 0.1
            if now > 2.2:
                raise KeyboardInterrupt

        metrics = b'{"cpu":10,"ram":20}\n'
        with self.assertRaises(KeyboardInterrupt), patch("builtins.print"):
            link.run_duplex(fake, self.pages, self.worker, lambda: metrics, LOG, clock=lambda: now, sleep=sleep)
        self.assertEqual([call.args[0] for call in fake.write.call_args_list], [metrics, metrics])
        self.worker.submit.assert_not_called()

    def test_duplex_keeps_telemetry_running_while_an_action_waits(self):
        fake = Mock()
        fake.out_waiting = 0
        hello = link.wire({"type": "shortcut_hello"})
        fake.in_waiting = len(hello)
        fake.read.return_value = b""
        fake.read.side_effect = [hello]
        fake.write.side_effect = len
        now = 0.0
        queued_request = False
        count = 0

        def sleep(_):
            nonlocal now, queued_request
            now += 0.025
            if not queued_request and fake.write.call_args:
                frame = json.loads(fake.write.call_args.args[0])
                if frame.get("type") == "shortcut_offer":
                    fake.read.side_effect = [link.wire(self.packet(session=frame["session"]))]
                    fake.in_waiting = 120
                    queued_request = True
            elif queued_request:
                fake.read.side_effect = None
                fake.in_waiting = 0
            if now > 2.2:
                raise KeyboardInterrupt

        def sample():
            nonlocal count
            count += 1
            return b'{"cpu":10,"ram":20}\n'

        with self.assertRaises(KeyboardInterrupt), patch("builtins.print"):
            link.run_duplex(fake, self.pages, self.worker, sample, LOG, clock=lambda: now, sleep=sleep)
        self.worker.submit.assert_called_once_with(OPEN.action)
        self.assertTrue(self.future.cancelled())
        metrics = [call for call in fake.write.call_args_list if call.args[0] == b'{"cpu":10,"ram":20}\n']
        self.assertEqual((count, len(metrics)), (3, 2))
        self.assertEqual((fake.timeout, fake.write_timeout), (0, 0))


if __name__ == "__main__":
    unittest.main()
