"""Exercise Package against a throwaway repository, including late fixes to a build."""
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import bugdesk as desk


class PackageRequestTests(unittest.TestCase):
    def test_selected_agent_and_draft(self):
        doc = {"packages": []}
        plan = dict(base=dict(version="0.4.0g", commit="abcd123"), head="abcdef0",
                    groups={key: [] for key, _ in desk.PACKAGE_GROUPS}, skip=[],
                    commits=[{}], changed=[], new=[], lists=dict(testers="default", dev="full"))
        with tempfile.TemporaryDirectory() as tmp, \
             mock.patch.object(desk, "DIST", Path(tmp)), \
             mock.patch.object(desk, "CHATS", default_provider="claude") as chats, \
             mock.patch.object(desk, "package_plan", return_value=plan), \
             mock.patch.object(desk, "change_roadmap", side_effect=lambda fn: fn(doc)):
            chats.available.return_value = False
            with self.assertRaises(desk.DeskError):
                desk.package_ask("0.4.0h", [], "check", "", {}, "codex")
            chats.available.return_value = True
            with self.assertRaises(desk.DeskError):
                desk.package_ask("0.4.0h", [], "x" * 30001, "", {}, "codex")
            self.assertFalse(doc["packages"])
            self.assertFalse(list(Path(tmp).iterdir()))
            result = desk.package_ask("0.4.0h", [], "my checks", "", {}, "codex")
            self.assertEqual(chats.hand_over.call_args.args[-1], "codex")
            self.assertEqual(result["provider"], "codex")
            self.assertEqual(doc["packages"][0]["testers"], "my checks\n")


class PackagePlanTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        repo = mock.patch.object(desk, "REPO", self.root)
        repo.start()
        self.addCleanup(repo.stop)
        self.addCleanup(desk._git_cache.clear)
        desk._git_cache.clear()
        self.git("init", "-q")
        self.git("config", "user.email", "desk@example.invalid")
        self.git("config", "user.name", "Desk test")
        self.old = self.commit("old files")
        header = self.root / desk.VERSION_FILE
        header.parent.mkdir(parents=True)
        header.write_text('constexpr char kModVersion[] = "0.4.0g";\n')
        self.bump = self.commit("version")
        self.shipped = self.commit("late fix")
        self.new = self.commit("next fix")
        self.package = dict(state="packaged", version="0.4.0g", head=self.shipped,
                            packaged="2030-01-01T10:00:00+00:00")

    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.root, text=True).strip()

    def commit(self, title):
        (self.root / "file").write_text(title)
        self.git("add", ".")
        self.git("commit", "-q", "--no-gpg-sign", "-m", title)
        return self.git("rev-parse", "--short", "HEAD")

    def test_version_set_by_the_merge_itself(self):
        # A detached release worktree resolves conflicts and bumps the version
        # while merging the feature branch into the build.
        trunk = self.git("branch", "--show-current")
        self.git("checkout", "-q", "-b", "feature")
        (self.root / "change").write_text("code")
        self.commit("feature")
        self.git("checkout", "-q", trunk)
        self.git("merge", "--no-ff", "--no-commit", "feature")
        (self.root / desk.VERSION_FILE).write_text('constexpr char kModVersion[] = "0.4.0h";\n')
        merged = self.commit("prepare tester build")
        self.commit("after release")
        result = desk.since_last_version({"packages": []})
        self.assertEqual(result["base"]["version"], "0.4.0h")
        self.assertEqual(result["base"]["commit"], merged)

    def test_completed_package_invalidates_cache_even_on_same_head(self):
        doc = {"packages": [dict(self.package, state="asked")]}
        self.assertEqual(desk.since_last_version(doc)["base"]["commit"], self.bump)
        doc["packages"][0]["state"] = "packaged"
        diff = desk.since_last_version(doc)
        self.assertEqual(diff["base"]["commit"], self.shipped)
        self.assertEqual([x["hash"] for x in diff["commits"]], [self.new])

    def test_invalid_or_unrelated_snapshot_falls_back_to_version_commit(self):
        self.git("checkout", "-q", "-b", "other", self.bump)
        other = self.commit("other branch")
        self.git("checkout", "-q", "--detach", self.new)
        for marker in (self.old, other, "", "--help", "deadbeef", "HEAD~1"):
            with self.subTest(marker=marker):
                doc = {"packages": [dict(self.package, head=marker)]}
                diff = desk.since_last_version(doc)
                self.assertEqual(diff["base"]["commit"], self.bump)
                self.assertIsNone(diff["packaged"])

    def test_release_stamp_is_not_a_retest(self):
        previous = dict(at="2030-01-01T09:00:00+00:00", stage="building")
        included = dict(at="2030-01-01T09:30:00+00:00", stage="testing")
        later = dict(at="2030-01-01T10:30:00+00:00", stage="testing")
        doc = {"packages": [self.package], "items": [
            dict(id="late", stage="testing", commits=[self.shipped]),
            dict(id="fix", stage="testing", commits=[self.new]),
            dict(id="stamp", stage="testing", history=[previous, included, dict(later, version="0.4.0g")]),
            dict(id="moved", stage="testing", history=[previous, later]),
        ]}
        with mock.patch.object(desk, "load_roadmap", return_value=doc), \
             mock.patch.object(desk, "load_state", return_value={}), \
             mock.patch.object(desk, "package_lists", return_value={}):
            groups = desk.package_plan()["groups"]
        self.assertEqual([r["id"] for r in groups["untested"]], ["fix", "moved"])
        self.assertEqual([r["id"] for r in groups["shipped"]], ["late", "stamp"])


if __name__ == "__main__":
    unittest.main()
