import tempfile
import unittest
from contextlib import closing
from dataclasses import replace
from pathlib import Path

from bridge import config, store, weather
from studio.settings import Fields


class ClaudeProjectsTests(unittest.TestCase):
    def test_projects_is_opt_in_and_uses_the_saved_configuration(self):
        fields = Fields.from_document({})
        self.assertEqual(fields.claudeProjects, "0")
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "local.json"
            self.assertFalse(config.settings(path)["claudeProjects"])
            changed = replace(fields, claudeProjects="1")
            config.update(path, changed.apply)
            self.assertTrue(config.settings(path)["claudeProjects"])
            self.assertEqual(Fields.from_document(config.read(path)), changed)
        with self.assertRaises(ValueError):
            Fields.from_document({"claudeProjects": "false"})

    def test_only_a_current_overview_contributes_working_threads(self):
        with closing(store.open_db(":memory:")) as db:
            now = 1786000000
            store.save(db, "claude.agents", {
                "sessionScope": 1, "sessions": [["code", "Code task", "working", now]],
            }, now, 90)
            store.save(db, "claude.projects", {
                "sessionScope": 1, "sessions": [["project", "Project task", "working", now]],
            }, now, 90)

            def feed(at=now):
                return store.snapshot(db, weather.AKO, at).decode()

            current = feed()
            self.assertIn(f"row\t1\t2\t{now}\tProject task", current)
            self.assertIn("作業 2 待ち 0", current)
            self.assertIn("Projects 開いた概要のみ", current)
            self.assertNotIn("claude-input-", current)
            self.assertNotIn("Project task", feed(now + 91))

            store.failed(db, "claude.projects")
            unavailable = feed()
            self.assertNotIn("Project task", unavailable)
            self.assertIn("作業 1 待ち 0", unavailable)
            self.assertIn("Projects 概要 未取得", unavailable)

            store.save(db, "claude.projects", {"sessionScope": 1, "sessions": []}, now, 90)
            self.assertIn("Projects 開いた概要のみ", feed())
            self.assertIn("作業 1 待ち 0", feed())


if __name__ == "__main__":
    unittest.main()
