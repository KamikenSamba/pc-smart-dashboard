"""Remove closed LibreHardwareMonitor CSV files older than seven days on Windows."""

import argparse
import ctypes
from ctypes import wintypes
from datetime import date
import os
from pathlib import Path
import re
import stat
import time

if __package__:
    from .hardware_sensors import protected_cpu_log_directory
else:
    from hardware_sensors import protected_cpu_log_directory


LOG_NAME = re.compile(r"LibreHardwareMonitorLog-(\d{4}-\d{2}-\d{2})(?:-[1-9]\d*)?\.csv")
FILETIME_EPOCH = 116_444_736_000_000_000
RETENTION_SECONDS = 7 * 24 * 60 * 60
FILE_READ_ATTRIBUTES = 0x80
DELETE = 0x10000
OPEN_EXISTING = 3
FILE_FLAG_OPEN_REPARSE_POINT = 0x00200000
FILE_DISPOSITION_INFO = 4
INVALID_HANDLE = ctypes.c_void_p(-1).value


class FileInformation(ctypes.Structure):
    _fields_ = [
        ("attributes", wintypes.DWORD),
        ("created", wintypes.FILETIME),
        ("accessed", wintypes.FILETIME),
        ("modified", wintypes.FILETIME),
        ("volume", wintypes.DWORD),
        ("size_high", wintypes.DWORD),
        ("size_low", wintypes.DWORD),
        ("links", wintypes.DWORD),
        ("index_high", wintypes.DWORD),
        ("index_low", wintypes.DWORD),
    ]


if os.name == "nt":
    _kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    _kernel.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    _kernel.CreateFileW.restype = wintypes.HANDLE
    _kernel.GetFileInformationByHandle.argtypes = (wintypes.HANDLE, ctypes.POINTER(FileInformation))
    _kernel.GetFileInformationByHandle.restype = wintypes.BOOL
    _kernel.SetFileInformationByHandle.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)
    _kernel.SetFileInformationByHandle.restype = wintypes.BOOL
    _kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    _kernel.CloseHandle.restype = wintypes.BOOL


def remove_closed_log(path, cutoff):
    # Keep the exclusive handle from the final age check through deletion.
    handle = _kernel.CreateFileW(str(path), FILE_READ_ATTRIBUTES | DELETE, 0, None,
                                 OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, None)
    if handle == INVALID_HANDLE:
        return False
    try:
        info = FileInformation()
        if not _kernel.GetFileInformationByHandle(handle, ctypes.byref(info)):
            return False
        if info.attributes & (stat.FILE_ATTRIBUTE_DIRECTORY | stat.FILE_ATTRIBUTE_REPARSE_POINT) or info.links != 1:
            return False
        modified = (info.modified.dwHighDateTime << 32) | info.modified.dwLowDateTime
        if not 0 < modified < cutoff:
            return False
        delete_file = ctypes.c_ubyte(1)
        return bool(_kernel.SetFileInformationByHandle(handle, FILE_DISPOSITION_INFO,
                                                       ctypes.byref(delete_file), ctypes.sizeof(delete_file)))
    finally:
        _kernel.CloseHandle(handle)


def cleanup(folder, *, now_ns=None):
    if os.name != "nt" or not folder.is_dir() or folder.is_symlink() or folder.is_junction():
        return 0
    now_ns = time.time_ns() if now_ns is None else now_ns
    today = date.fromtimestamp(now_ns / 1_000_000_000)
    cutoff = FILETIME_EPOCH + now_ns // 100 - RETENTION_SECONDS * 10_000_000
    removed = 0
    for path in folder.iterdir():
        match = LOG_NAME.fullmatch(path.name)
        if not match:
            continue
        try:
            log_date = date.fromisoformat(match[1])
        except ValueError:
            continue
        if log_date < today and remove_closed_log(path, cutoff):
            removed += 1
    return removed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--protected-sensor-logs", action="store_true")
    args = parser.parse_args()
    root = Path(os.environ["LOCALAPPDATA"]) / "PCSmartDashboard"
    folder = protected_cpu_log_directory() if args.protected_sensor_logs else root / "lhm"
    print(f"Expired CPU sensor logs removed: {cleanup(folder)}")
