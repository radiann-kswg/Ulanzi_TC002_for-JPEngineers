import json
from pathlib import Path
import tempfile
from threading import Event
import time
import unittest
from unittest.mock import patch

try:
    import tkinter as tk
    from tkinter import ttk
except ImportError:
    tk = None


def descendants(widget):
    for child in widget.winfo_children():
        yield child
        yield from descendants(child)


@unittest.skipIf(tk is None, "the Windows settings interface requires Tk")
class StudioWindowTests(unittest.TestCase):
    def setUp(self):
        from studio.app import create_window

        try:
            self.root = tk.Tk()
        except tk.TclError as error:
            if "display" in str(error).lower():
                self.skipTest(f"Tk display unavailable: {error}")
            raise
        self.addCleanup(self.root.destroy)
        self.root.withdraw()
        folder = self.enterContext(tempfile.TemporaryDirectory())
        self.path = Path(folder) / "bridge/local.json"
        self.enterContext(patch("studio.setup.load_paths", return_value=("", "")))
        self.enterContext(patch("studio.setup._mode_scroll_mailbox",
                                side_effect=AssertionError("Unexpected device connection in Studio UI tests")))
        self.app = create_window(self.root, self.path)
        self.root.update()

    def wait_for(self, ready, description):
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            self.root.update()
            if ready():
                return
            time.sleep(0.01)
        self.fail(description)

    def clock_sync_window(self, read_clock, interval=250):
        from studio.app import create_window
        from studio.settings_page import SettingsPage

        self.path.parent.mkdir()
        self.path.write_text(json.dumps({"device": "192.0.2.20"}), encoding="utf-8")

        def target(path, _ide):
            return json.loads(path.read_text(encoding="utf-8"))["device"], "adb"

        self.enterContext(patch.object(SettingsPage, "CLOCK_SYNC_MS", interval, create=True))
        self.enterContext(patch("studio.settings_page.device_target", side_effect=target))
        query = self.enterContext(patch("studio.settings_page.configure_clock_scroll", side_effect=read_clock))
        window = tk.Toplevel(self.root)
        window.withdraw()
        self.addCleanup(window.destroy)
        return create_window(window, self.path), query

    def key(self, widget, sequence):
        # A virtual event exercises the registered shortcut from its child widget
        # while keeping the test window hidden and the user's keyboard focus intact.
        script = self.root.bind(sequence)
        self.assertTrue(script, f"Missing shortcut {sequence}")
        self.assertIn(str(self.root), widget.bindtags())
        event = "<<StudioShortcutTest>>"
        self.root.tk.call("bind", str(self.root), event, script)
        try:
            widget.event_generate(event)
            self.root.update()
        finally:
            self.root.tk.call("bind", str(self.root), event, "")

    def test_edit_survives_page_shortcuts_and_only_settings_shortcut_saves(self):
        settings = self.app.settings
        self.assertEqual(self.root.title(), "Ulanzi TC002 JPエンジニア向けOS設定 (for-JPEngineers)")
        self.assertEqual(self.app.current, "settings")
        settings.device.insert(0, "192.0.2.20")
        self.key(settings.device, "<Control-Tab>")
        self.assertEqual(self.app.current, "setup")
        field = next(w for w in descendants(self.app.pages["setup"]) if isinstance(w, ttk.Entry))
        self.key(field, "<Control-s>")
        self.assertFalse(self.path.exists())
        self.assertTrue(settings.dirty)
        self.assertEqual(settings.saved_device.get(), "")

        self.key(field, "<Control-Shift-Tab>")
        self.assertEqual(self.app.current, "settings")
        self.key(settings.device, "<Control-s>")
        self.assertEqual(json.loads(self.path.read_text(encoding="utf-8"))["device"], "192.0.2.20")
        self.assertEqual(settings.saved_device.get(), "192.0.2.20")
        self.assertFalse(settings.dirty)

        self.key(settings.device, "<Control-Next>")
        self.assertEqual(self.app.current, "setup")
        self.key(field, "<Control-Prior>")
        self.assertEqual(self.app.current, "settings")

    def test_first_show_maps_fields_on_both_pages(self):
        self.root.overrideredirect(True)
        self.root.attributes("-alpha", 0)
        if self.root.tk.call("tk", "windowingsystem") == "win32":
            self.root.attributes("-disabled", True)
        self.root.deiconify()
        self.root.update()
        self.assertTrue(self.app.settings.device.winfo_viewable())
        self.app.show_page("setup")
        self.root.update()
        field = next(w for w in descendants(self.app.pages["setup"]) if isinstance(w, ttk.Entry))
        self.assertTrue(field.winfo_viewable())

    def test_developer_mode_controls_show_the_clocks_acknowledged_settings(self):
        from studio.setup import ModeScrollSettings

        def execute(title, worker):
            self.app.status.message(worker())

        settings = self.app.settings
        cross = next(w for w in descendants(settings)
                     if isinstance(w, ttk.Button) and w.cget("text") == "有効なモードを横断")
        claude = next(w for w in descendants(settings) if isinstance(w, ttk.Label) and w.cget("text") == "Claude")
        row = claude.master.grid_slaves(row=int(claude.grid_info()["row"]), column=1)[0]
        disable = next(w for w in row.winfo_children() if w.cget("text") == "無効にする")
        with patch.object(self.app.status, "run", side_effect=execute), \
             patch("studio.settings_page.device_target", return_value=("192.0.2.20", "adb")), \
             patch("studio.settings_page.configure_mode_scroll", return_value=ModeScrollSettings(True, True, 5)) as change:
            cross.invoke()
            change.assert_called_once_with("192.0.2.20", "adb", "across", True)
            disable.invoke()
            self.assertEqual(change.call_args.args, ("192.0.2.20", "adb", "claude", False))
        self.assertIn("有効なモードを横断", self.app.status.text.get())
        self.assertIn("GitHub・Codex", self.app.status.text.get())

    def test_clock_rotation_controls_show_the_selected_targets(self):
        from studio.setup import ClockScrollSettings

        def execute(title, worker, *, complete=None):
            value = worker()
            self.app.status.message(complete(value) if complete else value)

        card = next(w.master for w in descendants(self.app.settings)
                    if isinstance(w, ttk.Label) and w.cget("text") == "時計カテゴリの自動送り")

        def button(label, action):
            title = next(w for w in card.winfo_children() if isinstance(w, ttk.Label) and w.cget("text") == label)
            row = card.grid_slaves(row=int(title.grid_info()["row"]), column=1)[0]
            return next(w for w in row.winfo_children() if w.cget("text") == action)

        steps = (
            ("自動送り", "オンにする", "auto", True, 7, "世界時計・時刻・カレンダー（暦）"),
            ("カレンダー（暦）", "巡回から外す", "calendar", False, 3, "世界時計・時刻"),
            ("天気", "巡回に含める", "weather", True, 11, "世界時計・時刻・天気"),
            ("和時計", "巡回に含める", "japanese", True, 27, "世界時計・時刻・和時計・天気"),
            ("和時計", "巡回から外す", "japanese", False, 11, "世界時計・時刻・天気"),
            ("世界時計", "巡回から外す", "world", False, 10, "時刻・天気"),
            ("天気", "巡回から外す", "weather", False, 2, "時刻"),
        )
        with patch.object(self.app.status, "run", side_effect=execute), \
             patch("studio.settings_page.device_target", return_value=("192.0.2.20", "adb")), \
             patch("studio.settings_page.configure_clock_scroll") as change:
            for label, action, option, enabled, mask, shown in steps:
                with self.subTest(label=label, action=action):
                    change.return_value = ClockScrollSettings(True, mask, japanese_supported=True)
                    button(label, action).invoke()
                    change.assert_called_with("192.0.2.20", "adb", option, enabled)
                    self.assertEqual(self.app.status.text.get(),
                                     f"時計カテゴリの自動送りはオンです。巡回対象は「{shown}」です。")
                    states = self.app.settings.clock_scroll_states
                    self.assertEqual(states["auto"].get(), "オン")
                    for code, _, bit in self.app.settings.CLOCK_MODES:
                        self.assertEqual(states[code].get(), "対象" if mask & bit else "対象外")

    def test_clock_rotation_sync_reads_at_startup_and_recovers_after_disconnect(self):
        from studio.setup import ClockScrollSettings

        live = ClockScrollSettings(True, 30, japanese_supported=True)

        def read_clock(_address, _adb, option=None, enabled=None):
            self.assertIsNone(option)
            self.assertIsNone(enabled)
            if isinstance(live, RuntimeError):
                raise live
            return live

        app, query = self.clock_sync_window(read_clock)
        self.wait_for(lambda: query.called, "Opening Studio did not read the saved clock")
        notice = app.settings.clock_sync_notice
        states = app.settings.clock_scroll_states
        self.wait_for(lambda: states["world"].get() == "対象外", "No initial state from the saved clock")
        self.assertEqual(query.call_args.args[:2], ("192.0.2.20", "adb"))
        self.assertEqual(notice.get(), "時計の設定を同期しました。")
        self.assertEqual(states["auto"].get(), "オン")
        self.assertEqual(states["japanese"].get(), "対象")
        shown_states = {str(widget.cget("textvariable")) for widget in descendants(app.settings)
                        if isinstance(widget, ttk.Label)}
        self.assertTrue(all(str(state) in shown_states for state in states.values()))

        live = ClockScrollSettings(False, 31, japanese_supported=True)
        self.wait_for(lambda: states["world"].get() == "対象", "A later device setting was not picked up")
        self.assertEqual(states["auto"].get(), "オフ")

        live = RuntimeError("clock connection lost")
        app.show_page("setup")
        before = query.call_count
        elapsed = Event()
        self.root.after(650, elapsed.set)
        self.wait_for(elapsed.is_set, "The UI event loop did not finish the pause check")
        self.assertEqual(query.call_count, before)
        app.show_page("settings")
        self.wait_for(lambda: "取得できません" in notice.get(), "No disconnect message")
        self.assertTrue(all(state.get() == "—" for state in states.values()))

        live = ClockScrollSettings(True, 7)
        self.wait_for(lambda: states["japanese"].get() == "未対応", "Sync did not recover with a legacy reply")
        self.assertEqual(notice.get(), "時計の設定を同期しました。")
        self.assertEqual(states["world"].get(), "対象")
        self.assertEqual(states["weather"].get(), "対象外")

    def test_clock_rotation_sync_discards_reply_for_previous_saved_address(self):
        from studio.setup import ClockScrollSettings

        first_started, first_reply = Event(), Event()
        second_started, second_reply = Event(), Event()

        def read_clock(address, _adb, option=None, enabled=None):
            if address == "192.0.2.20":
                first_started.set()
                first_reply.wait(5)
                return ClockScrollSettings(True, 31, japanese_supported=True)
            self.assertEqual(address, "192.0.2.21")
            second_started.set()
            second_reply.wait(5)
            return ClockScrollSettings(False, 30, japanese_supported=True)

        app, _ = self.clock_sync_window(read_clock, interval=10_000)
        settings = app.settings
        try:
            self.wait_for(first_started.is_set, "The first saved clock was not queried")
            states = settings.clock_scroll_states
            settings.variables["device"].set("192.0.2.21")
            self.assertTrue(settings.persist())
            first_reply.set()
            self.wait_for(second_started.is_set, "The newly saved clock was not queried immediately")
            self.assertEqual(states["world"].get(), "—")
            self.assertEqual(states["auto"].get(), "—")
            second_reply.set()
            self.wait_for(lambda: states["world"].get() == "対象外", "The new clock's reply was not applied")
            self.assertEqual(states["auto"].get(), "オフ")
        finally:
            first_reply.set()
            second_reply.set()

    def test_claude_projects_checkbox_uses_saved_bridge_settings(self):
        settings = self.app.settings
        checkbox = next(w for w in descendants(settings) if isinstance(w, ttk.Checkbutton)
                        and w.cget("text") == "Claude Projects の作業中を取得")
        self.assertTrue(checkbox.instate(["!selected"]))
        checkbox.invoke()
        self.assertTrue(settings.dirty)
        self.assertFalse(self.path.exists())
        self.key(checkbox, "<Control-s>")
        self.assertIs(json.loads(self.path.read_text(encoding="utf-8"))["claudeProjects"], True)
        self.assertFalse(settings.dirty)
        checkbox.invoke()
        settings.save_button.invoke()
        self.assertIs(json.loads(self.path.read_text(encoding="utf-8"))["claudeProjects"], False)

    def test_weather_and_japanese_clock_checkboxes_save_independently(self):
        settings = self.app.settings
        checkboxes = {w.cget("text"): w for w in descendants(settings) if isinstance(w, ttk.Checkbutton)}
        enabled_by_default = ("地域名", "気圧", "風速", "空気質指数")
        for label in (*enabled_by_default, "日時計", "二十四節気"):
            box = checkboxes[label]
            self.assertEqual(box.instate(["selected"]), label in enabled_by_default)
            box.invoke()
        self.assertTrue(settings.dirty)
        self.assertFalse(self.path.exists())
        self.key(checkboxes["日時計"], "<Control-s>")
        self.assertFalse(settings.dirty)
        document = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(document["weather"], {"showLocation": False, "showPressure": False, "showWind": False,
                                               "showAirQuality": False})
        self.assertEqual(document["japaneseClock"], {"showSolarClock": True, "showSolarTerm": True})

        checkboxes["気圧"].invoke()
        checkboxes["日時計"].invoke()
        settings.save_button.invoke()
        settings.load()
        self.assertTrue(checkboxes["気圧"].instate(["selected"]))
        self.assertTrue(checkboxes["空気質指数"].instate(["!selected"]))
        self.assertTrue(checkboxes["日時計"].instate(["!selected"]))
        self.assertTrue(checkboxes["二十四節気"].instate(["selected"]))
        document = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(document["weather"], {"showLocation": False, "showPressure": True, "showWind": False,
                                               "showAirQuality": False})
        self.assertEqual(document["japaneseClock"], {"showSolarClock": False, "showSolarTerm": True})

        checkboxes["空気質指数"].invoke()
        settings.save_button.invoke()
        reenabled = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(reenabled["weather"], {**document["weather"], "showAirQuality": True})

    def test_recovery_cancels_before_starting_a_device_operation(self):
        self.app.show_page("setup")
        page = self.app.pages["setup"]
        entries = [w for w in descendants(page) if isinstance(w, ttk.Entry)]
        entries[0].insert(0, "C:/FlyThings")
        button = next(w for w in descendants(page)
                      if isinstance(w, ttk.Button) and w.cget("text") == "純正バックアップを選択…")
        with patch("studio.setup.device_target", return_value=("192.0.2.20", "adb")), \
             patch("studio.setup_tab.filedialog.askopenfilename", return_value="C:/backup/update.img"), \
             patch("studio.recovery.inspect_image", return_value=3158588), \
             patch("studio.setup_tab.messagebox.askokcancel", return_value=False) as confirm, \
             patch("studio.setup.restore_stock") as restore:
            button.invoke()
        self.assertEqual(confirm.call_args.kwargs["default"], "cancel")
        self.assertIn("192.0.2.20", confirm.call_args.args[1])
        restore.assert_not_called()

    def test_build_keeps_global_status_and_rejects_bridge_action_on_other_page(self):
        release = Event()

        def simulated_build(*args, **kwargs):
            release.wait(5)
            return "テストビルド完了"

        self.app.show_page("setup")
        button = next(w for w in descendants(self.app.pages["setup"])
                      if isinstance(w, ttk.Button) and w.cget("text") == "ARM ビルド")
        with patch("studio.setup.build_project", side_effect=simulated_build) as build, \
                patch("studio.settings_page.bridge_action") as bridge:
            button.invoke()
            try:
                self.assertTrue(self.app.status.busy)
                message = self.app.status.text.get()
                self.assertIn("ビルド", message)
                self.app.show_page("settings")
                self.assertTrue(self.app.settings.save_button.instate(["disabled"]))
                self.app.settings.operate("status")
                self.assertEqual(self.app.status.text.get(), message)
                bridge.assert_not_called()
            finally:
                release.set()
                deadline = time.monotonic() + 4
                while self.app.status.busy and time.monotonic() < deadline:
                    self.root.update()
                    time.sleep(0.01)
        build.assert_called_once()
        self.assertFalse(self.app.status.busy)
        self.assertTrue(self.app.settings.save_button.instate(["!disabled"]))
        self.assertEqual(self.app.status.text.get(), "テストビルド完了")
