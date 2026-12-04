"""Read the open Claude Desktop project Overview through Windows UI Automation."""
import ctypes
import json
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import urlsplit

from .desktop import session


OVERVIEW = ("概要", "Overview")
THREADS = ("スレッド", "Threads")
CONTEXT = ("コンテキスト", "Context")
PROJECT_PATH = re.compile(r"/epitaxy/project/([A-Za-z0-9_-]{6,100})/?")
THREAD_QUERY = re.compile(r"thread=([A-Za-z0-9_-]{6,100})")
GROUP_HEADING = re.compile(r"(.+?)(?:\s*[·・•]\s*(\d+))?")
WORKING = {"実行中", "作業中", "Working"}
OTHER_GROUPS = {
    "レビュー準備完了", "レビュー待ち", "レビュー可能", "Ready for review",
    "あなたを待機中", "対応待ち", "あなたの対応待ち", "入力待ち", "Waiting on you",
    "マージ待ち", "ランディング", "Landing",
    "アイドル", "Idle", "解決済み", "Resolved",
}
THREAD_LIST_HEADINGS = {*THREADS, "自分のスレッド", "My threads"}
NON_THREAD_HEADINGS = {"アーティファクト", "Artifacts"}
CLAUDE_PACKAGE = "Claude_pzs8sxrjxfjjc"


class _Unavailable(ValueError):
    pass


def _project_location(value):
    if not isinstance(value, str):
        return None, None
    try:
        url = urlsplit(value)
    except ValueError:
        return None, None
    if url.scheme != "https" or url.netloc != "claude.ai" or url.fragment:
        return None, None
    path = PROJECT_PATH.fullmatch(url.path)
    thread = THREAD_QUERY.fullmatch(url.query)
    if not path or (url.query and not thread):
        return None, None
    return path.group(1), thread.group(1) if thread else None


def _collect_rows(thread_list, project, now):
    rows, seen = [], set()
    expected = None
    working = False
    groups = set()
    for node in thread_list:
        role = node.role
        if role == "heading":
            heading = (node.name or "").strip()
            name, count = GROUP_HEADING.fullmatch(heading).groups() if heading else ("", None)
            if name in NON_THREAD_HEADINGS:
                working = False
                continue
            if name not in WORKING and name not in OTHER_GROUPS:
                raise _Unavailable("Unrecognized Claude Projects thread group")
            if name in groups:
                raise _Unavailable("Duplicate Claude Projects thread group")
            groups.add(name)
            working = name in WORKING
            if working:
                expected = int(count) if count is not None else None
        elif role == "link" and working:
            card_project, thread = _project_location(node.value)
            if card_project != project or thread is None:
                raise _Unavailable("Unrecognized Claude Projects thread row")
            row = session(f"claude-project:{project}:{thread}", node.name or "", "working", now)
            if not row[1] or row[0] in seen:
                raise _Unavailable("Ambiguous Claude Projects thread row")
            rows.append(row)
            seen.add(row[0])
    has_working = bool(WORKING & groups)
    if not groups or len(WORKING & groups) > 1 or (has_working and not rows and expected != 0):
        raise _Unavailable("Claude Projects thread groups are incomplete")
    if expected is not None and len(rows) != expected:
        raise _Unavailable("Claude Projects working thread count is incomplete")
    return {"sessionScope": 1, "sessions": rows, "observedAt": now}


def _matching_tabs(tabs, labels):
    # A pending-thread badge can be part of the accessibility name.
    return [tab for tab, name in tabs if any(
        name == label or (name.startswith(label) and name[len(label):len(label)+1].isspace())
        for label in labels
    )]


