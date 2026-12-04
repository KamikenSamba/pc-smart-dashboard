"""Non-blocking shortcut traffic on the monitor's existing serial connection."""
from collections import deque
from concurrent.futures import Future
import json
import re
import secrets
from threading import Thread
import time

import serial

if __package__:
    from .shortcuts import HOME_PAGE, ID, MEDIA_KEYS, execute_action, parse_json
else:
    from shortcuts import HOME_PAGE, ID, MEDIA_KEYS, execute_action, parse_json

POLL_SECONDS = 0.015
OFFER_SECONDS = 1
MAX_LINE = 256
MAX_REQUESTS = 4096
TOKEN = re.compile(r"[0-9a-f]{16}")


def wire(frame):
    return (json.dumps(frame, separators=(",", ":"), ensure_ascii=True) + "\n").encode("ascii")


class Lines:
    def __init__(self):
        self.line = bytearray()
        self.discard = False

    def feed(self, chunk):
        for byte in chunk:
            if byte == 10:
                if not self.discard and self.line:
                    try:
                        yield parse_json(self.line.decode("ascii"))
                    except ValueError:
                        pass
                self.line.clear()
                self.discard = False
            elif not self.discard:
                if byte == 0 or len(self.line) >= MAX_LINE:
                    self.discard = True
                else:
                    self.line.append(byte)


class ActionWorker:
    """One action at a time across reconnects, with no queue of actions."""
    def __init__(self, execute=execute_action):
        self.execute = execute
        self.future = None

    def submit(self, action):
        if self.future is not None and not self.future.done():
            return None
        future = self.future = Future()

        def run():
            if future.set_running_or_notify_cancel():
                try:
                    self.execute(action)
                except Exception as error:
                    future.set_exception(error)
                else:
                    future.set_result(None)

        # Interpreter shutdown must allow keyboard actions to release their keys.
        sends_keys = action.kind == "keys" or action.kind in MEDIA_KEYS
        Thread(target=run, daemon=not sends_keys, name="dashboard-shortcut").start()
        return future


class ShortcutSession:
    def __init__(self, config, worker, logger):
        self.config = config
        self.buttons = {button.id: button for page in config.pages for button in page if button is not None}
        self.home = tuple(self.buttons[id_] if id_ is not None else None for id_ in config.home)
        self.worker = worker
        self.logger = logger
        self.pending = None
        self.peer = False
        self.page_output = deque()
        self.replies = deque(maxlen=16)
        self.new_token()

    def new_token(self):
        self.token = secrets.token_hex(8)
        self.seen = set()
        self.page_output.clear()
        self.replies.clear()
        self.next_offer = 0

    def close(self):
        if self.pending is not None:
            self.pending[2].cancel()

    def accept(self, frame):
        if frame == {"type": "shortcut_hello"}:
            self.peer = True
            return
        if not self.peer or not isinstance(frame, dict) or frame.get("session") != self.token:
            return
        kind = frame.get("type")
        if kind == "shortcut_page" and frame.keys() == {"type", "session", "page"}:
            page = frame["page"]
            if type(page) is int and 0 <= page < len(self.config.pages):
                name = self.config.page_names[page] if self.config.page_names else None
                self.prepare_page(page, self.config.pages[page], name)
            elif type(page) is int and page == HOME_PAGE and self.home:
                self.prepare_page(page, self.home)
        elif kind == "shortcut_press" and frame.keys() == {"type", "session", "request", "id", "hold"}:
            self.press(frame)

    def prepare_page(self, page, buttons, name=None):
        self.page_output.clear()
        mask = 0
        for index, button in enumerate(buttons):
            if button is not None:
                mask |= 1 << index
                self.page_output.append(self.packet(
                    "shortcut_slot", page=page, slot=index, id=button.id, label=button.label,
                    icon=button.icon, color=button.color, hold=button.hold,
                ))
        fields = {"name": name} if name is not None else {}
        self.page_output.append(self.packet("shortcut_end", page=page, mask=mask, **fields))

    def packet(self, kind, **fields):
        return wire({"type": kind, "session": self.token, **fields})

    def reply(self, request, status):
        self.replies.append(self.packet("shortcut_result", request=request, status=status))

    def press(self, frame):
        request, id_, hold = frame["request"], frame["id"], frame["hold"]
        if not isinstance(request, str) or not TOKEN.fullmatch(request):
            return
        if request in self.seen:
            if self.pending is None or request != self.pending[0]:
                self.reply(request, "duplicate")
            return
        if len(self.seen) >= MAX_REQUESTS:
            self.reply(request, "busy")
            return
        self.seen.add(request)
        button = self.buttons.get(id_) if isinstance(id_, str) and ID.fullmatch(id_) else None
        if button is None or type(hold) is not bool or hold != button.hold:
            self.reply(request, "rejected")
            return
        # A completed action's result is sent before accepting another request,
        # so even a burst of frames cannot overwrite a pending result.
        if self.pending is not None:
            self.reply(request, "busy")
            return
        future = self.worker.submit(button.action)
        if future is None:
            self.reply(request, "busy")
        else:
            self.pending = (request, button.id, future)

    def next_packet(self, now):
        if not self.peer:
            return None
        if self.pending is not None and self.pending[2].done():
            request, id_, future = self.pending
            self.pending = None
            try:
                future.result()
            except Exception as error:
                self.logger.warning("Shortcut %s failed: %s", id_, error)
                self.reply(request, "error")
            else:
                self.logger.info("Shortcut %s accepted by Windows", id_)
                self.reply(request, "ok")
        if self.replies:
            return self.replies.popleft()
        if len(self.seen) >= MAX_REQUESTS and self.pending is None:
            self.new_token()
        if now >= self.next_offer:
            self.next_offer = now + OFFER_SECONDS
            fields = {"home": True} if self.home else {}
            return self.packet("shortcut_offer", pages=len(self.config.pages), **fields)
        if self.page_output:
            return self.page_output.popleft()
        return None


def run_duplex(port, config, worker, sample, logger, *, clock=time.monotonic, sleep=time.sleep):
    """Pace metrics, page output and serial reads in a single port owner."""
    port.timeout = port.write_timeout = 0
    port.reset_input_buffer()
    session = ShortcutSession(config, worker, logger)
    lines = Lines()
    sample()  # Establish psutil's non-blocking CPU baseline.
    next_sample = clock() + 1
    blocked_since = None
    try:
        while True:
            now = clock()
            for frame in lines.feed(port.read(min(port.in_waiting, 512))):
                session.accept(frame)
            if port.out_waiting:
                if blocked_since is None:
                    blocked_since = now
                elif now - blocked_since > 1:
                    raise serial.SerialTimeoutException("serial output stalled")
            else:
                blocked_since = None
                if now >= next_sample:
                    message = sample()
                    next_sample = now + 1
                    print(message.decode("ascii").strip())
                else:
                    message = session.next_packet(now)
                if message and port.write(message) != len(message):
                    raise serial.SerialException("incomplete serial write")
            sleep(POLL_SECONDS)
    finally:
        session.close()
