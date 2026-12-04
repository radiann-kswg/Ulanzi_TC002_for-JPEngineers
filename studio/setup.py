"""Commands run by the Windows setup screen. Device operations always take a saved target."""
from dataclasses import dataclass
import ipaddress
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import uuid

from bridge.config import adb_command, read, update
from scripts.device_audio import OPTIONAL_STOCK_FILES, STOCK_FILES
from . import recovery
from .runner import console_python

ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT / "build/TC002Dev"
PATHS = ROOT / "build/studio-paths.json"


def load_paths(path=PATHS):
    values = read(path)
    ide, sample = values.get("ide", os.environ.get("FLYTHINGS_HOME", "")), values.get("sample", "")
    if not isinstance(ide, str) or not isinstance(sample, str):
        raise ValueError("フォルダーは文字列で指定してください。")
    return ide, sample


def store_paths(ide, sample, path=PATHS):
    update(path, lambda current: {**current, "ide": ide, "sample": sample})


def run_logged(args, action):
    logs = ROOT / "build/studio-logs"
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix=action+"-", suffix=".log", dir=logs, delete=False) as log:
        result = subprocess.run(args, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT,
                                env={**os.environ, "PYTHONIOENCODING": "utf-8", "GIT_TERMINAL_PROMPT": "0"},
                                creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        with open(log.name, "rb") as stream:
            stream.seek(max(0, stream.seek(0, os.SEEK_END) - 4096))
            tail = stream.read().decode("utf-8", "replace").splitlines()
        reason = next((line.strip() for line in reversed(tail) if line.strip()), "")
        raise RuntimeError(f"{reason[:260]}\nログ {log.name}")
    return Path(log.name)


def setup_tools(ide, sample):
    store_paths(ide, sample)
    python = console_python()
    for target, requirements in (("bridge-deps", ["-r", str(ROOT / "bridge/requirements.txt")]),
                                 ("audio-tools", ["imageio-ffmpeg==0.6.0"])):
        run_logged([python, "-m", "pip", "install", "--disable-pip-version-check", "--upgrade",
                    "--target", str(ROOT / "build" / target), *requirements], "dependencies")
    return "PC ブリッジと一時実行の音声ツールを準備しました。"


def build_project(ide, sample, prepare_only=False):
    args = [console_python(), str(ROOT / "scripts/build-device.py")]
    if ide:
        args.extend(["--ide", ide])
    elif not prepare_only:
        raise ValueError("FlyThings IDE のフォルダーを選んでください。")
    if sample:
        args.extend(["--sample", sample])
    if prepare_only:
        args.append("--prepare-only")
    store_paths(ide, sample)
    log = run_logged(args, "prepare" if prepare_only else "build")
    report = ["プロジェクトを生成しました。" if prepare_only else "ARM ビルドが完了しました。"]
    prefix = "Preserved previous local files outside the image project: "
    with log.open(encoding="utf-8", errors="replace") as lines:
        for line in lines:
            if line.startswith(prefix):
                report.append(f"旧ファイルの退避先　{line[len(prefix):].rstrip()}")
    report.append(f"ログ　{log}")
    return "\n".join(report)


def open_ide(ide):
    exe = Path(ide) / "bin/ide.exe"
    if not ide or not exe.is_file():
        raise ValueError("bin/ide.exe を含む FlyThings IDE のフォルダーを選んでください。")
    if not (PROJECT / ".project").is_file():
        raise ValueError("先に「プロジェクトを生成」を実行してください。")
    subprocess.Popen([str(exe.resolve()), "-data", str(ROOT / "flythings-workspace")], cwd=ROOT)
    return "FlyThings で build/TC002Dev を既存プロジェクトとしてインポートしてください。"


def device_target(config_path, ide):
    conf = read(config_path)
    try:
        address = str(ipaddress.IPv4Address(conf.get("device", "")))
    except ValueError:
        raise ValueError("「接続と表示」で時計の IPv4 アドレスを保存してください。") from None
    adb = adb_command(conf, ide)
    if not shutil.which(adb):
        raise ValueError("ADB が見つかりません。「接続と表示」で adb.exe を指定してください。")
    return address, adb


def debug_device(address, adb, restore):
    if not restore and not (PROJECT / "Release/libzkgui.so").is_file():
        raise ValueError("先に「ARM ビルド」を実行してください。")
    args = [console_python(), str(ROOT / "scripts/debug-device.py"), address, "--adb", adb]
    if restore:
        args.append("--restore")
    run_logged(args, "restore" if restore else "debug")
    return f"{address} の一時設定を解除しました。" if restore else f"{address} で独自時計が起動しました。"


def _mode_scroll_mailbox(address, adb, *, extended_clock=False):
    serial = str(ipaddress.IPv4Address(address)) + ":5555"

    def run(*args):
        return subprocess.run([adb, *args], capture_output=True, text=True, timeout=5,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))

    if run("connect", serial).returncode or run("-s", serial, "get-state").stdout.strip() != "device":
        raise RuntimeError("時計に接続できません。保存した IP アドレスと時計の接続を確認してください。")

    def request(pid, operation, value=None):
        token = uuid.uuid4().hex
        inbox = "/tmp/tc002-mode-scroll.request"
        temp = f"{inbox}.{token}"
        # Publish a complete request in one rename so the clock cannot read a partial file.
        fields = f"{token} {pid} {operation}"
        if value is not None:
            fields += f" {value}"
        if extended_clock:
            fields += " 4 5"  # Older firmware reads only the first capability.
        command = (f"echo '{fields}' > {temp} && "
                   f"mv {temp} {inbox} && echo READY")
        if run("-s", serial, "shell", command).stdout.strip() != "READY":
            raise RuntimeError("時計へ自動送りの設定を送れませんでした。")
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            reply = run("-s", serial, "shell", "cat /tmp/tc002-mode-scroll.response").stdout.split()
            if (len(reply) >= 3 and reply[0] == token and len(reply[1]) <= 10 and
                    reply[1].isascii() and reply[1].isdecimal()):
                clock_pid = int(reply[1])
                if clock_pid > 0 and (pid == 0 or pid == clock_pid):
                    return clock_pid, reply[2:]
            time.sleep(0.2)
        raise RuntimeError("時計から応答がありません。自動送りに対応した独自時計を起動してからお試しください。")

    return request