def _thread_list_blocks(document):
    panels = [panel for panel in document.overview_panels() if panel.visible]
    if len(panels) != 1:
        raise _Unavailable("Open the Claude Desktop project Overview")
    panel = panels[0]
    tabs = [(tab, tab.name or "") for tab in panel.tabs()]
    threads = _matching_tabs(tabs, THREADS)
    context = _matching_tabs(tabs, CONTEXT)
    if len(threads) != 1 or len(context) != 1 or threads[0].selected is False or context[0].selected is True:
        raise _Unavailable("Select Threads in the Claude Desktop project Overview")

    # The thread list follows its heading beside the Overview toolbar. Do not walk
    # the entire project document or a conversation opened in the Overview.
    children = list(panel.children())
    headings = [
        i for i, child in enumerate(children)
        if child.role == "heading" and child.name in THREAD_LIST_HEADINGS
    ]
    if len(headings) != 1 or headings[0] == len(children)-1:
        raise _Unavailable("Claude Projects thread list is unavailable")
    return children[headings[0]+1:]


def _read_project(document, now):
    project, thread = _project_location(document.value)
    if not project or thread:
        raise _Unavailable("Open a Claude Desktop project")
    blocks = _thread_list_blocks(document)

    def thread_list():
        # Chromium can omit an unnamed grouping node from its control view.
        for child in blocks:
            yield child
            yield from child.descendants()

    result = _collect_rows(thread_list(), project, now)
    if not document.visible or _project_location(document.value) != (project, None):
        raise _Unavailable("Claude Desktop project changed during observation")
    _thread_list_blocks(document)
    return result


class _UIANode:
    def __init__(self, automation, api, element):
        self.automation = automation
        self.api = api
        self.element = element

    @property
    def role(self):
        kind = self.element.CurrentControlType
        if kind == self.api.UIA_HyperlinkControlTypeId:
            return "link"
        if kind == self.api.UIA_TextControlTypeId:
            if self.element.CurrentLocalizedControlType in ("heading", "見出し"):
                return "heading"
            if self.element.GetCurrentPropertyValue(self.api.UIA_AriaRolePropertyId) == "heading":
                return "heading"
        return None

    @property
    def name(self):
        return self.element.CurrentName

    @property
    def visible(self):
        return not self.element.CurrentIsOffscreen

    @property
    def value(self):
        # Chromium's Value provider exposes document and link URLs. Its generic
        # Value property reads the node's text value, which can be empty.
        for pattern_id, interface in (
            (self.api.UIA_ValuePatternId, self.api.IUIAutomationValuePattern),
            (self.api.UIA_LegacyIAccessiblePatternId, self.api.IUIAutomationLegacyIAccessiblePattern),
        ):
            try:
                pattern = self.element.GetCurrentPattern(pattern_id)
                value = pattern.QueryInterface(interface).CurrentValue if pattern else None
            except Exception as error:
                # A native UIA element or MSAA proxy can omit one of the patterns.
                if getattr(error, "hresult", 0) & 0xFFFFFFFF not in (0x80040204, 0x80004002):
                    raise
                continue
            if _project_location(value)[0]:
                return value
        return None

    @property
    def selected(self):
        result = self.element.GetCurrentPropertyValueEx(self.api.UIA_SelectionItemIsSelectedPropertyId, True)
        return result if type(result) is bool else None

    def _find(self, scope, control, names=()):
        make = self.automation.CreatePropertyCondition
        condition = make(self.api.UIA_ControlTypePropertyId, control)
        if names:
            localized = [make(self.api.UIA_NamePropertyId, name) for name in names]
            name_condition = localized[0]
            for alternative in localized[1:]:
                name_condition = self.automation.CreateOrCondition(name_condition, alternative)
            condition = self.automation.CreateAndCondition(condition, name_condition)
        found = self.element.FindAll(scope, condition)
        return [_UIANode(self.automation, self.api, found.GetElement(i)) for i in range(found.Length)]

    def windows(self):
        return self._find(self.api.TreeScope_Children, self.api.UIA_WindowControlTypeId)

    def documents(self):
        return self._find(self.api.TreeScope_Descendants, self.api.UIA_DocumentControlTypeId)

    def overview_panels(self):
        return self._find(self.api.TreeScope_Descendants, self.api.UIA_GroupControlTypeId, OVERVIEW)

    def tabs(self):
        return self._find(self.api.TreeScope_Descendants, self.api.UIA_TabItemControlTypeId)

    def children(self):
        walker = self.automation.ControlViewWalker
        item = walker.GetFirstChildElement(self.element)
        for _ in range(64):
            if not item:
                return
            yield _UIANode(self.automation, self.api, item)
            item = walker.GetNextSiblingElement(item)
        raise _Unavailable("Claude Projects Overview is too large to verify")

    def descendants(self):
        walker = self.automation.ControlViewWalker
        stack = [(walker.GetFirstChildElement(self.element), 0)]
        visited = 0
        while stack:
            item, depth = stack.pop()
            if not item:
                continue
            visited += 1
            if visited > 2500 or depth > 48:
                raise _Unavailable("Claude Projects Overview is too large to verify")
            yield _UIANode(self.automation, self.api, item)
            stack.append((walker.GetNextSiblingElement(item), depth))
            stack.append((walker.GetFirstChildElement(item), depth+1))


