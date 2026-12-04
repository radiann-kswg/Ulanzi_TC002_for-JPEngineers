import unittest
from types import SimpleNamespace
from unittest.mock import Mock, call

from bridge import claude_projects
from bridge.desktop import session


PROJECT = "chan_test_project"
URL = "https://claude.ai/epitaxy/project/" + PROJECT


class Node:
    def __init__(self, role=None, name="", value="", children=(), selected=None):
        self.role = role
        self._name = name
        self.value = value
        self._children = children
        self.selected = selected
        self.visible = True

    @property
    def name(self):
        if self._name is None:
            raise AssertionError("Read the name of an inactive thread")
        return self._name

    def children(self):
        return iter(self._children)

    def descendants(self):
        for child in self._children:
            yield child
            yield from child.descendants()

    def tabs(self):
        return [node for node in self.descendants() if node.role == "tab"]

    def overview_panels(self):
        return [node for node in self.children() if node.role == "group" and node.name in claude_projects.OVERVIEW]


def document(*rows, language="ja", selected=True, value=URL, flattened=False, threads_tab=None):
    overview, threads, context = ("概要", "スレッド", "コンテキスト") if language == "ja" else (
        "Overview", "Threads", "Context",
    )
    toolbar = Node("toolbar", overview, children=(
        Node("tab", threads_tab or threads, selected=selected),
        Node("tab", context, selected=None if selected is None else not selected),
    ))
    section = rows if flattened else (Node("group", children=rows),)
    panel = Node("group", overview, children=(
        toolbar, Node("heading", threads), *section,
    ))
    return Node("document", value=value, children=(panel,))


def thread(title, key="thread_test_1", base=URL, query=None):
    return Node("link", title, base + "?" + (query if query is not None else "thread=" + key))


