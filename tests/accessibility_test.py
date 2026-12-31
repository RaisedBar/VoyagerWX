"""Runs the real program and checks its accessibility the way a screen reader sees it (Windows UI Automation).

    python tests/accessibility_test.py [path of the program]

Needs Windows, Python 3.8 or later and comtypes (python -m pip install comtypes). It goes through every page of the main
window and the dialogs named in tests/accessibility.json, and checks that every control has a name and that Tab reaches it.
The program runs on hidden desktops, so nothing appears on the screen, takes the focus or makes a screen reader speak.
It can't tell what a screen reader says, and keys sent this way don't reach F1 and other shortcuts in dialogs.
"""
import sys

sys.coinit_flags = 0  # multithreaded COM: makes no hidden windows, which would stop a thread changing desktop

import concurrent.futures
import ctypes
import itertools
import json
import os
import threading
import time
import traceback
from ctypes import wintypes as w

import comtypes
import comtypes.client

comtypes.client.GetModule("UIAutomationCore.dll")
from comtypes.gen import UIAutomationClient as UIA  # noqa: E402

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
ENUM = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user32.CreateDesktopW.restype = w.HANDLE
user32.CreateDesktopW.argtypes = [w.LPCWSTR, w.LPCWSTR, ctypes.c_void_p, w.DWORD, w.DWORD, ctypes.c_void_p]
user32.SetThreadDesktop.argtypes = user32.CloseDesktop.argtypes = [w.HANDLE]
user32.GetThreadDesktop.restype = w.HANDLE
user32.EnumDesktopWindows.argtypes = [w.HANDLE, ENUM, w.LPARAM]
user32.EnumChildWindows.argtypes = [w.HWND, ENUM, w.LPARAM]
user32.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
user32.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, ctypes.c_void_p]
user32.GetMenu.restype = user32.GetSubMenu.restype = w.HMENU
user32.GetMenu.argtypes = [w.HWND]
user32.GetParent.restype = w.HWND
user32.GetSubMenu.argtypes = [w.HMENU, ctypes.c_int]
user32.GetMenuItemCount.argtypes = [w.HMENU]
user32.GetMenuItemID.argtypes = [w.HMENU, ctypes.c_int]
user32.GetMenuItemID.restype = ctypes.c_uint
user32.GetMenuStringW.argtypes = [w.HMENU, w.UINT, w.LPWSTR, ctypes.c_int, w.UINT]
user32.GetWindowLongW.argtypes = [w.HWND, ctypes.c_int]
kernel32.TerminateProcess.argtypes = [w.HANDLE, w.UINT]
kernel32.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
kernel32.CloseHandle.argtypes = [w.HANDLE]

TAB = 0x09
WS_VISIBLE, WS_DISABLED, WS_TABSTOP = 0x10000000, 0x08000000, 0x00010000
WAIT = 90.0  # seconds before giving up on something that should happen
SECONDS = 180  # the longest one group of checks may take


class StartupInfo(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR),
                ("x", w.DWORD), ("y", w.DWORD), ("xs", w.DWORD), ("ys", w.DWORD), ("xc", w.DWORD), ("yc", w.DWORD),
                ("fill", w.DWORD), ("flags", w.DWORD), ("show", w.WORD), ("cbr2", w.WORD), ("r2", ctypes.c_void_p),
                ("i", w.HANDLE), ("o", w.HANDLE), ("e", w.HANDLE)]


class ProcessInfo(ctypes.Structure):
    _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("pid", w.DWORD), ("tid", w.DWORD)]


class GuiInfo(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("flags", w.DWORD), ("active", w.HWND), ("focus", w.HWND), ("capture", w.HWND),
                ("menu", w.HWND), ("move", w.HWND), ("caret", w.HWND), ("rc", w.RECT)]


class Report:
    """The checks of one group, printed together at the end so groups running at once don't mix."""

    def __init__(self, name):
        self.name, self.lines, self.checks, self.failures = name, [], 0, 0

    def check(self, ok, what):
        self.checks += 1
        if not ok:
            self.failures += 1
            self.lines.append("FAILED: " + what)
        return ok

    def note(self, text):
        self.lines.append(text)


def text_of(hwnd):
    buffer = ctypes.create_unicode_buffer(1024)
    copied = ctypes.c_size_t()
    user32.SendMessageTimeoutW(hwnd, 0x000D, 1024, ctypes.cast(buffer, ctypes.c_void_p).value, 2, 3000,
                               ctypes.byref(copied))  # WM_GETTEXT
    return buffer.value


