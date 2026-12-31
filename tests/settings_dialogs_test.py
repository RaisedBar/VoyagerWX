"""Checks Find Setting, the MIDI settings and the question about saving, in the running program on a hidden desktop.

    python tests/settings_dialogs_test.py [path of the program]

Needs Windows and comtypes, like accessibility_test.py, whose tools it uses. The program has no MIDI ports, and its settings
are not changed: the MIDI settings are cancelled. The searches are under "find" in accessibility.json: the words, how the
first result starts, and the name of the control that gets the focus.
"""
import sys

sys.coinit_flags = 0
import os
import time
from ctypes import wintypes as w

import accessibility_test as t
from accessibility_test import user32

PRESS, SET_TEXT, GET_CHECK, COMMAND, CLOSE = 0xF5, 0x0C, 0xF0, 0x111, 0x10


def open_dialog(app, command):
    before = app.windows()
    user32.PostMessageW(w.HWND(app.main), COMMAND, t.menu_id(app, command), 0)
    dialog = app.dialog(below=before)
    time.sleep(0.5)
    app.settle()
    return dialog


def button(app, dialog, label):
    return next((h for h in app.children(dialog) if t.class_of(h) == "Button" and
                 t.text_of(h).replace("&", "") == label), None)


def press(app, dialog, label):
    user32.PostMessageW(w.HWND(button(app, dialog, label)), PRESS, 0, 0)
    app.gone(dialog)
    time.sleep(0.6)  # a page changes 0.3 s after its name is said
    app.settle()


def finds(app, settings, report):
    command = next(c for c in settings["dialogs"] if c.startswith("Find"))

    def search(words):
        dialog = open_dialog(app, command)
        report.check(app.name(app.focus()) == "Search", "Find Setting opens on %r" % app.name(app.focus()))
        box = next(h for h in app.children(dialog) if t.class_of(h) == "Edit")
        user32.SendMessageW(w.HWND(box), SET_TEXT, 0, t.ctypes.c_wchar_p(words))
        app.settle()
        found = next(h for h in app.children(dialog) if t.class_of(h) == "ListBox")
        lines = []
        for i in range(user32.SendMessageW(w.HWND(found), 0x018B, 0, 0)):  # LB_GETCOUNT
            buffer = t.ctypes.create_unicode_buffer(400)
            user32.SendMessageW(w.HWND(found), 0x0189, i, buffer)  # LB_GETTEXT
            lines.append(buffer.value)
        return dialog, app.name(found), lines

    dialog, name, lines = search("no such setting")
    report.check(name == "Results, no settings found" and not lines, "nothing found: %r, %r" % (name, lines))
    report.check(not user32.IsWindowEnabled(w.HWND(button(app, dialog, "Go to setting"))),
                 "Go to setting can be pressed with nothing found")
    t.close_dialog(app, report, dialog, "Find Setting")
    for words, first, control in settings["find"]:
        dialog, name, lines = search(words)
        if os.environ.get("SHOW_RESULTS"):
            print(words, "->", name, lines[:4])
        report.check(lines and lines[0].startswith(first), "%s: the first result is %r, not %r" % (words, lines[:1], first))
        if not lines:
            t.close_dialog(app, report, dialog, "Find Setting")
            continue
        press(app, dialog, "Go to setting")
        h = app.focus()
        report.check(h and user32.IsWindowVisible(w.HWND(h)) and app.name(h).startswith(control),
                     "%s: the focus is on %r, not %r" % (words, app.name(h) if h else None, control))


def midi_settings(app, settings, report):
    dialog = open_dialog(app, "Settings")
    h = app.focus()
    report.check(t.class_of(h) == "ComboBox" and app.name(h).startswith("MIDI input"),
                 "the MIDI settings open on %r" % app.name(h))
    live = [h for h in app.children(app.main) if t.class_of(h) == "Button" and app.name(h).startswith("Live: ")]
    box = next((h for h in app.children(dialog) if t.class_of(h) == "Button" and " live " in t.text_of(h).replace("&", "")
                and "Log" not in t.text_of(h)), None)
    report.check(bool(box) == bool(live), "%d Live check boxes, and the MIDI settings have %s for them" %
                 (len(live), "one" if box else "none"))
    if box:
        want = user32.SendMessageW(w.HWND(box), GET_CHECK, 0, 0)
        for h in live:
            report.check(user32.SendMessageW(w.HWND(h), GET_CHECK, 0, 0) == want, "Live doesn't start as the MIDI settings say")
    t.close_dialog(app, report, dialog, "MIDI settings")


def saving(app, settings, report):
    name = next((h for h in app.children(app.main) if t.class_of(h) == "Edit" and user32.IsWindowVisible(w.HWND(h)) and
                 app.name(h).endswith(" name")), None)
    if not name:
        report.note("no name to change, so the question about saving was not tried")
        return
    user32.SendMessageW(w.HWND(name), SET_TEXT, 0, t.ctypes.c_wchar_p("Changed"))
    app.settle()

    def ask():
        before = app.windows()
        user32.PostMessageW(w.HWND(app.main), CLOSE, 0, 0)
        dialog = app.dialog(below=before)
        time.sleep(0.4)
        return dialog

    dialog = ask()
    labels = [t.text_of(h).replace("&", "") for h in app.children(dialog) if t.class_of(h) == "Button"]
    report.check(labels == ["Yes", "No", "Cancel"], "the buttons are %r" % labels)
    press(app, dialog, "Cancel")
    report.check(app.running() and user32.IsWindowVisible(w.HWND(app.main)), "Cancel closed the program")
    dialog = ask()
    user32.PostMessageW(w.HWND(dialog), CLOSE, 0, 0)  # as Escape
    app.gone(dialog)
    time.sleep(0.5)
    report.check(app.running() and user32.IsWindowVisible(w.HWND(app.main)), "Escape closed the program")
    dialog = ask()
    user32.PostMessageW(w.HWND(button(app, dialog, "No")), PRESS, 0, 0)
    app.wait(lambda: not app.running(), "the program to close after No")


def everything(settings, report):
    app = t.start(settings)
    try:
        t.close_first(app, report)
        if settings.get("find"):
            finds(app, settings, report)
        midi_settings(app, settings, report)
        report.check(app.running(), "the program stopped")
        saving(app, settings, report)
    finally:
        app.close()


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "accessibility.json"), encoding="utf-8") as f:
        settings = t.json.load(f)
    report = t.run_group(everything, settings)
    for app in t.running:
        if app.info.process and app.running():
            t.kernel32.TerminateProcess(app.info.process, 1)
    for line in report.lines:
        print(line)
    print("%d checks, %d failed" % (report.checks, report.failures))
    sys.stdout.flush()
    os._exit(1 if report.failures else 0)


if __name__ == "__main__":
    main()
