"""Restore the verified TC002 stock resource image through a temporary FlyThings loader."""
import ipaddress
from pathlib import Path
import subprocess
import tempfile
import time
import uuid

from .tf_card import digest, image_size


STOCK_VERSION = "2.0.4"
STOCK_IMAGE = "1964d1cfef83261979251be1781fa7d1f0ffb0dfb6dc278c9e2a4b77358f6163"
STOCK_LIBRARY = "86617b81e119578500f30102b63ef391af9d2d79f2c5821a50ffe97d36a5f88e"
STAGING = "/mnt/extsd/tc002-stock-restore"


def inspect_image(source):
    size = image_size(source)
    if size != 3158588 or digest(source) != STOCK_IMAGE:
        raise ValueError(f"照合済みの純正 {STOCK_VERSION} バックアップと SHA-256 が一致しません。")
    return size


def restore(address, adb, source, debug, loader_hash):
    inspect_image(source)
    serial = str(ipaddress.IPv4Address(address)) + ":5555"

    def run(*args):
        response = subprocess.run([adb, *args], capture_output=True, timeout=12,
                                  creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        if response.returncode:
            raise RuntimeError("時計との ADB 通信に失敗しました。")
        return response.stdout.decode("utf-8", "replace").strip()

    def shell(command):
        return run("-s", serial, "shell", command)

    def boot():
        return uuid.UUID(shell("cat /proc/sys/kernel/random/boot_id"))

    def matches(remote, expected):
        with tempfile.TemporaryDirectory() as work:
            local = Path(work) / "readback"
            run("-s", serial, "pull", remote, str(local))
            return local.is_file() and digest(local) == expected

    run("connect", serial)
    if shell("if [ ! -e /tmp/EasyUI.cfg ]; then getprop sys.zkapp.state; fi") != "running":
        raise RuntimeError("時計の一時実行を終了し、常設アプリが起動してから復元してください。")
    partitions = shell("cat /proc/mtd").splitlines()
    if not {'mtd3: 00800000 00010000 "res"', 'mtd7: 00880000 00010000 "UDISK"'} <= set(partitions):
        raise RuntimeError("この時計の記憶領域が対応する TC002 と一致しません。")
    original_boot = boot()
    if matches("/res/lib/libzkgui.so", STOCK_LIBRARY):
        return f"すでに純正 {STOCK_VERSION} が常設されています。"
    if shell(f"mkdir {STAGING} && echo READY") != "READY":
        raise RuntimeError("時計に以前の復元作業が残っています。状態を確かめてから再試行してください。")

    started = False
    armed = False
    try:
        run("-s", serial, "push", str(source), f"{STAGING}/update.img")
        if not matches(f"{STAGING}/update.img", STOCK_IMAGE):
            raise RuntimeError("時計から読み戻したイメージが一致しません。")
        debug(False)
        started = True
        pid = shell("cat /tmp/tc002-dev.ready")
        if (boot() != original_boot or not pid.isascii() or not pid.isdecimal() or
                "/tmp/lib/tc002-dev.so" not in shell(f"cat /proc/{pid}/maps") or
                not matches("/tmp/lib/tc002-dev.so", loader_hash)):
            raise RuntimeError("復元用ローダーを確認できません。")
        armed = True  # A lost connection may mean the clock has already begun installing.
        try:
            shell(f"cd {STAGING} && echo 3 > zkautoupgrade && touch armed")
        except (RuntimeError, OSError, subprocess.SubprocessError):
            pass

        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            try:
                run("connect", serial)
                if boot() != original_boot:
                    if (shell("getprop sys.zkapp.state") == "running" and
                            matches("/res/lib/libzkgui.so", STOCK_LIBRARY)):
                        return f"純正 {STOCK_VERSION} に戻りました。再起動と常設ライブラリの SHA-256 を照合しました。"
                elif shell(f"if [ -f {STAGING}/result ]; then cat {STAGING}/result; fi") == "rejected":
                    armed = False
                    break
            except (ValueError, RuntimeError, OSError, subprocess.SubprocessError):
                pass
            time.sleep(2)
        if armed:
            raise RuntimeError("復元結果を確認できません。書き込み中の可能性があるため、給電を維持して時計の画面を確認してください。")
        raise RuntimeError("時計がイメージを受け付けませんでした。")
    except Exception as failure:
        if not armed:
            try:
                run("connect", serial)
                if started:
                    debug(True)
                shell(f"cd {STAGING} && rm -f update.img zkautoupgrade armed received result && cd / && rmdir {STAGING}")
            except (RuntimeError, OSError, subprocess.SubprocessError) as cleanup:
                raise RuntimeError(f"{failure}\n一時領域の後片付けを確認できませんでした。") from cleanup
        raise
