"""Load the local shortcut allowlist and execute Windows actions."""
import ctypes
from ctypes import wintypes
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess
from time import sleep
from urllib.parse import urlsplit
import webbrowser

MAX_PAGES = 8
SLOTS = 12
HOME_SLOTS = 4
HOME_PAGE = MAX_PAGES
ICONS = ("app", "web", "key", "volume", "mute", "play", "next", "previous", "lock")
ID = re.compile(r"[A-Za-z0-9_-]{1,16}")
PAGE_NAME = re.compile(r"[A-Za-z0-9 ._+&()/!-]{1,16}")
LABEL = re.compile(r"[A-Za-z0-9 ._+&()/!-]{1,12}")
MEDIA_KEYS = {
    "volume_up": 0xAF, "volume_down": 0xAE, "mute": 0xAD,
    "play_pause": 0xB3, "next": 0xB0, "previous": 0xB1,
}
MODIFIERS = {"CTRL": 0x11, "SHIFT": 0x10, "ALT": 0x12, "WIN": 0x5B}
KEYS = {c: ord(c) for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"}
KEYS.update({f"F{i}": 0x6F + i for i in range(1, 25)})
KEYS.update({
    "ENTER": 0x0D, "ESC": 0x1B, "SPACE": 0x20, "TAB": 0x09, "BACKSPACE": 0x08,
    "LEFT": 0x25, "UP": 0x26, "RIGHT": 0x27, "DOWN": 0x28, "DELETE": 0x2E,
    "HOME": 0x24, "END": 0x23, "PAGEUP": 0x21, "PAGEDOWN": 0x22,
})
EXTENDED_KEYS = {0x5B, *range(0x21, 0x29), 0x2E, *MEDIA_KEYS.values()}
LEFT_MODIFIERS = {0x11: 0xA2, 0x12: 0xA4, 0x10: 0xA0}
MAPVK_VK_TO_VSC_EX = 4
KEYEVENTF_EXTENDEDKEY = 0x01
KEYEVENTF_KEYUP = 0x02
KEYEVENTF_SCANCODE = 0x08
KEY_GAP_SECONDS = 0.020
MAIN_KEY_HOLD_SECONDS = 0.100


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def reject_constant(value):
    raise ValueError(f"invalid JSON constant: {value}")


def parse_json(value):
    return json.loads(value, object_pairs_hook=unique_object, parse_constant=reject_constant)


@dataclass(frozen=True)
class Action:
    kind: str
    argument: str | tuple[int, ...] = ""


@dataclass(frozen=True)
class Button:
    id: str
    label: str
    icon: int
    color: int
    action: Action

    @property
    def hold(self):
        return self.action.kind == "lock"


def read_action(value):
    if not isinstance(value, dict):
        raise ValueError("action must be an object")
    kind = value.get("type")
    if not isinstance(kind, str):
        raise ValueError("action.type must be a string")
    fields = {"app": "path", "web": "url", "keys": "keys"}
    if kind in MEDIA_KEYS or kind == "lock":
        if value.keys() == {"type"}:
            return Action(kind)
    elif kind in fields and value.keys() == {"type", fields[kind]}:
        argument = value[fields[kind]]
        if kind == "app" and isinstance(argument, str):
            path = Path(os.path.expandvars(argument))
            if path.is_absolute() and path.drive and not path.drive.startswith("\\") and path.suffix.lower() == ".exe":
                return Action(kind, str(path))
        elif kind == "web" and isinstance(argument, str) and all(33 <= ord(c) < 127 for c in argument):
            url = urlsplit(argument)
            if url.scheme in {"https", "http"} and url.hostname and url.username is None and url.password is None:
                return Action(kind, argument)
        elif kind == "keys" and isinstance(argument, list) and 1 <= len(argument) <= 5:
            if all(isinstance(key, str) for key in argument):
                modifiers, key = argument[:-1], argument[-1]
                if (len(set(modifiers)) == len(modifiers) and all(m in MODIFIERS for m in modifiers)
                        and key in KEYS and not (key == "L" and "WIN" in modifiers)):
                    return Action(kind, tuple(MODIFIERS[m] for m in modifiers) + (KEYS[key],))
    raise ValueError(f"invalid action: {kind}")


def read_button(value, seen):
    if not isinstance(value, dict) or value.keys() != {"id", "label", "icon", "color", "action"}:
        raise ValueError("button must contain id, label, icon, color and action")
    id_, label, icon, color = (value[name] for name in ("id", "label", "icon", "color"))
    if not isinstance(id_, str) or not ID.fullmatch(id_) or id_ in seen:
        raise ValueError("button id is invalid or duplicated")
    if not isinstance(label, str) or not LABEL.fullmatch(label) or not label.strip():
        raise ValueError(f"invalid display label: {id_}")
    if icon not in ICONS or not isinstance(color, str) or not re.fullmatch(r"#[0-9A-Fa-f]{6}", color):
        raise ValueError(f"invalid icon or color: {id_}")
    button = Button(id_, label, ICONS.index(icon), int(color[1:], 16), read_action(value["action"]))
    seen.add(id_)
    return button


@dataclass(frozen=True)
class ShortcutConfig:
    pages: tuple[tuple[Button | None, ...], ...]
    home: tuple[str | None, ...] = ()
    page_names: tuple[str | None, ...] = ()


def read_shortcuts(path):
    data = parse_json(path.read_text(encoding="utf-8-sig"))
    if not isinstance(data, dict) or "pages" not in data or data.keys() - {"pages", "home", "page_names"}:
        raise ValueError("shortcut config must have a pages array")
    pages = data["pages"]
    if not isinstance(pages, list) or not 1 <= len(pages) <= MAX_PAGES:
        raise ValueError(f"expected 1–{MAX_PAGES} pages")
    seen = set()
    result = []
    for page in pages:
        if not isinstance(page, list) or len(page) > SLOTS:
            raise ValueError(f"a page must contain at most {SLOTS} slots")
        result.append(tuple(None if item is None else read_button(item, seen) for item in page))
    home = data.get("home", [])
    if "home" not in data:
        default_ids = ("discord_mic", "discord_deafen", "discord_vol_down", "discord_vol_up")
        defaults = [id_ if id_ in seen else None for id_ in default_ids]
        if any(defaults):
            home = defaults
    if not isinstance(home, list) or len(home) > HOME_SLOTS:
        raise ValueError(f"home must contain at most {HOME_SLOTS} shortcut IDs")
    if any(item is not None and (not isinstance(item, str) or item not in seen) for item in home):
        raise ValueError("home entries must refer to existing shortcut IDs or be null")
    names = data.get("page_names", [None] * len(pages))
    if not isinstance(names, list) or len(names) != len(pages):
        raise ValueError("page_names must have one entry per page")
    if any(name is not None and (not isinstance(name, str) or not PAGE_NAME.fullmatch(name) or not name.strip())
           for name in names):
        raise ValueError("page_names entries must be 1–16 display characters or null")
    return ShortcutConfig(tuple(result), tuple(home), tuple(names))


def read_pages(path):
    return read_shortcuts(path).pages


# INPUT's union must include MOUSEINPUT so sizeof(INPUT) matches the Windows ABI.
class KeyboardInput(ctypes.Structure):
    _fields_ = [("vk", wintypes.WORD), ("scan", wintypes.WORD), ("flags", wintypes.DWORD),
                ("time", wintypes.DWORD), ("extra", ctypes.c_size_t)]


class MouseInput(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG), ("data", wintypes.DWORD),
                ("flags", wintypes.DWORD), ("time", wintypes.DWORD), ("extra", ctypes.c_size_t)]