def class_of(hwnd):
    buffer = ctypes.create_unicode_buffer(256)
    user32.GetClassNameW(w.HWND(hwnd), buffer, 256)
    return buffer.value


NO_MIDI = "EDITOR_NO_MIDI"


class App:
    """One copy of the program on a hidden desktop of its own."""

    _numbers = itertools.count()

    def __init__(self, exe, *arguments):
        self.desktop = None
        name = "AccessTest%d_%d" % (os.getpid(), next(self._numbers))
        self.old_desktop = user32.GetThreadDesktop(kernel32.GetCurrentThreadId())
        self.desktop = user32.CreateDesktopW(name, None, None, 0, 0x10000000, None)
        if not self.desktop or not user32.SetThreadDesktop(self.desktop):
            raise ctypes.WinError(ctypes.get_last_error())
        self.uia = comtypes.client.CreateObject(UIA.CUIAutomation, interface=UIA.IUIAutomation)
        # The program must not reach a real instrument: with this variable it has no MIDI ports.
        with open(exe, "rb") as f:
            if NO_MIDI.encode() not in f.read():
                raise SystemExit("%s doesn't know %s, so it could change a real instrument. Build it again." % (exe, NO_MIDI))
        os.environ[NO_MIDI] = "1"
        start, self.info = StartupInfo(), ProcessInfo()
        start.cb, start.desktop = ctypes.sizeof(start), name
        command = ctypes.create_unicode_buffer(" ".join('"%s"' % a for a in (exe,) + arguments))
        if not kernel32.CreateProcessW(exe, command, None, None, False, 0, None, None, ctypes.byref(start),
                                       ctypes.byref(self.info)):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            self.main = self.wait(lambda: next((h for h in self.windows() if user32.GetMenu(h)), None), "the main window")
        except Exception:
            self.close()
            raise

    def close(self):
        """Ends the program if it is still running (only the copy this test started)."""
        if self.running():
            kernel32.TerminateProcess(self.info.process, 1)
            kernel32.WaitForSingleObject(self.info.process, 5000)
        kernel32.CloseHandle(self.info.process)
        kernel32.CloseHandle(self.info.thread)
        self.info.process = self.info.thread = self.uia = None
        if self.desktop:
            user32.SetThreadDesktop(self.old_desktop)
            user32.CloseDesktop(self.desktop)

    def running(self):
        return kernel32.WaitForSingleObject(self.info.process, 0) == 0x102

    def wait(self, condition, what, seconds=WAIT):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            result = condition()
            if result:
                return result
            time.sleep(0.03)
        raise AssertionError("gave up waiting for " + what)

    def settle(self):
        """Waits until the program has dealt with everything sent to it."""
        for _ in range(3):
            user32.SendMessageTimeoutW(self.main, 0, 0, 0, 2, 5000, None)
            time.sleep(0.02)

    # ---- windows ----
    def windows(self):
        found = []

        def each(hwnd, _):
            pid = w.DWORD()
            user32.GetWindowThreadProcessId(w.HWND(hwnd), ctypes.byref(pid))
            if pid.value == self.info.pid and user32.IsWindowVisible(w.HWND(hwnd)):
                found.append(hwnd)
            return True

        user32.EnumDesktopWindows(self.desktop, ENUM(each), 0)
        return found

    def dialog(self, title=None, below=()):
        """Waits for a dialog above the windows in 'below', with the title given if any."""
        def find():
            for hwnd in self.windows():
                if hwnd != self.main and hwnd not in below and class_of(hwnd) == "#32770" and \
                        (title is None or text_of(hwnd) == title):
                    return hwnd
        return self.wait(find, "the dialog " + (title or "to open"))

    def gone(self, hwnd):
        self.wait(lambda: not user32.IsWindow(w.HWND(hwnd)) or not user32.IsWindowVisible(w.HWND(hwnd)),
                  "a dialog to close")
        self.settle()

    def children(self, hwnd):
        found = []
        user32.EnumChildWindows(hwnd, ENUM(lambda h, _: found.append(h) or True), 0)
        return found

    def controls(self, hwnd):
        """The controls Tab should reach."""
        result = []
        for h in self.children(hwnd):
            style = user32.GetWindowLongW(h, -16)
            # The arrows of a number field are part of the field, not a stop of their own
            if style & WS_TABSTOP and style & WS_VISIBLE and not style & WS_DISABLED and \
                    class_of(h) != "msctls_updown32" and \
                    user32.IsWindowVisible(w.HWND(h)):
                result.append(h)
        return result

    def focus(self):
        info = GuiInfo()
        info.cb = ctypes.sizeof(info)
        user32.GetGUIThreadInfo(self.info.tid, ctypes.byref(info))
        return info.focus

    # ---- what a screen reader reads ----
    def element(self, hwnd):
        return self.uia.ElementFromHandle(hwnd)

    def name(self, hwnd):
        """A control's name, without the colon of the label it may come from."""
        for attempt in range(20):
            try:
                return (self.element(hwnd).CurrentName or "").rstrip(":")
            except comtypes.COMError:  # the window is still being made
                if attempt == 19:
                    raise
                time.sleep(0.1)


