"""Interactive Windows regression. Run with Python, Pillow and pywin32:
    python tests/tools/verify_picture_borderless.py build/soleview.exe [--screen-trace]
Uses only its own HWNDs and a temporary profile. No global input. The optional
trace needs an unobscured window on the active desktop. It samples a 192 px
square inside the grid using the compositor, without saving any screenshots.
"""
import ctypes
import math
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


def capture(hwnd, center=None):
    _, _, width, height = gui.GetClientRect(hwnd)
    if center:
        width = height = 192
        x, y = center
        assert all(gui.WindowFromPoint((x+i, y+j)) == hwnd
                   for i in (-96, 0, 95) for j in (-96, 0, 95)), "grid obscured"
    dc = gui.GetDC(0) if center else gui.GetWindowDC(hwnd)
    source = win32ui.CreateDCFromHandle(dc)
    target = source.CreateCompatibleDC()
    buf = win32ui.CreateBitmap()
    buf.CreateCompatibleBitmap(source, width, height)
    old = target.SelectObject(buf)
    try:
        if center:
            target.BitBlt((0, 0), (width, height), source, (x-96, y-96),
                          win.SRCCOPY | 0x40000000)  # CAPTUREBLT includes layered windows
        else:
            assert ctypes.windll.user32.PrintWindow(hwnd, target.GetSafeHdc(), 2)
        return Image.frombytes("RGB", (width, height), buf.GetBitmapBits(True), "raw", "BGRX")
    finally:
        target.SelectObject(old)
        gui.DeleteObject(buf.GetHandle())
        target.DeleteDC()
        source.DeleteDC()
        gui.ReleaseDC(0 if center else hwnd, dc)


