from pathlib import Path
import subprocess
import unittest
from unittest.mock import Mock, patch

from studio import recovery


class RecoveryTests(unittest.TestCase):
    def test_unrecognised_stock_image_stops_before_connecting(self):
        with patch.object(recovery, "image_size", return_value=3158588), \
             patch.object(recovery, "digest", return_value="wrong image"), \
             patch.object(recovery.subprocess, "run") as adb:
            with self.assertRaisesRegex(ValueError, "SHA-256"):
                recovery.restore("192.0.2.1", "adb", Path("update.img"), Mock(), "loader")
        adb.assert_not_called()

    def test_transfer_and_loader_are_checked_before_arming(self):
        for corrupt in ("", "update.img", "tc002-dev.so"):
            with self.subTest(corrupt=corrupt):
                self.verify_order(corrupt)

    def verify_order(self, corrupt):
        events = []
        armed = False
        debug = Mock(side_effect=lambda restore: events.append("restore" if restore else "loader"))
        boot_ids = ["00000000-0000-0000-0000-000000000001", "00000000-0000-0000-0000-000000000002"]

        def adb(args, **_):
            nonlocal armed
            reply = ""
            if args[3:4] == ["pull"]:
                remote = args[4]
                events.append(remote)
                values = {"update.img": recovery.STOCK_IMAGE, "tc002-dev.so": "loader",
                          "libzkgui.so": recovery.STOCK_LIBRARY if armed else "custom"}
                name = remote.rsplit("/", 1)[1]
                Path(args[5]).write_text("mismatch" if name == corrupt else values[name])
            elif args[3:4] == ["shell"]:
                command = args[4]
                if command == "cat /proc/mtd":
                    reply = 'mtd3: 00800000 00010000 "res"\nmtd7: 00880000 00010000 "UDISK"'
                elif command == "cat /proc/sys/kernel/random/boot_id":
                    reply = boot_ids[int(armed)]
                elif "getprop sys.zkapp.state" in command:
                    reply = "running"
                elif command.startswith("mkdir "):
                    reply = "READY"
                elif command == "cat /tmp/tc002-dev.ready":
                    reply = "123"
                elif command == "cat /proc/123/maps":
                    reply = "/tmp/lib/tc002-dev.so"
                elif "touch armed" in command:
                    events.append("armed")
                    armed = True
                elif "rmdir" in command:
                    events.append("cleanup")
            return subprocess.CompletedProcess(args, 0, reply.encode())

        with patch.object(recovery, "inspect_image"), \
             patch.object(recovery, "digest", side_effect=lambda path: path.read_text()), \
             patch.object(recovery.subprocess, "run", side_effect=adb):
            args = ("192.0.2.1", "adb", Path("update.img"), debug, "loader")
            if corrupt:
                with self.assertRaises(RuntimeError):
                    recovery.restore(*args)
                self.assertNotIn("armed", events)
                self.assertIn("cleanup", events)
                self.assertEqual("restore" in events, corrupt == "tc002-dev.so")
            else:
                self.assertIn("純正 2.0.4 に戻りました", recovery.restore(*args))
                self.assertLess(events.index(recovery.STAGING + "/update.img"), events.index("loader"))
                self.assertLess(events.index("/tmp/lib/tc002-dev.so"), events.index("armed"))
                self.assertEqual(events[-1], "/res/lib/libzkgui.so")
                self.assertNotIn("restore", events)
