# SPDX-License-Identifier: MIT
"""Runs the x64 SpacewarManager.exe on a desktop of its own, so nothing appears on the screen.

    build_host_tests.cmd app
    python app_test.py

There is no driver on a PC: this covers the window, drawing, the
notification area, files, a second start, autostart, and the way out. The taskbar on that desktop
is a stand-in made here. The program always gets --data, so it never opens the Run key of the
user; the test checks that too.
"""
import ctypes
import json
import pathlib
import sys
import tempfile
import threading
import time
import winreg
from ctypes import wintypes as w

EXE = pathlib.Path(__file__).resolve().parent.parent / "build/test/app/SpacewarManager.exe"
u = ctypes.WinDLL("user32", use_last_error=True)
k = ctypes.WinDLL("kernel32", use_last_error=True)
for f, r, a in [(u.CreateDesktopW, w.HANDLE, [w.LPCWSTR, w.LPVOID, w.LPVOID, w.DWORD, w.DWORD, w.LPVOID]), (u.SetThreadDesktop, w.BOOL, [w.HANDLE]),
                (u.FindWindowW, w.HWND, [w.LPCWSTR, w.LPCWSTR]), (u.PostMessageW, w.BOOL, [w.HWND, w.UINT, w.WPARAM, w.LPARAM]),
                (u.SendMessageTimeoutW, w.LPARAM, [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, w.LPVOID]),
                (u.IsWindowVisible, w.BOOL, [w.HWND]),
                (u.ShowWindow, w.BOOL, [w.HWND, ctypes.c_int]), (u.IsIconic, w.BOOL, [w.HWND]), (u.IsZoomed, w.BOOL, [w.HWND]),
                (u.SetWindowPos, w.BOOL, [w.HWND, w.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, w.UINT]),
                (u.GetClientRect, w.BOOL, [w.HWND, ctypes.POINTER(w.RECT)]),
                (u.DefWindowProcW, w.LPARAM, [w.HWND, w.UINT, w.WPARAM, w.LPARAM]), (u.DestroyWindow, w.BOOL, [w.HWND]),
                (u.CreateWindowExW, w.HWND, [w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD] + [ctypes.c_int] * 4 + [w.HWND, w.HMENU, w.HINSTANCE, w.LPVOID]),
                (k.WaitForSingleObject, w.DWORD, [w.HANDLE, w.DWORD]), (k.GetExitCodeProcess, w.BOOL, [w.HANDLE, w.LPVOID]),
                (k.TerminateProcess, w.BOOL, [w.HANDLE, w.UINT]),
                (k.CreateProcessW, w.BOOL, [w.LPCWSTR, w.LPWSTR, w.LPVOID, w.LPVOID, w.BOOL, w.DWORD, w.LPVOID, w.LPCWSTR, w.LPVOID, w.LPVOID])]:
    f.restype, f.argtypes = r, a


class Startup(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("r", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR), ("n", w.DWORD * 8), ("show", w.WORD), ("cb2", w.WORD), ("r2", w.LPVOID), ("h", w.HANDLE * 3)]


class Process(ctypes.Structure):
    _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("pid", w.DWORD), ("tid", w.DWORD)]


def check(condition, text):
    print(("ok    " if condition else "FAIL  ") + text)
    if not condition:
        for p in running:
            k.TerminateProcess(p.process, 9)
        sys.exit(1)


def start(*arguments):
    s, p = Startup(), Process()
    s.cb, s.desktop = ctypes.sizeof(s), "WinSta0\\SpacewarManagerTest"
    line = ctypes.create_unicode_buffer(" ".join([f'"{EXE}"', "--data", f'"{data}"', *arguments]))
    check(k.CreateProcessW(None, line, None, None, False, 0, None, None, ctypes.byref(s), ctypes.byref(p)), "started " + " ".join(arguments))
    running.append(p)
    return p


def window():
    for _ in range(50):
        h = u.FindWindowW("SpacewarManagerWindow", None)
        if h:
            return h
        time.sleep(0.1)
    return None


def alive(h):
    return u.SendMessageTimeoutW(h, 0, 0, 0, 2, 2000, None) != 0 or ctypes.get_last_error() == 0


def ended(p, seconds=8, expected=0):
    code = w.DWORD(99)
    done = k.WaitForSingleObject(p.process, seconds * 1000) == 0
    k.GetExitCodeProcess(p.process, ctypes.byref(code))
    return done and code.value == expected