def _official_process(pid):
    from ctypes import wintypes

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    open_process = kernel.OpenProcess
    open_process.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    open_process.restype = wintypes.HANDLE
    family_name = kernel.GetPackageFamilyName
    family_name.argtypes = (wintypes.HANDLE, ctypes.POINTER(wintypes.UINT), wintypes.LPWSTR)
    family_name.restype = wintypes.LONG
    close_handle = kernel.CloseHandle
    close_handle.argtypes = (wintypes.HANDLE,)

    process = open_process(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not process:
        return False
    try:
        value = ctypes.create_unicode_buffer(256)
        length = wintypes.UINT(len(value))
        return family_name(process, ctypes.byref(length), value) == 0 and value.value == CLAUDE_PACKAGE
    finally:
        close_handle(process)


def _poll(now):
    # Run in a fresh process so comtypes initializes COM in an MTA with no UI windows.
    sys.coinit_flags = 0
    import comtypes.client

    api = comtypes.client.GetModule("UIAutomationCore.dll")
    automation = comtypes.client.CreateObject(api.CUIAutomation, interface=api.IUIAutomation)
    root = _UIANode(automation, api, automation.GetRootElement())
    documents = [
        doc for win in root.windows()
        if _official_process(win.element.CurrentProcessId) and win.visible
        for doc in win.documents()
        if doc.visible and _project_location(doc.value)[0]
    ]
    if len(documents) != 1:
        raise _Unavailable("Open one project in the official Claude Desktop app")
    return _read_project(documents[0], now)


def collect(now):
    if sys.platform != "win32":
        raise ValueError("Claude Projects requires Windows Claude Desktop")
    try:
        proc = subprocess.run(
            [sys.executable, "-m", "bridge.claude_projects", str(now)],
            cwd=Path(__file__).resolve().parents[1], capture_output=True,
            timeout=12, creationflags=subprocess.CREATE_NO_WINDOW, check=False,
        )
        data = json.loads(proc.stdout)
    except (OSError, subprocess.TimeoutExpired, ValueError):
        raise ValueError("Claude Desktop Projects accessibility is unavailable") from None
    if proc.returncode:
        raise ValueError(data.get("error", "Claude Desktop Projects accessibility is unavailable"))
    return data


if __name__ == "__main__":
    try:
        print(json.dumps(_poll(int(sys.argv[1]))))
    except _Unavailable as exc:
        print(json.dumps({"error": str(exc)}))
        raise SystemExit(1) from None
    except ImportError:
        print(json.dumps({"error": "Install the Windows PC tools to read Claude Projects"}))
        raise SystemExit(1) from None
    except Exception:
        print(json.dumps({"error": "Claude Desktop Projects accessibility is unavailable"}))
        raise SystemExit(1) from None