class InputData(ctypes.Union):
    _fields_ = [("mouse", MouseInput), ("keyboard", KeyboardInput)]


class Input(ctypes.Structure):
    _fields_ = [("type", wintypes.DWORD), ("data", InputData)]


def insert_keys(send, events):
    entries = (Input * len(events))(*events)
    return send(len(entries), entries, ctypes.sizeof(Input))


def release_keys(send, pending):
    # A failed key-up must not prevent the other keys from being released.
    for _ in range(2):
        failed = []
        for event in reversed(pending):
            try:
                if insert_keys(send, (event,)) == 1:
                    continue
            except Exception:
                pass
            failed.append(event)
        if not failed:
            return
        pending = list(reversed(failed))
    raise OSError("Windows did not accept all shortcut key releases")


def send_key_sequence(send, down, up, *, paced):
    pending = []
    try:
        if not paced:
            pending = list(up)
            events = (*down, *reversed(up))
            sent = insert_keys(send, events)
            if sent == len(events):
                pending.clear()
                return
            # SendInput inserts a prefix of the batch. The media key is released
            # only if its key-down was accepted and its key-up was not.
            still_down = min(sent, len(down)) - max(0, sent - len(down))
            del pending[still_down:]
            raise OSError("Windows did not accept the complete shortcut")

        for index, (press, release) in enumerate(zip(down, up)):
            # Keep a release ready even if the call raises before reporting its count.
            pending.append(release)
            if insert_keys(send, (press,)) != 1:
                pending.pop()
                raise OSError("Windows did not accept a shortcut key-down")
            sleep(MAIN_KEY_HOLD_SECONDS if index == len(down) - 1 else KEY_GAP_SECONDS)

        while pending:
            if insert_keys(send, (pending[-1],)) != 1:
                raise OSError("Windows did not accept a shortcut key-up")
            pending.pop()
            if pending:
                sleep(KEY_GAP_SECONDS)
    finally:
        if pending:
            release_keys(send, pending)