def drag(hwnd, dx, dy, window_delta=None):
    left, top, right, bottom = gui.GetWindowRect(hwnd)
    point = ((left + right) // 2, (top + bottom) // 2)
    for i in range(10):
        pos = tuple(a + round(min(i, 8) * b / 8) for a, b in zip(point, (dx, dy)))
        local = gui.ScreenToClient(hwnd, pos)
        event = win.WM_LBUTTONDOWN if i == 0 else win.WM_LBUTTONUP if i == 9 else win.WM_MOUSEMOVE
        gui.PostMessage(hwnd, event, win.MK_LBUTTON if i < 9 else 0, api.MAKELONG(*local))
        time.sleep(0.05)
    wx, wy = window_delta if window_delta is not None else (dx, dy)
    expected = (left + wx, top + wy, right + wx, bottom + wy)
    assert gui.GetWindowRect(hwnd) == expected, (gui.GetWindowRect(hwnd), expected)
    gui.PostMessage(hwnd, win.WM_MOUSEMOVE, 0, api.MAKELONG(140, 170))
    time.sleep(0.15)
    assert gui.GetWindowRect(hwnd) == expected, "continued moving after release"


def zoom(hwnd, steps):
    for _ in range(abs(steps)):
        anchor = gui.ClientToScreen(hwnd, (105, 145))
        delta = 120 if steps > 0 else -120
        gui.PostMessage(hwnd, win.WM_MOUSEWHEEL, api.MAKELONG(0, delta & 0xffff),
                        api.MAKELONG(*anchor))
        time.sleep(0.09)
    time.sleep(0.36)
    return gui.GetWindowRect(hwnd)


def marker_box(image):
    red, green, _ = image.split()
    marker = ImageChops.subtract(green, red).point(lambda i: 255 if i > 128 else 0)
    bounds = marker.getbbox()
    assert bounds, "missing marker"
    return bounds


def check_motion(hwnd):
    # PrintWindow alone can render the new image even while DWM shows the previous
    # bitmap at the new origin. Compare the marker with a fixed screen point.
    x, y, right, bottom = gui.GetWindowRect(hwnd)
    cx, cy = (x+right)//2, (y+bottom)//2
    for steps in (1, -1, 2, -2):
        widths = []
        start = time.perf_counter()
        sent = 0
        while (elapsed := time.perf_counter() - start) < 0.32:
            if sent < abs(steps) and elapsed >= 0.02 + sent*0.04:
                delta = 120 if steps > 0 else -120
                gui.PostMessage(hwnd, win.WM_MOUSEWHEEL, api.MAKELONG(0, delta & 0xffff),
                                api.MAKELONG(cx-121, cy-102))
                sent += 1
            left, top, right, bottom = gui.GetWindowRect(hwnd)
            a, b, c, d = marker_box(capture(hwnd, (cx, cy)))
            offset = max(abs(left+right-2*cx), abs(top+bottom-2*cy),
                         abs(a+c-192), abs(b+d-192)) / 2
            assert offset <= 2, (steps, elapsed, offset)
            widths.append(right-left)
        assert len(set(widths)) >= 3, "too few intermediate frames"
        assert all((b-a)*steps >= 0 for a, b in zip(widths, widths[1:])), widths
        print("screen trace:", steps, "steps,", len(widths), "samples,", len(set(widths)), "sizes")


def check_overflow(hwnd):
    work = api.GetMonitorInfo(api.MonitorFromWindow(hwnd, win.MONITOR_DEFAULTTONEAREST))["Work"]
    limit = min(work[2]-work[0], work[3]-work[1])
    steps = math.ceil(math.log(limit / 512, 1.25))

    def marker_width(count):
        x, y, right, bottom = zoom(hwnd, count)
        assert work[0] <= x < right <= work[2] and work[1] <= y < bottom <= work[3]
        assert min(right-x, bottom-y) == limit
        a, b, c, d = marker_box(capture(hwnd))
        assert abs(a+c-(right-x)) <= 3 and abs(b+d-(bottom-y)) <= 3
        return c - a

    before = marker_width(steps)
    after = marker_width(1)
    assert abs(after - 1.25*before) <= 3, (before, after)
    zoom(hwnd, -steps-1)


def verify(exe, root, trace=False):
    image = Image.new("RGB", (512, 512), "white")
    painter = ImageDraw.Draw(image)
    for y in range(16):
        for x in range(y % 2, 16, 2):
            painter.rectangle((32*x, 32*y, 32*x+31, 32*y+31), fill="black")
    painter.rectangle((224, 224, 287, 287), fill="lime")
    sample = root / "grid.png"
    image.save(sample)
    config = root / "profile.ini"
    config.write_text("[config]\ncheck_updates=false\nview\\show_zoom_control=false\n"
                      "view\\show_minimap=false\n")
    args = [str(exe), "--smoke", "pictureborderless,hover:-20:-20", str(sample)]
    env = dict(os.environ, SOLEVIEW_CONFIG_PATH=str(config), TEMP=str(root), TMP=str(root),
               QT_SCALE_FACTOR="1", QT_ENABLE_HIGHDPI_SCALING="0", SOLEVIEW_CLOSE_AFTER_MS="30000")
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
        if trace:
            check_motion(hwnd)
        drag(hwnd, 176, -35)
        after = capture(hwnd)
        assert not ImageChops.difference(before, after).getbbox(), "image panned inside its window"
        left, top, right, bottom = gui.GetWindowRect(hwnd)
        assert zoom(hwnd, 1) == (left - 64, top - 64, right + 64, bottom + 64)
        drag(hwnd, -50, 45)
        assert zoom(hwnd, -1) == (left - 50, top + 45, right - 50, bottom + 45)
        assert not ImageChops.difference(capture(hwnd).crop(interior), image.crop(interior)).getbbox()
        check_overflow(hwnd)
        assert not ImageChops.difference(capture(hwnd).crop(interior), image.crop(interior)).getbbox()
        # Centre a smaller viewport over the 512 px grid. Panning consumes 76 / 96 px
        # before the leading image edges reach the viewport and the frame takes over.
        left, top, _, _ = gui.GetWindowRect(hwnd)
        gui.SetWindowPos(hwnd, 0, left+76, top+96, 360, 320, win.SWP_NOACTIVATE | win.SWP_NOZORDER)
        time.sleep(0.25)

        def check_crop(x, y):
            inside = (8, 8, 352, 312)
            target = image.crop((x+8, y+8, x+352, y+312))
            assert not ImageChops.difference(capture(hwnd).crop(inside), target).getbbox(), (x, y)

        check_crop(76, 96)
        drag(hwnd, 40, 22, (0, 0))
        check_crop(36, 74)
        drag(hwnd, 68, 103, (32, 29))
        check_crop(0, 0)
        drag(hwnd, -61, -47, (0, 0))
        check_crop(61, 47)
        zoom(hwnd, 1)
        zoom(hwnd, -1)
        assert not ImageChops.difference(capture(hwnd).crop(interior), image.crop(interior)).getbbox()
        gui.PostMessage(hwnd, win.WM_KEYDOWN, win.VK_ESCAPE, 1)
        normal = wait_for(lambda: window(thread, False))
        wait_for(lambda: gui.GetWindowRect(normal) == original)
        print("PASS: checker, drag, release, off-centre zoom, overflow, pan, edge handoff, resync, restore")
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
        verify(binary, Path(folder), "--screen-trace" in sys.argv[2:])
