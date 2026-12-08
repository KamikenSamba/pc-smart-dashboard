"""Optional Windows telemetry. Sensor subprocesses never run on the serial thread."""

import math
import os
import shutil
import subprocess
from threading import Event, Thread


GPU_QUERY = "--query-gpu=utilization.gpu,temperature.gpu,memory.used,memory.total"
CPU_QUERY = r"""
$ErrorActionPreference = 'Stop'
$sensor = Get-CimInstance -Namespace 'root\LibreHardwareMonitor' -ClassName Sensor -Filter "SensorType='Temperature'" |
    Where-Object {
        $_.Identifier -match '^/(intelcpu|amdcpu)/0/' -and
        $_.Name -in @('CPU Package','Core (Tctl/Tdie)','CPU (Tctl/Tdie)')
    } | Select-Object -First 1
if ($null -ne $sensor.Value) {
    $sensor.Value.ToString([Globalization.CultureInfo]::InvariantCulture)
}
"""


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


def parse_cpu(text):
    temperature = number(text.strip(), -50, 150)
    return {"cpu_temp": temperature} if temperature is not None else {}


def read_sensor(command, parse):
    try:
        result = subprocess.run(
            command, capture_output=True, text=True, encoding="utf-8", errors="replace",
            timeout=3, check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
    except (OSError, subprocess.SubprocessError):
        return {}
    return parse(result.stdout)


class HardwareSensors:
    def __init__(self):
        self._stop = Event()
        self._gpu = {}
        self._cpu = {}

    def __enter__(self):
        if os.name == "nt":
            nvidia = shutil.which("nvidia-smi.exe")
            if nvidia:
                self._start("_gpu", (nvidia, "--id=0", GPU_QUERY, "--format=csv,noheader,nounits"), parse_gpu, 1)
            powershell = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"),
                                      r"System32\WindowsPowerShell\v1.0\powershell.exe")
            self._start("_cpu", (powershell, "-NoProfile", "-NonInteractive", "-Command", CPU_QUERY), parse_cpu, 5)
        return self

    def __exit__(self, *_):
        self._stop.set()

    def _start(self, field, command, parse, interval):
        def poll():
            while not self._stop.is_set():
                setattr(self, field, read_sensor(command, parse))
                self._stop.wait(interval)

        Thread(target=poll, name="dashboard" + field, daemon=True).start()

    def snapshot(self):
        return {**self._gpu, **self._cpu}