class ClaudeProjectsTests(unittest.TestCase):
    def test_only_working_cards_are_read_and_thread_id_is_hashed(self):
        open_view = document(
            Node("heading", "レビュー準備完了 · 1"),
            thread(None, "thread_test_5"),
            Node("heading", "あなたを待機中 · 1"),
            thread(None, "thread_test_6"),
            Node("group", children=(
                Node("heading", "作業中 · 2"),
                Node("button", "作業中 · 2"),
            )),
            Node("group", children=(thread(" 同じ   タイトル ", "thread_test_1"),)),
            thread("同じ タイトル", "thread_test_2"),
            Node("heading", "Artifacts"),
            Node("link", None, "https://claude.ai/artifacts/example"),
            Node("heading", "Landing · 1"),
            thread(None, "thread_test_7"),
            Node("heading", "アイドル · 1"),
            thread(None, "thread_test_3"),
            Node("heading", "解決済み · 1"),
            thread(None, "thread_test_4"),
        )
        result = claude_projects._read_project(open_view, 200)
        self.assertEqual(result, {
            "sessionScope": 1,
            "sessions": [
                session(f"claude-project:{PROJECT}:thread_test_1", "同じ タイトル", "working", 200),
                session(f"claude-project:{PROJECT}:thread_test_2", "同じ タイトル", "working", 200),
            ],
            "observedAt": 200,
        })

    def test_idle_only_is_a_current_empty_observation(self):
        open_view = document(
            Node("heading", "Idle · 1"), thread(None), language="en", selected=None, flattened=True,
        )
        self.assertEqual(claude_projects._read_project(open_view, 25), {
            "sessionScope": 1, "sessions": [], "observedAt": 25,
        })

    def test_thread_tab_name_can_include_a_pending_thread_badge(self):
        rows = (
            Node("heading", "対応待ち · 1"), thread(None, "thread_test_1"),
            Node("heading", "アイドル · 7"), thread(None, "thread_test_2"),
            Node("heading", "解決済み · 12"), thread(None, "thread_test_3"),
        )
        open_view = document(*rows, threads_tab="スレッド 1件のスレッドが対応待ちです")
        self.assertEqual(claude_projects._read_project(open_view, 25), {
            "sessionScope": 1, "sessions": [], "observedAt": 25,
        })
        with self.assertRaises(ValueError):
            claude_projects._read_project(document(*rows, threads_tab="スレッド管理"), 25)

    def test_rejects_conversation_wrong_host_or_wrong_tab(self):
        fixtures = (
            document(value=URL + "?thread=thread_test_1"),
            document(value=URL.replace("claude.ai", "example.com")),
            document(selected=False),
            Node("document", value=URL),
        )
        for view in fixtures:
            with self.subTest(view=view):
                with self.assertRaises(ValueError):
                    claude_projects._read_project(view, 200)

    def test_rechecks_overview_after_reading_the_rows(self):
        for change in ("hide", "switch tab"):
            with self.subTest(change=change):
                open_view = document(Node("heading", "Working · 1"), thread("One"), language="en")
                panel = open_view.overview_panels()[0]
                toolbar, _, group = panel.children()
                threads, context = toolbar.children()
                panel.tabs = toolbar.tabs
                original = group.descendants

                def change_after_reading():
                    yield from original()
                    if change == "hide":
                        panel.visible = False
                    else:
                        threads.selected = False
                        context.selected = True

                group.descendants = change_after_reading
                with self.assertRaises(ValueError):
                    claude_projects._read_project(open_view, 200)

    def test_rejects_unverified_groups_and_thread_rows(self):
        fixtures = (
            (),
            (Node("heading", "Recent · 1"), thread(None)),
            (Node("heading", "Working · 2"), thread("One")),
            (Node("heading", "作業中"),),
            (Node("heading", "作業中 · 2"), thread("One"), thread("Duplicate")),
            (Node("heading", "作業中 · 1"), thread("Other project", base=URL + "x")),
            (Node("heading", "作業中 · 1"), thread("Unsupported URL", query="session=thread_test_1")),
        )
        for rows in fixtures:
            with self.subTest(rows=rows):
                with self.assertRaises(ValueError):
                    claude_projects._read_project(document(*rows), 200)

    def test_chromium_document_and_msaa_proxy_link_values(self):
        api = SimpleNamespace(
            UIA_ValuePatternId=10002,
            IUIAutomationValuePattern=object(),
            UIA_LegacyIAccessiblePatternId=10018,
            IUIAutomationLegacyIAccessiblePattern=object(),
        )
        native = Mock()
        native.GetCurrentPattern.return_value.QueryInterface.return_value.CurrentValue = URL
        document = claude_projects._UIANode(None, api, native)
        self.assertEqual(claude_projects._project_location(document.value), (PROJECT, None))
        native.GetCurrentPattern.assert_called_once_with(api.UIA_ValuePatternId)
        native.GetCurrentPattern.return_value.QueryInterface.assert_called_once_with(api.IUIAutomationValuePattern)
        native.GetCurrentPropertyValue.assert_not_called()

        class PatternUnavailable(OSError):
            hresult = 0x80040204 - (1 << 32)

        proxy = Mock()
        legacy = Mock()
        legacy.QueryInterface.return_value.CurrentValue = URL + "?thread=thread_test_1"
        proxy.GetCurrentPattern.side_effect = [PatternUnavailable(), legacy]
        card = claude_projects._UIANode(None, api, proxy)
        self.assertEqual(claude_projects._project_location(card.value), (PROJECT, "thread_test_1"))
        self.assertEqual(proxy.GetCurrentPattern.call_args_list, [
            call(api.UIA_ValuePatternId), call(api.UIA_LegacyIAccessiblePatternId),
        ])
        legacy.QueryInterface.assert_called_once_with(api.IUIAutomationLegacyIAccessiblePattern)
        proxy.GetCurrentPropertyValue.assert_not_called()


if __name__ == "__main__":
    unittest.main()
