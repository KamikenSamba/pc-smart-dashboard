import argparse
import json
import logging
import os
import re
import sys
import tempfile
import time
from contextlib import contextmanager
from functools import partial
from logging.handlers import RotatingFileHandler
from pathlib import Path

import psutil
import serial
from serial.tools import list_ports

if __package__:
    from .hardware_sensors import HardwareSensors, protected_cpu_log_directory
    from .shortcut_link import ActionWorker, run_duplex
    from .shortcuts import read_shortcuts
else:
    from hardware_sensors import HardwareSensors, protected_cpu_log_directory
    from shortcut_link import ActionWorker, run_duplex
    from shortcuts import read_shortcuts

BAUD_RATE = 115200
RECONNECT_INTERVAL = 2
STARTUP_DELAY = 2
WRITE_TIMEOUT = 1
DEFAULT_CONFIG = Path(__file__).with_name("dashboard.local.json")
INSTANCE_LOCK_PATH = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "PCSmartDashboard" / "monitor.lock"
LOGGER = logging.getLogger("pc-smart-dashboard")
LOGGER.addHandler(logging.NullHandler())
LOGGER.propagate = False


def find_usb_port(vid, pid, identity_field, identity):
    matches = [
        port.device
        for port in list_ports.comports()
        if (port.vid, port.pid) == (vid, pid)
        and getattr(port, identity_field) == identity
    ]
    if not matches:
        raise serial.SerialException("指定したUSB機器のポートが見つかりません")
    if len(matches) > 1:
        raise serial.SerialException(
            f"指定したUSB識別情報に複数のポートが一致しました: {', '.join(matches)}"
        )
    return matches[0]


def sample_frame(interval, sensors=None):
    try:
        cpu_usage = psutil.cpu_percent(interval=interval)
        ram_usage = psutil.virtual_memory().percent
    except (psutil.Error, OSError) as error:
        raise RuntimeError("CPU・RAM使用率を取得できません") from error
    values = {"cpu": cpu_usage, "ram": ram_usage}
    if sensors is not None:
        values.update(sensors.snapshot())
    return (json.dumps(values) + "\n").encode("ascii")


def open_serial(port):
    connection = serial.Serial(baudrate=BAUD_RATE, write_timeout=WRITE_TIMEOUT)
    # Avoid pulsing EN/BOOT on auto-reset boards when reopening the UART.
    connection.dtr = False
    connection.rts = False
    connection.port = port
    try:
        connection.open()
    except BaseException:
        connection.close()
        raise
    return connection


class AlreadyRunning(Exception):
    pass


@contextmanager
def instance_guard():
    if os.name != "nt":
        yield
        return
    import errno
    import msvcrt

    INSTANCE_LOCK_PATH.parent.mkdir(parents=True, exist_ok=True)
    with INSTANCE_LOCK_PATH.open("a+b") as lock:
        lock.seek(0)
        try:
            # Windows permits locking one byte beyond the end of this file.
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as error:
            if error.errno != errno.EACCES:
                raise
            raise AlreadyRunning from error
        yield


def run_monitor(resolve_port, shortcuts=None, *, log_directory=None):
    try:
        with HardwareSensors(log_directory=log_directory) as sensors:
            stream_usage(resolve_port, shortcuts, sensors)
    except KeyboardInterrupt:
        print("モニタリングを終了しました")
        LOGGER.info("Ctrl+Cで監視終了")


def stream_usage(resolve_port, shortcuts, sensors):
    worker = ActionWorker() if shortcuts is not None else None
    while True:
        try:
            # Windows can assign a different COM number when USB reconnects.
            port = resolve_port()
            with open_serial(port) as ser:
                print(f"シリアル接続: {port}")
                LOGGER.info("シリアル接続: %s", port)
                # Allow devices that reset during enumeration to finish booting.
                time.sleep(STARTUP_DELAY)

                if worker is not None:
                    run_duplex(ser, shortcuts, worker, partial(sample_frame, None, sensors), LOGGER)
                    continue

                while True:
                    message = sample_frame(1, sensors)
                    if ser.write(message) != len(message):
                        raise serial.SerialException("送信データが不完全です")
                    # write() sends the data; flush() can block indefinitely
                    # on some drivers even when write_timeout is configured.
                    print(message.decode("utf-8").strip())

        except (serial.SerialException, OSError) as error:
            print(f"シリアル通信エラー: {error}")
            print(f"{RECONNECT_INTERVAL}秒後に再接続します")
            LOGGER.warning("シリアル通信エラー: %s。%s秒後に再接続", error, RECONNECT_INTERVAL)
            time.sleep(RECONNECT_INTERVAL)


