"""Connection, data source and bridge controls for the Windows settings screen."""
from pathlib import Path
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from bridge import config
from .map_picker import MapPicker
from .runner import bridge_action
from .settings import Fields, save
from .setup import configure_clock_scroll, configure_mode_scroll, device_target, mode_scroll


class SettingsPage(ttk.Frame):
    DEVELOPER_MODES = (("github", "GitHub"), ("claude", "Claude"), ("codex", "Codex"))
    CLOCK_MODES = (("world", "世界時計", 1 << 0), ("clock", "時刻", 1 << 1),
                   ("calendar", "カレンダー（暦）", 1 << 2), ("japanese", "和時計", 1 << 4), ("weather", "天気", 1 << 3))
    WEEKDAY_OPTIONS = (
        ("sunday", "日曜のみ変更"),
        ("sunday_holiday", "日曜・祝日のみ変更"),
        ("weekend_holiday", "土曜・日曜・祝日のみ変更"),
        ("all_weekdays", "すべての曜日を変更（祝日を除く）"),
        ("all_holidays", "すべての曜日を変更（祝日を含む）"),
    )

    def __init__(self, parent, config_path, status):
        super().__init__(parent)
        self.path = Path(config_path)
        self.status = status
        self.baseline = None
        self.variables = {key: (tk.BooleanVar if field.type is bool else tk.StringVar)(self)
                          for key, field in Fields.__dataclass_fields__.items()}
        self.notice = tk.StringVar(self)
        self.saved_device = tk.StringVar(self)
        self.columnconfigure((0, 1), weight=1, uniform="panels")

        pair = ttk.Frame(self)
        pair.grid(row=0, column=0, columnspan=2, sticky="ew")
        pair.columnconfigure((0, 1), weight=1, uniform="pair")
        clock = self.card("時計との接続", pair)
        clock.grid(row=0, column=0, sticky="nsew", padx=(0, 6))
        clock.columnconfigure(0, weight=1)
        self.device = self.field(clock, 1, 0, "時計の IPv4 アドレス", "device", span=2)
        self.field(clock, 3, 0, "ADB（空欄で自動検出）", "adb", span=2).grid_configure(columnspan=1)
        ttk.Button(clock, text="参照…", command=self.browse).grid(
            row=4, column=1, sticky="ew", padx=(6, 0))

        weather = self.card("天気の取得地点", pair)
        weather.grid(row=0, column=1, sticky="nsew", padx=(6, 0))
        weather.columnconfigure((0, 1), weight=1, uniform="coordinates")
        self.map_button = ttk.Button(weather, text="地図から選ぶ…", command=self.open_map)
        self.map_button.grid(row=0, column=1, sticky="e", padx=(5, 0))
        self.field(weather, 1, 0, "地点の表示名", "name", span=2)
        self.field(weather, 3, 0, "緯度", "lat", padx=(0, 5))
        self.field(weather, 3, 1, "経度", "lon", padx=(5, 0))
        ttk.Label(weather, text="天気画面に表示する項目", style="Card.TLabel").grid(
            row=5, column=0, columnspan=2, sticky="w", pady=(8, 0))
        self.checkboxes(weather, 6, (("地域名", "show_weather_location"),
                                    ("気圧", "show_weather_pressure"),
                                    ("風速", "show_weather_wind")))

        def fit_cards(event):
            stacked = event.width < 2 * max(clock.winfo_reqwidth(), weather.winfo_reqwidth()) + 12
            clock.grid(columnspan=2 if stacked else 1, padx=0 if stacked else (0, 6))
            weather.grid(row=int(stacked), column=0 if stacked else 1, columnspan=2 if stacked else 1,
                         padx=0 if stacked else (6, 0), pady=(10 if stacked else 0, 0))

        pair.bind("<Configure>", fit_cards)

        japanese_clock = self.card("和時計")
        japanese_clock.grid(row=1, column=0, columnspan=2, sticky="ew", pady=(12, 0))
        japanese_clock.columnconfigure(0, weight=1)
        self.checkboxes(japanese_clock, 1, (("日時計", "show_solar_clock"), ("二十四節気", "show_solar_term")))
        self.hint(japanese_clock, 2, "いずれかを選ぶと、時計の表示に「和時計」が加わります。"
                  "日時計は、取得地点の日の出を午前6時、日の入りを午後6時とします。")

        github = self.card("GitHub の監視対象")
        github.grid(row=2, column=0, columnspan=2, sticky="ew", pady=(12, 0))
        github.columnconfigure((0, 1), weight=1, uniform="github")
        self.field(github, 1, 0, "所有者", "owner", padx=(0, 8))
        self.field(github, 1, 1, "個別のリポジトリ", "repos", padx=(8, 0))
        self.hint(github, 3, "所有者を指定すると、その所有者の全リポジトリを監視します。個別に指定するときは所有者を空欄にし、owner/name をコンマで区切ります。")

        appearance = self.card("時計の曜日配色")
        appearance.grid(row=3, column=0, columnspan=2, sticky="ew", pady=(12, 0))
        appearance.columnconfigure(0, weight=1)
        ttk.Label(appearance, text="色を変える曜日", style="Card.TLabel").grid(
            row=1, column=0, sticky="w", pady=(8, 3))
        self.weekday_labels = {code: label for code, label in self.WEEKDAY_OPTIONS}
        self.weekday_codes = {label: code for code, label in self.WEEKDAY_OPTIONS}
        self.weekday_choice = tk.StringVar(self)
        ttk.Combobox(appearance, state="readonly", textvariable=self.weekday_choice,
                     values=tuple(self.weekday_codes), width=34).grid(row=2, column=0, sticky="ew")
        self.hint(appearance, 3, "祝日は日本の祝日です。祝日を含む設定では、実際の曜日より日曜の赤系配色を優先します。")
        actions = ttk.Frame(self)
        actions.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(10, 16))
        actions.columnconfigure(0, weight=1)
        ttk.Label(actions, textvariable=self.notice).grid(row=0, column=0, sticky="w")
        reload_button = ttk.Button(actions, text="再読み込み", command=self.reload)
        reload_button.grid(row=0, column=1, padx=(0, 8))
        self.save_button = ttk.Button(actions, text="設定を保存", command=self.persist, style="Accent.TButton")
        self.save_button.grid(row=0, column=2)

        def mode_row(card, row, title, choices):
            ttk.Label(card, text=title, style="Card.TLabel").grid(
                row=row, column=0, sticky="w", pady=(6, 0), padx=(0, 12))
            buttons = ttk.Frame(card, style="Card.TFrame")
            buttons.grid(row=row, column=1, sticky="w", pady=(6, 0))
            for label, action in choices:
                button = ttk.Button(buttons, text=label, command=action)
                button.pack(side="left", padx=(0, 6))
                self.status.register(button)

        development = self.card("開発モード")
        development.grid(row=5, column=0, columnspan=2, sticky="ew", pady=(0, 12))
        development.columnconfigure(1, weight=1)
        mode_row(development, 1, "自動送り", (("オンにする", lambda: self.change_mode_scroll(True)),
                                            ("オフにする", lambda: self.change_mode_scroll(False)),
                                            ("時計の設定を確認", self.change_developer_modes)))
        mode_row(development, 2, "巡回範囲", (("モード内", lambda: self.change_developer_modes("across", False)),
                                            ("有効なモードを横断", lambda: self.change_developer_modes("across", True))))
        for row, (code, name) in enumerate(self.DEVELOPER_MODES, start=3):
            mode_row(development, row, name, (("有効にする", lambda key=code: self.change_developer_modes(key, True)),
                                              ("無効にする", lambda key=code: self.change_developer_modes(key, False))))
        self.hint(development, 6,
                  "保存済みの時計を操作します。無効にしたモードは、カテゴリ選択と自動送りから外れます。"
                  "各モードの自動送りは「利用残量」まで。「電池・IP」は時計で手動選択できます。")

        clock_rotation = self.card("時計カテゴリの自動送り")
        clock_rotation.grid(row=6, column=0, columnspan=2, sticky="ew", pady=(0, 12))
        clock_rotation.columnconfigure(1, weight=1)
        mode_row(clock_rotation, 1, "自動送り", (("オンにする", lambda: self.change_clock_scroll("auto", True)),
                                               ("オフにする", lambda: self.change_clock_scroll("auto", False)),
                                               ("巡回設定を確認", self.change_clock_scroll)))
        for row, (code, name, _) in enumerate(self.CLOCK_MODES, start=2):
            mode_row(clock_rotation, row, name, (("巡回に含める", lambda key=code: self.change_clock_scroll(key, True)),
                                                 ("巡回から外す", lambda key=code: self.change_clock_scroll(key, False))))
        self.hint(clock_rotation, len(self.CLOCK_MODES) + 2, "巡回対象から外した画面は、時計で手動選択できます。"
                  "和時計は「日時計」か「二十四節気」が有効なときに巡回します。")

        controls = self.card("PC ブリッジ")
        controls.grid(row=7, column=0, columnspan=2, sticky="ew")
        controls.columnconfigure(0, weight=1)
        self.hint(controls, 1, "PC が取得した天気や開発情報を時計に送ります。")
        ttk.Checkbutton(controls, text="Claude Projects の作業中を取得", style="Card.TCheckbutton",
                        variable=self.variables["claudeProjects"], onvalue="1", offvalue="0").grid(
            row=2, column=0, sticky="w", pady=(8, 0))
        self.hint(controls, 3, "Claude Desktop で開いている概要の「スレッド」が対象です。")
        buttons = ttk.Frame(controls, style="Card.TFrame")
        buttons.grid(row=4, column=0, columnspan=2, sticky="w", pady=(8, 0))
        self.bridge_buttons = []
        for label, action in (("保存して起動", "start"), ("停止", "stop"), ("状態を確認", "status")):
            button = ttk.Button(buttons, text=label, command=lambda op=action: self.operate(op))
            button.pack(side="left", padx=(0, 8))
            self.bridge_buttons.append(button)
        self.status.register(self.save_button, reload_button, *self.bridge_buttons)

        for variable in self.variables.values():
            variable.trace_add("write", self.changed)
        self.weekday_choice.trace_add("write", self.changed)
        self.load()

    def card(self, title, parent=None):
        frame = ttk.Frame(parent or self, style="Card.TFrame", padding=(16, 12))
        ttk.Label(frame, text=title, style="CardTitle.TLabel").grid(row=0, column=0, columnspan=2, sticky="w")
        return frame

    def field(self, parent, row, column, title, key, span=1, padx=0):
        ttk.Label(parent, text=title, style="Card.TLabel").grid(
            row=row, column=column, columnspan=span, sticky="w", padx=padx, pady=(8, 3))
        entry = ttk.Entry(parent, textvariable=self.variables[key], width=12)
        entry.grid(row=row + 1, column=column, columnspan=span, sticky="ew", padx=padx)
        return entry

    def checkboxes(self, parent, row, options):
        group = ttk.Frame(parent, style="Card.TFrame")
        group.grid(row=row, column=0, columnspan=2, sticky="w", pady=(4, 0))
        for index, (label, key) in enumerate(options):
            ttk.Checkbutton(group, text=label, style="Card.TCheckbutton", variable=self.variables[key]).grid(
                row=0, column=index, sticky="w", padx=(12 if index else 0, 0))

    def hint(self, parent, row, text):
        label = ttk.Label(parent, text=text, style="CardMuted.TLabel", justify="left", wraplength=400)
        label.grid(row=row, column=0, columnspan=2, sticky="ew", pady=(8, 0))
        label.bind("<Configure>", lambda event: label.configure(wraplength=max(80, event.width - 4)))

    def values(self):
        values = {key: variable.get() for key, variable in self.variables.items()}
        values["weekday_coloring"] = self.weekday_codes.get(
            self.weekday_choice.get(), values["weekday_coloring"])
        return Fields(**values)

    @property
    def dirty(self):
        return self.baseline is not None and self.values() != self.baseline

    def changed(self, *_):
        self.notice.set("未保存の変更があります" if self.dirty else "")

    def populate(self, fields):
        self.baseline = fields
        for key, variable in self.variables.items():
            if key != "weekday_coloring":
                variable.set(getattr(fields, key))
        self.variables["weekday_coloring"].set(fields.weekday_coloring)
        self.weekday_choice.set(self.weekday_labels[fields.weekday_coloring])
        self.saved_device.set(fields.device)

    def load(self):
        try:
            self.populate(Fields.from_document(config.read(self.path)))
        except (OSError, ValueError) as error:
            self.baseline = None
            self.saved_device.set("")
            self.notice.set("")
            self.status.message(f"設定を読み込めません。ファイルを確認し、再読み込みしてください。\n{error}")
            return
        self.status.message("設定を読み込みました。" if self.path.exists() else "初回設定です。標準OSで時計を 2.4 GHz Wi-Fi に接続し、「4 - Tools → IP Address」の IPv4 を入力してください。")

    def reload(self):
        if not self.dirty or messagebox.askyesno("再読み込み", "未保存の変更を破棄して設定を読み込みますか？", parent=self):
            self.load()

    def persist(self):
        if self.baseline is None:
            self.status.message("設定を再読み込みしてから保存してください。")
            return False
        try:
            self.populate(save(self.path, self.baseline, self.values()))
        except (OSError, ValueError) as error:
            self.status.message(f"設定を保存できません。{error}")
            return False
        self.status.message("設定を保存しました。")
        return True

    def browse(self):
        path = filedialog.askopenfilename(parent=self, title="Android Debug Bridge を選択",
                                         filetypes=[("Android Debug Bridge", "adb.exe")])
        if path:
            self.variables["adb"].set(path)

    def open_map(self):
        return MapPicker(self, *(self.variables[key].get() for key in ("name", "lat", "lon")), self.use_place)

    def use_place(self, name, lat, lon):
        for key, value in (("name", name), ("lat", f"{lat:.6f}"), ("lon", f"{lon:.6f}")):
            self.variables[key].set(value)
        self.status.message("天気の地点を取り込みました。「設定を保存」で反映します。")

    def operate(self, action):
        if self.status.busy:
            return
        if action == "start":
            if not self.variables["device"].get().strip():
                self.status.message("時計の IPv4 アドレスを入力してから起動してください。")
                self.device.focus_set()
                return
            if not self.persist():
                return
            try:
                device_target(self.path, "")
            except (OSError, ValueError) as error:
                self.status.message(str(error))
                return
        titles = {"start": "ブリッジを起動しています…", "stop": "停止を待っています…", "status": "状態を確認しています…"}
        self.status.run(titles[action], lambda: bridge_action(action))

    def change_mode_scroll(self, enabled):
        def change():
            address, adb = device_target(self.path, "")
            return mode_scroll(address, adb, enabled)
        title = "時計の自動送りを確認しています…" if enabled is None else "時計の自動送りを切り替えています…"
        self.status.run(title, change)

    def change_developer_modes(self, option=None, enabled=None):
        def change():
            address, adb = device_target(self.path, "")
            saved = configure_mode_scroll(address, adb, option, enabled)
            active = [name for index, (_, name) in enumerate(self.DEVELOPER_MODES) if saved.mask & (1 << index)]
            state = "オン" if saved.enabled else "オフ"
            scope = "有効なモードを横断" if saved.across else "モード内"
            return f"時計の自動送りは{state}です。巡回範囲は「{scope}」、有効なモードは「{'・'.join(active) or 'なし'}」です。"

        title = "時計の開発モード設定を確認しています…" if option is None else "時計の開発モード設定を変更しています…"
        self.status.run(title, change)

    def change_clock_scroll(self, option=None, enabled=None):
        def change():
            address, adb = device_target(self.path, "")
            saved = configure_clock_scroll(address, adb, option, enabled)
            active = [name for _, name, bit in self.CLOCK_MODES if saved.mask & bit]
            state = "オン" if saved.enabled else "オフ"
            return f"時計カテゴリの自動送りは{state}です。巡回対象は「{'・'.join(active) or 'なし'}」です。"

        title = "時計カテゴリの巡回設定を確認しています…" if option is None else "時計カテゴリの巡回設定を変更しています…"
        self.status.run(title, change)