def mode_scroll(address, adb, enabled=None):
    request = _mode_scroll_mailbox(address, adb)

    def read_setting(pid, operation):
        clock_pid, reply = request(pid, operation)
        if reply == ["2"]:
            raise RuntimeError("時計に設定を保存できませんでした。")
        if reply not in (["0"], ["1"]):
            raise RuntimeError("時計から自動送りの状態を読み取れませんでした。")
        return clock_pid, reply[0] == "1"

    pid, current = read_setting(0, -1)
    if enabled is not None and current != enabled:
        _, current = read_setting(pid, int(enabled))
    return f"時計の自動送りは{'オン' if current else 'オフ'}です。"


@dataclass(frozen=True)
class ModeScrollSettings:
    enabled: bool
    across: bool
    mask: int


def _scroll_operation(operations, option, enabled):
    if option is None:
        if enabled is not None:
            raise ValueError("変更する項目を指定してください。")
        return None
    if option not in operations or not isinstance(enabled, bool):
        raise ValueError("無効な自動送り設定です。")
    return operations[option]


def configure_mode_scroll(address, adb, option=None, enabled=None):
    """Read the live settings or change one option and return the clock's saved state."""
    operation = _scroll_operation({"across": 3, "github": 4, "claude": 5, "codex": 6}, option, enabled)
    request = _mode_scroll_mailbox(address, adb)

    def read_settings(pid, operation, value=None):
        clock_pid, reply = request(pid, operation, value)
        if len(reply) == 4 and reply[0] == "2":
            raise RuntimeError("時計に設定を保存できませんでした。")
        if (len(reply) != 4 or reply[0] != "0" or reply[1] not in ("0", "1") or
                reply[2] not in ("0", "1") or len(reply[3]) != 1 or reply[3] not in "01234567"):
            raise RuntimeError("時計から巡回範囲と有効なモードを読み取れませんでした。")
        return clock_pid, ModeScrollSettings(reply[1] == "1", reply[2] == "1", int(reply[3]))

    pid, saved = read_settings(0, -2)
    if operation is not None:
        _, saved = read_settings(pid, operation, int(enabled))
    return saved