def state(h):
    answer = ctypes.c_size_t(99)
    u.SendMessageTimeoutW(h, TRAY_STATE, 0, 0, 2, 3000, ctypes.byref(answer))
    return answer.value


def until(condition, seconds=4):
    end = time.time() + seconds
    while time.time() < end:
        if condition():
            return True
        time.sleep(0.05)
    return False


def run_key():
    """The real entry of the user. Only read."""
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Run") as key:
            return winreg.QueryValueEx(key, "SpacewarManager")
    except FileNotFoundError:
        return None


PROCEDURE = ctypes.WINFUNCTYPE(w.LPARAM, w.HWND, w.UINT, w.WPARAM, w.LPARAM)


class WindowClass(ctypes.Structure):
    _fields_ = [("style", w.UINT), ("procedure", PROCEDURE), ("a", ctypes.c_int), ("b", ctypes.c_int), ("instance", w.HINSTANCE), ("icon", w.HANDLE), ("cursor", w.HANDLE),
                ("brush", w.HANDLE), ("menu", w.LPCWSTR), ("name", w.LPCWSTR)]


class CopyData(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_size_t), ("size", w.DWORD), ("data", ctypes.c_void_p)]


class Taskbar(threading.Thread):
    """Answers Shell_NotifyIcon() on the desktop of the test."""

    def __init__(self):
        super().__init__(daemon=True)
        self.icons, self.infos, self.window, self.ready = set(), [], None, threading.Event()
        self.start()
        self.ready.wait()

    def run(self):
        u.SetThreadDesktop(desktop)

        def procedure(h, message, a, b):
            if message == 0x4A:                 # WM_COPYDATA: signature, NIM_..., NOTIFYICONDATA
                data = ctypes.cast(b, ctypes.POINTER(CopyData)).contents
                signature, action = (ctypes.c_uint32 * 2).from_address(data.data)
                if data.kind != 1 or signature != 0x34753423:
                    return 0
                icon = data.data + 8            # NOTIFYICONDATA with 32-bit handles
                number, flags = (ctypes.c_uint32 * 2).from_address(icon + 8)
                if action == 0:
                    if number in self.icons:
                        return 0
                    self.icons.add(number)
                elif action == 2:
                    self.icons.discard(number)
                if action < 2 and flags & 0x10:  # NIF_INFO
                    self.infos.append((number, ctypes.wstring_at(icon + 804), ctypes.wstring_at(icon + 288)))
                return 1 if action == 2 or number in self.icons else 0
            return u.DefWindowProcW(h, message, a, b)

        self.procedure = PROCEDURE(procedure)
        c = WindowClass(0, self.procedure, 0, 0, None, None, None, None, None, "Shell_TrayWnd")
        u.RegisterClassW(ctypes.byref(c))
        self.window = u.CreateWindowExW(0, "Shell_TrayWnd", "", 0x80000000, 0, 0, 1, 1, None, None, None, None)
        self.ready.set()
        message = w.MSG()
        while u.GetMessageW(ctypes.byref(message), None, 0, 0) > 0:
            u.DispatchMessageW(ctypes.byref(message))


OPEN, TORCH, SHARE_OFF, EXIT, RATE, COMMAND, DRAWN, TRAY_STATE, TRAY = 100, 101, 102, 103, 110, 0x111, 0x8004, 0x8006, 0x8001
NOTICE, RESIZES = 0x8007, 0x8009
CLOSE, SYSCOMMAND, MINIMIZE = 0x10, 0x112, 0xF020
SWP_NOMOVE, SWP_NOZORDER, SWP_NOACTIVATE, SWP_ASYNCWINDOWPOS = 0x0002, 0x0004, 0x0010, 0x4000
HIDDEN, ICON, AUTOSTART, LIMIT, TIMER, AUDIO = 1, 2, 4, 8, 16, 32


def cpu(p):
    """Seconds of processor time so far."""
    t = [ctypes.c_uint64() for _ in range(4)]
    k.GetProcessTimes(p.process, *[ctypes.byref(x) for x in t])
    return (t[2].value + t[3].value) / 1e7


def drawn(h):
    n = ctypes.c_size_t()
    u.SendMessageTimeoutW(h, DRAWN, 0, 0, 2, 2000, ctypes.byref(n))
    return n.value


def resizes(h):
    n = ctypes.c_size_t()
    u.SendMessageTimeoutW(h, RESIZES, 0, 0, 2, 2000, ctypes.byref(n))
    return n.value


