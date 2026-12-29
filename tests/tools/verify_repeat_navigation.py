"""#120 Windows 回归。参数为本地测试版 exe 和 Z049-新西兰风光原始目录。

依赖 pywin32。在独立桌面上只向测试进程发送按键。普通窗口从首绘后 190 ms 开始，
无边框等待内置 smoke 命令进入模式。检查实际绘制序列、末图升清和无边框倍率。
"""
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import uuid

import win32api
import win32con as win
import win32event
import win32gui as gui
import win32process
import win32security
import win32service


def window(desktop, thread):
    for hwnd in desktop.EnumDesktopWindows():
        if (gui.IsWindowVisible(hwnd) and win32process.GetWindowThreadProcessId(hwnd)[0] == thread
                and re.match(r"\d{4}\.jpg", gui.GetWindowText(hwnd), re.I)):
            return hwnd
    return None


def until(deadline):
    while time.monotonic() < deadline:
        time.sleep(min(0.002, max(0, deadline - time.monotonic())))


def check(exe, photos, root, desktop, name, count, borderless, wheel=0):
    config, log = root / "test.ini", root / "events.csv"
    config.write_text("[config]\ncheck_updates=false\nallow_multiple_instances=true\n")
    log.write_bytes(b"")
    args = [str(exe)]
    if borderless:
        args.extend(["--smoke", "pictureborderless"])
    args.append(str(photos / "0001.jpg"))
    env = dict(os.environ, SOLEVIEW_CONFIG_PATH=str(config), SOLEVIEW_PERF_LOG=str(log),
               TEMP=str(root), TMP=str(root), QT_QPA_PLATFORM="windows", QT_SCALE_FACTOR="1",
               QT_ENABLE_HIGHDPI_SCALING="0")
    startup = win32process.STARTUPINFO()
    startup.lpDesktop = "WinSta0\\" + name
    handle, th, _, thread = win32process.CreateProcess(
        None, subprocess.list2cmdline(args), None, None, False, 0, env, str(exe.parent), startup)
    try:
        deadline = time.monotonic() + 12
        while b",first-paint," not in log.read_bytes():
            assert win32event.WaitForSingleObject(handle, 0) == win.WAIT_TIMEOUT, (
                "viewer exited", win32process.GetExitCodeProcess(handle))
            assert time.monotonic() < deadline, "no first paint"
            time.sleep(0.002)
        first = time.monotonic()
        until(first + (1.9 if borderless else 0.19))
        hwnd = window(desktop, thread)
        assert hwnd, "viewer window missing"
        initial = gui.GetWindowRect(hwnd)
        start = time.monotonic()
        key = 1 | (0x4d << 16) | (1 << 24)
        gui.PostMessage(hwnd, win.WM_KEYDOWN, win.VK_RIGHT, key)
        for i in range(count - 2):
            until(start + 0.500 + i * 0.033)
            gui.PostMessage(hwnd, win.WM_KEYDOWN, win.VK_RIGHT, key | (1 << 30))
        time.sleep(0.017)
        gui.PostMessage(hwnd, win.WM_KEYUP, win.VK_RIGHT, ctypes.c_int(key | 0xc0000000).value)
        release = round((time.monotonic() - first) * 1000)
        if wheel:
            # 末张快帧刚出现时滚一格。高清帧可能在缩放动画结束前抵达。
            deadline = time.monotonic() + 1
            while True:
                _, match, rows = log.read_bytes().partition(b"0005.jpg")
                if match and b",show-preview," in rows:
                    assert b",show-full," not in rows, "missed the preview interval"
                    break
                assert time.monotonic() < deadline, "no final preview frame"
                time.sleep(.002)
            anchor = gui.ClientToScreen(hwnd, (105, 145))
            gui.PostMessage(hwnd, win.WM_MOUSEWHEEL, win32api.MAKELONG(0, (wheel*120) & 0xffff),
                            win32api.MAKELONG(*anchor))
        time.sleep(1.9)
        events = [row.split(",", 3) for row in log.read_text("utf-8").splitlines()
                  if row.count(",") >= 3]
        paths = {seq: int(path[-8:-4]) for seq, op, _, path in events
                 if op == "trigger-detail" and re.search(r"\d{4}\.jpg$", path, re.I)}
        origin = next(int(us) for _, op, us, _ in events if op == "first-paint")

        def timeline(name):
            return [(paths[seq], round((int(us) - origin) / 1000))
                    for seq, op, us, _ in events if op == name]

        paints = timeline("first-paint")
        full = timeline("show-full")
        print("borderless", borderless, "wheel", wheel, "paint (index, ms)", paints, "release", release,
              "full", full[-1:], "frame", initial, "->", gui.GetWindowRect(hwnd))
        order = [n for n, _ in paints]
        assert order == sorted(set(order)) and order[0] == 1 and order[-1] == count
        assert len(order) >= (4 if count == 5 else 6), "intermediate pictures missing"
        assert full[-1][0] == count and gui.GetWindowText(hwnd).startswith(f"{count:04d}.jpg")
        assert not any(n != count and t > release + 3 for n, t in paints), "stale frame"
        if borderless:
            # 0001 为 3648×5472，0005 为 5472×3648。升清后保持中心与原图倍率。
            x, y, r, b = initial
            left, top, right, bottom = gui.GetWindowRect(hwnd)
            factor = 1.25 ** wheel
            assert abs((right - left) - (b - y) * factor) <= 2
            assert abs((bottom - top) - (r - x) * factor) <= 2
            assert abs(left + right - x - r) <= 4 and abs(top + bottom - y - b) <= 4
    finally:
        hwnd = window(desktop, thread)
        if hwnd:
            gui.PostMessage(hwnd, win.WM_CLOSE, 0, 0)
        if win32event.WaitForSingleObject(handle, 6000) != win.WAIT_OBJECT_0:
            win32process.TerminateProcess(handle, 1)
            win32event.WaitForSingleObject(handle, 2000)
        th.Close()
        handle.Close()


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(-4)
    binary, folder = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
    assert all((folder / f"{i:04d}.jpg").is_file() for i in range(1, 21))
    name = "SoleViewTest" + uuid.uuid4().hex
    # 开发目录可能继承了低完整性标签。只在临时桌面上允许该测试窗口绘制。
    security = win32security.SECURITY_ATTRIBUTES()
    security.SECURITY_DESCRIPTOR = win32security.ConvertStringSecurityDescriptorToSecurityDescriptor(
        "S:(ML;;NW;;;LW)", win32security.SDDL_REVISION_1)
    private = win32service.CreateDesktop(name, 0, 0x1ff, security)
    try:
        for length, frameless, wheel in [(5, False, 0), (20, False, 0), (5, True, 0),
                                         (5, True, 1), (5, True, -1)]:
            with tempfile.TemporaryDirectory(dir=binary.parent) as temp:
                check(binary, folder, Path(temp), private, name, length, frameless, wheel)
    finally:
        private.CloseDesktop()
