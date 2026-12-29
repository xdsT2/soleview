"""Interactive Windows regression. Run with Python, Pillow and pywin32:
    python tests/tools/verify_picture_borderless.py build/soleview.exe
Uses only its own HWNDs and a temporary profile. No global input or screen capture.
"""
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from PIL import Image, ImageChops, ImageDraw
import win32api as api
import win32con as win
import win32event
import win32gui as gui
import win32process
import win32ui


def wait_for(query, timeout=6):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        result = query()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {query}")


def window(thread, layered):
    found = []

    def collect(hwnd, _):
        if gui.IsWindowVisible(hwnd) and gui.GetWindowText(hwnd).startswith("grid.png"):
            style = gui.GetWindowLong(hwnd, win.GWL_EXSTYLE)
            if bool(style & win.WS_EX_LAYERED) == layered:
                found.append(hwnd)

    gui.EnumThreadWindows(thread, collect, None)
    return next(iter(found), None)


def capture(hwnd):
    _, _, width, height = gui.GetClientRect(hwnd)
    dc = gui.GetWindowDC(hwnd)
    source = win32ui.CreateDCFromHandle(dc)
    target = source.CreateCompatibleDC()
    buf = win32ui.CreateBitmap()
    buf.CreateCompatibleBitmap(source, width, height)
    old = target.SelectObject(buf)
    try:
        assert ctypes.windll.user32.PrintWindow(hwnd, target.GetSafeHdc(), 2)
        return Image.frombytes("RGB", (width, height), buf.GetBitmapBits(True), "raw", "BGRX")
    finally:
        target.SelectObject(old)
        gui.DeleteObject(buf.GetHandle())
        target.DeleteDC()
        source.DeleteDC()
        gui.ReleaseDC(hwnd, dc)


def drag(hwnd, dx, dy):
    left, top, right, bottom = gui.GetWindowRect(hwnd)
    point = ((left + right) // 2, (top + bottom) // 2)
    for i in range(10):
        pos = tuple(a + round(min(i, 8) * b / 8) for a, b in zip(point, (dx, dy)))
        local = gui.ScreenToClient(hwnd, pos)
        event = win.WM_LBUTTONDOWN if i == 0 else win.WM_LBUTTONUP if i == 9 else win.WM_MOUSEMOVE
        gui.PostMessage(hwnd, event, win.MK_LBUTTON if i < 9 else 0, api.MAKELONG(*local))
        time.sleep(0.05)
    expected = (left + dx, top + dy, right + dx, bottom + dy)
    assert gui.GetWindowRect(hwnd) == expected, (gui.GetWindowRect(hwnd), expected)
    gui.PostMessage(hwnd, win.WM_MOUSEMOVE, 0, api.MAKELONG(140, 170))
    time.sleep(0.15)
    assert gui.GetWindowRect(hwnd) == expected, "continued moving after release"


def zoom(hwnd, step):
    anchor = gui.ClientToScreen(hwnd, (105, 145))
    gui.PostMessage(hwnd, win.WM_MOUSEWHEEL, api.MAKELONG(0, step * 120 & 0xffff),
                    api.MAKELONG(*anchor))
    time.sleep(0.45)
    return gui.GetWindowRect(hwnd)


def verify(exe, root):
    image = Image.new("RGB", (512, 512), "white")
    painter = ImageDraw.Draw(image)
    for y in range(16):
        for x in range(y % 2, 16, 2):
            painter.rectangle((32*x, 32*y, 32*x+31, 32*y+31), fill="black")
    sample = root / "grid.png"
    image.save(sample)
    config = root / "profile.ini"
    config.write_text("[config]\ncheck_updates=false\nview\\show_zoom_control=false\n")
    args = [str(exe), "--smoke", "pictureborderless,hover:-20:-20", str(sample)]
    env = dict(os.environ, SOLEVIEW_CONFIG_PATH=str(config), TEMP=str(root), TMP=str(root),
               QT_SCALE_FACTOR="1", QT_ENABLE_HIGHDPI_SCALING="0", SOLEVIEW_CLOSE_AFTER_MS="18000")
    start = win32process.STARTUPINFO()
    handle, _, _, thread = win32process.CreateProcess(
        None, subprocess.list2cmdline(args), None, None, False, 0, env, str(exe.parent), start)
    try:
        original = gui.GetWindowRect(wait_for(lambda: window(thread, False)))
        hwnd = wait_for(lambda: window(thread, True))
        time.sleep(1.6)
        # Avoid the native rounded corners and the edge hover controls.
        interior = (6, 6, 506, 506)
        before = capture(hwnd)
        assert before.size == image.size, before.size
        assert not ImageChops.difference(before.crop(interior), image.crop(interior)).getbbox()
        drag(hwnd, 176, -35)
        after = capture(hwnd)
        assert not ImageChops.difference(before, after).getbbox(), "image panned inside its window"
        left, top, right, bottom = gui.GetWindowRect(hwnd)
        assert zoom(hwnd, 1) == (left - 64, top - 64, right + 64, bottom + 64)
        drag(hwnd, -50, 45)
        assert zoom(hwnd, -1) == (left - 50, top + 45, right - 50, bottom + 45)
        assert not ImageChops.difference(capture(hwnd).crop(interior), image.crop(interior)).getbbox()
        gui.PostMessage(hwnd, win.WM_KEYDOWN, win.VK_ESCAPE, 1)
        normal = wait_for(lambda: window(thread, False))
        wait_for(lambda: gui.GetWindowRect(normal) == original)
        print("PASS: checker, drag, release, off-centre zoom, drag while zoomed, restore")
    finally:
        for layered in (True, False):
            hwnd = window(thread, layered)
            if hwnd:
                gui.PostMessage(hwnd, win.WM_CLOSE, 0, 0)
        win32event.WaitForSingleObject(handle, 20000)


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(-4)
    binary = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="picture-window-", dir=binary.parent) as folder:
        verify(binary, Path(folder))