running = []
user_entry = run_key()
desktop = u.CreateDesktopW("SpacewarManagerTest", None, None, 0, 0x10000000, None)
check(desktop and u.SetThreadDesktop(desktop), "separate desktop")
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as data:
    settings = pathlib.Path(data) / "settings.json"
    history = pathlib.Path(data) / "history.dat"
    for tab, option in enumerate(("", "--software", "", "", "", "", "")):       # every page once
        app = start("--tab", str(tab), *[option] if option else [])
        h = window()
        check(h and until(lambda: u.IsWindowVisible(h) and drawn(h) > 0), f"page {tab} is drawn")
        check(until(lambda: not state(h) & TIMER), "and no timer runs while nothing moves")
        u.PostMessageW(h, COMMAND, EXIT, 0)
        check(ended(app), "ends with code 0")
    saved = json.loads(settings.read_text("utf-8"))
    check(saved["format"] == "SpacewarManager" and "ypass" not in settings.read_text("utf-8") and history.read_bytes()[:4] == b"EPIH", "settings and history were saved")
    settings.write_text("{ damaged", "utf-8")
    history.write_bytes(b"EPIH damaged")

    # Logon: the program is there before the taskbar.
    app = start("--minimized")
    h = window()
    check(h and alive(h), "starts with damaged files")
    time.sleep(1)
    check(not u.IsWindowVisible(h) and state(h) == HIDDEN, "--minimized without a taskbar: hidden, and waits for one")
    check(ended(start("--tray")) and not u.IsWindowVisible(h), "a second --tray changes nothing")
    taskbar = Taskbar()
    check(until(lambda: state(h) == HIDDEN | ICON) and taskbar.icons == {1}, "the icon follows when the taskbar is there")
    taskbar.icons.clear()
    u.PostMessageW(h, u.RegisterWindowMessageW("TaskbarCreated"), 0, 0)
    check(until(lambda: taskbar.icons == {1}), "a new taskbar gets the icon again")

    # Hidden with nothing switched on: no work at all.
    count, before = drawn(h), cpu(app)
    time.sleep(4)
    used = cpu(app) - before
    check(drawn(h) == count and used < 0.02 and state(h) == HIDDEN | ICON, f"hidden: {used * 1000:.0f} ms of processor time in 4 s, no picture, no timer, no sound capture")

    def hidden():
        return until(lambda: not u.IsWindowVisible(h) and state(h) == HIDDEN | ICON and taskbar.icons == {1})

    def shown():
        return until(lambda: u.IsWindowVisible(h) and not u.IsIconic(h) and not state(h) & HIDDEN and taskbar.icons == {1})

    check(ended(start()) and shown(), "a second start brings the window back; one icon")
    for name, event in (("select", 0x400), ("key", 0x401), ("tap", 0x202), ("double tap", 0x203)):
        u.PostMessageW(h, CLOSE, 0, 0)
        check(hidden() and k.WaitForSingleObject(app.process, 0) != 0, "X hides the window, the program goes on")
        u.PostMessageW(h, TRAY, 0x00100010, 1 << 16 | event)
        check(shown(), f"icon: {name} shows it")
    u.PostMessageW(h, SYSCOMMAND, MINIMIZE, 0)
    check(hidden() and not u.IsIconic(h), "the minimize button hides it")
    check(ended(start()) and shown(), "and back")
    u.ShowWindow(h, 6)
    check(hidden(), "minimized from outside: hidden a moment later")
    check(ended(start()) and shown(), "and back, not minimized")
    for event in (0x205, 0x7B):                 # both messages of one right click
        u.PostMessageW(h, TRAY, 0, 1 << 16 | event)
    time.sleep(0.5)
    check(alive(h), "tray menu")
    u.PostMessageW(h, 0x1F, 0, 0)               # WM_CANCELMODE closes it
    time.sleep(0.2)
    for item in (TORCH, SHARE_OFF):             # there is no driver
        u.PostMessageW(h, COMMAND, item, 0)
        check(alive(h), f"tray menu item {item} without a driver")
    u.PostMessageW(h, NOTICE, 0, 0)
    check(until(lambda: len(taskbar.infos) == 1) and taskbar.infos[0][0] == 1 and "USB-PD" in taskbar.infos[0][2] and taskbar.icons == {1}, "a notification uses the one icon")
    u.PostMessageW(h, COMMAND, EXIT, 0)
    check(ended(app) and not taskbar.icons, "Quit ends the program and removes the icon")

    # Both listeners switched on, but no driver: nobody captures sound in the background.
    options = json.loads(settings.read_text("utf-8"))
    options["glyph"]["mode"] = "music"
    options["haptics"]["music"]["on"] = True
    settings.write_text(json.dumps(options), "utf-8")
    app = start("--minimized")
    h = window()
    check(hidden() and not state(h) & AUDIO, "music modes without a driver: no capture while hidden")
    u.PostMessageW(h, COMMAND, EXIT, 0)
    check(ended(app), "ends")
    app = start("--tab", "2")
    h = window()
    check(until(lambda: state(h) & AUDIO and state(h) & TIMER), "the preview on the glyph page listens and moves")
    u.PostMessageW(h, CLOSE, 0, 0)
    check(until(lambda: state(h) == HIDDEN | ICON), "hidden: the capture and the timer stop")
    u.PostMessageW(h, COMMAND, EXIT, 0)
    check(ended(app), "ends")

    # A start right after Quit takes over from the one that is still ending.
    app = start()
    h = window()
    until(lambda: u.IsWindowVisible(h))
    u.PostMessageW(h, COMMAND, EXIT, 0)
    while u.FindWindowW("SpacewarManagerWindow", None):
        pass
    after = start()
    check(ended(app) and until(lambda: (lambda x: x and u.IsWindowVisible(x))(u.FindWindowW("SpacewarManagerWindow", None))), "a start during the exit still gives a window")
    h = window()
    u.PostMessageW(h, COMMAND, EXIT, 0)
    check(ended(after), "ends")

    # Without the background option X is the end. Also verify coalesced resize and minimize/restore.
    options["app"]["tray"] = False
    settings.write_text(json.dumps(options), "utf-8")
    app = start()
    h = window()
    check(until(lambda: u.IsWindowVisible(h) and drawn(h) > 0), "background option off")
    drawn_before, resizes_before = drawn(h), resizes(h)
    steps = 30
    for i in range(steps):
        u.SetWindowPos(h, None, 0, 0, 420 + i * 16, 520 + i * 6, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS)
    rect = w.RECT()
    check(until(lambda: u.GetClientRect(h, ctypes.byref(rect)) and rect.right >= 840 and drawn(h) > drawn_before), "rapid resize paints at final size")
    delta_drawn, delta_resizes = drawn(h) - drawn_before, resizes(h) - resizes_before
    check(alive(h) and delta_resizes >= 1 and delta_resizes <= delta_drawn and delta_resizes < steps,
          f"resize coalesced ({steps} SetWindowPos -> {delta_resizes} Resize(), {delta_drawn} frames)")
    u.ShowWindow(h, 6)                          # SW_MINIMIZE
    check(until(lambda: u.IsIconic(h) and (state(h) & HIDDEN) != 0), "minimized without tray drops visibility")
    drawn_min = drawn(h)
    u.ShowWindow(h, 9)                          # SW_RESTORE
    check(until(lambda: not u.IsIconic(h) and (state(h) & HIDDEN) == 0 and drawn(h) > drawn_min), "restored without tray repaints cleanly")
    u.PostMessageW(h, CLOSE, 0, 0)
    check(ended(app), "X ends the program")

    # Autostart, in the private registry file of --data.
    check(ended(start("--autostart", "on")), "--autostart on")
    app = start("--minimized")
    h = window()
    check(until(lambda: state(h) & AUTOSTART), "the program sees it")
    check(ended(start("--autostart", "off")) and until(lambda: not state(h) & AUTOSTART), "--autostart off, also while the program runs")

    # --reset-sensor-guard helper mode runs headlessly without conflicting with the running GUI instance.
    helper = start("--reset-sensor-guard")
    hcode = w.DWORD(99)
    hdone = k.WaitForSingleObject(helper.process, 8000) == 0
    k.GetExitCodeProcess(helper.process, ctypes.byref(hcode))
    check(hdone and (hcode.value == 0 or (hcode.value >> 24) in (1, 2, 3)), f"--reset-sensor-guard exits cleanly while app runs (0x{hcode.value:08X})")
    check(alive(h) and not u.IsWindowVisible(h), "running app stays untouched after --reset-sensor-guard")

    u.PostMessageW(h, COMMAND, EXIT, 0)
    check(ended(app), "ends")
    for wrong in (["--autostart"], ["--autostart", "maybe"]):
        check(ended(start(*wrong), expected=2), "wrong usage: " + " ".join(wrong))
check(run_key() == user_entry, "the Run key of the user is unchanged")
print("app_test passed")
