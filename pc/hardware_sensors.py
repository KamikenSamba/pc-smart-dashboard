"""Optional Windows telemetry. Sensor reads never run on the serial thread."""

import ctypes
import csv
import math
import os
import shutil
import subprocess
import time
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from threading import Event, Thread


GPU_QUERY = "--query-gpu=utilization.gpu,temperature.gpu,memory.used,memory.total"
GPU_POLL_SECONDS = 1
CPU_POLL_SECONDS = 5
GPU_MAX_AGE_SECONDS = 3
CPU_MAX_AGE_SECONDS = 12
# Allow for the clock reads being separated by scheduling latency.
RESUME_THRESHOLD_SECONDS = 0.1
if os.name == "nt":
    _kernel = ctypes.WinDLL("kernel32")
    _elapsed_time = _kernel.GetTickCount64
    _elapsed_time.argtypes = ()
    _elapsed_time.restype = ctypes.c_ulonglong
    _awake_interrupt_time = _kernel.QueryUnbiasedInterruptTime
    _awake_interrupt_time.argtypes = (ctypes.POINTER(ctypes.c_ulonglong),)
    _awake_interrupt_time.restype = ctypes.c_int
CPU_SENSOR_IDS = ("/intelcpu/0/temperature/", "/amdcpu/0/temperature/")
CPU_SENSOR_NAMES = ("CPU Package", "Core (Tctl/Tdie)", "CPU (Tctl/Tdie)")
CPU_LOG_READ_LIMIT = 65536


def number(text, minimum, maximum):
    try:
        value = float(text)
    except ValueError:
        return None
    return value if math.isfinite(value) and minimum <= value <= maximum else None


def parse_gpu(text):
    fields = text.strip().split(",")
    if len(fields) != 4:
        return {}
    load, temperature, used, total = fields
    values = {
        "gpu": number(load, 0, 100),
        "gpu_temp": number(temperature, -50, 150),
    }
    used_mib = number(used, 0, 1048576)
    total_mib = number(total, 1, 1048576)
    if (used_mib is not None and total_mib is not None and used_mib.is_integer() and
            total_mib.is_integer() and used_mib <= total_mib):
        values.update(vram_used=int(used_mib), vram_total=int(total_mib))
    return {key: value for key, value in values.items() if value is not None}


def cpu_log_directory():
    default_root = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "PCSmartDashboard"
    return Path(os.environ.get("PCSD_LHM_LOG_DIR") or default_root / "lhm")


def protected_cpu_log_directory():
    return Path(os.environ["ProgramData"]) / "PCSmartDashboard" / "SensorLogs"


def read_cpu_log(folder, date):
    """Read the latest complete row from today's LibreHardwareMonitor CSV."""
    try:
        path = max(folder.glob(f"LibreHardwareMonitorLog-{date:%Y-%m-%d}*.csv"),
                   key=lambda item: item.stat().st_mtime_ns, default=None)
        if path is None:
            return None
        with path.open("rb") as log:
            ids = next(csv.reader([log.readline(CPU_LOG_READ_LIMIT).decode("utf-8-sig")]))
            names = next(csv.reader([log.readline(CPU_LOG_READ_LIMIT).decode("utf-8")]))
            first_row = log.tell()
            end = log.seek(0, os.SEEK_END)
            start = max(first_row, end - CPU_LOG_READ_LIMIT)
            log.seek(start)
            rows = log.read(CPU_LOG_READ_LIMIT).split(b"\n")
        # The final split entry is empty or part of a row still being written.
        complete = rows[1:-1] if start != first_row else rows[:-1]
        if not complete:
            return None
        cells = next(csv.reader([complete[-1].decode("utf-8").rstrip("\r")]))
        if len(cells) != len(ids) or len(cells) != len(names):
            return None
        for identifier, name, value in zip(ids, names, cells):
            if identifier.startswith(CPU_SENSOR_IDS) and name in CPU_SENSOR_NAMES:
                temperature = number(value, -50, 150)
                if temperature is not None:
                    timestamp = datetime.strptime(cells[0], "%m/%d/%Y %H:%M:%S").timestamp()
                    return timestamp, temperature
    except (OSError, ValueError, csv.Error):
        pass
    return None