def scan_code_keys(user32, keys):
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.GetWindowThreadProcessId.argtypes = (wintypes.HWND, ctypes.POINTER(wintypes.DWORD))
    user32.GetWindowThreadProcessId.restype = wintypes.DWORD
    user32.GetKeyboardLayout.argtypes = (wintypes.DWORD,)
    user32.GetKeyboardLayout.restype = wintypes.HANDLE
    user32.MapVirtualKeyExW.argtypes = (wintypes.UINT, wintypes.UINT, wintypes.HANDLE)
    user32.MapVirtualKeyExW.restype = wintypes.UINT
    window = user32.GetForegroundWindow()
    thread = user32.GetWindowThreadProcessId(window, None) if window else 0
    layout = user32.GetKeyboardLayout(thread)

    entries = []
    for key in keys:
        scan = user32.MapVirtualKeyExW(LEFT_MODIFIERS.get(key, key), MAPVK_VK_TO_VSC_EX, layout)
        prefix = scan >> 8
        if not scan or prefix not in (0, 0xE0):
            raise OSError(f"Windows could not map shortcut key {key:#x} to a scan code")
        flags = KEYEVENTF_SCANCODE
        if prefix == 0xE0:
            flags |= KEYEVENTF_EXTENDEDKEY
        entries.append((0, scan & 0xFF, flags))
    return entries


def send_keys(keys, *, paced=True):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.GetAsyncKeyState.argtypes = (ctypes.c_int,)
    user32.GetAsyncKeyState.restype = ctypes.c_short
    relevant_keys = set(keys) | set(MODIFIERS.values()) | {0x5C}
    if any(user32.GetAsyncKeyState(key) & 0x8000 for key in relevant_keys):
        raise OSError("a shortcut key is already held on the keyboard")
    send = user32.SendInput
    send.argtypes = (wintypes.UINT, ctypes.POINTER(Input), ctypes.c_int)
    send.restype = wintypes.UINT

    if paced:
        entries = scan_code_keys(user32, keys)
    else:
        # System volume and media keys retain their virtual-key batch.
        entries = [(key, 0, KEYEVENTF_EXTENDEDKEY if key in EXTENDED_KEYS else 0) for key in keys]

    def event(entry, released):
        key, scan, flags = entry
        if released:
            flags |= KEYEVENTF_KEYUP
        return Input(1, InputData(keyboard=KeyboardInput(key, scan, flags, 0, 0)))

    down = tuple(event(entry, False) for entry in entries)
    up = tuple(event(entry, True) for entry in entries)
    send_key_sequence(send, down, up, paced=paced)


def execute_action(action):
    if action.kind == "app":
        if not Path(action.argument).is_file():
            raise FileNotFoundError(action.argument)
        subprocess.Popen([action.argument], shell=False)
    elif action.kind == "web":
        if not webbrowser.open(action.argument, new=2):
            raise OSError("no browser accepted the URL")
    elif action.kind == "keys":
        send_keys(action.argument)
    elif action.kind in MEDIA_KEYS:
        send_keys((MEDIA_KEYS[action.kind],), paced=False)
    elif action.kind == "lock":
        user32 = ctypes.WinDLL("user32", use_last_error=True)
        if not user32.LockWorkStation():
            raise OSError("Windows did not accept the lock request")
    else:
        raise ValueError("unknown action")
