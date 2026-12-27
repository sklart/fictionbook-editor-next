"""Оконные команды изолированному экземпляру FBE на Windows."""

import argparse
import ctypes as c
from ctypes import wintypes as w
import json


user = c.WinDLL("user32", use_last_error=True)
visitor = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
user.EnumWindows.argtypes = [visitor, w.LPARAM]
user.EnumChildWindows.argtypes = [w.HWND, visitor, w.LPARAM]
user.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
user.GetWindowRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
user.IsWindowVisible.argtypes = [w.HWND]
user.GetWindowTextW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
user.GetClassNameW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
user.GetDlgCtrlID.argtypes = [w.HWND]
user.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
user.GetForegroundWindow.restype = w.HWND
user.SetForegroundWindow.argtypes = [w.HWND]
user.WindowFromPoint.argtypes = [w.POINT]
user.WindowFromPoint.restype = w.HWND
user.AttachThreadInput.argtypes = [w.DWORD, w.DWORD, w.BOOL]
user.SetCursorPos.argtypes = [c.c_int, c.c_int]
user.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
user.SendMessageTimeoutW.argtypes = [
    w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, c.POINTER(c.c_size_t)
]


class ComboBoxInfo(c.Structure):
    _fields_ = [("size", w.DWORD), ("item", w.RECT), ("button", w.RECT),
                ("state", w.DWORD), ("combo", w.HWND), ("edit", w.HWND), ("list", w.HWND)]


user.GetComboBoxInfo.argtypes = [w.HWND, c.POINTER(ComboBoxInfo)]


def windows(pid, parent=None):
    found = []

    @visitor
    def collect(handle, _):
        owner = w.DWORD()
        user.GetWindowThreadProcessId(handle, c.byref(owner))
        if owner.value == pid and user.IsWindowVisible(handle):
            title, cls = c.create_unicode_buffer(512), c.create_unicode_buffer(256)
            rect = w.RECT()
            user.GetWindowTextW(handle, title, len(title))
            user.GetClassNameW(handle, cls, len(cls))
            user.GetWindowRect(handle, c.byref(rect))
            found.append(dict(handle=handle, title=title.value, kind=cls.value,
                              id=user.GetDlgCtrlID(handle),
                              rect=[rect.left, rect.top, rect.right, rect.bottom]))
        return True

    if parent:
        user.EnumChildWindows(parent, collect, 0)
    else:
        user.EnumWindows(collect, 0)
    return found


def send(handle, message, value=0, data=0, *, wait=False):
    if wait:
        result = c.c_size_t()
        if not user.SendMessageTimeoutW(handle, message, value, data, 2, 2000, c.byref(result)):
            raise c.WinError(c.get_last_error())
        return result.value
    if not user.PostMessageW(handle, message, value, data):
        raise c.WinError(c.get_last_error())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pid", type=int)
    parser.add_argument("action", choices=("list", "children", "command", "close", "set-text",
                                          "click", "combo", "move", "focus", "point", "key",
                                          "list-select", "mouse", "dropdown", "combo-list",
                                          "scroll", "context", "wheel"))
    parser.add_argument("value", nargs="?")
    parser.add_argument("data", nargs="?")
    parser.add_argument("--window", type=int)
    args = parser.parse_args()
    user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
    available = windows(args.pid)
    if args.action == "list":
        print(json.dumps(available, ensure_ascii=False))
        return
    selected = args.window
    if not selected:
        selected = next(window["handle"] for window in available if "FB Editor Next" in window["title"])
    owned = available + [child for window in available for child in windows(args.pid, window["handle"])]
    if selected not in {window["handle"] for window in owned}:
        raise ValueError("Окно не принадлежит указанному процессу")
    if args.action == "children":
        print(json.dumps(windows(args.pid, selected), ensure_ascii=False))
    elif args.action == "command":
        send(selected, 0x0111, int(args.value, 0))
    elif args.action == "close":
        send(selected, 0x0010)
    elif args.action == "set-text":
        buffer = c.create_unicode_buffer(args.value)
        send(selected, 0x000C, data=c.addressof(buffer), wait=True)
    elif args.action == "click":
        send(selected, 0x00F5)
    elif args.action in ("combo", "list-select"):
        message = 0x014E if args.action == "combo" else 0x0186
        send(selected, message, int(args.value), wait=True)
        if args.data:
            control = user.GetDlgCtrlID(selected)
            send(int(args.data), 0x0111, control | (1 << 16), selected)
    elif args.action == "mouse":
        x, y = map(int, args.value.split(","))
        send(selected, 0x0201, 1, (y << 16) | x)
        send(selected, 0x0202, 0, (y << 16) | x)
    elif args.action in ("scroll", "context"):
        x, y = map(int, args.value.split(","))
        point = (y << 16) | x
        if args.action == "scroll":
            send(selected, 0x020A, (int(args.data) & 0xFFFF) << 16, point)
        else:
            send(selected, 0x007B, selected, point)
    elif args.action == "dropdown":
        send(selected, 0x014F, int(args.value), wait=True)
    elif args.action == "combo-list":
        info = ComboBoxInfo()
        info.size = c.sizeof(info)
        if not user.GetComboBoxInfo(selected, c.byref(info)):
            raise c.WinError(c.get_last_error())
        rect = w.RECT()
        user.GetWindowRect(info.list, c.byref(rect))
        print(json.dumps(dict(handle=info.list, rect=[rect.left, rect.top, rect.right, rect.bottom])))
    elif args.action == "move":
        x, y, width, height = map(int, args.value.split(","))
        if not user.SetWindowPos(selected, None, x, y, width, height, 0x14):
            raise c.WinError(c.get_last_error())
    elif args.action == "focus":
        current = c.windll.kernel32.GetCurrentThreadId()
        foreground = user.GetForegroundWindow()
        other = user.GetWindowThreadProcessId(foreground, None) if foreground else 0
        attached = bool(other and user.AttachThreadInput(current, other, True))
        try:
            user.SetForegroundWindow(selected)
        finally:
            if attached:
                user.AttachThreadInput(current, other, False)
    elif args.action in ("point", "key", "wheel"):
        owner = w.DWORD()
        user.GetWindowThreadProcessId(user.GetForegroundWindow(), c.byref(owner))
        if owner.value != args.pid:
            raise ValueError("Редактор не находится на переднем плане")
        if args.action in ("point", "wheel"):
            x, y = map(int, args.value.split(","))
            user.GetWindowThreadProcessId(user.WindowFromPoint(w.POINT(x, y)), c.byref(owner))
            if owner.value != args.pid:
                raise ValueError("Точка не принадлежит редактору")
            user.SetCursorPos(x, y)
            if args.action == "wheel":
                user.mouse_event(0x0800, 0, 0, int(args.data), 0)
            else:
                right = args.data == "right"
                user.mouse_event(0x0008 if right else 0x0002, 0, 0, 0, 0)
                user.mouse_event(0x0010 if right else 0x0004, 0, 0, 0, 0)
        else:
            keys = [int(value, 16) for value in args.value.split("+")]
            for key in keys:
                user.keybd_event(key, 0, 0, 0)
            for key in reversed(keys):
                user.keybd_event(key, 0, 2, 0)


if __name__ == "__main__":
    main()