def read_sensor(command, parse):
    try:
        result = subprocess.run(
            command, capture_output=True, text=True, encoding="utf-8", errors="replace",
            timeout=3, check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
    except (OSError, subprocess.SubprocessError):
        return {}
    return parse(result.stdout)


@dataclass(frozen=True)
class SensorTime:
    elapsed: float
    awake: float | None

    def crossed_sleep_since(self, earlier):
        if self.awake is None or earlier.awake is None:
            return True
        slept = (self.elapsed - earlier.elapsed) - (self.awake - earlier.awake)
        return abs(slept) >= RESUME_THRESHOLD_SECONDS


def sensor_clock():
    if os.name == "nt":
        elapsed = _elapsed_time() / 1000
        awake = ctypes.c_ulonglong()
        # Both clocks are monotonic. Only GetTickCount64 includes system suspend.
        if _awake_interrupt_time(ctypes.byref(awake)):
            return SensorTime(elapsed, awake.value / 10_000_000)
        return SensorTime(elapsed, None)
    now = time.monotonic()
    return SensorTime(now, now)


@dataclass(frozen=True)
class SensorReading:
    time: SensorTime
    values: dict

    def fresh_at(self, now, max_age):
        age = now.elapsed - self.time.elapsed
        return 0 <= age < max_age and not now.crossed_sleep_since(self.time)


class HardwareSensors:
    def __init__(self, clock=sensor_clock, wall_clock=time.time, *, log_directory=None):
        self._clock = clock
        self._wall_clock = wall_clock
        self._stop = Event()
        self._gpu = None
        self._cpu = None
        self._last_cpu_poll = None
        self._cpu_valid_after = 0
        self._log_directory = log_directory

    def __enter__(self):
        if os.name == "nt":
            nvidia = shutil.which("nvidia-smi.exe")
            if nvidia:
                query = (nvidia, "--id=0", GPU_QUERY, "--format=csv,noheader,nounits")
                self._start("_gpu", lambda: self._query_gpu(query), GPU_POLL_SECONDS)
            folder = self._log_directory or cpu_log_directory()
            self._start("_cpu", lambda: self._query_cpu(folder), CPU_POLL_SECONDS)
        return self

    def __exit__(self, *_):
        self._stop.set()

    def _start(self, field, sample, interval):
        def poll():
            while not self._stop.is_set():
                setattr(self, field, sample())
                self._stop.wait(interval)

        Thread(target=poll, name="dashboard" + field, daemon=True).start()

    def _query_gpu(self, command):
        started = self._clock()
        values = read_sensor(command, parse_gpu)
        sampled = self._clock()
        if values and not sampled.crossed_sleep_since(started):
            return SensorReading(sampled, values)
        return None

    def _query_cpu(self, folder):
        result = read_cpu_log(folder, datetime.fromtimestamp(self._wall_clock()))
        sampled = self._clock()
        wall = self._wall_clock()
        if self._last_cpu_poll is None or sampled.crossed_sleep_since(self._last_cpu_poll):
            # Reading a pre-suspend row from disk does not make it a new reading.
            self._cpu_valid_after = wall
        self._last_cpu_poll = sampled
        if result is None or sampled.awake is None:
            return None
        timestamp, temperature = result
        age = wall - timestamp
        if timestamp < self._cpu_valid_after or not 0 <= age < CPU_MAX_AGE_SECONDS:
            return None
        measured = SensorTime(sampled.elapsed - age, sampled.awake - age)
        return SensorReading(measured, {"cpu_temp": temperature})

    def snapshot(self):
        readings = ((self._gpu, GPU_MAX_AGE_SECONDS), (self._cpu, CPU_MAX_AGE_SECONDS))
        now = self._clock()
        values = {}
        for reading, max_age in readings:
            if reading is not None and reading.fresh_at(now, max_age):
                values.update(reading.values)
        return values