EDITS = ("edit", "richedit")


def styles(h):
    return user32.GetWindowLongW(w.HWND(h), -16)


def is_edit(h):
    return class_of(h).lower().startswith(EDITS)


def books(app, window):
    """The visible rows of tabs in a window, outermost first."""
    return [h for h in app.children(window) if "SysTabCtl32" in class_of(h) and user32.IsWindowVisible(w.HWND(h))]


def tab_stops(app, window):
    """The controls Tab should reach, with one-line read-only boxes whatever their style. A group of radio buttons is
    one stop, so only the chosen one counts."""
    stops = app.controls(window)
    for h in app.children(window):
        if is_edit(h) and styles(h) & 0x800 and not styles(h) & 4 and styles(h) & WS_VISIBLE and \
                not styles(h) & WS_DISABLED and user32.IsWindowVisible(w.HWND(h)) and h not in stops:
            stops.append(h)
    # A panel or a decimal number field passes the focus on to the controls inside it
    stops = [h for h in stops if not (class_of(h).startswith("wxWindow") and app.children(h))]
    return [h for h in stops if class_of(h) != "Button" or styles(h) & 0xF not in (4, 9) or
            user32.SendMessageW(w.HWND(h), 0xF0, 0, 0) == 1]


def number_fields(app, window):
    """The arrows and the text field of each number field."""
    found = []
    for h in app.children(window):
        if class_of(h) == "msctls_updown32" and user32.IsWindowVisible(w.HWND(h)):
            field = user32.SendMessageW(w.HWND(h), 0x046A, 0, 0) & 0xFFFFFFFF  # UDM_GETBUDDY
            if field:
                found.append((h, field))
    return found


def next_focus(app):
    """Presses Tab and returns where the focus went."""
    before = app.focus()
    user32.PostMessageW(w.HWND(before or app.main), 0x100, TAB, 0x000F0001)
    end = time.monotonic() + 6
    while time.monotonic() < end:
        user32.SendMessageTimeoutW(app.main, 0, 0, 0, 2, 5000, None)
        if app.focus() != before:
            break
        time.sleep(0.005)
    return app.focus()


def check_window(app, report, window, where, done):
    """Checks the controls not checked before (a page of tabs shares the window with the controls around it)."""
    stops = tab_stops(app, window)
    new = [h for h in stops if h not in done]
    done.update(new)
    arrows = {field: h for h, field in number_fields(app, window)}
    for h in new:
        name = app.name(h).strip()
        # A text field whose only name is its own text has none
        nameless = not name or (is_edit(h) and name == text_of(h).strip() and h not in arrows)
        report.check(not nameless, "%s: a control of class %s has no name%s" %
                     (where, class_of(h), " (it reads %s)" % text_of(h)[:40] if text_of(h) else ""))
        if h in arrows:
            wanted = app.name(arrows[h]).strip()
            generic = ("", "Spinner", text_of(arrows[h]))
            report.check(wanted in generic or wanted == name,
                         "%s: the number field %s is read as %s" % (where, wanted, name or "nothing"))
    if not new:
        return
    reached = []
    for _ in range(len(stops) + 5):
        h = next_focus(app)
        if h in reached:
            break
        reached.append(h)
        owner = user32.GetParent(w.HWND(h)) if h else None
        if owner and class_of(owner) == "ComboBox":  # the text field of a list that can also be typed in
            reached.append(owner)
    for h in new:
        report.check(h in reached, "%s: Tab doesn't reach %s (class %s)" % (where, app.name(h) or "a control", class_of(h)))


def check_pages(app, report, window, where, done, end, depth=0, seen=None):
    """Goes through every page of every row of tabs."""
    seen = set() if seen is None else seen
    fresh = [b for b in books(app, window) if b not in seen]
    if not fresh:
        return
    book = fresh[0]
    seen.add(book)
    for i in range(user32.SendMessageW(w.HWND(book), 0x1304, 0, 0)):  # TCM_GETITEMCOUNT
        if time.monotonic() > end:
            report.check(False, "ran out of time at %s page %d; raise SECONDS" % (where, i + 1))
            return
        user32.SendMessageW(w.HWND(book), 0x1330, i, 0)  # TCM_SETCURFOCUS chooses a page as a click does
        time.sleep(0.15)
        app.settle()
        page = "%s page %d" % (where, i + 1)
        check_window(app, report, window, page, done)
        if depth < 3:
            while [b for b in books(app, window) if b not in seen]:
                check_pages(app, report, window, page, done, end, depth + 1, seen)


