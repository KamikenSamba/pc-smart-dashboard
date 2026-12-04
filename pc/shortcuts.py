"""Load the local shortcut allowlist and execute Windows actions."""
import ctypes
from ctypes import wintypes
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import subprocess
from urllib.parse import urlsplit
import webbrowser

MAX_PAGES = 8
SLOTS = 12
ICONS = ("app", "web", "key", "volume", "mute", "play", "next", "previous", "lock")
ID = re.compile(r"[A-Za-z0-9_-]{1,16}")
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


def read_pages(path):
    data = parse_json(path.read_text(encoding="utf-8-sig"))
    if not isinstance(data, dict) or data.keys() != {"pages"}:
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
    return tuple(result)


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


def send_keys(keys):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    user32.GetAsyncKeyState.argtypes = (ctypes.c_int,)
    user32.GetAsyncKeyState.restype = ctypes.c_short
    relevant_keys = set(keys) | set(MODIFIERS.values()) | {0x5C}
    if any(user32.GetAsyncKeyState(key) & 0x8000 for key in relevant_keys):
        raise OSError("a shortcut key is already held on the keyboard")
    send = user32.SendInput
    send.argtypes = (wintypes.UINT, ctypes.POINTER(Input), ctypes.c_int)
    send.restype = wintypes.UINT

    def event(key, released):
        flags = (0x01 if key in EXTENDED_KEYS else 0) | (0x02 if released else 0)
        return Input(1, InputData(keyboard=KeyboardInput(key, 0, flags, 0, 0)))

    events = (Input * (2 * len(keys)))(
        *(event(key, False) for key in keys), *(event(key, True) for key in reversed(keys))
    )
    sent = send(len(events), events, ctypes.sizeof(Input))
    if sent != len(events):
        if sent:
            releases = (Input * len(keys))(*(event(key, True) for key in reversed(keys)))
            send(len(releases), releases, ctypes.sizeof(Input))
        raise OSError("Windows did not accept the complete shortcut")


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
        send_keys((MEDIA_KEYS[action.kind],))
    elif action.kind == "lock":
        user32 = ctypes.WinDLL("user32", use_last_error=True)
        if not user32.LockWorkStation():
            raise OSError("Windows did not accept the lock request")
    else:
        raise ValueError("unknown action")