def port_resolver(settings):
    if not isinstance(settings, dict):
        raise ValueError("接続設定にはJSONオブジェクトを指定してください")
    if settings.keys() == {"port"}:
        port = settings["port"]
        if not isinstance(port, str) or not port.strip():
            raise ValueError("port に空の値は指定できません")
        return lambda: port.strip()

    fields = {"usb_serial": "serial_number", "usb_location": "location"}
    for key, field in fields.items():
        if settings.keys() == {"vid_pid", key}:
            usb_id = settings["vid_pid"]
            identity = settings[key]
            if not isinstance(usb_id, str) or not re.fullmatch(r"[0-9a-fA-F]{4}:[0-9a-fA-F]{4}", usb_id):
                raise ValueError("VID:PID は4桁の16進数2組で指定してください")
            if not isinstance(identity, str) or not identity.strip():
                raise ValueError("USBシリアル番号またはUSB接続位置を指定してください")
            vid, pid = (int(part, 16) for part in usb_id.split(":"))
            return partial(find_usb_port, vid, pid, field, identity.strip())
    raise ValueError("port、または vid_pid と usb_serial / usb_location の片方を指定してください")


def save_config(path, settings):
    path.parent.mkdir(parents=True, exist_ok=True)
    file = tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=path.parent, delete=False)
    temporary = Path(file.name)
    try:
        with file:
            json.dump(settings, file, indent=2, ensure_ascii=False)
            file.write("\n")
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def execute(args, parser):
    explicit = None
    if args.port is not None:
        explicit = {"port": args.port}
    elif args.usb_serial:
        explicit = dict(zip(("vid_pid", "usb_serial"), args.usb_serial))
    elif args.usb_location:
        explicit = dict(zip(("vid_pid", "usb_location"), args.usb_location))

    try:
        if args.save_config and explicit is None:
            raise ValueError("--save-config には --port、--usb-serial、--usb-location の指定が必要です")
        settings = explicit if explicit is not None else json.loads(args.config.read_text(encoding="utf-8-sig"))
        resolve_port = port_resolver(settings)
        if args.save_config:
            save_config(args.config, settings)
            print(f"接続設定を保存しました: {args.config}")
            return 0
    except (OSError, UnicodeError, ValueError) as error:
        LOGGER.error("接続設定エラー: %s", error)
        parser.error(f"接続設定を確認してください ({args.config}): {error}")

    try:
        shortcuts = None
        if args.shortcuts is not None:
            try:
                shortcuts = read_shortcuts(args.shortcuts)
            except (OSError, UnicodeError, ValueError) as error:
                LOGGER.error("Shortcut config %s: %s", args.shortcuts, error)
                parser.error(f"Shortcut config {args.shortcuts}: {error}")
        if args.check_config:
            return 0
        options = {"log_directory": protected_cpu_log_directory()} if args.protected_sensor_logs else {}
        if shortcuts is None:
            run_monitor(resolve_port, **options)
        else:
            run_monitor(resolve_port, shortcuts, **options)
        return 0
    except Exception as error:
        LOGGER.exception("監視を続行できません: %s", error)
        print(f"監視を続行できません: {error}", file=sys.stderr)
        return 1


def main(argv=None):
    parser = argparse.ArgumentParser(description="ESP32へPCのCPU・RAM使用率を送信します。")
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--port", metavar="COM", help="ポートを手動指定します。")
    selection.add_argument(
        "--usb-serial",
        nargs=2,
        metavar=("VID:PID", "SERIAL"),
        help="VID/PIDとUSBシリアル番号でポートを検出します。",
    )
    selection.add_argument(
        "--usb-location",
        nargs=2,
        metavar=("VID:PID", "LOCATION"),
        help="VID/PIDとUSB接続位置でポートを検出します。",
    )
    parser.add_argument("--config", type=Path, default=DEFAULT_CONFIG, help="接続設定JSONを指定します。")
    parser.add_argument("--save-config", action="store_true", help="指定した接続方法を保存して終了します。")
    parser.add_argument("--log", type=Path, help="接続、再試行、異常終了をUTF-8ログへ記録します。")
    parser.add_argument("--shortcuts", type=Path, metavar="JSON", help="Enable the local Windows shortcut deck.")
    parser.add_argument("--check-config", action="store_true", help="Validate local settings without opening serial.")
    parser.add_argument("--protected-sensor-logs", action="store_true",
                        help="Read CPU sensor logs from the protected ProgramData deployment.")
    args = parser.parse_args(argv)
    if args.save_config or args.check_config:
        return run_with_logging(args, parser)
    try:
        with instance_guard():
            return run_with_logging(args, parser)
    except AlreadyRunning:
        print("PC Smart Dashboard monitor is already running.")
        return 0
    except OSError as error:
        print(f"Could not acquire the monitor lock: {error}", file=sys.stderr)
        return 1


def run_with_logging(args, parser):
    if not args.log:
        return execute(args, parser)
    try:
        args.log.parent.mkdir(parents=True, exist_ok=True)
        handler = RotatingFileHandler(args.log, maxBytes=256 * 1024, backupCount=2, encoding="utf-8")
    except OSError as error:
        parser.error(f"ログを開けません ({args.log}): {error}")
    handler.setFormatter(logging.Formatter("%(asctime)s %(levelname)s %(message)s"))
    LOGGER.setLevel(logging.INFO)
    LOGGER.addHandler(handler)
    try:
        return execute(args, parser)
    finally:
        LOGGER.removeHandler(handler)
        handler.close()


if __name__ == "__main__":
    sys.exit(main())