def menu_id(app, command):
    """The number of a menu command, found by its text without &, shortcut or dots."""
    def search(menu):
        for i in range(max(0, user32.GetMenuItemCount(menu))):
            buffer = ctypes.create_unicode_buffer(300)
            user32.GetMenuStringW(menu, i, buffer, 300, 0x400)
            if buffer.value.split("\t")[0].replace("&", "").rstrip(".").lower() == command.lower():
                return user32.GetMenuItemID(menu, i)
            below = user32.GetSubMenu(menu, i)
            found = search(below) if below else None
            if found:
                return found
    return search(user32.GetMenu(w.HWND(app.main)))


def start(settings):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    exe = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, settings["program"])
    if not os.path.exists(exe):
        raise SystemExit("There is no program at %s. Build it first, or give its path." % exe)
    app = App(os.path.abspath(exe), *settings.get("arguments", []))
    running.append(app)
    time.sleep(settings.get("start_seconds", 2))
    counts = [0]
    while len(counts) < 60 and len(set(counts[-5:])) > 1 or len(counts) < 6:  # until it stops making controls
        time.sleep(0.2)
        counts.append(len(app.children(app.main)))
    return app


running = []


def close_dialog(app, report, dialog, where):
    close = [h for h in app.controls(dialog) if app.name(h) in ("Cancel", "Close", "OK")]
    if report.check(close, "%s has no Cancel, Close or OK button" % where):
        user32.PostMessageW(w.HWND(close[-1]), 0xF5, 0, 0)  # presses it
        app.gone(dialog)


def close_first(app, report):
    """Closes a dialog the program opens by itself, as some do until MIDI ports have been chosen."""
    for h in app.windows():
        if h != app.main and class_of(h) == "#32770":
            close_dialog(app, report, h, "the dialog open at the start, %s," % text_of(h))


def main_pages(settings, report):
    app = start(settings)
    try:
        close_first(app, report)
        done = set()
        check_window(app, report, app.main, "main window", done)
        check_pages(app, report, app.main, "main window", done, time.monotonic() + SECONDS)
        report.note("main window: %d controls checked" % len(done))
        report.check(app.running(), "the program stopped")
    finally:
        app.close()


def dialogs(settings, report):
    app = start(settings)
    try:
        close_first(app, report)
        for command in settings["dialogs"]:
            number = menu_id(app, command)
            if not report.check(number, "there is no menu command " + command):
                continue
            before = app.windows()
            user32.PostMessageW(w.HWND(app.main), 0x111, number, 0)
            dialog = app.dialog(below=before)
            time.sleep(0.5)
            if not report.check(app.controls(dialog), "%s opened a message instead: %s" % (command, text_of(dialog))):
                return
            done = set()
            check_window(app, report, dialog, command, done)
            check_pages(app, report, dialog, command, done, time.monotonic() + SECONDS)
            report.note("%s: %d controls checked" % (command, len(done)))
            close_dialog(app, report, dialog, command)
        report.check(app.running(), "the program stopped")
    finally:
        app.close()


def run_group(work, settings):
    report = Report(work.__name__.replace("_", " "))

    def body():
        comtypes.CoInitializeEx(0)
        try:
            work(settings, report)
        except Exception:
            report.check(False, "the test stopped: " + traceback.format_exc())

    thread = threading.Thread(target=body, daemon=True)  # a new thread, as one that has used a desktop may not change it
    thread.start()
    thread.join(SECONDS + 40)
    report.check(not thread.is_alive(), "the checks did not finish in time")
    return report


def main():
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "accessibility.json"), encoding="utf-8") as f:
        settings = json.load(f)
    if not isinstance(settings, dict):
        raise SystemExit("tests/accessibility.json must hold one object.")
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        reports = list(pool.map(lambda work: run_group(work, settings), (main_pages, dialogs)))
    for app in running:  # ends any copy a stuck check left behind
        if app.running():
            kernel32.TerminateProcess(app.info.process, 1)
    for report in reports:
        for line in report.lines:
            print(line)
    checks, failures = sum(r.checks for r in reports), sum(r.failures for r in reports)
    print("%d checks, %d failed" % (checks, failures))
    sys.stdout.flush()
    os._exit(1 if failures else 0)


if __name__ == "__main__":
    main()