@dataclass(frozen=True)
class ClockScrollSettings:
    enabled: bool
    mask: int
    japanese_supported: bool = False


def configure_clock_scroll(address, adb, option=None, enabled=None):
    """Read or update automatic rotation within the clock category."""
    operations = {"auto": 7, "world": 8, "clock": 9, "calendar": 10, "weather": 11, "japanese": 12}
    operation = _scroll_operation(operations, option, enabled)
    request = _mode_scroll_mailbox(address, adb, extended_clock=True)

    def read_settings(pid, command, value=None):
        clock_pid, reply = request(pid, command, value)
        japanese_supported = reply[3:] == ["5"]
        if len(reply) != 3 and not japanese_supported:
            raise RuntimeError("時計から巡回対象を読み取れませんでした。")
        status, enabled, mask = reply[:3]
        if status == "2":
            raise RuntimeError("時計に設定を保存できませんでした。")
        valid_masks = {str(value) for value in range(32 if japanese_supported else 16)}
        if status != "0" or enabled not in ("0", "1") or mask not in valid_masks:
            raise RuntimeError("時計から巡回対象を読み取れませんでした。")
        return clock_pid, ClockScrollSettings(enabled == "1", int(mask), japanese_supported)

    pid, saved = read_settings(0, -3)
    if option == "japanese" and not saved.japanese_supported:
        raise RuntimeError("和時計を巡回に含めるには、時計側のアプリを更新してください。")
    if operation is not None:
        _, saved = read_settings(pid, operation, int(enabled))
    return saved


def restore_stock(address, adb, source, ide, sample):
    recovery.inspect_image(source)
    project = ROOT / "build/TC002StockRecovery"
    args = [console_python(), str(ROOT / "scripts/build-device.py"), "--ide", ide,
            "--output", str(project), "--stock-recovery"]
    if sample:
        args.extend(["--sample", sample])
    run_logged(args, "stock-recovery-build")

    def debug(restore):
        args = [console_python(), str(ROOT / "scripts/debug-device.py"), address,
                "--adb", adb, "--project", str(project)]
        if restore:
            args.append("--restore")
        run_logged(args, "stock-recovery-loader")

    return recovery.restore(address, adb, source, debug, recovery.digest(project / "Release/libzkgui.so"))


def copy_stock_sounds(source):
    """Merge known factory files from this clock's backup into its personal build."""
    if not (PROJECT / ".project").is_file():
        raise ValueError("先に「プロジェクトを生成」を実行してください。")
    source = Path(source)
    available = [name for name in STOCK_FILES + OPTIONAL_STOCK_FILES if (source / name).is_file()]
    if not available:
        raise RuntimeError("標準音源が見つかりません。同じ時計のバックアップの ui/audio を選んでください。")
    folder = PROJECT / "resources/audio"
    with tempfile.TemporaryDirectory(dir=PROJECT.parent) as work:
        for name in available:
            copy = Path(work) / name
            shutil.copyfile(source / name, copy)
            if not copy.stat().st_size:
                raise RuntimeError(f"標準音源 {name} が空です。音源の読み出し元を確認してください。")
        folder.mkdir(parents=True, exist_ok=True)
        for name in available:
            os.replace(Path(work) / name, folder / name)
    missing = [name for name in STOCK_FILES if name not in available]
    report = f"標準音源を{len(available)}点取り込みました。"
    if missing:
        report += "取り込み元にない音源　" + "、".join(missing) + "。"
    return report + "FlyThings で Image Build を実行してください。"


def import_stock_sounds(address, adb):
    serial = str(ipaddress.IPv4Address(address)) + ":5555"
    with tempfile.TemporaryDirectory() as work:
        incoming = Path(work) / "audio"
        for args in (["connect", serial], ["-s", serial, "pull", "/res/ui/audio", str(incoming)]):
            result = subprocess.run([adb, *args], capture_output=True, timeout=30,
                                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            if result.returncode:
                raise RuntimeError("標準音源を取得できませんでした。時計の接続を確認するか、バックアップから取り込んでください。")
        return copy_stock_sounds(incoming)
